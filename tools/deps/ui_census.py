#!/usr/bin/env python3
# net1436 (UI0): опись интерфейса - что показ на RmlUi, что старые окна и их отрисовка.
# Запуск из корня репозитория: python tools/deps/ui_census.py [--write]  ->  doc/ui_census.md
# Метод - по исходникам (как game_census.py): файл относится к группе по каталогу, признаки - по вхождениям в тексте.
import os, re, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'src')
XRUI = 'Engine/UI/xrUI'
GAMEUI = 'Game/xrGame/ui'

DRAW = re.compile(r'UIRender\(\)|GEnv\.UIRender|IUIRender|IUIShader|CUIStaticItem|CGameFont|->OutText|OutNext\(|UICursor|ui_shader|\bDraw\s*\(\s*\)')
XML = re.compile(r'CUIXmlInit|CUIXml\b|CXml\b|xml_init|InitWindow\(|Init3tButton|InitStatic\(')
LUA = re.compile(r'SCRIPT_EXPORT|script_register|luabind::')
RML = re.compile(r'xray::ui::|rml_game|Rml::|html_ui\.h|js_bind')
GAME = re.compile(r'#include\s+"[^"]*(actor/|Actor\.h|inventory/|Inventory|alife/|Level\.h|game_cl|game_sv|ai/|items/|entities/|gameplay/|trade/)')
CLASS = re.compile(r'^\s*class\s+(?:\w+_API\s+)?(\w+)\s*(?:final\s*)?:\s*(?:public|protected|private)?\s*([\w:]+)', re.M)

def text(path):
    for enc in ('utf-8-sig', 'cp1251'):
        try:
            return open(path, encoding=enc).read()
        except UnicodeDecodeError:
            continue
    return open(path, encoding='latin-1').read()

def files(rel):
    for base, _, names in os.walk(os.path.join(SRC, rel)):
        for name in sorted(names):
            if name.endswith(('.cpp', '.h', '.hpp')) and '.bak' not in name:
                yield os.path.relpath(os.path.join(base, name), SRC).replace('\\', '/')

def group(rel):
    if rel.startswith(XRUI + '/html/'):
        return 'NEW'      # показ на RmlUi + QuickJS
    if rel.startswith(GAMEUI) and os.path.basename(rel).startswith('rml_'):
        return 'NEW'      # модели показа и намерения игры для RmlUi
    if rel.startswith(XRUI):
        return 'WIDGET'   # старые окна-механизмы: дерево окон, кнопки, списки, XML
    return 'SCREEN'       # старые экраны игры на этих окнах

units = collections.OrderedDict()  # (группа, каталог, имя без расширения) -> признаки
for rel in list(files(XRUI)) + list(files(GAMEUI)):
    t = text(os.path.join(SRC, rel))
    key = (group(rel), os.path.dirname(rel), os.path.splitext(os.path.basename(rel))[0])
    u = units.setdefault(key, dict(lines=0, draw=0, xml=0, lua=0, rml=0, game=0, classes=[]))
    u['lines'] += t.count('\n') + 1
    u['draw'] += len(DRAW.findall(t))
    u['xml'] += len(XML.findall(t))
    u['lua'] += len(LUA.findall(t))
    u['rml'] += len(RML.findall(t))
    u['game'] += len(GAME.findall(t))
    if rel.endswith('.h'):
        u['classes'] += CLASS.findall(t)

rml_game = ''
for rel in files(GAMEUI):
    if os.path.basename(rel).startswith('rml_'):
        rml_game += text(os.path.join(SRC, rel))

gd = os.path.join(ROOT, 'res', 'gamedata', 'ui')
docs = sorted(os.path.relpath(os.path.join(b, n), gd).replace('\\', '/') for b, _, ns in os.walk(gd) for n in ns if n.endswith('.rml'))
scripts = sorted(os.path.relpath(os.path.join(b, n), gd).replace('\\', '/') for b, _, ns in os.walk(gd) for n in ns if n.endswith('.js'))
xml_dir = os.path.join(ROOT, 'res', 'gamedata', 'configs', 'ui')
xml_count = sum(1 for b, _, ns in os.walk(xml_dir) for n in ns if n.endswith('.xml'))

