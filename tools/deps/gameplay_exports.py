#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1255 (G1b.22): что домен (xrGame) берёт из механизмов (xrGameplay) - объём экспорта будущей DLL xrGameplay.

Обратная к gameplay_link.py сторона: undefined-символы DOMAIN-объектов, определённые только в MECH-объектах
(.obj сборки Mixed). Каждый такой символ при DLL должен экспортироваться xrGameplay.dll (класс с XRGAMEPLAY_API
или функция/данные). Группировка по классу (scope) - сколько классов механизма видит домен.

  gameplay_exports.py              отчёт tools/deps/out/gameplay_exports.md
  gameplay_exports.py --annotate   разметить XRGAMEPLAY_API определения классов механизмов, нужных домену
                                   (objects/base/gameplay_api.h; повторный запуск размечает только новые)
"""
import os, sys, re, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gameplay_link as gk
from link_deps import coff_symbols

OUT = os.path.join(HERE, 'out', 'gameplay_exports.md')


def scope_of(sym):
    h = gk.demangle_hint(sym)
    parts = h.split('::')
    if len(parts) >= 2:
        return '::'.join(parts[:-1])
    return '<free>'


def annotate(scopes):
    """Определение класса - строка `class|struct [alignas(..)] Имя` не после template<...>, не предварительное
    объявление; ровно одно на имя среди MECH-заголовков. Позиции ищутся в самом файле (не в копии gl.load)."""
    files = gk.gl.load()
    mech_h = sorted(r for r in files if r.endswith(('.h', '.hpp')) and gk.gl.side(r) == 'MECH')
    texts = {}
    for r in mech_h:
        p = os.path.join(gk.gl.GAME, r)
        raw = open(p, 'rb').read()
        t = raw.decode('utf-8-sig', errors='surrogateescape')
        texts[r] = [raw, t.replace('\r\n', '\n'), '\r\n' in t, raw.startswith(b'\xef\xbb\xbf')]
    def defs(sc, t):
        pat = re.compile(r'^[ \t]*(class|struct)[ \t]+(?:alignas\([^)]*\)[ \t]+)?' + re.escape(sc) + r'\b', re.M)
        out = []
        for m in pat.finditer(t):
            if re.search(r'template\s*<[^;{}]*>\s*$', t[max(0, m.start() - 300):m.start()]):
                continue
            nl = t.find('\n', m.end())
            rest = t[m.end():nl if nl > 0 else len(t)]
            if re.match(r'\s*;', rest):
                continue  # предварительное объявление
            if 'XRGAMEPLAY_API' in t[m.start():m.end()]:
                continue
            out.append(m)
        return out
    skipped, plan = [], collections.defaultdict(list)
    for sc in sorted(scopes):
        if not re.match(r'^[A-Za-z_]\w*$', sc) or sc in ('std', 'ALife', 'mp', 'gameplay'):
            continue
        hits = [(r, m) for r in mech_h for m in defs(sc, texts[r][1])]
        if len(hits) != 1:
            skipped.append((sc, len(hits)))
            continue
        plan[hits[0][0]].append(hits[0][1])
    done = 0
    for r, ms in plan.items():
        raw, t, crlf, bom = texts[r]
        for m in sorted(ms, key=lambda m: -m.start()):
            kw_end = m.start(1) + len(m.group(1))
            t = t[:kw_end] + ' XRGAMEPLAY_API' + t[kw_end:]
            done += 1
        inc = '#include "objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)\n'
        if inc not in t:
            mm = re.search(r'^#pragma once[^\n]*\n', t, re.M)
            pos = mm.end() if mm else 0
            t = t[:pos] + inc + t[pos:]
        p = os.path.join(gk.gl.GAME, r)
        if not os.path.exists(p + '.bak_net1255'):
            open(p + '.bak_net1255', 'wb').write(raw)
        out = t.replace('\n', '\r\n') if crlf else t
        open(p, 'wb').write((b'\xef\xbb\xbf' if bom else b'') + out.encode('utf-8', errors='surrogateescape'))
    print(f'[gameplay_exports] annotated {done} classes in {len(plan)} headers; skipped {len(skipped)}')
    return skipped


def main():
    src = gk.sources()
    objs = {}
    for OBJ in gk.OBJ_DIRS:
        for dp, dn, fn in os.walk(OBJ):
            for f in fn:
                if not f.endswith('.obj'):
                    continue
                p = os.path.join(dp, f)
                key = os.path.relpath(p, OBJ).replace('\\', '/')[:-4].lower()
                r = src.get(key)
                if not r:
                    continue
                with open(p, 'rb') as fh:
                    d, u, _ = coff_symbols(fh.read())
                objs[r] = (gk.gl.side(r), d, u)
    defined = collections.defaultdict(set)
    for r, (s, d, u) in objs.items():
        for x in d:
            defined[x].add(r)
    dom_def = {x for x, rs in defined.items() if any(objs[r][0] == 'DOMAIN' for r in rs)}
    need = collections.defaultdict(set)  # symbol -> domain users
    for r, (s, d, u) in objs.items():
        if s != 'DOMAIN':
            continue
        for x in u:
            if x in dom_def or x not in defined:
                continue
            need[x].add(r)
    # COMDAT (inline/шаблоны) определены во многих объектах - экспортировать не надо, если домен тоже их определяет;
    # здесь остались только символы, которых в домене нет вовсе
    by_scope = collections.defaultdict(set)
    for x in need:
        by_scope[scope_of(x)].add(x)
    data = [x for x in need if x.startswith('?') and re.match(r'\?[^@]+@[^@]*@@[0-9]', x)]
    vft = [x for x in need if x.startswith('??_7')]
    lines = ['# G1b: что домен берёт из механизмов (экспорт будущей xrGameplay.dll)\n',
             f'Символов механизма, нужных домену: **{len(need)}**; классов/пространств имён: **{len(by_scope)}**; '
             f'данных (глобалы, статические члены): {len(data)}; vtable: {len(vft)}.\n',
             '\n## По классам (больше всего символов)\n']
    for sc, xs in sorted(by_scope.items(), key=lambda kv: -len(kv[1]))[:150]:
        users = set().union(*(need[x] for x in xs))
        lines.append(f'- `{sc}` - {len(xs)} симв., доменных объектов {len(users)}')
    data_list = sorted(gk.demangle_hint(x) for x in need if re.match(r'\?[^@?][^@]*@(?:[^@]+@)*@[0-9]', x))
    lines.append(f'\n## Данные ({len(data_list)}) - нужен XRGAMEPLAY_DATA на объявлениях\n')
    lines += [f'- `{x}`' for x in data_list]
    if '--annotate' in sys.argv:
        skipped = annotate({sc.split('::')[0] for sc in by_scope})
        lines.append(f'\n## Не размечены автоматически ({len(skipped)}): пространства имён, свободные функции, шаблоны\n')
        lines += [f'- `{sc}` ({n} определений)' for sc, n in skipped]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'[gameplay_exports] domain needs {len(need)} mechanism symbols in {len(by_scope)} scopes '
          f'(data {len(data)}, vtables {len(vft)}) -> {OUT}')


if __name__ == '__main__':
    main()
