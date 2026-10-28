#!/usr/bin/env python3
# net1049 (dg_plan §3.20, шаг 7в): карты конусов для cone step / relaxed cone POM.
# Конус точки p: c(p) = min |p-q| / (h(q) - h(p)) по всем q выше p (расстояние - в UV, периодически; высота 0..1 -
# альфа `*_bump#.dds`, 1 - поверхность). Так же считает `computeConeMap` Normal Map Studio (ext-nm, src/core/cone.ts),
# но полный перебор O(n^4) для 512² - часы. Здесь - по уровням высоты: для уровня L маска «выше L», периодическое
# преобразование расстояний (EDT), кандидат dist_L(p) / (L + dL - h(p)) - нижняя граница настоящего (конус чуть
# уже - безопасно: шаг луча не перепрыгнет поверхность; сверка с перебором - --check). Карта высот больше 512 -
# уменьшается средним до 512, конус x0,75 (запас на мелочь; конец луча - секущие/деление).
# Выход: `<bump>_cone.dds`, L8 (R8_UNORM), мипы - минимум 2x2 (тоже консервативно); значение = sqrt(c / CONE_MAX).
#   pom_cone.py <gamedata/textures> [--apply] [--only подстрока] [--budget сек] [--check] [--force]
import argparse, os, struct, sys, time
import numpy as np
from PIL import Image

CONE_MAX = 0.25     # UV на единицу высоты; шире - не нужно (шаг луча и так упрётся в число итераций)
LEVELS = 64
RES_MAX = 512
EPS = 0.004         # перепад «ровно» (шум 8 бит) - как у студии
SKIP_DIRS = ('ui/', 'pfx/', 'fx/', 'ed/', 'intro/', 'outro/')

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pom_height import thm_bumps  # noqa: E402  (те же ссылки .thm -> bump#)


def edt_periodic(mask, pad):
    """расстояние (в текселях) до ближайшего True, текстура повторяется; pad - сколько текселей смотреть за край"""
    from scipy.ndimage import distance_transform_edt
    n = mask.shape[0]
    pad = min(pad, n)
    big = np.pad(mask, pad, mode='wrap')
    d = distance_transform_edt(~big)
    return d[pad:pad + n, pad:pad + n]


def cone_map(h):
    """h - float32 n x n в 0..1 (n - степень двойки). Возврат - c (UV на единицу высоты), n x n.
    Полосы высоты j (шаг 1/LEVELS): для точки полосы b препятствия - полосы выше (h >= T_j, j > b), кандидат
    D_j / (T_{j+1} - h) - нижняя граница настоящего отношения; ступени внутри своей полосы (< 1/LEVELS) не считаются"""
    hq, hp, k = h, h, 1
    while hq.shape[0] > RES_MAX:   # уменьшение средним (max/min по блоку дают конус 0 у любой неровности блока)
        m = hq.shape[0] // 2
        hq = hq.reshape(m, 2, m, 2).mean(axis=(1, 3))
        k *= 2
    hp = hq
    n = hq.shape[0]
    pad = int(np.ceil(CONE_MAX * n)) + 2
    c = np.full((n, n), CONE_MAX, np.float32)
    band = np.floor(hp * LEVELS).astype(np.int32)
    top = int(np.floor(float(hq.max()) * LEVELS))
    for j in range(int(band.min()) + 1, min(top, LEVELS - 1) + 1):
        below = band < j
        if not below.any():
            continue
        mask = hq >= j / LEVELS
        if not mask.any():
            break
        d = edt_periodic(mask, pad)
        cand = (d / n) / np.maximum((j + 1) / LEVELS - hp, 1e-4)
        c = np.where(below, np.minimum(c, cand), c)
    if k > 1:
        c *= 0.75   # запас: мелочь, пропавшая при уменьшении (шаги луча кончаются секущими/делением - доберут)
    return c        # карта конусов - своего размера (до RES_MAX), шейдер берёт её по UV


def cone_brute(h, eps=EPS):
    """проверка: полный перебор (как computeConeMap студии) - только для малых карт"""
    n = h.shape[0]
    ys, xs = np.mgrid[0:n, 0:n]
    c = np.full((n, n), CONE_MAX, np.float32)
    for y in range(n):
        for x in range(n):
            dh = h - h[y, x]
            m = dh > eps
            if not m.any():
                continue
            dx = np.abs(xs - x); dx = np.minimum(dx, n - dx) / n
            dy = np.abs(ys - y); dy = np.minimum(dy, n - dy) / n
            r = np.sqrt(dx * dx + dy * dy)[m] / dh[m]
            c[y, x] = min(CONE_MAX, float(r.min()))
    return c


