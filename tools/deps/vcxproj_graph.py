#!/usr/bin/env python3
"""net773 (A0, doc/architecture_plan.md): опись модулей и граф зависимостей проектов из .vcxproj.

Читает src/engine.sln (проекты, папки решения) и каждый .vcxproj: тип (DLL / static lib / exe / utility),
имя бинарника, ProjectReference, число исходников и заголовков, пометка «Externals». Пишет:

  doc/modules.md            - таблица модулей по папкам решения, граф (mermaid), кто кого использует,
                              проекты без ссылок на них (кандидаты в A2)
  tools/deps/out/projects.json - то же для машин

  python tools/deps/vcxproj_graph.py

Граф include'ов (кто кого включает и слои) - scan_includes.py рядом; этот - про сборку и линковку.
"""
import json
import os
import re
import sys
import xml.etree.ElementTree as ET
from collections import defaultdict

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SRC = os.path.join(ROOT, 'src')
SLN = os.path.join(SRC, 'engine.sln')
FOLDER_GUID = '{2150E333-8FDC-42A3-9474-1A3956D46DE8}'
NS = {'m': 'http://schemas.microsoft.com/developer/msbuild/2003'}


def read_sln():
    text = open(SLN, encoding='utf-8-sig', errors='replace').read()
    projects, folders = {}, {}
    for m in re.finditer(r'Project\("(\{[^}]+\})"\)\s*=\s*"([^"]+)",\s*"([^"]+)",\s*"(\{[^}]+\})"', text):
        kind, name, path, guid = m.groups()
        guid = guid.upper()
        if kind.upper() == FOLDER_GUID:
            folders[guid] = name
        else:
            projects[guid] = {'name': name, 'path': path.replace('\\', '/')}
    parent = {}
    nested = re.search(r'GlobalSection\(NestedProjects\)[^\n]*\n(.*?)EndGlobalSection', text, re.S)
    if nested:
        for a, b in re.findall(r'(\{[^}]+\})\s*=\s*(\{[^}]+\})', nested.group(1)):
            parent[a.upper()] = b.upper()
    for guid, p in projects.items():
        chain, g = [], parent.get(guid)
        while g and g in folders:
            chain.append(folders[g])
            g = parent.get(g)
        p['folder'] = '/'.join(reversed(chain)) or '-'
    return projects


def strip_ns(root):
    # проекты бывают и со схемой msbuild/2003, и без неё - теги без пространства имён
    for el in root.iter():
        if isinstance(el.tag, str) and '}' in el.tag:
            el.tag = el.tag.split('}', 1)[1]
    return root


def first_text(root, tag):
    for el in root.iter(tag):
        if el.text and not el.get('Condition'):
            return el.text.strip()
    for el in root.iter(tag):
        if el.text:
            return el.text.strip()
    return None


def read_project(path):
    full = os.path.normpath(os.path.join(SRC, path))
    info = {'file': os.path.relpath(full, ROOT).replace('\\', '/'), 'refs': [], 'sources': 0, 'headers': 0,
            'type': '?', 'target': None, 'missing': not os.path.exists(full)}
    if info['missing']:
        return info
    try:
        root = strip_ns(ET.parse(full).getroot())
    except ET.ParseError as e:
        info['type'] = 'parse error: %s' % e
        return info
    info['type'] = first_text(root, 'ConfigurationType') or '?'
    info['target'] = first_text(root, 'TargetName')
    for el in root.iter('ProjectReference'):
        g = el.find('Project')
        info['refs'].append({'include': el.get('Include', '').replace('\\', '/'),
                             'guid': g.text.strip().upper() if g is not None and g.text else None})
    info['sources'] = sum(1 for _ in root.iter('ClCompile') if _.get('Include'))
    info['headers'] = sum(1 for _ in root.iter('ClInclude') if _.get('Include'))
    if info['type'] == '?':
        # тип из общего props (xray_project_configuration.props и т.п.) - по импортам
        for imp in root.iter('Import'):
            proj = imp.get('Project', '')
            if 'StaticLib' in proj:
                info['type'] = 'StaticLibrary'
            elif proj.endswith('xray_project_configuration.props'):
                info['type'] = 'DynamicLibrary'  # общий props: DLL (в Master Gold - static lib)
    return info


