#!/usr/bin/env python3
# net1179 (G1 scope): замкнутость набора каталогов-механизмов - какие включения ведут из набора в остаток xrGame.
import os, re, sys, collections
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME = os.path.join(ROOT, 'src', 'Game', 'xrGame')
SET = sys.argv[1:] or ['ik', 'ai/movement', 'ai/cover', 'ai/decision', 'ai/moving_objects', 'utils']
def rel(p): return os.path.relpath(p, GAME).replace('\\', '/')
files = {}
for dp, dn, fn in os.walk(GAME):
    for f in fn:
        if f.endswith(('.cpp', '.h', '.hpp')) and '.bak' not in f:
            r = rel(os.path.join(dp, f)); files[r] = open(os.path.join(dp, f), encoding='utf-8', errors='replace').read()
def in_set(r): return any(r == d or r.startswith(d + '/') for d in SET)
inc_re = re.compile(r'^\s*#include\s*"([^"]+)"', re.M)
out = collections.Counter(); who = collections.defaultdict(set); lines = 0
for r, t in files.items():
    if not in_set(r): continue
    lines += t.count('\n')
    base = os.path.dirname(r)
    for i in inc_re.findall(t):
        for c in (os.path.normpath(os.path.join(base, i)).replace('\\', '/'), i, i.replace('Game/xrGame/', '')):
            if c in files:
                if not in_set(c) and os.path.basename(c) not in ('stdafx.h', 'pch_script.h', 'pch.h'):
                    out[c] += 1; who[c].add(r)
                break
print(f'набор {SET}: строк {lines}, внешних включений в остаток xrGame: {len(out)} файлов, {sum(out.values())} раз')
for c, n in out.most_common(60):
    print(f'{n:4d} {c}   <- {", ".join(sorted(who[c])[:3])}')