out = []
w = out.append
w('# Опись интерфейса (UI0)\n')
w('*Создаётся `tools/deps/ui_census.py --write`; руками не править. План - `doc/ui_split_plan.md`.*\n')
w('Группы: **NEW** - показ на RmlUi + QuickJS и модели показа игры; **WIDGET** - старые окна-механизмы (`xrUI`: дерево окон,')
w('кнопки, списки, разбор XML); **SCREEN** - старые экраны игры на этих окнах (`xrGame/ui`).\n')
tot = collections.defaultdict(lambda: [0, 0, 0, 0, 0])
for (g, d, n), u in units.items():
    t = tot[g]
    t[0] += 1; t[1] += u['lines']; t[2] += 1 if u['draw'] else 0; t[3] += 1 if u['xml'] else 0; t[4] += 1 if u['lua'] else 0
w('| Группа | Единиц (.h+.cpp) | Строк | Из них рисуют сами | Читают UI-XML | Экспорт в Lua |')
w('|---|---:|---:|---:|---:|---:|')
for g in ('NEW', 'WIDGET', 'SCREEN'):
    t = tot[g]
    w(f'| {g} | {t[0]} | {t[1]} | {t[2]} | {t[3]} | {t[4]} |')
w('')
w(f'Данные: документов RmlUi (`res/gamedata/ui/**/*.rml`) - {len(docs)}, скриптов JS - {len(scripts)}, старых разметок (`configs/ui/*.xml`) - {xml_count}.\n')
w('Документы: ' + ', '.join(f'`{d}`' for d in docs) + '\n')

w('## Старые окна-механизмы (WIDGET) по каталогам\n')
w('| Каталог | Единиц | Строк | Вхождений старой отрисовки | Экспорт в Lua |')
w('|---|---:|---:|---:|---:|')
by_dir = collections.OrderedDict()
for (g, d, n), u in units.items():
    if g != 'WIDGET':
        continue
    r = by_dir.setdefault(d, [0, 0, 0, 0])
    r[0] += 1; r[1] += u['lines']; r[2] += u['draw']; r[3] += 1 if u['lua'] else 0
for d, r in by_dir.items():
    w(f'| `{d}` | {r[0]} | {r[1]} | {r[2]} | {r[3]} |')
w('')

w('## Старые экраны игры (SCREEN)\n')
w('«Знает RmlUi» - единица сама обращается к показу RmlUi или её класс упомянут в `rml_*.cpp` (экран уже питает документ')
w('или служит ему источником данных). «Нет» - экран виден только старой отрисовкой.\n')
w('| Единица | Строк | Классы (база) | Старая отрисовка | UI-XML | Lua | Знает RmlUi |')
w('|---|---:|---|---:|---:|---:|---|')
known = unknown = known_lines = unknown_lines = 0
rows = []
for (g, d, n), u in units.items():
    if g != 'SCREEN':
        continue
    names = [c for c, _ in u['classes']]
    linked = bool(u['rml']) or any(re.search(r'\b' + re.escape(c) + r'\b', rml_game) for c in names)
    if linked:
        known += 1; known_lines += u['lines']
    else:
        unknown += 1; unknown_lines += u['lines']
    cls = ', '.join(f'{c} ({b})' for c, b in u['classes'][:3]) or '-'
    rows.append((d, n, u, cls, linked))
for d, n, u, cls, linked in sorted(rows, key=lambda r: (-r[2]['lines'])):
    sub = d[len(GAMEUI):].strip('/')
    w(f"| `{(sub + '/' if sub else '') + n}` | {u['lines']} | {cls} | {u['draw']} | {u['xml']} | {u['lua']} | {'да' if linked else 'нет'} |")
w('')
w(f'Итог по экранам: знают RmlUi - {known} единиц ({known_lines} строк), не знают - {unknown} единиц ({unknown_lines} строк).\n')

result = '\n'.join(out) + '\n'
if '--write' in sys.argv:
    open(os.path.join(ROOT, 'doc', 'ui_census.md'), 'w', encoding='utf-8', newline='\n').write(result)
    print('written doc/ui_census.md')
print('\n'.join(out[:22]))
print(out[-2])
