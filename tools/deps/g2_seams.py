#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1180 (G2): какие швы MECH->DOMAIN - пустые (заголовок включён, но ни один его класс не используется), и какие
символы домена механизмы реально трогают. Пустые включения снимаются скриптом (--fix), остальные - список работы.

  g2_seams.py                 отчёт по целям: включений / пустых / используемые символы (out/g2_seams.md)
  g2_seams.py --fix [цель..]  убрать пустые включения указанных доменных заголовков (или всех) из файлов-механизмов
"""
import os, re, sys, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import game_layers as gl

CLASS_RE = re.compile(r'^\s*(?:class|struct)\s+(?:XRGAME_API\s+)?(\w+)\s*(?:final\s*)?(?::|\{)', re.M)
FUNC_RE = re.compile(r'^\s*(?:XRGAME_API\s+)?[\w:<>\*&\s]+?\b(\w+)\s*\([^;{]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:override\s*)?;', re.M)
MACRO_RE = re.compile(r'^\s*#\s*define\s+(\w+)', re.M)
ENUM_RE = re.compile(r'^\s*enum\s+(?:class\s+)?(\w+)', re.M)
GLOBAL_RE = re.compile(r'^\s*extern\s+[\w:<>\*&\s]+?\b(\w+)\s*(?:;|\[)', re.M)


def strip(t):
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


NS_RE = re.compile(r'\bnamespace\s+(\w+)')
TYPEDEF_RE = re.compile(r'\btypedef\b[^;]*?\b(\w+)\s*;')
USING_RE = re.compile(r'\busing\s+(\w+)\s*=')
TCLASS_RE = re.compile(r'\btemplate\s*<[^>]*>\s*(?:class|struct)\s+(\w+)')
INLINE_RE = re.compile(r'\b(\w+)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?\{')
CONST_RE = re.compile(r'\b(?:const|constexpr)\s+[\w:<>]+\s+(\w+)\s*=')
ENUM_BODY_RE = re.compile(r'\benum\b[^{;]*\{([^}]*)\}', re.S)


def symbols(header_text):
    t = strip(header_text)
    syms = set(CLASS_RE.findall(t)) | set(MACRO_RE.findall(t)) | set(ENUM_RE.findall(t)) | set(GLOBAL_RE.findall(t))
    syms |= set(FUNC_RE.findall(t)) | set(NS_RE.findall(t)) | set(TYPEDEF_RE.findall(t)) | set(USING_RE.findall(t))
    syms |= set(TCLASS_RE.findall(t)) | set(INLINE_RE.findall(t)) | set(CONST_RE.findall(t))
    for body in ENUM_BODY_RE.findall(t):
        syms |= set(re.findall(r'^\s*(\w+)\s*(?:=|,|$)', body, re.M))
    syms -= {'public', 'private', 'protected', 'return', 'if', 'else', 'for', 'while', 'switch', 'sizeof', 'operator'}
    return {s for s in syms if len(s) > 2}


def main():
    argv = sys.argv[1:]
    fix = '--fix' in argv
    targets = [a for a in argv if not a.startswith('--')]
    files = gl.load()
    s = gl.seams(files)
    by_target = collections.defaultdict(list)
    for (a, b) in s:
        by_target[b].append(a)
    sym_cache = {}
    rows = []
    removed = []
    for b, srcs in sorted(by_target.items(), key=lambda kv: -len(kv[1])):
        if b not in sym_cache:
            sym_cache[b] = symbols(files[b])
        syms = sym_cache[b]
        used_total = collections.Counter()
        empty = []
        for a in srcs:
            t = strip(files[a])
            # убрать саму строку include, чтобы имя файла не считалось использованием
            t = re.sub(r'^\s*#include.*$', '', t, flags=re.M)
            used = {x for x in syms if re.search(r'\b' + re.escape(x) + r'\b', t)}
            # Actor(): свободная функция возвращает CActor* - использование Actor.h даже без имени класса
            if b.endswith('actor/Actor.h') and re.search(r'\bActor\s*\(\s*\)', t):
                used.add('Actor()')
            # Тип, приходящий через возврат метода (`Actor()->memory()` -> CActorMemory&, `g_actor->memory()`): имени
            # класса в тексте нет, а полный тип нужен - такие заголовки считаем использованными по вызову метода.
            if b.endswith('actor/actor_memory.h') and re.search(r'(?:Actor\(\)|g_actor|actor|pActor)\s*->\s*memory\(\)', t):
                used.add('->memory()')
            if used:
                used_total.update(used)
            else:
                empty.append(a)
        rows.append((b, len(srcs), len(empty), used_total.most_common(8), empty))
        if fix and (not targets or any(b == t or b.endswith('/' + t) or os.path.basename(b) == t for t in targets)):
            for a in empty:
                p = os.path.join(gl.GAME, a)
                raw = open(p, encoding='utf-8', errors='replace').read()
                base = os.path.basename(b)
                # заголовок-заглушка (только #include "Engine/...") - включение не снимается, а переписывается на цель
                body = strip(files[b]).strip()
                m = re.fullmatch(r'#pragma once\s*#include\s*"([^"]+)"', body)
                if m:
                    new, n = re.subn(r'^([ \t]*#include\s*)"[^"\n]*' + re.escape(base) + r'"', r'\1"' + m.group(1) + '"', raw, flags=re.M)
                else:
                    new, n = re.subn(r'^[ \t]*#include\s*"[^"\n]*' + re.escape(base) + r'"[^\n]*\n', '', raw, flags=re.M)
                if n:
                    bak = p + '.bak_net1180'
                    if not os.path.exists(bak):
                        open(bak, 'w', encoding='utf-8', newline='').write(raw)
                    open(p, 'w', encoding='utf-8', newline='').write(new)
                    removed.append((a, b))
    o = ['# G2: швы по доменным целям - пустые включения и используемые символы\n',
         f'Целей {len(rows)}, швов {sum(r[1] for r in rows)}, из них пустых (символы цели не используются) {sum(r[2] for r in rows)}.\n',
         '| Доменный заголовок | Включений | Пустых | Что реально используют механизмы |', '|---|---|---|---|']
    for b, n, ne, used, empty in rows:
        o.append(f'| `{b}` | {n} | {ne} | {", ".join(f"`{k}`×{v}" for k, v in used)} |')
    o += ['', '## Пустые включения (кандидаты на снятие)\n']
    for b, n, ne, used, empty in rows:
        for a in empty:
            o.append(f'- `{a}` -> `{b}`')
    os.makedirs(os.path.join(HERE, 'out'), exist_ok=True)
    out = os.path.join(HERE, 'out', 'g2_seams.md')
    open(out, 'w', encoding='utf-8', newline='\n').write('\n'.join(o) + '\n')
    print(f'targets {len(rows)} seams {sum(r[1] for r in rows)} empty {sum(r[2] for r in rows)} -> {out}')
    if fix:
        print(f'removed {len(removed)} include(s):')
        for a, b in removed:
            print(f'  {a} -> {b}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
