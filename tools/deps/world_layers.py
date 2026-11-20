#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1422: слои игры (doc/world_layers_plan.md) - что в коде к какому слою относится и где слои склеены.

    python3 tools/deps/world_layers.py            отчёт tools/deps/out/world_layers.md + doc/world_layers.svg
    python3 tools/deps/world_layers.py --json     то же и сырые числа в tools/deps/out/world_layers.json

Слои снизу вверх: уровень -> мир (время, погода, перечень уровней) -> симуляция (объекты, A-Life, ИИ) -> игрок.
Режим игры (сюжет) - сбоку: он пользуется всеми слоями, слои о нём знать не должны. Каркас (сеть, скриптовый
движок, консоль, отладка) в счёт не идёт.

Склейка - включение заголовка ВЕРХНЕГО слоя из файла НИЖНЕГО (или заголовка режима из любого слоя): нижний слой
после этого не существует без верхнего. Вторая мера - обращения по имени: глобальный актёр (g_actor, Actor())
и симулятор (ai().alife(), get_alife()) из слоёв, которым они не положены.

Разметка - по каталогам и именам файлов, список ниже; файл вне списка попадает в «каркас».
"""
import collections, json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
SRC = os.path.join(ROOT, 'src')
OUT_MD = os.path.join(HERE, 'out', 'world_layers.md')
OUT_JSON = os.path.join(HERE, 'out', 'world_layers.json')
OUT_SVG = os.path.join(ROOT, 'doc', 'world_layers.svg')

SCAN = ['Game/xrGame', 'Game/xrAICore', 'Engine/xrEngine']
SKIP_DIRS = {'_to_delete'}

LEVEL, WORLD, SIM, PLAYER, MODE, FRAME = 'level', 'world', 'sim', 'player', 'mode', 'frame'
ORDER = [LEVEL, WORLD, SIM, PLAYER]           # снизу вверх
TITLE = {LEVEL: 'Уровень', WORLD: 'Мир', SIM: 'Симуляция', PLAYER: 'Игрок', MODE: 'Режим игры: сюжет', FRAME: 'Каркас'}

# (слой, блок на схеме, шаблон пути от src/). Первое совпадение выигрывает - частное раньше общего.
RULES = [
    # --- каркас: предкомпилированные заголовки и экспортные макросы лежат в каталогах слоёв, но слоем не являются
    (FRAME, 'каркас', r'.*/(pch[^/]*|stdafx[^/]*|StdAfx[^/]*|gameplay_api\.h|xrGame\.cpp)$'),
    # --- режим игры (сюжет): правила одиночной игры и сюжетные реестры
    (MODE, 'правила режима', r'Game/xrGame/game/game_(sv|cl)_single'),
    (MODE, 'сюжет: задания, диалоги, новости', r'Game/xrGame/gameplay/'),
    (MODE, 'торговля', r'Game/xrGame/trade/'),
    # --- игрок
    (PLAYER, 'тело и ввод (actor)', r'Game/xrGame/actor/'),
    (PLAYER, 'сессии и намерения (mp)', r'Game/xrGame/mp/'),
    (PLAYER, 'интерфейс (ui)', r'Game/xrGame/ui/'),
    (PLAYER, 'худ оружия (items/hud)', r'Game/xrGame/items/hud/'),
    (PLAYER, 'учётная запись', r'Game/xrGame/game/player_account'),
    (PLAYER, 'камеры и эффекторы', r'Engine/xrEngine/(Camera|Effector|CameraManager|SdkCamera|Demo|FDemo|xr_input|IInputReceiver)'),
    (PLAYER, 'интерфейс (ui)', r'Engine/xrEngine/(CustomHUD|GameFont|IGameFont|XR_IOConsole|line_edit)'),
    # --- мир: время, погода, перечень уровней
    (WORLD, 'погода и небо', r'Engine/xrEngine/(Environment|Rain|thunderbolt|xrHemisphere|LightAnimLibrary|PS_instance)'),
    (WORLD, 'состояние мира (world)', r'Engine/xrEngine/world/'),
    (WORLD, 'перечень уровней (граф игры)', r'Game/xrAICore/Navigation/(game_graph|game_level_cross_table)'),
    (WORLD, 'часы мира', r'Game/xrGame/alife/alife_time_manager'),
    (WORLD, 'состояние режима (база)', r'Game/xrGame/game/'),
    (WORLD, 'мир на клиенте', r'Game/xrGame/level/(GamePersistent|level_game)'),
    (WORLD, 'мир на клиенте', r'Engine/xrEngine/IGame_Persistent'),
    # --- уровень
    (LEVEL, 'уровень движка', r'Engine/xrEngine/(IGame_Level|xr_area|xr_collide|ObjectSpace|cl_intersect|Feel_|ISpatial|ISheduled|xrSheduler|IGame_ObjectPool|xr_object|IRenderable|ICollidable|xrLevel|pure_relcase|xr_level_controller)'),
    (LEVEL, 'материалы и звук уровня', r'Engine/xrEngine/materials/'),
    (LEVEL, 'уровень игры (CLevel)', r'Game/xrGame/level/'),
    (LEVEL, 'ИИ-сетка уровня', r'Game/xrAICore/Navigation/(level_graph|PathManagers|graph_engine|vertex_|data_storage|dijkstra|a_star|edge_path|builder_allocator|binary_heap|bucket_list|PatrolPath)'),
    # --- симуляция
    (SIM, 'A-Life', r'Game/xrGame/alife/'),
    (SIM, 'сервер объектов', r'Game/xrGame/server/'),
    (SIM, 'серверные сущности', r'Game/xrGame/entities/'),
    (SIM, 'НПС и монстры (ai)', r'Game/xrGame/ai/'),
    (SIM, 'предметы', r'Game/xrGame/items/'),
    (SIM, 'объекты мира', r'Game/xrGame/objects/'),
    (SIM, 'зоны и триггеры', r'Game/xrGame/zones/'),
    (SIM, 'инвентарь', r'Game/xrGame/inventory/'),
    (SIM, 'транспорт', r'Game/xrGame/vehicles/'),
    (SIM, 'физика объектов', r'Game/xrGame/(physics|ik)/'),
    (SIM, 'эффекты', r'Game/xrGame/effects/'),
    (SIM, 'пространство ИИ', r'Game/xrAICore/'),
]
RULES = [(l, b, re.compile(p)) for l, b, p in RULES]

INC = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)
NAMES = {
    'актёр (g_actor / Actor())': re.compile(r'\bg_actor\b|\bActor\(\)'),
    'симулятор (alife() / get_alife())': re.compile(r'\bai\(\)\.alife\(\)|\bget_alife\(\)|\balife\(\)\.'),
}
# кому имя положено: актёр - игроку и режиму; симулятор - симуляции и режиму
NAME_OWNERS = {'актёр (g_actor / Actor())': {PLAYER, MODE}, 'симулятор (alife() / get_alife())': {SIM, MODE}}


def classify(rel):
    for layer, block, pattern in RULES:
        if pattern.match(rel):
            return layer, block
    return FRAME, 'каркас'


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', ' ', text)


def scan():
    files = {}
    for top in SCAN:
        for dp, dirs, names in os.walk(os.path.join(SRC, top)):
            dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
            for name in names:
                if not name.endswith(('.h', '.hpp', '.cpp')) or '.bak_' in name:
                    continue
                rel = os.path.relpath(os.path.join(dp, name), SRC).replace('\\', '/')
                files[rel] = classify(rel)

    by_name = collections.defaultdict(list)
    for rel in files:
        by_name[os.path.basename(rel).lower()].append(rel)

    def resolve(src_rel, inc):
        inc = inc.replace('\\', '/')
        for base in (os.path.dirname(src_rel), '', 'Game/xrGame', 'Engine/xrEngine', 'Game/xrAICore', 'Game'):
            cand = os.path.normpath(os.path.join(base, inc)).replace('\\', '/')
            if cand in files:
                return cand
        found = by_name.get(os.path.basename(inc).lower(), [])
        return found[0] if len(found) == 1 else None

    edges = collections.Counter()          # (слой-откуда, слой-куда) -> включений
    edge_files = collections.defaultdict(collections.Counter)   # пара -> файл-источник -> включений
    edge_targets = collections.defaultdict(collections.Counter)  # пара -> заголовок-цель -> включений
    names = collections.defaultdict(collections.Counter)         # имя -> слой -> обращений
    name_files = collections.defaultdict(collections.Counter)    # (имя, слой) -> файл -> обращений
    for rel, (layer, _block) in files.items():
        try:
            text = open(os.path.join(SRC, rel), encoding='utf-8', errors='replace').read()
        except OSError:
            continue
        code = strip_comments(text)
        for inc in INC.findall(code):
            target = resolve(rel, inc)
            if target is None:
                continue
            to_layer = files[target][0]
            if to_layer == layer:
                continue
            edges[(layer, to_layer)] += 1
            edge_files[(layer, to_layer)][rel] += 1
            edge_targets[(layer, to_layer)][target] += 1
        for name, pattern in NAMES.items():
            count = len(pattern.findall(code))
            if count:
                names[name][layer] += count
                name_files[(name, layer)][rel] += count
    return files, edges, edge_files, edge_targets, names, name_files


def is_glue(src, dst):
    """Нижний слой тянет верхний, либо слой тянет режим игры."""
    if src in ORDER and dst == MODE:
        return True
    return src in ORDER and dst in ORDER and ORDER.index(dst) > ORDER.index(src)


def summary(files, edges, edge_files, edge_targets, names, name_files):
    blocks = collections.defaultdict(collections.Counter)
    for rel, (layer, block) in files.items():
        blocks[layer][block] += 1
    glue = {pair: n for pair, n in edges.items() if is_glue(*pair)}
    return {
        'files': {layer: sum(c.values()) for layer, c in blocks.items()},
        'blocks': {layer: dict(c.most_common()) for layer, c in blocks.items()},
        'edges': {'%s>%s' % pair: n for pair, n in edges.items()},
        'glue': {'%s>%s' % pair: {'includes': n, 'files': len(edge_files[pair]),
                                  'top_sources': edge_files[pair].most_common(6),
                                  'top_targets': edge_targets[pair].most_common(6)}
                 for pair, n in sorted(glue.items(), key=lambda kv: -kv[1])},
        'names': {name: {layer: {'uses': n, 'files': len(name_files[(name, layer)]),
                                 'top': name_files[(name, layer)].most_common(5)}
                         for layer, n in by_layer.items()}
                  for name, by_layer in names.items()},
    }


def write_md(data):
    lines = ['# Слои игры: что есть в коде', '',
             'Собрано `tools/deps/world_layers.py`. Принцип и порядок работ - `doc/world_layers_plan.md`.', '',
             '## Объём слоёв', '', '| Слой | Файлов | Блоки |', '|---|---|---|']
    for layer in ORDER[::-1] + [MODE, FRAME]:
        blocks = ', '.join('%s %d' % kv for kv in data['blocks'].get(layer, {}).items())
        lines.append('| %s | %d | %s |' % (TITLE[layer], data['files'].get(layer, 0), blocks))
    lines += ['', '## Склейки: нижний слой включает заголовки верхнего', '',
              '| Откуда -> куда | Включений | Файлов | Кто тянет больше всех | Что тянут чаще всего |', '|---|---|---|---|---|']
    for key, row in data['glue'].items():
        src, dst = key.split('>')
        lines.append('| %s -> %s | %d | %d | %s | %s |' % (
            TITLE[src], TITLE[dst], row['includes'], row['files'],
            '; '.join('`%s` %d' % (os.path.basename(f), n) for f, n in row['top_sources'][:4]),
            '; '.join('`%s` %d' % (os.path.basename(f), n) for f, n in row['top_targets'][:4])))
    lines += ['', '## Обращения по имени', '']
    for name, by_layer in data['names'].items():
        lines += ['### ' + name, '', '| Слой | Обращений | Файлов | Положено | Где больше всего |', '|---|---|---|---|---|']
        for layer in ORDER[::-1] + [MODE, FRAME]:
            row = by_layer.get(layer)
            if not row:
                continue
            allowed = 'да' if layer in NAME_OWNERS[name] else ('-' if layer == FRAME else 'нет')
            lines.append('| %s | %d | %d | %s | %s |' % (
                TITLE[layer], row['uses'], row['files'], allowed,
                '; '.join('`%s` %d' % (os.path.basename(f), n) for f, n in row['top'][:4])))
        lines.append('')
    os.makedirs(os.path.dirname(OUT_MD), exist_ok=True)
    with open(OUT_MD, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')


def main():
    data = summary(*scan())
    write_md(data)
    if True:
        os.makedirs(os.path.dirname(OUT_JSON), exist_ok=True)
        with open(OUT_JSON, 'w', encoding='utf-8') as f:
            json.dump(data, f, ensure_ascii=False, indent=1)
    try:
        import world_layers_svg
        world_layers_svg.render(data, OUT_SVG)
        print('svg:', os.path.relpath(OUT_SVG, ROOT))
    except ImportError:
        pass
    for layer in ORDER[::-1] + [MODE, FRAME]:
        print('%-22s %5d' % (TITLE[layer], data['files'].get(layer, 0)))
    for key, row in data['glue'].items():
        print('glue %-14s %5d includes, %4d files' % (key, row['includes'], row['files']))
    for name, by_layer in data['names'].items():
        print(name, {k: v['uses'] for k, v in by_layer.items()})


if __name__ == '__main__':
    main()
