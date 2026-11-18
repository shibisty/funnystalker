#!/usr/bin/env python3
"""net1385: проверка пар r__step_pair по снимкам (нужен numpy; без него - молча пропускает).
Для каждой строки `r__step_compare: step_X_N vs step_X_M` в логе читает 10_rp_self_illum_accum и 11_rp_lights_accum
из <игра>/_appdata_/captures и печатает вклад света (11 - 10): среднее в кадрах А и Б, отношение сумм, число освещённых
пикселей и «только в А / только в Б», пикселей выше допуска 0.002.
Кадр А (DG) без света при непустых списках ламп - ошибка стенда, а не NG. Использование: pair_check.py <лог>"""
import os, re, sys
try:
    import numpy as np
except ImportError:
    sys.exit(0)

def rd(p):
    b = open(p, "rb").read()
    h = int.from_bytes(b[12:16], "little"); w = int.from_bytes(b[16:20], "little")
    return np.frombuffer(b[len(b) - w * h * 8:], dtype=np.float16).reshape(h, w, 4).astype(np.float32)

def main():
    if len(sys.argv) < 2:
        print(__doc__); return 1
    log = sys.argv[1]
    cap = os.path.normpath(os.path.join(os.path.dirname(log), "..", "captures"))
    pairs = []
    with open(log, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"\* r__step_compare: (\S+) vs (\S+),", line)
            if m:
                pairs.append((m.group(1), m.group(2)))
    print()
    for n, (da, db) in enumerate(pairs, 1):
        try:
            A = rd(os.path.join(cap, da, "11_rp_lights_accum.dds")) - rd(os.path.join(cap, da, "10_rp_self_illum_accum.dds"))
            B = rd(os.path.join(cap, db, "11_rp_lights_accum.dds")) - rd(os.path.join(cap, db, "10_rp_self_illum_accum.dds"))
        except OSError:
            print("pair %d: %s vs %s - снимки удалены (пара прошла) или нет" % (n, da, db)); continue
        a = A[:, :, :3].sum(axis=2); b = B[:, :, :3].sum(axis=2)
        la, lb = a > 0.01, b > 0.01
        over = (np.abs(A - B)[:, :, :3].max(axis=2) > 0.002).sum()
        fa = rd(os.path.join(cap, da, "12_rp_combine_final.dds"))[:, :, :3].mean(); fb = rd(os.path.join(cap, db, "12_rp_combine_final.dds"))[:, :, :3].mean()
        ratio = b.sum() / a.sum() if a.sum() > 0 else float("inf")
        verdict = "OK" if (a.sum() > 0 and abs(ratio - 1) < 0.01) else ("КАДР А БЕЗ СВЕТА" if a.sum() == 0 else ("КАДР Б БЕЗ СВЕТА" if b.sum() == 0 else "РАСХОЖДЕНИЕ"))
        if a.sum() == 0 and b.sum() == 0:
            verdict = "ОБА КАДРА БЕЗ СВЕТА"
        print("pair %d %s vs %s: light mean A %.4f B %.4f ratio %.5f | lit px A %d B %d (только А %d, только Б %d) | >0.002: %d px | итог кадра A %.4f Б %.4f | %s" % (
            n, da, db, a.mean(), b.mean(), ratio, la.sum(), lb.sum(), (la & ~lb).sum(), (lb & ~la).sum(), over, fa, fb, verdict))
    return 0

if __name__ == "__main__":
    sys.exit(main())
