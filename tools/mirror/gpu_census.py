#!/usr/bin/env python3
"""mirror_plan M0: сводка GPU-стоимости проходов кадра из лога (frame.census gpu / gpu_rp / gpu_cb).
Берёт медианы по «спокойным» строкам (кадр < порога мс), сортирует по убыванию.
Использование: python3 gpu_census.py <лог> [порог_мс=60]"""
import re, sys, statistics as st
log = sys.argv[1]; thr = float(sys.argv[2]) if len(sys.argv) > 2 else 60.0
rows = {'gpu': [], 'gpu_rp': [], 'gpu_cb': []}
for ln in open(log, encoding='utf-8', errors='replace'):
    m = re.search(r'frame\.census (gpu_rp|gpu_cb|gpu): (.*)', ln)
    if not m: continue
    d = {}
    for part in m.group(2).split(' | '):
        for mm in re.finditer(r'([A-Za-z_0-9]+) (\d+\.\d+)/(\d+\.\d+)/(\d+\.\d+)', part):
            d[mm.group(1)] = float(mm.group(2))
    rows[m.group(1)].append(d)
good = [i for i, d in enumerate(rows['gpu']) if d.get('frame', 1e9) < thr and d.get('frame', 0) > 1]
print(f'{log}: строк gpu {len(rows["gpu"])}, спокойных {len(good)} (кадр < {thr} мс)')
def agg(kind):
    r = rows[kind]; acc = {}
    for i in good:
        if i >= len(r): continue
        for k, v in r[i].items(): acc.setdefault(k, []).append(v)
    return {k: st.median(v) for k, v in acc.items()}
for kind in ('gpu', 'gpu_rp', 'gpu_cb'):
    a = agg(kind)
    print(f'-- {kind} (медиана по строкам, мс):')
    for k, v in sorted(a.items(), key=lambda x: -x[1])[:14]:
        print(f'   {k:20s} {v:7.2f}')
