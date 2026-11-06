#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1178 (G0, game_plan.md §5): опись xrGame - механизмы против домена.

Домен задаёт фабрика объектов (entities/object_factory_register.cpp): 157 пар ADD(Client, Server, CLSID, "clsid")
- это классы-реализации (оружие, монстры, зоны, предметы...). Файл xrGame считается механизмом, если он не включает
заголовки доменных классов и не делает к ним smart_cast/dynamic_cast; иначе - домен или смешанный (механизм, который
знает соседей по домену, - правило 2 плана). CActor считается отдельно (его знают почти все - это самый частый шов).

Для каждого класса фабрики: собственный заголовок/cpp, число строк, число своих виртуальных/объявленных методов,
число чтений ltx (pSettings->r_*, READ_IF_EXISTS) - по ним класс помечается:
  params   - своего кода < 150 строк и методов <= 6 (отличается от родителя параметрами -> блюпринт)
  logic    - код есть, но чтений ltx мало: отличается поведением на событиях (Lua-хук / компонент домена)
  compute  - крупный (> 800 строк): тяжёлое вычисление, остаётся механизмом с параметрами

Запуск из корня репозитория: python3 tools/deps/game_census.py [--write]  (-> doc/game_census.md)
"""
import os, re, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME = os.path.join(ROOT, 'src', 'Game', 'xrGame')
OUT = os.path.join(ROOT, 'doc', 'game_census.md')
SRC_EXT = ('.cpp', '.h', '.hpp')

# Разметка каталогов по плану (§2): M - механизм, D - домен, X - смешанный (ожидается разрез)
DIR_MARK = {
    'ai/monsters': 'X', 'ai/stalker': 'X', 'ai/crow': 'D', 'ai/phantom': 'D', 'ai/trader': 'D', 'ai': 'M',
    'ui': 'X', 'items/weapons': 'X', 'items/hud': 'M', 'items': 'D', 'inventory': 'M', 'entities': 'X',
    'objects/base': 'M', 'objects': 'D', 'physics': 'M', 'ik': 'M', 'effects': 'M', 'alife': 'X', 'actor': 'X',
    'level': 'M', 'game': 'D', 'server': 'M', 'mp': 'D', 'net': 'M', 'script': 'M', 'vehicles': 'D', 'zones': 'D',
    'trade': 'D', 'gameplay': 'D', 'debug': 'M', 'console': 'M', 'utils': 'M', '.': 'M',
}

def rel(p):
    return os.path.relpath(p, GAME).replace('\\', '/')

def dir_mark(r):
    d = os.path.dirname(r) or '.'
    while True:
        if d in DIR_MARK:
            return DIR_MARK[d]
        if '/' not in d:
            return DIR_MARK.get(d, '?')
        d = d.rsplit('/', 1)[0]

def iter_files():
    for dp, dn, fn in os.walk(GAME):
        dn[:] = [d for d in dn if not d.startswith('_to_delete')]
        for f in fn:
            if f.endswith(SRC_EXT) and '.bak' not in f:
                yield os.path.join(dp, f)

def read(p):
    with open(p, 'r', encoding='utf-8', errors='replace') as f:
        return f.read()

def strip_comments(s):
    s = re.sub(r'/\*.*?\*/', '', s, flags=re.S)
    return re.sub(r'//[^\n]*', '', s)

def main():
    write = '--write' in sys.argv
    files = {rel(p): p for p in iter_files()}
    texts = {r: strip_comments(read(p)) for r, p in files.items()}
    lines = {r: read(p).count('\n') + 1 for r, p in files.items()}

    # --- фабрика: доменные классы -------------------------------------------------------------------------------
    reg = texts['entities/object_factory_register.cpp']
    factory = []  # (client, server, clsid, name)
    for m in re.finditer(r'\bADD\(\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*"([^"]+)"', reg):
        factory.append(m.groups())
    for m in re.finditer(r'\badd<(\w+)>\(\s*(\w+)\s*,\s*"([^"]+)"', reg):
        factory.append((m.group(1), '', m.group(2), m.group(3)))
    domain_classes = {c for c, s, _, _ in factory if c} | {s for c, s, _, _ in factory if s}
    domain_classes.discard('CActor')  # считаем отдельно

    # где объявлен класс
    decl = {}
    for r, t in texts.items():
        for m in re.finditer(r'^\s*class\s+(?:XRGAME_API\s+)?(\w+)\s*(?:final\s*)?:\s*(?:public|protected|private)\s+([\w:<>, ]+?)\s*(?:\{|$)', t, re.M):
            decl.setdefault(m.group(1), (r, m.group(2)))
    domain_headers = {decl[c][0] for c in domain_classes if c in decl}

    # --- разметка файлов ----------------------------------------------------------------------------------------
    cast_re = re.compile(r'(?:smart_cast|dynamic_cast)\s*<\s*(?:const\s+)?(\w+)\s*\*')
    inc_re = re.compile(r'#include\s*"([^"]+)"')
    rows = []
    by_dir = collections.defaultdict(lambda: [0, 0, 0, 0, 0])  # files, lines, M, D(шов), actor
    for r in sorted(files):
        t = texts[r]
        casts = collections.Counter(c for c in cast_re.findall(t) if c in domain_classes)
        actor_casts = len(re.findall(r'(?:smart_cast|dynamic_cast)\s*<\s*(?:const\s+)?CActor\s*\*', t)) + len(re.findall(r'\bActor\(\)', t))
        incs = set()
        base = os.path.dirname(r)
        for i in inc_re.findall(t):
            cand = os.path.normpath(os.path.join(base, i)).replace('\\', '/')
            for c in (cand, i, i.replace('Game/xrGame/', '')):
                if c in domain_headers:
                    incs.add(c)
                    break
        ltx = len(re.findall(r'pSettings->r_\w+\(|READ_IF_EXISTS\(|pSettings->line_exist\(', t))
        mark = dir_mark(r)
        is_domain_file = r in domain_headers or any(
            decl.get(c, ('',))[0].rsplit('.', 1)[0] == r.rsplit('.', 1)[0] for c in domain_classes)
        if is_domain_file:
            verdict = 'D'
        elif casts or incs:
            verdict = 'X'  # механизм/прочее, знающее домен - шов
        else:
            verdict = 'M'
        rows.append((r, mark, verdict, lines[r], sum(casts.values()), len(incs), actor_casts, ltx,
                     ', '.join(f'{k}×{v}' for k, v in casts.most_common(4))))
        d = os.path.dirname(r).split('/')[0] or '.'
        if '/' in os.path.dirname(r) and os.path.dirname(r).split('/')[0] in ('ai', 'items', 'objects'):
            d = '/'.join(os.path.dirname(r).split('/')[:2])
        agg = by_dir[d]
        agg[0] += 1; agg[1] += lines[r]
        agg[2] += lines[r] if verdict == 'M' else 0
        agg[3] += lines[r] if verdict == 'X' else 0
        agg[4] += actor_casts

    # --- классы фабрики: чем отличаются ---------------------------------------------------------------------------
    def own_code(cls):
        if cls not in decl:
            return None
        h = decl[cls][0]
        # cpp-файлы класса: все .cpp того же каталога, где есть определения Cls::method (у монстров и машин
        # реализация разложена по нескольким файлам: helicopter2.cpp, bloodsucker_*.cpp)
        # Файл принадлежит классу, у которого в нём больше всего определений (WeaponScript.cpp с одним
        # CWeaponAK74::script_register - не код АК-74)
        cpps = [r for r in files if r.endswith('.cpp') and cpp_owner.get(r) == cls]
        # методы класса в cpp: Cls::name(
        n_methods = 0; n_ltx = 0; n_lines = 0
        for c in cpps:
            t = texts[c]
            n_methods += len(set(re.findall(r'\b' + re.escape(cls) + r'::(\w+)\s*\(', t)))
            n_ltx += len(re.findall(r'pSettings->r_\w+\(|READ_IF_EXISTS\(', t))
            n_lines += lines[c]
        # объявления в заголовке (только тело класса грубо: от class до следующего class/EOF)
        t = texts[h]
        m = re.search(r'class\s+(?:XRGAME_API\s+)?' + re.escape(cls) + r'\b.*?\{(.*?)\n\};', t, re.S)
        n_decl = len(re.findall(r'\)\s*(?:const\s*)?(?:override|;|\{)', m.group(1))) if m else 0
        return h, decl[cls][1].strip().rstrip(',').strip(), n_lines, n_methods, n_decl, n_ltx

    cpp_owner = {}
    for r, t in texts.items():
        if r.endswith('.cpp'):
            c = collections.Counter(re.findall(r'\b(C?\w+)::\w+\s*\(', t))
            for k in list(c):
                if k not in decl: del c[k]
            if c: cpp_owner[r] = c.most_common(1)[0][0]
    fact_rows = []
    kind_count = collections.Counter()
    for client, server, clsid, name in factory:
        info = own_code(client) if client in decl else None
        if not info:
            fact_rows.append((name, client, server, '?', '', 0, 0, 0, 0)); kind_count['?'] += 1; continue
        h, base, n_lines, n_methods, n_decl, n_ltx = info
        if n_lines > 800:
            kind = 'compute'
        elif n_lines < 150 and n_decl <= 6:
            kind = 'params'
        else:
            kind = 'logic'
        kind_count[kind] += 1
        fact_rows.append((name, client, base, kind, h, n_lines, n_methods, n_decl, n_ltx))

    # --- отчёт --------------------------------------------------------------------------------------------------
    total = sum(lines.values())
    tot_M = sum(l for _, _, v, l, *_ in rows if v == 'M')
    tot_X = sum(l for _, _, v, l, *_ in rows if v == 'X')
    tot_D = total - tot_M - tot_X
    o = []
    o.append('# Опись xrGame: механизмы и домен (G0)\n')
    o.append(f'*Сгенерировано `tools/deps/game_census.py` (net1178). Файлов {len(files)}, строк {total:,}.*\n')
    o.append('Домен задаёт фабрика объектов: `ADD(Client, Server, CLSID, "clsid")` в `entities/object_factory_register.cpp` - '
             f'{len(factory)} записей, {len(domain_classes)} доменных классов (без CActor). Файл - **M** (механизм), если не '
             'включает заголовки доменных классов и не делает к ним `smart_cast`; **D** - объявляет/реализует доменный класс; '
             '**X** - шов: не доменный файл, знающий домен (правило 2 плана - разрезать интерфейсом/событием). '
             '`Actor()`/`smart_cast<CActor*>` считается отдельно: это самый частый шов и он не делает файл доменным.\n')
    o.append(f'**Итог по строкам:** M {tot_M:,} ({100*tot_M//total}%), X {tot_X:,} ({100*tot_X//total}%), D {tot_D:,} ({100*tot_D//total}%).\n')
    o.append('## 1. По каталогам\n')
    o.append('| Каталог | План | Файлов | Строк | M строк | X строк (шов) | D строк | Actor() |')
    o.append('|---|---|---|---|---|---|---|---|')
    for d, (nf, nl, nm, nx, na) in sorted(by_dir.items(), key=lambda kv: -kv[1][1]):
        o.append(f'| `{d}` | {DIR_MARK.get(d, DIR_MARK.get(d.split("/")[0], "?"))} | {nf} | {nl:,} | {nm:,} | {nx:,} | {nl-nm-nx:,} | {na} |')
    o.append('')
    o.append('## 2. Классы фабрики: чем отличаются от родителя\n')
    o.append(f'params (блюпринт) {kind_count["params"]}, logic (Lua-хук/компонент) {kind_count["logic"]}, '
             f'compute (механизм) {kind_count["compute"]}, не найдено {kind_count["?"]}.\n')
    o.append('| clsid | Класс | Родитель | Вид | Файл | Строк cpp | Методов cpp | Объявлений | Чтений ltx |')
    o.append('|---|---|---|---|---|---|---|---|---|')
    for row in sorted(fact_rows, key=lambda r: ({'params': 0, 'logic': 1, 'compute': 2, '?': 3}[r[3]], r[5])):
        name, client, base, kind, h, n_lines, n_methods, n_decl, n_ltx = row
        o.append(f'| {name} | `{client}` | `{base}` | {kind} | `{h}` | {n_lines} | {n_methods} | {n_decl} | {n_ltx} |')
    o.append('')
    o.append('## 3. Швы: файлы-механизмы, знающие домен (X), по числу обращений\n')
    o.append('| Файл | План | Строк | smart_cast к домену | include домена | Actor() | Чаще всего |')
    o.append('|---|---|---|---|---|---|---|')
    xs = [r for r in rows if r[2] == 'X']
    for r, mark, v, l, nc, ni, na, ltx, top in sorted(xs, key=lambda r: -(r[4] * 3 + r[5]))[:120]:
        o.append(f'| `{r}` | {mark} | {l} | {nc} | {ni} | {na} | {top} |')
    o.append(f'\nВсего X-файлов: {len(xs)}; показаны первые 120.\n')
    o.append('## 4. Механизмы (M) в каталогах, размеченных планом как домен/смешанные\n')
    o.append('Кандидаты на перенос в `xrGameplay` на шаге G1 без разреза (ничего доменного не знают):\n')
    o.append('| Файл | План | Строк | Чтений ltx |')
    o.append('|---|---|---|---|')
    ms = [r for r in rows if r[2] == 'M' and r[1] in ('D', 'X') and r[3] >= 200]
    for r, mark, v, l, nc, ni, na, ltx, top in sorted(ms, key=lambda r: -r[3])[:100]:
        o.append(f'| `{r}` | {mark} | {l} | {ltx} |')
    o.append(f'\nВсего таких: {len(ms)} (≥200 строк); показаны первые 100.\n')
    o.append('## 5. Файлы по разметке (полный список)\n')
    o.append('| Файл | План | Вердикт | Строк | cast | inc | Actor | ltx |')
    o.append('|---|---|---|---|---|---|---|---|')
    for r, mark, v, l, nc, ni, na, ltx, top in rows:
        o.append(f'| `{r}` | {mark} | {v} | {l} | {nc} | {ni} | {na} | {ltx} |')
    text = '\n'.join(o) + '\n'
    if write:
        with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print('написано:', OUT)
    print(f'файлов {len(files)}, строк {total}, M {tot_M} X {tot_X} D {tot_D}; фабрика {len(factory)}: {dict(kind_count)}')

if __name__ == '__main__':
    main()
