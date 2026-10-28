#!/usr/bin/env python3
"""mirror_plan M0/V0: размер мира для кэша поверхностей. Читает level.cform (CDB v4) и считает
площадь поверхности (вверх/стены), занятые воксели на 1,0 и 0,5 м и оценку для 0,25 и 0,125 м.
Использование: python3 cform_stats.py <путь к level.cform> [выход.txt]"""
import struct, sys, time
import numpy as np

path = sys.argv[1]
out = open(sys.argv[2], 'w', encoding='utf-8') if len(sys.argv) > 2 else sys.stdout
def P(*a):
    print(*a, file=out); out.flush()

t0 = time.time()
raw = open(path, 'rb').read()
ver, vc, fc = struct.unpack_from('<III', raw, 0)
bb = struct.unpack_from('<6f', raw, 12)
assert ver == 4 and len(raw) == 36 + vc * 12 + fc * 16, 'не CDB v4'
V = np.frombuffer(raw, dtype='<f4', count=vc * 3, offset=36).reshape(-1, 3).astype(np.float64)
T = np.frombuffer(raw, dtype='<u4', count=fc * 4, offset=36 + vc * 12).reshape(-1, 4)[:, :3].astype(np.int64)
a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
n = np.cross(b - a, c - a)
area = 0.5 * np.linalg.norm(n, axis=1)
nn = n / np.maximum(np.linalg.norm(n, axis=1), 1e-12)[:, None]
up = np.abs(nn[:, 1]) > 0.7
P(f'level: {path}')
P(f'вершин {vc}, треугольников {fc}, bbox x {bb[0]:.0f}..{bb[3]:.0f}, y {bb[1]:.0f}..{bb[4]:.0f}, z {bb[2]:.0f}..{bb[5]:.0f}')
P(f'площадь поверхности: всего {area.sum():,.0f} м2; вверх/вниз {area[up].sum():,.0f}; стены {area[~up].sum():,.0f}')
P(f'размер треугольника: медиана {np.median(area):.3f} м2, p99 {np.percentile(area,99):.1f} м2, макс {area.max():.0f} м2')
foot = (bb[3] - bb[0]) * (bb[5] - bb[2])
P(f'площадь по плану {foot:,.0f} м2; отношение поверхность/план {area.sum()/foot:.2f}')

def occupied(r, per=0.5, cap=40_000_000):
    """занятые воксели размера r: точки по поверхности с шагом r*per, ключи уникальны (порциями)"""
    step = r * per
    keys = []
    total = 0
    k = np.maximum(1, np.ceil(np.sqrt(area) / step).astype(np.int64))  # точек на сторону
    order = np.argsort(k)
    idx = 0
    seen = np.empty(0, dtype=np.int64)
    ox, oy, oz = bb[0] - 1, bb[1] - 1, bb[2] - 1
    nx = int((bb[3] - bb[0]) / r) + 3; ny = int((bb[4] - bb[1]) / r) + 3
    while idx < fc:
        # порция: треугольники одного «размерного» класса (k до 2x), бюджет точек 6 млн
        lo = int(k[order[idx]]); hi = max(2 * lo, lo + 1)
        j = idx
        while j < fc and k[order[j]] <= hi and (j - idx + 1) * hi * hi < 6_000_000:
            j += 1
        if j == idx: j = idx + 1
        sel = order[idx:j]
        ks = min(int(k[sel].max()), 3000)
        u = (np.arange(ks) + 0.5) / ks
        uu, vv = np.meshgrid(u, u)
        m = (uu + vv) <= 1.0
        uu, vv = uu[m], vv[m]
        A_, B_, C_ = a[sel], b[sel], c[sel]
        pts = (A_[:, None, :] + (B_ - A_)[:, None, :] * uu[None, :, None] + (C_ - A_)[:, None, :] * vv[None, :, None]).reshape(-1, 3)
        ix = ((pts[:, 0] - ox) / r).astype(np.int64); iy = ((pts[:, 1] - oy) / r).astype(np.int64); iz = ((pts[:, 2] - oz) / r).astype(np.int64)
        key = (iz * ny + iy) * nx + ix
        seen = np.union1d(seen, np.unique(key))
        idx = j
        if time.time() - t0 > 140:
            return None
    return len(seen)

res = {}
for r in (2.0, 1.0, 0.5):
    t = time.time()
    cnt = occupied(r)
    if cnt is None:
        P(f'воксель {r} м: прервано по времени'); break
    res[r] = cnt
    P(f'воксель {r} м: занято {cnt:,} ({time.time()-t:.0f} с)')
if 0.5 in res and 1.0 in res:
    # занятость растёт как r^-2 (поверхность); оценка по двум точкам
    ratio = res[0.5] / res[1.0]
    P(f'рост 1,0 -> 0,5 м: x{ratio:.2f} (чистая поверхность дала бы x4)')
    for r in (0.25, 0.125):
        est = res[0.5] * ratio ** np.log2(0.5 / r)
        res[r] = int(est)
        P(f'воксель {r} м: оценка {int(est):,}')
for B in (8, 12, 16):
    P(f'память кэша при {B} байт/воксель (альбедо+нормаль+материал+hemi):')
    for r in sorted(res, reverse=True):
        P(f'   {r} м: {res[r]*B/2**30:.2f} ГиБ')
P(f'время {time.time()-t0:.0f} с')
