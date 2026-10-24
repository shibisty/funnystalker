#!/usr/bin/env python3
# net1002 (dg_plan §3.20, шаг 2б): выравнивание высот POM в альфе карт `*_bump#.dds` (DXT5).
# В текстурах Зова Припяти высота в альфе bump# сжата в узкий диапазон (кирпич: ~45..162 из 255) и не доходит до 1:
# POM (луч сверху, 1 - поверхность) видит «утопленную» плоскость со слабым рельефом. Растягиваем p0.5..p99.5 -> 0..255
# прямо в альфа-блоках BC3 (две опорные точки на блок 4x4, индексы не трогаем): аффинное преобразование точно
# сохраняет интерполяцию, цвет (RGB-блоки) и все мипы - без пережатия. Бэкап исходников - tar.gz, параметры - манифест.
#   pom_height.py <gamedata/textures> [--apply] [--backup out.tgz] [--manifest out.json] [--restore in.tgz]
import argparse, json, os, struct, sys, tarfile, time
import numpy as np
from PIL import Image

SKIP_DIRS = ('act/', 'wpn/', 'ui/', 'pfx/', 'fx/', 'item/', 'ed/', 'intro/', 'outro/')  # персонажи, оружие, интерфейс
FULL = 230   # диапазон уже почти полный - не трогаем
FLAT = 10    # высоты нет (константа 127) - нечего растягивать
GAIN_PAR = 8.0  # помеченные «параллакс» в .thm - высота рисовалась для него, растягиваем полностью
GAIN = 4.0      # остальные - не больше x4: узкий диапазон там - растягивать шум и ступени DXT опасно


def thm_bumps(root):
    """карты рельефа, на которые ссылаются .thm (режим bump: 2 - use, 3 - use+parallax)"""
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            if not f.endswith('.thm') or f.endswith('_bump.thm'):
                continue
            b = open(os.path.join(d, f), 'rb').read()
            i = 0
            while i + 8 <= len(b):
                cid, sz = struct.unpack_from('<II', b, i)
                c = b[i + 8:i + 8 + sz]
                if (cid & 0x7fffffff) == 0x0817 and len(c) >= 8:
                    mode = struct.unpack_from('<I', c, 4)[0]
                    name = c[8:].split(b'\0')[0].decode('latin1').replace('\\', '/').lower()
                    if name and mode in (2, 3):
                        out.setdefault(name + '#.dds', set()).add(mode)
                i += 8 + sz
    return out


def dds_blocks(path):
    b = bytearray(open(path, 'rb').read())
    if b[:4] != b'DDS ' or b[84:88] != b'DXT5':
        return None, None
    payload = len(b) - 128
    if payload % 16:
        return None, None
    return b, np.frombuffer(b, dtype=np.uint8, offset=128).reshape(-1, 16).copy()


def remap(blocks, lo, hi):
    a0 = blocks[:, 0].astype(np.int32)
    a1 = blocks[:, 1].astype(np.int32)
    k = 255.0 / max(hi - lo, 1e-3)
    n0 = np.clip(np.rint((a0 - lo) * k), 0, 255).astype(np.int32)
    n1 = np.clip(np.rint((a1 - lo) * k), 0, 255).astype(np.int32)
    # режим блока задаётся порядком опорных точек (a0 > a1 - 8 значений, иначе 6 + явные 0/255) - сохраняем
    eight = a0 > a1
    bad = eight & (n0 <= n1)
    up = bad & (n1 < 255)
    n0 = np.where(up, n1 + 1, n0)
    dn = bad & ~up
    n1 = np.where(dn, 254, n1)
    n0 = np.where(dn, 255, n0)
    six = ~eight
    n1 = np.where(six & (n0 > n1), n0, n1)
    blocks[:, 0] = n0.astype(np.uint8)
    blocks[:, 1] = n1.astype(np.uint8)
    return blocks


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('root')
    ap.add_argument('--apply', action='store_true')
    ap.add_argument('--backup')
    ap.add_argument('--manifest')
    ap.add_argument('--only', help='подстрока пути - для пробы')
    ap.add_argument('--budget', type=float, default=0, help='секунд на запуск (0 - без ограничения)')
    a = ap.parse_args()
    root = a.root
    refs = thm_bumps(root)
    man = json.load(open(a.manifest)) if a.manifest and os.path.exists(a.manifest) else {}
    todo = []
    for rel, modes in sorted(refs.items()):
        if rel.startswith(SKIP_DIRS) or (a.only and a.only not in rel) or rel in man:
            continue
        p = os.path.join(root, rel)
        if not os.path.exists(p):
            continue
        im = Image.open(p)
        im.draft('RGBA', (512, 512))
        al = np.asarray(im.convert('RGBA'))[..., 3].astype(np.float32)
        lo, hi = (float(x) for x in np.percentile(al, [0.5, 99.5]))
        if hi - lo < FLAT or (hi - lo >= FULL and hi >= 245):
            continue
        lo = min(lo, hi - 255.0 / (GAIN_PAR if 3 in modes else GAIN))  # верх -> 255 (поверхность), низ - не дальше x GAIN
        todo.append((rel, lo, hi, sorted(modes)))
    print(f'карт рельефа по .thm: {len(refs)}, к выравниванию: {len(todo)}')
    for rel, lo, hi, m in todo[:12]:
        print(f'  {rel}: {lo:.0f}..{hi:.0f} -> 0..255  (thm {m})')
    if not a.apply:
        return
    # по частям (оболочка с ограничением времени): бэкап файла - в tar (дописывается), затем правка, манифест - в конце
    t0 = time.time()
    done = 0
    tf = tarfile.open(a.backup, 'a' if os.path.exists(a.backup) and os.path.getsize(a.backup) > 0 else 'w') if a.backup else None
    try:
        for rel, lo, hi, m in todo:
            if a.budget and time.time() - t0 > a.budget:
                break
            p = os.path.join(root, rel)
            b, blocks = dds_blocks(p)
            if b is None:
                print('  пропуск (не DXT5):', rel)
                man[rel] = {'skip': 'not dxt5'}
                continue
            if tf:
                tf.add(p, arcname=rel)
            b[128:] = remap(blocks, lo, hi).tobytes()
            tmp = p + '.tmp'
            open(tmp, 'wb').write(b)
            os.replace(tmp, p)
            man[rel] = {'lo': round(lo, 2), 'hi': round(hi, 2), 'thm': m}
            done += 1
    finally:
        if tf:
            tf.close()
        if a.manifest:
            json.dump(man, open(a.manifest, 'w'), indent=1, sort_keys=True)
    left = len(todo) - done
    print(f'готово: {done} за {time.time() - t0:.1f} с, осталось {left}')


if __name__ == '__main__':
    main()
