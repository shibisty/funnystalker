# net230 (M0/P0, 26.09): перепись анимаций .omf/.ogf
# Запуск: python3 anim_census.py <gamedata>  (нужен numpy)
import glob, os, collections, json, sys, time
import numpy as np
from xrfmt import *  # tools/metrics/xrfmt.py
root = os.path.join(sys.argv[1] if len(sys.argv) > 1 else "gamedata", "meshes")
t0 = time.time()
omfs = {}
for p in sorted(glob.glob(root + "/**/*.omf", recursive=True)):
    omfs[os.path.relpath(p, root).replace("\\", "/")[:-4].lower()] = read_omf(p)
ogfs = {}
for p in sorted(glob.glob(root + "/**/*.ogf", recursive=True)):
    ogfs[os.path.relpath(p, root)[:-4].lower()] = read_ogf(p)
print("parse %.1f s" % (time.time() - t0))

def mstats(sets):
    s = collections.Counter(); flags = collections.Counter(); marks = collections.Counter(); dur = []
    for o in sets:
        s["sets"] += 1; s["parts"] += len(o["parts"]); s["bones_in_sets"] += o["nbones"]
        for md in o["mdefs"]:
            for i, n in enumerate(ESM):
                if md["flags"] & (1 << i): flags[n] += 1
            for mn, c in md["marks"]: marks[mn] += 1; s["mark_intervals"] += c
            if md["marks"]: s["motions_with_marks"] += 1
        for name, n, tracks in o["motions"]:
            s["motions"] += 1; s["frames"] += n; dur.append(n / FPS)
            for fl, rn, tn in tracks:
                s["tracks"] += 1; s["rkeys"] += rn; s["tkeys"] += tn if fl & flTKeyPresent else 0
                s["key_samples"] += n
                if fl & flRKeyAbsent: s["r_const"] += 1
                if not fl & flTKeyPresent: s["t_const"] += 1
                elif fl & flTKey16IsBit: s["t16"] += 1
                else: s["t8"] += 1
                s["bytes_keys"] += rn * 8 + (tn * (6 if fl & flTKey16IsBit else 3) if fl & flTKeyPresent else 0)
    return s, flags, marks, dur

s, flags, marks, dur = mstats(omfs.values())
emb = [o["embedded"] for o in ogfs.values() if o["embedded"]]
se, flagse, markse, dure = mstats(emb)
print("OMF:", dict(s)); print("OMF flags:", dict(flags)); print("OMF marks:", marks.most_common(12))
print("OMF size MB %.1f" % (sum(o["size"] for o in omfs.values()) / 1e6))
d = np.array(dur); print("dur s: total %.0f  med %.2f p95 %.2f max %.1f" % (d.sum(), np.median(d), np.percentile(d, 95), d.max()))
print("EMBEDDED in ogf:", dict(se), "flags", dict(flagse))
# модели
types = collections.Counter(o["type"] for o in ogfs.values())
nb = np.array([len(o["bones"]) for o in ogfs.values()])
nba = np.array([len(o["bones"]) for o in ogfs.values() if o["type"] == 3])
print("models", dict(types), "bones all med %d max %d | anim med %d p95 %d max %d" % (np.median(nb), nb.max(), np.median(nba), np.percentile(nba, 95), nba.max()))
refs = collections.Counter()
missing = set()
for k, o in ogfs.items():
    for r in o["refs"]:
        r2 = r.replace("\\", "/").lower()
        if "*" in r2:
            pre = r2.split("*")[0]
            hit = [x for x in omfs if x.startswith(pre)]
            for x in hit: refs[x] += 1
            if not hit: missing.add(r2)
        else:
            if r2 in omfs: refs[r2] += 1
            else: missing.add(r2)
print("anim models with refs", sum(1 for o in ogfs.values() if o["refs"]), "embedded", len(emb), "neither(anim)", sum(1 for o in ogfs.values() if o["type"] == 3 and not o["refs"] and not o["embedded"]))
print("omf referenced", len(refs), "of", len(omfs), "unreferenced", sorted(set(omfs) - set(refs))[:20])
print("top shared omf", refs.most_common(8)); print("missing refs", sorted(missing)[:20], len(missing))
# крупнейшие наборы
big = sorted(omfs.items(), key=lambda kv: -kv[1]["size"])[:10]
for k, o in big:
    print("  %-50s %6.1f MB motions %4d bones %3d parts %d" % (k, o["size"] / 1e6, len(o["motions"]), o["nbones"], len(o["parts"])))
json.dump(dict(omf=dict(s), flags=dict(flags), emb=dict(se)), open("census.json", "w"))
