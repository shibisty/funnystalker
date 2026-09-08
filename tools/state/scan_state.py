#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Инвентарь состояния ИИ: какие поля классов нельзя положить в снимок.

Механический разбор объявлений членов, а не чтение глазами - список,
составленный чтением, наполовину неверен (правило 6).

Ограничения прибора, названные заранее:
  * разбор построчный, без препроцессора: поля под #ifdef попадают все;
  * псевдонимы типов раскрываются только по typedef/using, найденным в тех же
    файлах; неразвёрнутое помечается kind=unknown и требует ручной проверки;
  * методы отсеиваются по круглой скобке, поэтому поле-указатель на функцию
    будет пропущено.
"""
import io, os, re, sys, json, collections

# Инициализатор может быть и фигурным: Fvector m_pos{ flt_max, flt_max };
# Первая версия этого правила знала только про '=', молча теряла целые классы и
# не жаловалась - см. отчёт по файлам ниже, он для того и печатается.
DECL = re.compile(r'^\s*(?:mutable\s+|static\s+|const\s+|volatile\s+)*'
                  r'(?P<type>[A-Za-z_][\w:<>,\s\*&]*?)\s+'
                  r'(?P<name>[A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*'
                  r'(?:=[^;]*|\{[^;]*\})?;\s*(?://.*)?$')
TYPEDEF = re.compile(r'^\s*typedef\s+(?P<type>.+?)\s+(?P<alias>\w+)\s*;')
USING = re.compile(r'^\s*using\s+(?P<alias>\w+)\s*=\s*(?P<type>.+?)\s*;')
OPEN = re.compile(r'^\s*(?:class|struct)\s+(?:\w+_API\s+)?(?P<name>\w+)\b')
SKIP = {'return','typedef','using','friend','public','private','protected',
        'class','struct','enum','namespace','template','virtual','inline','IC','else','do'}
PRIMITIVE = re.compile(r'^(u8|u16|u32|u64|s8|s16|s32|s64|int|float|bool|char|double|shared_str|'
                       r'Fvector|Fvector2|Fvector4|Fmatrix|SRotation|Frect|Fbox|CTime)\b')

def collect_aliases(paths):
    al = {}
    for p in paths:
        for line in io.open(p, encoding='utf-8', errors='replace'):
            for rx in (TYPEDEF, USING):
                m = rx.match(line)
                if m:
                    al[m.group('alias')] = ' '.join(m.group('type').split())
    return al

def expand(t, al, depth=0):
    if depth > 6:
        return t
    base = re.sub(r'^(?:const\s+|volatile\s+)+', '', t).strip()
    if base in al:
        return expand(al[base], al, depth + 1)
    # раскрыть аргументы шаблона: xr_vector<VISIBLES> и т.п.
    m = re.match(r'^([\w:]+)\s*<(.+)>$', base)
    if m:
        inner = ', '.join(expand(x.strip(), al, depth + 1) for x in m.group(2).split(','))
        return '%s<%s>' % (m.group(1), inner)
    return base

def classify(t, expanded):
    if '*' in expanded.split('<')[0]:
        return 'ptr'
    if re.search(r'<[^>]*\*', expanded):
        return 'ptr-in-container'
    if PRIMITIVE.match(expanded) or re.match(r'^(xr_vector|xr_map|xr_set|svector|associative_vector)<', expanded):
        return 'value'
    return 'unknown'

def members(path, al):
    out, stack, depth, pending = [], [], 0, None
    for i, raw in enumerate(io.open(path, encoding='utf-8', errors='replace'), 1):
        line = raw.rstrip('\n')
        s = line.strip()
        m = OPEN.match(s)
        if m and not s.endswith(';'):
            pending = m.group('name')

        before = depth
        depth += line.count('{') - line.count('}')

        if pending and depth > before:
            stack.append((pending, depth))
            pending = None

        while stack and depth < stack[-1][1]:
            stack.pop()

        if not stack or not s or s.startswith('//') or s.startswith('#') or '(' in s or ')' in s:
            continue
        if depth != stack[-1][1]:
            continue
        d = DECL.match(line)
        if not d:
            continue
        t = ' '.join(d.group('type').split())
        n = d.group('name')
        if t.split()[0] in SKIP or n in SKIP:
            continue
        e = expand(t, al)
        out.append({'file': os.path.basename(path), 'line': i, 'class': stack[-1][0],
                    'type': t, 'expanded': e, 'name': n, 'kind': classify(t, e)})
    return out

def main(paths):
    paths = [p for p in paths if os.path.isfile(p)]
    al = collect_aliases(paths)
    rows = []
    for p in paths:
        rows += members(p, al)
    kinds = {}
    for r in rows:
        kinds.setdefault(r['kind'], []).append(r)
    print('# Инвентарь состояния ИИ\n')
    print('Файлов: %d. Полей: %d.\n' % (len(paths), len(rows)))
    # Правило 9 применительно к прибору: файл, в котором прибор ничего не нашёл,
    # и файл без полей выглядят одинаково. Поэтому счётчик по каждому файлу
    # печатается всегда, и ноль в нём - повод проверить прибор, а не радоваться.
    per = collections.Counter(r['file'] for r in rows)
    print('| файл | полей |')
    print('|---|---:|')
    for p in paths:
        b = os.path.basename(p)
        print('| %s | %d |' % (b, per.get(b, 0)))
    print()
    print('| вид | сколько |')
    print('|---|---:|')
    for k in ('ptr', 'ptr-in-container', 'unknown', 'value'):
        print('| %s | %d |' % (k, len(kinds.get(k, []))))
    print()
    for k in ('ptr', 'ptr-in-container', 'unknown'):
        rs = kinds.get(k, [])
        if not rs:
            continue
        print('## %s (%d)\n' % (k, len(rs)))
        print('| место | класс | тип | поле |')
        print('|---|---|---|---|')
        for r in sorted(rs, key=lambda r: (r['file'], r['line'])):
            t = r['type'] if r['type'] == r['expanded'] else '%s = `%s`' % (r['type'], r['expanded'])
            print('| %s:%d | %s | `%s` | `%s` |' % (r['file'], r['line'], r['class'], t, r['name']))
        print()
    json.dump(rows, io.open(os.environ.get('STATE_JSON', 'state_inventory.json'), 'w',
                            encoding='utf-8'), ensure_ascii=False, indent=1)

if __name__ == '__main__':
    main(sys.argv[1:])
