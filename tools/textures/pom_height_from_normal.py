#!/usr/bin/env python3
# net1050 (dg_plan §3.20, шаг 2 - единый источник высоты; 7е): высота POM/тесселяции из обычной карты нормалей `<имя>_bump.dds`
# для карт, у которых альфа `<имя>_bump#.dds` плоская или слабая (в Зове Припяти таких десятки, см. net1002).
#
# Как: нормаль X-Ray DXT5 - nx = альфа, ny = синий (шейдер: Nu.wzy), nz = зелёный. Склон g = (-nx/nz, -ny/nz), высота -
# периодическое интегрирование (Frankot-Chellappa, БПФ: текстура тайлится, шва нет). На `briks_br2` (там есть и родная
# высота) совпадение с родной альфой - 0,83 (знаки: +,+). Крупный дрейф интегрирования срезается высоким срезом
# (--lowcut, циклов на текстуру), затем процентили 1..99 растягиваются на 0..255.
# Запись - только в альфа-блоки BC3 (8 байт из 16; цвет RGB и размеры не трогаются), мипы пересчитываются из той же высоты.
#
#   pom_height_from_normal.py <gamedata/textures> [--apply] [--backup out.tgz] [--manifest out.json]
#                             [--weak 24] [--only подстрока] [--force] [--lowcut 2] [--png папка]
# Без --apply - только список (имя, диапазон родной высоты, что будет). --weak: порог диапазона p1..p99 родной альфы
# (0..255), ниже него - заменяем (умолч. 24); --force - заменить и сильные (проверка/эксперимент).
import argparse, json, os, struct, sys, tarfile, time
import numpy as np
from PIL import Image

SKIP_DIRS = ('act/', 'wpn/', 'ui/', 'pfx/', 'fx/', 'item/', 'ed/', 'intro/', 'outro/')


def read_dds(path):
    d = open(path, 'rb').read()
    if d[:4] != b'DDS ':
        raise ValueError('не DDS')
    h = struct.unpack('<31I', d[4:128])
    if d[84:88] != b'DXT5':
        raise ValueError('не DXT5')
    return d, h[2], h[3], max(h[6], 1)   # данные, высота, ширина, число мипов


