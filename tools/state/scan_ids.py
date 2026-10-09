#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Классификация литералов «нет объекта» перед шагом 5b.

Расширять ALife::_OBJECT_ID нельзя, пока смысл 0xffff размазан по коду литералом:
компилятор такое расширение не поймает, получится молчаливое усечение. Прежде чем
заменять, надо знать, ЧТО именно каждый литерал означает - идентификатор объекта,
идентификатор смарт-террейна или вовсе идентификатор клиента.

Прибор группирует вхождения по имени переменной рядом с литералом. Чего он не
умеет, названо заранее:
  * имя берётся из той же строки; многострочные выражения попадут в "?";
  * тип переменной не выясняется, только имя - решение по каждой группе
    принимает человек, прибор лишь показывает размер группы;
  * комментарии и строки не отфильтровываются.
"""
import io, os, re, sys, collections

LIT = re.compile(r'\b(0xffff|0xFFFF|u16\(-1\)|ALife::_OBJECT_ID\(-1\))\b')
NAME = re.compile(r'([A-Za-z_]\w*)\s*(?:\(\s*\))?\s*(?:==|!=|=|<|>|<=|>=)\s*(?:0xffff|0xFFFF|u16\(-1\)|ALife::_OBJECT_ID\(-1\))'
                  r'|(?:0xffff|0xFFFF|u16\(-1\)|ALife::_OBJECT_ID\(-1\))\s*(?:==|!=|<|>|<=|>=)\s*([A-Za-z_][\w\.\-\>]*)')

def walk(roots):
    for root in roots:
        if os.path.isfile(root):
            yield root
            continue
        for d, _, fs in os.walk(root):
            if '.vs' in d:
                continue
            for f in fs:
                if f.endswith(('.cpp', '.h', '.hpp', '.inl')):
                    yield os.path.join(d, f)

def main(roots):
    groups = collections.defaultdict(list)
    for p in walk(roots):
        for i, line in enumerate(io.open(p, encoding='utf-8', errors='replace'), 1):
            if not LIT.search(line):
                continue
            m = NAME.search(line)
            key = '?'
            if m:
                key = (m.group(1) or m.group(2) or '?').split('.')[-1].split('->')[-1]
            groups[key].append((p, i, line.strip()))
    total = sum(len(v) for v in groups.values())
    print('# Литералы «нет объекта»\n')
    print('Всего вхождений: %d, различимых групп: %d.\n' % (total, len(groups)))
    print('| переменная | сколько | пример |')
    print('|---|---:|---|')
    for k, v in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        p, i, line = v[0]
        ex = line if len(line) < 70 else line[:67] + '...'
        print('| `%s` | %d | `%s`<br>%s:%d |' % (k, len(v), ex.replace('|', '\\|'), os.path.basename(p), i))
    print()
    for k, v in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        if k == '?':
            continue
        print('## %s (%d)' % (k, len(v)))
        for p, i, line in v:
            print('  %s:%d  %s' % (p, i, line))
        print()

if __name__ == '__main__':
    main(sys.argv[1:] or ['.'])
