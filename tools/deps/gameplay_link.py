#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1241 (G1b, шаг 1): связность «механизм -> домен» на уровне ЛИНКОВКИ внутри xrGame.

game_layers.py считает включения (швы = 0). Но вынос механизмов в DLL xrGameplay требует большего: ни один символ,
нужный объекту-механизму, не должен определяться только в объекте-домене (корень композиции: объявление в
механизме, тело в домене - net1209+; глобалы домена; виртуальные вызовы не в счёт - они идут через vtable).
Источник правды - таблицы символов COFF .obj сборки Mixed (без /GL): undefined у MECH-объекта, определённый только в
DOMAIN-объектах = восходящая связь, которая порвёт DLL.

  gameplay_link.py [obj_dir]           отчёт tools/deps/out/gameplay_link.md (по умолчанию .../x64/Mixed/xrGame)
  gameplay_link.py --check             exit 1, если появилась связь не из gameplay_link_baseline.json (после сборки)
  gameplay_link.py --write-baseline    зафиксировать текущие связи (храповик, как game_layers.py)
"""
import os, sys, re, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import game_layers as gl
from link_deps import coff_symbols


def demangle_hint(sym):
    """MSVC: ?name@Scope1@Scope2@@... -> Scope2::Scope1::name; ??0/??1 - конструктор/деструктор, ??_7 - vtable"""
    special = {'0': '{ctor}', '1': '{dtor}', '_7': '{vftable}', '_G': '{sdtor}', '_E': '{vdtor}'}
    m = re.match(r'\?\?(_[0-9A-Z]|[0-9A-Z])([^@]*(?:@[^@]+)*?)@@', sym)
    if m:
        scope = [x for x in m.group(2).split('@') if x]
        return '::'.join(list(reversed(scope)) + [special.get(m.group(1), '{op' + m.group(1) + '}')])
    m = re.match(r'\?([^@?]+)@(.*?)@@', sym)
    if m:
        scope = [x for x in m.group(2).split('@') if x]
        return '::'.join(list(reversed(scope)) + [m.group(1)])
    m = re.match(r'\?([^@?]+)@@', sym)
    return m.group(1) if m else sym

ROOT = gl.ROOT
ARGS = [a for a in sys.argv[1:] if not a.startswith('--')]
# net1252: механизмы собираются в xrGameplay (статическая библиотека) - объекты в двух каталогах
OBJ_DIRS = ARGS or [os.path.join(ROOT, 'build', 'intermediate', 'x64', 'Mixed', p) for p in ('xrGame', 'xrGameplay')]
BASELINE = os.path.join(HERE, 'gameplay_link_baseline.json')
OUT = os.path.join(HERE, 'out', 'gameplay_link.md')


def sources():
    """rel-путь .obj (без расширения) -> rel-путь исходника .cpp. Большинство .obj лежат плоско (по имени файла),
    одноимённые - в подкаталогах (ObjectFileName = %(RelativeDir)): сначала полный путь, потом уникальное имя."""
    m, by_stem = {}, collections.defaultdict(list)
    for dp, dn, fn in os.walk(gl.GAME):
        dn[:] = [d for d in dn if not d.startswith('_to_delete')]
        for f in fn:
            if f.endswith('.cpp') and '.bak' not in f:
                r = gl.rel(os.path.join(dp, f))
                m[r[:-4].lower()] = r
                by_stem[os.path.basename(r)[:-4].lower()].append(r)
    for stem, rs in by_stem.items():
        if len(rs) == 1 and stem not in m:
            m[stem] = rs[0]
    return m


def main():
    src = sources()
    objs = {}
    unknown = []
    for OBJ in OBJ_DIRS:
      for dp, dn, fn in os.walk(OBJ):
        for f in fn:
            if not f.endswith('.obj'):
                continue
            p = os.path.join(dp, f)
            key = os.path.relpath(p, OBJ).replace('\\', '/')[:-4].lower()
            r = src.get(key)
            if not r:
                unknown.append(key)
                continue
            with open(p, 'rb') as fh:
                d, u, ltcg = coff_symbols(fh.read())
            objs[r] = (gl.side(r), d, u, ltcg)
    ltcg = [r for r, v in objs.items() if v[3]]
    defined = collections.defaultdict(set)
    for r, (s, d, u, _) in objs.items():
        for x in d:
            defined[x].add(r)
    mech_def = {x for x, rs in defined.items() if any(objs[r][0] == 'MECH' for r in rs)}

    edges = collections.defaultdict(set)   # (mech_obj, domain_obj) -> symbols
    sym_users = collections.defaultdict(set)
    for r, (s, d, u, _) in objs.items():
        if s != 'MECH':
            continue
        for x in u:
            if x in mech_def or x not in defined:
                continue  # механизм сам определяет / внешний (xrEngine, CRT, ...)
            for dr in defined[x]:
                edges[(r, dr)].add(x)
            sym_users[x].add(r)

    by_dom = collections.defaultdict(set)
    by_mech = collections.defaultdict(set)
    for (m, dr), xs in edges.items():
        by_dom[dr] |= xs
        by_mech[m] |= xs
    n_mech = sum(1 for v in objs.values() if v[0] == 'MECH')
    lines = [f'# G1b: восходящие связи линковки механизм -> домен (xrGame)\n',
             f'Объекты: {len(objs)} (MECH {n_mech}, DOMAIN {len(objs) - n_mech}); без исходника: {len(unknown)}; '
             f'/GL без таблицы символов: {len(ltcg)}.\n',
             f'**Символов домена, нужных механизму: {len(sym_users)}** (из {len(by_mech)} объектов-механизмов, '
             f'определены в {len(by_dom)} объектах-доменах).\n',
             '\n## По объектам-доменам (кто держит механизм)\n']
    for dr, xs in sorted(by_dom.items(), key=lambda kv: -len(kv[1])):
        users = sorted({m for (m, d2) in edges if d2 == dr})
        lines.append(f'\n### {dr} — {len(xs)} симв., механизмов {len(users)}\n')
        for x in sorted(xs, key=demangle_hint)[:40]:
            us = sorted(sym_users[x])
            lines.append(f'- `{demangle_hint(x)}` ← {", ".join(us[:4])}{" …" if len(us) > 4 else ""}')
        if len(xs) > 40:
            lines.append(f'- … ещё {len(xs) - 40}')
    lines.append('\n## По объектам-механизмам\n')
    for m, xs in sorted(by_mech.items(), key=lambda kv: -len(kv[1])):
        lines.append(f'- {m}: {len(xs)}')
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'[gameplay_link] objs {len(objs)} (MECH {n_mech}), unknown {len(unknown)}, ltcg {len(ltcg)}; '
          f'domain symbols needed by mechanisms: {len(sym_users)} from {len(by_dom)} domain objs -> {OUT}')
    if unknown[:5]:
        print('  unknown obj e.g.:', unknown[:5])
    import json
    cur = sorted(sym_users)
    if '--write-baseline' in sys.argv:
        with open(BASELINE, 'w', encoding='utf-8') as f:
            json.dump(cur, f, indent=0)
        print(f'[gameplay_link] baseline written: {len(cur)}')
    elif '--check' in sys.argv:
        base = set(json.load(open(BASELINE, encoding='utf-8'))) if os.path.exists(BASELINE) else set()
        new = [x for x in cur if x not in base]
        gone = len(base - set(cur))
        for x in new:
            print(f'  NEW: {demangle_hint(x)} <- {", ".join(sorted(sym_users[x])[:3])}')
        print(f'[gameplay_link] {"FAIL" if new else "OK"}: new {len(new)}, removed {gone} (baseline {len(base)})')
        return 1 if new else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