def write_l8_mips(path, c):
    """DDS L8 с мипами; уровни - минимум 2x2 (консервативно); значение sqrt(c / CONE_MAX)"""
    v = np.sqrt(np.clip(c / CONE_MAX, 0.0, 1.0))
    levels = []
    cur = v
    while True:
        levels.append(np.clip(np.floor(cur * 255.0), 0, 255).astype(np.uint8))   # вниз - уже
        if cur.shape[0] == 1 or cur.shape[1] == 1:
            break
        m0, m1 = cur.shape[0] // 2, cur.shape[1] // 2
        cur = cur[:m0 * 2, :m1 * 2].reshape(m0, 2, m1, 2).min(axis=(1, 3))
    hgt, wid = c.shape
    DDSD_CAPS, DDSD_HEIGHT, DDSD_WIDTH, DDSD_PITCH, DDSD_PIXELFORMAT, DDSD_MIPMAPCOUNT = 1, 2, 4, 8, 0x1000, 0x20000
    flags = DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_MIPMAPCOUNT
    DDPF_LUMINANCE = 0x20000
    caps = 0x1000 | 0x8 | 0x400000   # TEXTURE | COMPLEX | MIPMAP
    hdr = struct.pack('<4sIIIIIII44x', b'DDS ', 124, flags, hgt, wid, wid, 0, len(levels))
    pf = struct.pack('<II4sIIIII', 32, DDPF_LUMINANCE, b'\0\0\0\0', 8, 0xFF, 0, 0, 0)
    tail = struct.pack('<IIIII', caps, 0, 0, 0, 0)
    tmp = path + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(hdr + pf + tail)
        for lv in levels:
            f.write(lv.tobytes())
    os.replace(tmp, path)


def load_height(path):
    im = Image.open(path)
    a = np.asarray(im.convert('RGBA'))[..., 3].astype(np.float32) / 255.0
    n = 1
    while n * 2 <= min(a.shape):
        n *= 2
    return a[:n, :n] if a.shape != (n, n) else a


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('root')
    ap.add_argument('--apply', action='store_true')
    ap.add_argument('--only')
    ap.add_argument('--budget', type=float, default=0)
    ap.add_argument('--force', action='store_true', help='пересчитать и существующие')
    ap.add_argument('--shard', default='0/1', help='i/n - доля списка (несколько процессов)')
    ap.add_argument('--check', action='store_true', help='сверка с полным перебором на 64x64')
    a = ap.parse_args()
    if a.check:
        rng = np.random.default_rng(1)
        h = rng.random((64, 64)).astype(np.float32)
        from scipy.ndimage import gaussian_filter
        h = gaussian_filter(h, 2.0, mode='wrap'); h = (h - h.min()) / (h.max() - h.min())
        fast = cone_map(h)
        ref = cone_brute(h, 1.0 / LEVELS)
        print(f'сверка 64x64: быстрый <= перебора везде: {bool((fast <= ref + 1e-6).all())}, '
              f'среднее быстрый/перебор {float((fast / np.maximum(ref, 1e-6))[ref < CONE_MAX].mean()):.3f}')
        return
    root = a.root
    todo = []
    for rel in sorted(thm_bumps(a.root)):
        if rel.startswith(SKIP_DIRS) or (a.only and a.only not in rel):
            continue
        src = os.path.join(root, rel)
        dst = os.path.join(root, rel.replace('_bump#.dds', '_bump_cone.dds'))
        if not os.path.exists(src) or (os.path.exists(dst) and not a.force):
            continue
        todo.append((rel, src, dst))
    si, sn = (int(x) for x in a.shard.split('/'))
    todo = todo[si::sn]
    print(f'карт конусов к построению: {len(todo)}')
    if not a.apply:
        return
    t0, done = time.time(), 0
    for rel, src, dst in todo:
        if a.budget and time.time() - t0 > a.budget:
            break
        try:
            h = load_height(src)
        except Exception as e:  # noqa: BLE001
            print('  пропуск', rel, e)
            continue
        if float(h.max() - h.min()) < 0.04:
            continue    # плоская (высоты нет) - метод сам упадёт на POM
        write_l8_mips(dst, cone_map(h))
        done += 1
    print(f'готово: {done} за {time.time() - t0:.1f} с, осталось {len(todo) - done}')


if __name__ == '__main__':
    main()
