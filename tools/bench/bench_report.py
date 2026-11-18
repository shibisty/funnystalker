#!/usr/bin/env python3
"""net1382: таблица по логу стенда xrFrame --bench.
Берёт строки `* bench: begin/end <метка>` и между ними - `~ frame.census gpu:` / `rphase:` (нужны -frame_diag и
`r__gpu_passes 1`): среднее по окнам метки (первое окно пропускается, если их больше двух), кадр в мс по часам xrFrame,
и строки `r__step_compare` после `* bench: mark`. Использование: bench_report.py <лог> [--keys a,b,c]"""
import re, sys, collections

# ключ = семья:имя. gpu - время GPU (frame, scene, узлы NG); gpu_rp - GPU фаз кадра (rp_*); rphase - время ЦП главного потока
DEF_KEYS = ["gpu:frame", "gpu:scene", "gpu_rp:rp_lights", "gpu:ng_clustered_light", "gpu:ng_cluster_build", "gpu:ng_light_list",
            "gpu_rp:rp_gbuffer", "gpu_rp:rp_sun", "gpu_rp:rp_combine", "rphase:rp_lights", "rphase:ng_cluster_build",
            "gpu_cb:cb_motes", "gpu_cb:cb_ssgi", "gpu_cb:cb_ssr", "gpu_cb:cb_probe", "gpu_cb:cb_sky_dg",
            "dg_gpu:pass_epipolar", "dg_gpu:pass_fog", "dg_gpu:pass_clouds",
            "rphase:rp_sun", "rphase:rp_cull_sun", "rr_shadow:CParticlesObject"]
NUM = re.compile(r"([A-Za-z_][\w.]*) (-?[\d.]+)/(-?[\d.]+)/(-?[\d.]+) n=")

def main():
    if len(sys.argv) < 2:
        print(__doc__); return 1
    keys = DEF_KEYS
    if "--keys" in sys.argv:
        keys = sys.argv[sys.argv.index("--keys") + 1].split(",")
    stages = collections.OrderedDict()   # метка -> {'windows': [ {key: mean} ], 'frames': str}
    cur = None
    compare = []
    mark = None
    with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\n")
            m = re.match(r"\* bench: begin (\S+)", line)
            if m:
                cur = m.group(1)
                stages.setdefault(cur, {"windows": [], "frames": ""})
                continue
            m = re.match(r"\* bench: end (\S+) (.*)", line)
            if m:
                stages.setdefault(m.group(1), {"windows": [], "frames": ""})["frames"] = m.group(2)
                cur = None
                continue
            m = re.match(r"\* bench: mark (\S+)", line)
            if m:
                mark = m.group(1)
                continue
            if mark and re.match(r"^[*!~] r__step_compare:", line):
                compare.append(line[:200])
            fm = re.match(r"~ frame\.census (\w+):", line)
            if cur and fm and fm.group(1) in ("gpu", "gpu_rp", "rphase"):
                d = {}
                for k, mean, p95, mx in NUM.findall(line):
                    d.setdefault(fm.group(1) + ":" + k, float(mean))
                if d:
                    stages[cur]["windows"].append(d)
    avg = collections.OrderedDict()
    for label, st in stages.items():
        w = st["windows"]
        if len(w) > 2:
            w = w[1:]
        row = {}
        for k in keys:
            vals = [x[k] for x in w if k in x]
            if vals:
                row[k] = sum(vals) / len(vals)
        avg[label] = row
    labels = list(avg.keys())
    print("%-26s" % "ms (mean)" + "".join("%14s" % l for l in labels))
    for k in keys:
        print("%-26s" % k + "".join("%14s" % ("%.2f" % avg[l][k] if k in avg[l] else "-") for l in labels))
    print()
    for l in labels:
        print("%-14s %s  (окон census: %d)" % (l, stages[l]["frames"], len(stages[l]["windows"])))
    # пары <место>_dg_* / <место>_ng_*
    print()
    done = set()
    for l in labels:
        m = re.match(r"(.+)_dg(_\w+)?$", l)
        if not m:
            continue
        base, suf = m.group(1), m.group(2) or ""
        n = "%s_ng%s" % (base, suf)
        if n in avg and (l, n) not in done:
            done.add((l, n))
            a, b = avg[l], avg[n]
            ra = a.get("gpu_rp:rp_lights", 0.0)
            rb = b.get("gpu_rp:rp_lights", 0.0) + b.get("gpu:ng_clustered_light", 0.0) + b.get("gpu:ng_cluster_build", 0.0)
            print("%s vs %s: GPU rp_lights DG %.3f ms -> NG (rp_lights + ng_clustered_light + ng_cluster_build) %.3f ms (%+.3f); кадр GPU %.2f -> %.2f" % (
                l, n, ra, rb, rb - ra, a.get("gpu:frame", 0.0), b.get("gpu:frame", 0.0)))
    # ABA: <имя>_a / <имя>_off / <имя>_b
    aba = [l[:-4] for l in labels if l.endswith("_off") and l[:-4] + "_a" in avg and l[:-4] + "_b" in avg]
    if aba:
        print()
        print("ABA: вклад прохода = off - среднее(a,b), мс; дрейф = |a-b|")
        for n in aba:
            a, o, b = avg[n + "_a"], avg[n + "_off"], avg[n + "_b"]
            out = []
            for k in ("gpu:frame", "gpu_rp:rp_gbuffer", "gpu_rp:rp_sun", "gpu_rp:rp_combine"):
                if k in a and k in o and k in b:
                    base = (a[k] + b[k]) / 2
                    out.append("%s %+.2f (дрейф %.2f)" % (k.split(":")[1], o[k] - base, abs(a[k] - b[k])))
            print("%-8s %s" % (n, " | ".join(out)))
    if compare:
        print()
        for c in compare:
            print(c)
    return 0

if __name__ == "__main__":
    sys.exit(main())