def main():
    projects = read_sln()
    by_file = {}
    for guid, p in projects.items():
        p.update(read_project(p['path']))
        by_file[os.path.basename(p['path']).lower()] = guid
    # ссылки: по GUID, иначе по имени файла
    users = defaultdict(set)
    for guid, p in projects.items():
        resolved = []
        for r in p['refs']:
            target = r['guid'] if r['guid'] in projects else by_file.get(os.path.basename(r['include']).lower())
            if target and target != guid:
                resolved.append(target)
                users[target].add(guid)
        p['deps'] = sorted(set(resolved), key=lambda g: projects[g]['name'].lower())

    out_dir = os.path.join(ROOT, 'tools', 'deps', 'out')
    os.makedirs(out_dir, exist_ok=True)
    json.dump({p['name'] + ('' if list(projects.values()).count(p) else ''): {
        'folder': p['folder'], 'file': p['file'], 'type': p['type'], 'target': p['target'],
        'sources': p['sources'], 'headers': p['headers'],
        'deps': [projects[d]['name'] for d in p['deps']],
        'used_by': sorted(projects[u]['name'] for u in users[g])} for g, p in projects.items()},
        open(os.path.join(out_dir, 'projects.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)

    def kind(t):
        return {'DynamicLibrary': 'DLL', 'StaticLibrary': 'lib', 'Application': 'exe', 'Utility': 'utility',
                'Makefile': 'make'}.get(t, t)

    own = {g: p for g, p in projects.items() if not p['folder'].startswith('Externals')}
    lines = ['# Модули и зависимости проектов', '',
             'Сгенерировано `tools/deps/vcxproj_graph.py` (net773, A0 из `architecture_plan.md`) по `src/engine.sln` и',
             '`.vcxproj`: тип, бинарник, ссылки `ProjectReference`. Не править руками — перезапустить скрипт.',
             'Слои по include\'ам — `tools/deps/scan_includes.py` (`tools/deps/out/deps_report.md`).', '',
             '## Модули по папкам решения', '',
             '| Папка | Проект | Тип | Бинарник | .cpp | .h | Зависит от | Им пользуются |',
             '|---|---|---|---|---:|---:|---|---|']
    for g, p in sorted(projects.items(), key=lambda kv: (kv[1]['folder'], kv[1]['name'].lower())):
        deps = ', '.join(projects[d]['name'] for d in p['deps']) or '—'
        used = ', '.join(sorted(projects[u]['name'] for u in users[g])) or '—'
        lines.append('| %s | %s | %s | %s | %d | %d | %s | %s |' % (
            p['folder'], p['name'] + (' (нет файла)' if p['missing'] else ''), kind(p['type']),
            p['target'] or p['name'], p['sources'], p['headers'], deps, used))

    lines += ['', '## Граф (свои проекты; Externals — без внутренних связей)', '', '```mermaid', 'graph LR']
    ids = {g: re.sub(r'\W', '_', p['name']) + '_' + g[1:5] for g, p in projects.items()}
    for g, p in sorted(own.items(), key=lambda kv: kv[1]['name'].lower()):
        lines.append('    %s["%s"]' % (ids[g], p['name']))
        for d in p['deps']:
            if projects[d]['folder'].startswith('Externals'):
                lines.append('    %s -.-> %s["%s"]' % (ids[g], ids[d], projects[d]['name']))
            else:
                lines.append('    %s --> %s' % (ids[g], ids[d]))
    lines += ['```', '']

    orphans = [p for g, p in own.items() if not users[g] and kind(p['type']) not in ('exe',)]
    lines += ['## Никто не ссылается (кандидаты в A2)', '',
              'Не exe и без `ProjectReference` на них из решения. Это не значит «не нужен»: DLL могут грузиться по',
              'имени (`LoadLibrary`), рендеры — через список модулей `xr_3da`. Проверять по коду перед удалением.', '']
    lines += ['- `%s` (%s, %s)' % (p['name'], kind(p['type']), p['file']) for p in
              sorted(orphans, key=lambda p: p['name'].lower())] or ['- нет']
    lines.append('')

    doc = os.path.join(ROOT, 'doc', 'modules.md')
    open(doc, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines))
    print('%d projects (%d own), %d orphans -> %s' % (len(projects), len(own), len(orphans), doc))
    return 0


if __name__ == '__main__':
    sys.exit(main())
