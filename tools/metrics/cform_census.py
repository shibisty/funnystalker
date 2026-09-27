# net230 (M0/P0, 26.09): статика уровней level.cform - треугольники, вершины, материалы (по ID из gamemtl.xr).
# Запуск: python3 cform_census.py <gamedata>  (нужен numpy)
import os, struct, sys
import numpy as np


def chunks(d, o=0, end=None):
    end = len(d) if end is None else end
    out = []
    while o + 8 <= end:
        cid, sz = struct.unpack_from("<II", d, o)
        out.append((cid, o + 8, sz))
        o += 8 + sz
    return out


gd = sys.argv[1] if len(sys.argv) > 1 else "gamedata"
g = open(os.path.join(gd, "gamemtl.xr"), "rb").read()
top = {c: (o, s) for c, o, s in chunks(g)}
mo, ms = top[0x1002]
names = {}
for cid, o, s in chunks(g, mo, mo + ms):
    sc = {c: (oo, ss) for c, oo, ss in chunks(g, o, o + s)}
    m = sc[0x1000][0]
    mid = struct.unpack_from("<I", g, m)[0]
    e = g.index(b"\0", m + 4)
    names[mid] = g[m + 4:e].decode("cp1251")
print("gamemtl.xr: materials", len(names))
used = set()
for lv in sorted(os.listdir(os.path.join(gd, "levels"))):
    p = os.path.join(gd, "levels", lv, "level.cform")
    if not os.path.exists(p):
        continue
    d = open(p, "rb").read()
    ver, vc, fc = struct.unpack_from("<III", d, 0)
    T = np.frombuffer(d, dtype="<u4", count=fc * 4, offset=36 + vc * 12).reshape(-1, 4)
    mat = T[:, 3] & 0x3FFF  # в файле - ID материала, в индекс его переводит CLevel::Load_GameSpecific_CFORM
    u, c = np.unique(mat, return_counts=True)
    used |= set(u.tolist())
    top5 = ", ".join("%s %.0f%%" % (names.get(int(m), m), 100 * n / fc) for n, m in sorted(zip(c, u), reverse=True)[:5])
    print("%-22s v%d tris %8d verts %8d mats %2d %6.1f MB | %s" % (lv, ver, fc, vc, len(u), len(d) / 1e6, top5))
print("materials used by levels:", len(used), "of", len(names))
