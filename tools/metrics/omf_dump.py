# net230 (M0/P0, 26.09): дамп наборов движений для ozz_convert.cpp -> sets.bin
# Запуск: python3 omf_dump.py <gamedata>  (нужен numpy)
# Дамп наборов движений в бинарь для conv.cpp: скелет (родитель по имени из .ogf) + ключи float.
import glob, os, sys, struct, sys
import numpy as np
from xrfmt import *  # tools/metrics/xrfmt.py
root = os.path.join(sys.argv[1] if len(sys.argv) > 1 else "gamedata", "meshes")
ogfs = {os.path.relpath(p, root)[:-4].lower(): p for p in glob.glob(root + "/**/*.ogf", recursive=True)}
heads = {k: read_ogf(p) for k, p in ogfs.items()}
by_omf = {}
for k, o in heads.items():
    for r in o["refs"]:
        by_omf.setdefault(r.replace("\\", "/").lower(), k)
out = open("sets.bin", "wb")
sets = []
for p in sorted(glob.glob(root + "/**/*.omf", recursive=True)):
    key = os.path.relpath(p, root)[:-4].lower()
    sets.append((key, read_omf(p, decode=True), heads.get(by_omf.get(key, ""), None)))
for k, o in heads.items():
    if o["embedded"]:
        sets.append((k + ".ogf", read_ogf(ogfs[k], decode=True)["embedded"], o))
out.write(struct.pack("<I", len(sets)))
nosk = 0
for key, s, sk in sets:
    names = [None] * s["nbones"]
    for _, bones in s["parts"]:
        for n, mi in bones: names[mi] = n.lower()
    idx = {n: i for i, n in enumerate(names)}
    skb = {b["name"]: b for b in sk["bones"]} if sk else {}
    if not sk: nosk += 1
    kb = key.encode(); out.write(struct.pack("<H", len(kb)) + kb + struct.pack("<I", len(names)))
    for n in names:
        b = skb.get(n)
        par = idx.get(b["parent"], -1) if b else (-1 if n == names[0] else 0)
        nb = n.encode(); out.write(struct.pack("<H", len(nb)) + nb)
        out.write(struct.pack("<i6f", par, *(b.get("bind_pos", (0, 0, 0)) if b else (0, 0, 0)), *(b.get("bind_rot", (0, 0, 0)) if b else (0, 0, 0))))
    out.write(struct.pack("<I", len(s["motions"])))
    for name, n, tracks in s["motions"]:
        out.write(struct.pack("<I", n))
        for fl, q, t in tracks:
            out.write(struct.pack("<I", len(q))); out.write(np.ascontiguousarray(q, dtype="<f4").tobytes())
            out.write(struct.pack("<I", len(t))); out.write(np.ascontiguousarray(t, dtype="<f4").tobytes())
print(len(sets), "sets, without skeleton", nosk, "bytes", out.tell())
