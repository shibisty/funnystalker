#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1179 (G1a, game_plan.md §5): граница «механизмы / домен» внутри xrGame - сторож с храповиком.

G1 как чистый перенос не замкнут: даже каталоги, не знающие доменных классов (ik, ai/movement, ai/cover...), включают
ai_space.h, Level.h, GameObject.h, CustomMonster.h, alife_*.h - мир и ядро объекта, которые по плану тоже механизмы,
но они сами знают домен (34 % строк xrGame - швы). Поэтому граница сначала проводится *внутри* проекта и
охраняется, как восходящие включения между слоями (scan_includes.py): каждое включение из файла-механизма в
файл-домен - «шов», список швов замораживается в game_layers_baseline.json, новые швы валят сборку, снятые швы
фиксируются --write-baseline. Когда швов 0 - разрез на DLL xrGameplay/xrGame становится механическим переносом.

Разметка каталогов - по плану (§2) и описи (game_census.md §1): MECH - механизмы (в т. ч. ядро объекта, мир,
симулятор, биндинг скриптов), всё остальное в xrGame - DOMAIN. Файл-исключение можно перекинуть через FILE_OVERRIDE.

  game_layers.py                   отчёт: швы по парам каталогов и по файлам (tools/deps/out/game_layers.md)
  game_layers.py --check           exit 1, если появился шов не из baseline (зовётся из scan_includes.py --check)
  game_layers.py --write-baseline  зафиксировать текущие швы
