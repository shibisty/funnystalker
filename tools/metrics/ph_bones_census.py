# net230 (M0/P0, 26.09): физика костей моделей: формы, суставы, материалы
# Запуск: python3 ph_bones_census.py <gamedata>  (нужен numpy)
import glob, os, sys, collections
import numpy as np
from xrfmt import *  # tools/metrics/xrfmt.py
root = os.path.join(sys.argv[1] if len(sys.argv) > 1 else "gamedata", "meshes")
st = collections.Counter(); jt = collections.Counter(); mt = collections.Counter(); fl = collections.Counter()
per_model = []; brk = []; top = collections.Counter()
for p in sorted(glob.glob(root + "/**/*.ogf", recursive=True)):
    o = read_ogf(p); k = os.path.relpath(p, root)
    top[k.split("/")[0] + "/" + k.split("/")[1] if "/" in k else k] += 1
    if not o["bones"] or "shape" not in o["bones"][0]: st["no_ikdata"] += 1; continue
    shapes = [b for b in o["bones"] if b["shape"] != 0 and not (b["shape_flags"] & 4)]
    per_model.append((k, len(o["bones"]), len(shapes), o["type"]))
    for b in o["bones"]:
        st[SHAPE[b["shape"]] if b["shape"] < 4 else "?"] += 1
        jt[JOINT[b["joint"]] if b["joint"] < 6 else "?"] += 1
        mt[b["mtl"]] += 1
        if b["ik_flags"] & 1: fl["breakable"] += 1; brk.append(k)
        if b["shape_flags"] & 4: fl["no_physics"] += 1
        if b["shape_flags"] & 2: fl["remove_after_break"] += 1
        if b["shape_flags"] & 1: fl["no_pickable"] += 1
        if b["friction"] > 0: fl["friction>0"] += 1
print("bones: shapes", dict(st)); print("joints", dict(jt)); print("flags", dict(fl))
print("materials on bones", len(mt), mt.most_common(15))
a = np.array([m[2] for m in per_model]); nb = np.array([m[1] for m in per_model])
print("models", len(per_model), "physical shapes per model med %d p95 %d max %d; zero-shape models %d" % (np.median(a), np.percentile(a, 95), a.max(), (a == 0).sum()))
print("breakable models", len(set(brk)), sorted(set(brk))[:12])
anim = [m for m in per_model if m[3] == 3]
aa = np.array([m[2] for m in anim]); print("anim (ragdoll) shapes med %d max %d" % (np.median(aa), aa.max()))
print("dirs", top.most_common(10))