def level_sizes(w, h, mips):
    out, off = [], 128
    for i in range(mips):
        lw, lh = max(w >> i, 1), max(h >> i, 1)
        n = max((lw + 3) // 4, 1) * max((lh + 3) // 4, 1) * 16
        out.append((lw, lh, off, n))
        off += n
    return out


def decode_rgba(path):
    return np.array(Image.open(path).convert('RGBA')).astype(np.float64) / 255.0


def alpha_range(path):
    d, h, w, mips = read_dds(path)
    a = np.array(Image.open(path).convert('RGBA'))[..., 3].astype(np.float64)
    lo, hi = np.percentile(a, [1, 99])
    return float(lo), float(hi)


def height_from_normal(nrm, lowcut):
    nx = nrm[..., 3] * 2 - 1
    ny = nrm[..., 2] * 2 - 1
    nz = np.sqrt(np.clip(1 - nx * nx - ny * ny, 0.05, 1.0))
    gx, gy = -nx / nz, -ny / nz
    h, w = gx.shape
    kx, ky = np.meshgrid(np.fft.fftfreq(w), np.fft.fftfreq(h))
    den = (2 * np.pi) ** 2 * (kx ** 2 + ky ** 2)
    den[0, 0] = 1.0
    f = (-1j * 2 * np.pi * kx * np.fft.fft2(gx) - 1j * 2 * np.pi * ky * np.fft.fft2(gy)) / den
    f[0, 0] = 0.0
    if lowcut > 0:   # мягкий высокий срез: гасим периоды длиннее ~ 1/lowcut текстуры (дрейф интегрирования)
        r = np.sqrt((kx * w) ** 2 + (ky * h) ** 2)
        f *= np.clip((r - 0.5 * lowcut) / max(0.5 * lowcut, 1e-6), 0.0, 1.0) ** 2
    hh = np.real(np.fft.ifft2(f))
    lo, hi = np.percentile(hh, [1, 99])
    return np.clip((hh - lo) / max(hi - lo, 1e-9), 0.0, 1.0)


def encode_bc3_alpha(v):
    """v - (nb, 16) значения 0..255; возврат (nb, 8) байт блока альфы (режим a0 > a1)"""
    a0 = np.ceil(v.max(axis=1)).astype(np.int64)
    a1 = np.floor(v.min(axis=1)).astype(np.int64)
    a0 = np.maximum(a0, a1 + 1)
    a0 = np.minimum(a0, 255)
    a1 = np.minimum(a1, a0 - 1)
    pal = np.empty((v.shape[0], 8))
    pal[:, 0], pal[:, 1] = a0, a1
    for i in range(6):
        pal[:, 2 + i] = ((6 - i) * a0 + (1 + i) * a1) / 7.0
    idx = np.abs(v[:, :, None] - pal[:, None, :]).argmin(axis=2).astype(np.uint64)
    bits = np.zeros(v.shape[0], dtype=np.uint64)
    for t in range(16):
        bits |= idx[:, t] << np.uint64(3 * t)
    out = np.empty((v.shape[0], 8), dtype=np.uint8)
    out[:, 0], out[:, 1] = a0.astype(np.uint8), a1.astype(np.uint8)
    for b in range(6):
        out[:, 2 + b] = ((bits >> np.uint64(8 * b)) & np.uint64(0xFF)).astype(np.uint8)
    return out


def write_alpha(path, hmap):
    """заменяет альфу DXT5 высотой hmap (0..1), мипы - усреднением; цветовые блоки не трогаются"""
    d, h, w, mips = read_dds(path)
    buf = bytearray(d)
    cur = hmap * 255.0
    for i, (lw, lh, off, n) in enumerate(level_sizes(w, h, mips)):
        if i > 0:
            ch, cw = cur.shape
            nh, nw = max(ch // 2, 1), max(cw // 2, 1)
            cur = cur[:nh * 2, :nw * 2].reshape(nh, 2, nw, 2).mean(axis=(1, 3)) if ch > 1 and cw > 1 else cur
        bx, by = max((lw + 3) // 4, 1), max((lh + 3) // 4, 1)
        pad = np.zeros((by * 4, bx * 4))
        pad[:cur.shape[0], :cur.shape[1]] = cur[:by * 4, :bx * 4]
        if cur.shape[0] < by * 4 or cur.shape[1] < bx * 4:   # мелкие мипы (< 4x4): край добиваем краем
            pad = np.pad(cur, ((0, by * 4 - cur.shape[0]), (0, bx * 4 - cur.shape[1])), mode='edge')
        blocks = pad.reshape(by, 4, bx, 4).transpose(0, 2, 1, 3).reshape(by * bx, 16)
        enc = encode_bc3_alpha(blocks)
        arr = np.frombuffer(bytes(buf[off:off + n]), dtype=np.uint8).copy().reshape(-1, 16)
        arr[:, :8] = enc
        buf[off:off + n] = arr.tobytes()
    return bytes(buf)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('root')
    ap.add_argument('--apply', action='store_true')
    ap.add_argument('--backup')
    ap.add_argument('--manifest')
    ap.add_argument('--weak', type=float, default=24.0)
    ap.add_argument('--only', default='')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--lowcut', type=float, default=2.0)
    ap.add_argument('--png')
    a = ap.parse_args()
    todo, skipped = [], 0
    for d, _, fs in os.walk(a.root):
        for f in sorted(fs):
            if not f.endswith('_bump#.dds'):
                continue
            hp = os.path.join(d, f)
            rel = os.path.relpath(hp, a.root).replace('\\', '/')
            if rel.startswith(SKIP_DIRS) or a.only not in rel:
                continue
            npth = os.path.join(d, f.replace('_bump#.dds', '_bump.dds'))
            if not os.path.exists(npth):
                skipped += 1
                continue
            try:
                lo, hi = alpha_range(hp)
                read_dds(npth)
            except Exception as e:
                print(f'? {rel}: {e}')
                continue
            if (hi - lo) < a.weak or a.force:
                todo.append((hp, npth, rel, lo, hi))
    print(f'кандидатов: {len(todo)} (без `_bump.dds`: {skipped})')
    for hp, npth, rel, lo, hi in todo:
        print(f'  {rel}: родная высота {lo:.0f}..{hi:.0f}')
    if not a.apply:
        print('Без --apply файлы не менялись.')
        return 0
    if a.backup:
        with tarfile.open(a.backup, 'w:gz') as t:
            for hp, _, rel, _, _ in todo:
                t.add(hp, arcname=rel)
        print('копия:', a.backup)
    man = {}
    for hp, npth, rel, lo, hi in todo:
        hmap = height_from_normal(decode_rgba(npth), a.lowcut)
        data = write_alpha(hp, hmap)   # сначала считаем: open(.., 'wb') обнуляет файл
        with open(hp, 'wb') as fo:
            fo.write(data)
        man[rel] = {'src': 'normal', 'from': os.path.basename(npth), 'old_lo': lo, 'old_hi': hi, 'lowcut': a.lowcut}
        if a.png:
            os.makedirs(a.png, exist_ok=True)
            Image.fromarray((hmap * 255).astype('uint8')).save(os.path.join(a.png, rel.replace('/', '_') + '.png'))
        print('записано:', rel)
    if a.manifest:
        old = json.load(open(a.manifest, encoding='utf-8')) if os.path.exists(a.manifest) else {}
        old.update(man)
        json.dump(old, open(a.manifest, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