"""
import os, re, sys, json, collections

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
GAME = os.path.join(ROOT, 'src', 'Game', 'xrGame')
BASELINE = os.path.join(HERE, 'game_layers_baseline.json')
OUT = os.path.join(HERE, 'out', 'game_layers.md')

MECH = [
    'objects/base', 'physics', 'ik', 'effects', 'inventory', 'items/hud', 'items/weapons/ballistics',
    'ai/movement', 'ai/sight', 'ai/memory', 'ai/cover', 'ai/decision', 'ai/eval', 'ai/restrictions', 'ai/sound',
    'ai/doors', 'ai/moving_objects', 'ai/hierarchy', 'ai/components', 'ai/agent_manager', 'ai/object_handler',
    'ai/monsters/basemonster', 'ai/monsters/common', 'ai/monsters/steering',
    'alife', 'level', 'server', 'net', 'script', 'debug', 'console', 'utils',
    # net1187: CAI_Stalker - механизм «НПС-человек»: его вариации (фракции, роли, поведение) уже данные - ltx-секции,
    # Lua-схемы xr_logic, смарт-террейны; в C++ один класс. Память, зрение, обработчик предметов, агент-менеджер
    # параметризованы им - это один механизм, не домен. Домен НПС - в gamedata.
    'ai/stalker',
]
# файлы корня ai/ (ai_space, mt_config, weighted_random) - механизм; ai_monsters_misc/anims - домен монстров
MECH_FILES = {'ai/ai_space.h', 'ai/ai_space.cpp', 'ai/ai_space_inline.h', 'ai/mt_config.h', 'ai/position_prediction.h',
              'ai/weighted_random.cpp', 'ai/weighted_random.h',
              # схема сетевых сообщений и C-API SDK - граница, не домен
              'entities/xrMessages.h', 'entities/clsid_game.h',  # идентификаторы классов - данные границы, не домен
              'game/game_type.h', 'game/game_type.cpp'}  # OnServer()/IsGameTypeSingle() - вопрос о роли процесса, не режим игры
# net1184: режим игры - базы (IGameState, game_GameState, game_cl_GameState, game_sv_GameState, очередь событий,
# респавн предметов, аккаунт игрока) - механизм «состояние режима»; домен - только фабричные game_cl_Single/game_sv_Single
MECH_FILES |= {'game/' + f for f in (
    'game_base.cpp', 'game_base.h', 'game_base_kill_type.h', 'game_base_script.cpp', 'game_cl_base.cpp', 'game_cl_base.h',
    'game_cl_base_script.cpp', 'game_sv_base.cpp', 'game_sv_base.h', 'game_sv_base_console_vars.cpp',
    'game_sv_base_console_vars.h', 'game_sv_base_script.cpp', 'game_sv_event_queue.cpp', 'game_sv_event_queue.h',
    'game_sv_item_respawner.cpp', 'game_sv_item_respawner.h', 'player_account.cpp', 'player_account.h')}
# net1185: держатель игрового UI (CUIGameCustom - база, фабричный лист CUIGameSP - домен)
MECH_FILES |= {'ui/game/UIGameCustom.h', 'ui/game/UIGameCustom.cpp'}
# корень ai/monsters (control_*, state_manager, squad, memory, abilities) - механизм монстра; виды - в подкаталогах
MECH_DIR_FILES = ['ai/monsters', 'mp/diag',
                  # net1224: схема сетевых сообщений mp (как entities/xrMessages.h) - граница, не домен
                  'mp/protocol']
# net1224: схема серверных сущностей A-Life (CSE_*: данные объекта, пакеты спавна/обновления) и механизм приведения
# типов (smart_cast) - граница данных, как clsid_game.h/xrMessages.h; база окон диалогов - каркас UI держателя
# Только заголовки (их замыкание по включениям - одни определения: alife_space, xrServer_Space, ShapeData, PHNetState,
# inventory_space, InfoPortionDefs, character_info_defs, xrEProps…); .cpp сущностей (Lua-экспорт, загрузка профилей)
# - домен.
MECH_FILES |= {'entities/' + f for f in os.listdir(os.path.join(GAME, 'entities'))
               if (f.startswith('xrServer_Objects') or f.startswith('smart_cast')) and f.endswith('.h')}
MECH_FILES |= {'entities/' + f for f in (
    'InfoPortionDefs.h', 'ItemListTypes.h', 'PHNetState.h', 'PHSynchronize.h', 'PropertiesListTypes.h', 'ShapeData.h',
    'alife_movement_manager_holder.h', 'alife_space.h', 'character_info_defs.h', 'gametype_chooser.h',
    'inventory_space.h', 'script_value_container.h', 'xrEProps.h', 'xrServer_Object_Base.h', 'xrServer_Space.h')}
MECH_FILES |= {'alife/alife_smart_terrain_task.h', 'alife/alife_smart_terrain_task_inline.h'}
# net1224: бывшая библиотека xrServerEntities (entities/) - не домен целиком: фабрика объектов (object_factory*,
# object_item*), типы ограничений и звуков ИИ, коды режима, макросы Lua-экспорта сущностей, «мозги» A-Life
# (alife_*_brain - планировщики симуляции) - механизмы; их включения - только определения и ядро
MECH_FILES |= {'entities/' + f for f in os.listdir(os.path.join(GAME, 'entities'))
               if f.startswith(('object_factory', 'object_item', 'alife_human_brain', 'alife_monster_brain'))
               and f.endswith('.h')}
MECH_FILES |= {'entities/' + f for f in ('restriction_space.h', 'ai_sounds.h', 'game_base_space.h',
                                         'xrServer_script_macroses.h', 'script_value_container_impl.h', 'script_value.h')}
MECH_FILES |= {'ui/UIDialogHolder.h', 'mp/core/ids.h', 'mp/core/role.h',  # ids/role - идентификаторы и роль процесса
               # net1224: определения заданий (типы реестра), строки имени игрока - данные/утилиты без домена
               'gameplay/tasks/GameTaskDefs.h', 'ui/multiplayer/player_name_modifyer.h',
               'ui/multiplayer/player_name_modifyer.cpp'}
# объекты физики: оболочка, разрушаемость, скелет - механизмы; конкретные объекты (PhysicObject, Breakable...) - домен
MECH_FILES |= {'objects/physics/' + f for f in (
    'PhysicsShellHolder.h', 'PhysicsShellHolder.cpp', 'PHDestroyable.h', 'PHDestroyable.cpp', 'PHDestroyableNotificate.h',
    'PHDestroyableNotificate.cpp', 'PHSkeleton.h', 'PHSkeleton.cpp', 'PHCollisionDamageReceiver.h',
    'PHCollisionDamageReceiver.cpp', 'animation_script_callback.h', 'animation_script_callback.cpp')}
# Клей домена: Lua-экспорт игровых объектов и окон, скриптовые/консольные команды уровня, C-API SDK, GamePersistent
# (меню, заставки, погода игры) - знают всё по роли; с блюпринтами уйдут или сожмутся (план §5 G6–G7). Считать их
# механизмами - значит мерить не то: шов там неустранимый по определению.
DOMAIN_DIRS = ['script/game_object', 'script/ui']
FILE_OVERRIDE = {'script/game_object/script_game_object_core.cpp': 'MECH',  # net1246: ядро обёртки (ctor, имя)
                 # net1247 (G1b.13): тела контейнера реестров A-Life (load/save/деструкторы доменных типов) - домен;
                 # симулятор создаёт/удаляет его через alife_registry_factory.h
                 'alife/alife_registry_container.cpp': 'DOMAIN',
                 # net1248 (G1b.14): профиль персонажа (данные из xml: имя, сообщество, ранг, репутация, визуал, голос,
                 # боевые параметры сталкера) - схема данных НПС, как CSE_*; его читают ИИ, баллистика, схема торговца
                 'entities/specific_character.cpp': 'MECH', 'entities/specific_character.h': 'MECH',
                 'entities/character_info.cpp': 'MECH', 'entities/character_info.h': 'MECH',
                 'entities/shared_data.h': 'MECH', 'entities/xml_str_id_loader.h': 'MECH',
                 'gameplay/relations/character_community.cpp': 'MECH', 'gameplay/relations/character_community.h': 'MECH',
                 'gameplay/relations/character_rank.cpp': 'MECH', 'gameplay/relations/character_rank.h': 'MECH',
                 'gameplay/relations/character_reputation.cpp': 'MECH', 'gameplay/relations/character_reputation.h': 'MECH',
                 'script/game_object/script_game_object.h': 'MECH', 'script/game_object/script_game_object_impl.h': 'MECH', # тип Lua-обёртки - механизм, его экспорт - домен
                 'level/level_script.cpp': 'DOMAIN', 'level/GamePersistent.cpp': 'DOMAIN', 'level/GamePersistent.h': 'DOMAIN',
                 'console/console_commands.cpp': 'DOMAIN', 'console/console_commands_net.cpp': 'DOMAIN',
                 'xrGame.cpp': 'DOMAIN', 'xrGame.h': 'DOMAIN',
                 'level/level_game.cpp': 'DOMAIN',
                 'ui/game/UIGameCustom_windows.cpp': 'DOMAIN',
                 'script/entities/binder_player.cpp': 'DOMAIN',  # net1213: контекст игрока для Lua-биндера
                 'inventory/InventoryOwner_trade.cpp': 'DOMAIN',  # net1214: разговор/торговля/ПДА владельца инвентаря
                 'inventory/eatable_item_net.cpp': 'DOMAIN',  # net1215: эффект предмета удалённому игроку (net313)
                 'inventory/inventory_ui.cpp': 'DOMAIN',  # net1218: окно актёра и раскладка пояса для инвентаря
                 'objects/base/entity_relations.cpp': 'DOMAIN',  # net1220: отношения по атаке/убийству
                 'objects/base/world_sound_net.cpp': 'DOMAIN',  # net1222: звук мира по сети (net197)
                 # net1224: перепись mp (считает метки карты, ПДА - доменные объекты) - клей диагностики, как консоль;
                 # контроль актёра контролёром - способность вида (ai/monsters/controller); отладка сталкера (подмена
                 # актёра); инфопоршни владельца - знания персонажа (gameplay)
                 'mp/diag/census.cpp': 'DOMAIN', 'ai/monsters/controlled_actor.h': 'DOMAIN',
                 'ai/monsters/controlled_actor.cpp': 'DOMAIN',
                 'ai/stalker/ai_stalker_debug.cpp': 'DOMAIN', 'inventory/inventory_owner_info.cpp': 'DOMAIN',
                 'entities/script_value_inline.h': 'MECH',
                 # net1222: данные без доменных зависимостей - отдача камеры, точка выстрела, патрон (баллистика),
                 # таблица видов существ (species → сообщество; её читают база существ и A-Life)
                 'items/weapons/CameraRecoil.h': 'MECH', 'items/weapons/firedeps.h': 'MECH', 'items/weapons/Cartridge.h': 'MECH',
                 'gameplay/relations/monster_community.h': 'MECH', 'gameplay/relations/monster_community.cpp': 'MECH',
                 # net1215: список доменных реестров A-Life (инфопоршни, отношения, новости, задания, карта, ПДА) - корень
                 # композиции сохранения; контейнер реестров (механизм) включает только его
                 'alife/alife_registry_container_composition.h': 'DOMAIN',
                 # net1216: туман войны карты ПДА - окно UI (CUICustomMap), лежит в level/ исторически
                 'level/LevelFogOfWar.cpp': 'DOMAIN', 'level/LevelFogOfWar.h': 'DOMAIN',
                 # net1217: рестриктор пространства - механизм ИИ (ai/restrictions его читают, зоны от него наследуют);
                 # его .cpp (отладочная раскраска по видам зон) - домен
                 'zones/space_restrictor.h': 'MECH', 'zones/space_restrictor_inline.h': 'MECH',
                 # net1217: экономика сталкера в A-Life (закупка/продажа, выбор еды/аптечек/детектора/оружия, торговые
                 # параметры) - доменные правила поверх механизма НПС (как InventoryOwner_trade.cpp)
                 'ai/stalker/ai_stalker_alife.cpp': 'DOMAIN',
                 # net1218: выбор группового действия (dwfChooseAction - шансы отряда), векторы анимаций (CAniVector),
                 # защита костей от попадания (SBoneProtections) - зависят только от механизмов, их зовут сталкер и монстры
                 'ai/ai_monsters_misc.h': 'MECH', 'ai/ai_monsters_misc.cpp': 'MECH', 'ai/ai_monsters_anims.h': 'MECH',
                 'items/outfit/BoneProtections.h': 'MECH', 'items/outfit/BoneProtections.cpp': 'MECH',
                 # net1213: контракт движения/ввода/сетевой интерполяции игрока (mcFwd…, net_input, InterpData) - без
                 # доменных зависимостей, его читают худ и эффекторы - механизм «игрок», как objects/base/player.h
                 'actor/actor_defs.h': 'MECH',
                 # net1246: флаги игрока (enum AF_*) - их держит механизм «игрок» (psActorFlags в player.cpp)
                 'actor/Actor_Flags.h': 'MECH'}  # net1213: окна игрового UI (держатель - механизм)  # net1212: корень композиции домена уровня (тела level_game.h)  # 'путь': 'MECH'|'DOMAIN'
# net1242 (G1b.3): схема серверных объектов A-Life (CSE_*: тела, пакеты, базовый Lua-экспорт схемы), фабрика
# объектов (кроме регистратора классов object_factory_register и спаунера SDK object_factory_spawner - домен), мозги
# A-Life (alife_human_brain, alife_monster_brain), свойства редактора (xrEProps, script_properties_list_helper,
# gametype_chooser), Lua-обёртки базовых типов (вектор, матрица, цвет, флаги, пакет, reader, ini, токены) - данные
# границы и механизмы, их тела механизм зовёт напрямую (tools/deps/gameplay_link.py: 224 -> 187)
_ENT_CORE = ('xrServer_Objects.cpp', 'xrServer_Objects_ALife.cpp', 'xrServer_Objects_ALife_Items.cpp',
             'xrServer_Objects_ALife_Monsters.cpp', 'xrServer_Objects_Abstract.cpp', 'xrServer_Object_Base.cpp',
             'xrServer_Objects_Alife_Smartcovers.cpp', 'xrServer_Factory.cpp', 'xrServer_Objects_script.cpp',
             'xrServer_Objects_ALife_script.cpp', 'xrServer_Objects_Alife_Smartcovers_script.cpp', 'alife_space.cpp',
             'script_fvector_script.cpp', 'script_fmatrix_script.cpp', 'script_fcolor_script.cpp',
             'script_flags_script.cpp', 'script_net_packet_script.cpp', 'script_reader_script.cpp',
             'object_item_script.cpp',
             'xrServer_Objects_script2.cpp')  # net1257: Lua схемы CSE_PHSkeleton/CSE_AbstractVisual - база MECH-наследников
_ENT_PREF = ('object_factory', 'script_ini_file', 'script_token_list', 'script_rtoken_list', 'gametype_chooser',
             'script_properties_list_helper', 'alife_human_brain', 'alife_monster_brain', 'xrEProps',
             'script_value_wrapper')
_ENT_KEEP = ('object_factory_register.cpp', 'object_factory_spawner.cpp', 'object_factory_spawner.h')
_ENT = os.path.join(GAME, 'entities')
for _f in (os.listdir(_ENT) if os.path.isdir(_ENT) else []):
    if '.bak' not in _f and _f.endswith(('.cpp', '.h')) and (
            _f in _ENT_CORE or (_f.startswith(_ENT_PREF) and _f not in _ENT_KEEP)):
        FILE_OVERRIDE.setdefault('entities/' + _f, 'MECH')
SKIP_INC = {'stdafx.h', 'pch_script.h', 'pch.h'}


def rel(p):
    return os.path.relpath(p, GAME).replace('\\', '/')


def side(r):
    if r in FILE_OVERRIDE:
        return FILE_OVERRIDE[r]
    for d in DOMAIN_DIRS:
        if r.startswith(d + '/'):
            return 'DOMAIN'
    if r in MECH_FILES:
        return 'MECH'
    if os.path.dirname(r) in MECH_DIR_FILES:
        return 'MECH'
    for d in MECH:
        if r == d or r.startswith(d + '/'):
            return 'MECH'
    return 'DOMAIN'


def load():
    files = {}
    for dp, dn, fn in os.walk(GAME):
        dn[:] = [d for d in dn if not d.startswith('_to_delete')]
        for f in fn:
            if f.endswith(('.cpp', '.h', '.hpp')) and '.bak' not in f:
                p = os.path.join(dp, f)
                with open(p, encoding='utf-8', errors='replace') as fh:
                    files[rel(p)] = fh.read()
    return files


# net1224: разрешённые структурные швы - механизм держит доменный тип по построению, развязка - работа компонентов
# (game_plan.md G4/G5), не правка включений. Считаются отдельно (раздел отчёта), в baseline не входят.
ALLOWED = {
    # профиль НПС (CCharacterInfo: сообщество, ранг, репутация, голос, параметры из XML) - член CInventoryOwner;
    # компонент «профиль» - G4
    ('inventory/InventoryOwner.h', 'entities/character_info.h'),
    ('inventory/InventoryOwner.cpp', 'entities/character_info.h'),
    ('ai/stalker/ai_stalker.cpp', 'entities/character_info.h'),
    ('ai/stalker/ai_stalker_misc.cpp', 'entities/character_info.h'),
    ('items/weapons/ballistics/Level_bullet_manager_firetrace.cpp', 'entities/character_info.h'),
    ('alife/objects/alife_trader_abstract.cpp', 'entities/specific_character.h'),
    # net1242: схема торговца CSE_ALifeTraderAbstract хранит профиль - тот же шов «профиль» (G4)
    ('entities/xrServer_Objects_ALife.cpp', 'entities/character_info.h'),
    ('entities/xrServer_Objects_ALife_Monsters.cpp', 'entities/character_info.h'),
    ('entities/xrServer_Objects_ALife_Monsters.cpp', 'entities/specific_character.h'),
    ('entities/xrServer_Objects_Alife_Smartcovers.cpp', 'entities/character_info.h'),
    # CAI_Stalker наследует менеджер диалогов НПС - компонент «разговор» - G4
    # net1250: шов ai_stalker.h -> AI_PhraseDialogManager.h снят (разговор - компонент, ai/stalker/stalker_talk.h)
    # список доменных реестров сохранения A-Life - корень композиции (net1215)
    ('alife/alife_registry_container.h', 'alife/alife_registry_container_composition.h'),
}


def seams(files):
    """{(from_file, to_file): n} - включения MECH -> DOMAIN (без комментариев)."""
    inc_re = re.compile(r'^\s*#include\s*"([^"]+)"', re.M)
    lower = {r.lower(): r for r in files}
    out = collections.Counter()
    for r, t in files.items():
        if side(r) != 'MECH':
            continue
        t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
        t = re.sub(r'//[^\n]*', '', t)
        base = os.path.dirname(r)
        for i in inc_re.findall(t):
            if os.path.basename(i).lower() in SKIP_INC:
                continue
            # net1224: + каталог entities/ - он в include-путях проекта (vcxproj), голые имена оттуда раньше не
            # разрешались и швы через них были не видны
            for c in (os.path.normpath(os.path.join(base, i)).replace('\\', '/'), i, i.replace('Game/xrGame/', ''), 'entities/' + i):
                c = lower.get(c.lower())
                if c:
                    if side(c) == 'DOMAIN' and (r, c) not in ALLOWED:
                        out[(r, c)] += 1
                    break
    return out


def main_check():
    return main(['--check'])


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    files = load()
    s = seams(files)
    keys = {f'{a} -> {b}' for a, b in s}
    if '--write-baseline' in argv:
        with open(BASELINE, 'w', encoding='utf-8') as fh:
            json.dump(sorted(keys), fh, indent=1, ensure_ascii=False)
        print(f'[game] baseline written: {len(keys)} seams -> {BASELINE}')
        return 0
    if '--check' in argv:
        base = set()
        if os.path.exists(BASELINE):
            with open(BASELINE, encoding='utf-8') as fh:
                base = set(json.load(fh))
        new = sorted(keys - base)
        fixed = sorted(base - keys)
        if fixed:
            print(f'[game] {len(fixed)} baseline seam(s) no longer present - run game_layers.py --write-baseline to lock the gain')
        if new:
            print(f'[game] ERROR: {len(new)} NEW mechanism -> domain include(s) in xrGame (game_plan.md rule 2):')
            for k in new:
                print('   ', k)
            print('[game] fix the include (interface/event), or re-mark the file in tools/deps/game_layers.py MECH/FILE_OVERRIDE.')
            return 1
        print(f'[game] OK: no new mechanism -> domain includes in xrGame ({len(keys)} known, baselined)')
        return 0
    # отчёт
    mech_lines = sum(t.count('\n') for r, t in files.items() if side(r) == 'MECH')
    dom_lines = sum(t.count('\n') for r, t in files.items() if side(r) == 'DOMAIN')
    by_dir = collections.Counter()
    by_target = collections.Counter()
    by_from = collections.Counter()
    for (a, b), n in s.items():
        by_dir[(os.path.dirname(a) or '.', os.path.dirname(b) or '.')] += 1
        by_target[b] += 1
        by_from[a] += 1
    o = [f'# Швы механизм -> домен внутри xrGame\n',
         f'MECH {mech_lines:,} строк, DOMAIN {dom_lines:,} строк; швов (пар файл->файл): {len(s)}; файлов-механизмов со швами: {len(by_from)}; доменных целей: {len(by_target)}.\n',
         '## Куда чаще всего включают (цели в домене)\n', '| Доменный файл | Включений из механизмов |', '|---|---|']
    for b, n in by_target.most_common(40):
        o.append(f'| `{b}` | {n} |')
    o += ['', '## Пары каталогов\n', '| Из (механизм) | В (домен) | Швов |', '|---|---|---|']
    for (a, b), n in by_dir.most_common(60):
        o.append(f'| `{a}` | `{b}` | {n} |')
    o += ['', '## Файлы-механизмы по числу швов\n', '| Файл | Швов | Цели |', '|---|---|---|']
    for a, n in by_from.most_common(80):
        tg = sorted(b for (x, b) in s if x == a)
        o.append(f'| `{a}` | {n} | {", ".join("`" + t + "`" for t in tg[:5])}{" …" if len(tg) > 5 else ""} |')
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(o) + '\n')
    print(f'MECH {mech_lines} DOMAIN {dom_lines} seams {len(s)} from {len(by_from)} files to {len(by_target)} targets -> {OUT}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
