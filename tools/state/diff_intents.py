#!/usr/bin/env python3
"""Compare two AI intent traces (xray_ai_trace.txt) per stalker.

An intent line looks like
    <frame>;<object name>;intent;action=<id>
and is written only when the top-level planner switches action. Two runs of
the same save are compared by the *sequence* of actions each stalker went
through, never by frame numbers: timing may drift, decisions must not.

Usage: diff_intents.py before.txt after.txt [--min-len N]

Prints, per stalker present in both traces, whether the sequences match, and
for a mismatch the longest common prefix and the first divergence. Stalkers
present in only one trace are listed separately: that is a difference too
(one side never thought about them), just a different kind.
"""
import argparse
import collections
import sys


def load(path):
    seqs = collections.OrderedDict()
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = line.rstrip("\n").split(";")
            if len(parts) < 4 or parts[2] != "intent":
                continue
            who = parts[1]
            action = parts[3].split("=", 1)[-1]
            seq = seqs.setdefault(who, [])
            if not seq or seq[-1] != action:
                seq.append(action)
    return seqs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("before")
    ap.add_argument("after")
    ap.add_argument("--min-len", type=int, default=1, help="ignore stalkers with fewer intents than this in both traces")
    args = ap.parse_args()

    a, b = load(args.before), load(args.after)
    both = [w for w in a if w in b]
    only_a = [w for w in a if w not in b]
    only_b = [w for w in b if w not in a]

    same = differ = 0
    rows = []
    for w in both:
        sa, sb = a[w], b[w]
        if max(len(sa), len(sb)) < args.min_len:
            continue
        if sa == sb:
            same += 1
            rows.append((w, "same", len(sa), None))
            continue
        differ += 1
        n = 0
        while n < min(len(sa), len(sb)) and sa[n] == sb[n]:
            n += 1
        rows.append((w, "DIFF", (len(sa), len(sb)), (n, sa[n:n + 4], sb[n:n + 4])))

    print(f"before: {len(a)} stalkers with intents, after: {len(b)}; in both: {len(both)}, "
          f"only before: {len(only_a)}, only after: {len(only_b)}")
    print(f"sequences same: {same}, differ: {differ}")
    print()
    for w, status, ln, d in rows:
        if status == "same":
            print(f"  same  {w:36} intents={ln}")
    for w, status, ln, d in rows:
        if status == "DIFF":
            n, ra, rb = d
            print(f"  DIFF  {w:36} len={ln[0]}/{ln[1]} common_prefix={n} then before={ra} after={rb}")
    if only_a:
        print("\nonly in before:", ", ".join(only_a))
    if only_b:
        print("\nonly in after:", ", ".join(only_b))

    # Dynamically spawned stalkers carry their object id in the name
    # (sim_default_csky_014597), and a new game hands out new ids, so they
    # never match by name. Compare them as a multiset of sequence shapes
    # instead: the same population should go through the same decisions in
    # the same proportions.
    if only_a or only_b:
        shapes_a = collections.Counter(">".join(a[w]) for w in only_a)
        shapes_b = collections.Counter(">".join(b[w]) for w in only_b)
        print("\nunmatched by name, compared by sequence shape (before | after):")
        for shape in sorted(set(shapes_a) | set(shapes_b), key=lambda k: -(shapes_a[k] + shapes_b[k])):
            mark = "" if shapes_a[shape] == shapes_b[shape] else "   <- differs"
            print(f"  {shapes_a[shape]:3} | {shapes_b[shape]:3}  {shape}{mark}")
    return 0 if differ == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
