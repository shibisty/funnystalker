#!/usr/bin/env python3
"""Сборка res/.luacheckrc (R0, doc/refactor_mp.md §5.9).

luacheck должен знать глобальные имена, которые скрипту даёт не Lua, а движок
и остальные скрипты игры:
  * экспорт движка - из lua_help.script каждой игры (классы "C++ class X",
    функции и пространства имён из "namespace {") плюс то, чего в стоковом
    lua_help нет (добавлено OpenXRay и нами) - список EXTRA ниже;
  * модули - имена всех *.script игры: файл X.script виден остальным как
    глобальная таблица X.

Стоковых скриптов в репозитории нет, поэтому список собирается на машине с
играми и .luacheckrc коммитится готовым; в CI генератор не нужен.

    python tools/lua/gen_luacheckrc.py "C:/games/stalker/Call of Pripyat" \
        "C:/games/stalker/Clear Sky" "C:/games/stalker/Shadow of Chernobyl"
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "res", ".luacheckrc")

# Экспорт движка, которого нет в стоковом lua_help.script. Пополняется, когда
# luacheck ругается на настоящее имя движка (а не на опечатку в скрипте).
EXTRA = [
    # OpenXRay
    "IsGameTypeSingle", "IsDynamicMusic", "IsImportantSave", "get_console", "dik_to_bind",
    "bind_to_dik", "key_bindings", "DIK_keys", "ui_events", "GAME_TYPE", "xrRender",
    "editor", "ai", "device", "app_ready", "command_line", "prefetch", "log", "error_log",
    "flush", "script_server_object_version", "verify_if_thread_is_running", "user_name",
    "time_global", "time_global_async", "bit_and", "bit_or", "bit_xor", "bit_not",
    "vector", "matrix", "Frect", "Fbox", "Fvector", "Fmatrix", "CUIScriptWnd",
    "has_alife_info", "cast_planner", "alife", "game_graph", "class_registrator",
    "ClearSkyMode", "ShadowOfChernobylMode", "utils", "marshal", "lfs", "jit", "bit",
    # OpenXRay: опции рендера и интерфейса
    "renderer_allow_override", "is_enough_address_space_available", "GetUIStyleManager",
    # luabind: class "имя" (База) и вызов конструктора базы
    "class", "super",
]


def lua_help_names(path):
    names = set()
    depth = 0
    in_ns = False
    for raw in open(path, encoding="cp1251", errors="replace"):
        line = raw.rstrip("\r\n")
        m = re.match(r"^C\+\+ class (\w+)", line)
        if m:
            names.add(m.group(1))
            continue
        if re.match(r"^namespace\s*\{", line):
            in_ns, depth = True, 1
            continue
        if not in_ns:
            continue
        s = line.strip()
        if depth == 1:
            m = re.match(r"function (\w+)\(", s)
            if m:
                names.add(m.group(1))
            m = re.match(r"namespace (\w+)\s*\{", s)
            if m:
                names.add(m.group(1))
        depth += s.count("{") - s.count("}")
        if depth <= 0:
            in_ns = False
    return names


def script_classes(folder):
    """Имена luabind-классов: class "X" (Base) создаёт глобальное X, а методы
    function X:m() его дописывают - для luacheck это запись в глобальное."""
    names = set()
    if not os.path.isdir(folder):
        return names
    for f in os.listdir(folder):
        if f.lower().endswith(".script"):
            text = open(os.path.join(folder, f), encoding="cp1251", errors="replace").read()
            names |= set(re.findall(r'^\s*class\s*"(\w+)"', text, re.M))
    return names


def script_modules(folder):
    return {f[:-7] for f in os.listdir(folder) if f.lower().endswith(".script")} if os.path.isdir(folder) else set()


def main(games):
    engine, modules, classes = set(EXTRA), set(), set()
    for game in games:
        scripts = os.path.join(game, "gamedata", "scripts")
        help_file = os.path.join(scripts, "lua_help.script")
        if os.path.exists(help_file):
            engine |= lua_help_names(help_file)
        modules |= script_modules(scripts)
        classes |= script_classes(scripts)
    for dp, _, _ in os.walk(os.path.join(ROOT, "res")):
        if dp.replace("\\", "/").endswith("gamedata/scripts"):
            modules |= script_modules(dp)
            classes |= script_classes(dp)
    if not engine - set(EXTRA):
        sys.exit("lua_help.script не найден - передайте папки игр")

    def block(items):
        return "\n".join('    "%s",' % n for n in sorted(items))

    text = '''-- СГЕНЕРИРОВАНО tools/lua/gen_luacheckrc.py - руками не править.
-- luacheck для скриптов res/ (R0, doc/refactor_mp.md §5.9): ловит обращения к
-- необъявленным глобальным (опечатки в именах, забытые local) до запуска игры.
std = "luajit"
include_files = {{ "**/*.script" }}
max_line_length = false
-- Каждый *.script - свой модуль: функции верхнего уровня - его поля.
allow_defined_top = true
-- Пока только ошибки: синтаксис, запись и чтение необъявленных имён. Стиль
-- (неиспользуемые, затенение, пробелы) стоковые скрипты нарушают сплошь.
only = {{ "011", "112", "113" }}

-- Экспорт движка (lua_help.script трёх игр + EXTRA): {nengine}
-- Модули скриптов игр и res/: {nmodules}
read_globals = {{
{engine}
{modules}
}}

-- luabind-классы скриптов (class "X"): их методы пишут в глобальное X: {nclasses}
globals = {{
{classes}
}}
'''.format(nengine=len(engine), nmodules=len(modules), nclasses=len(classes), engine=block(engine),
           modules=block(modules - engine - classes), classes=block(classes - engine))
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("wrote %s: %d engine names, %d modules" % (os.path.relpath(OUT, ROOT), len(engine), len(modules)))


if __name__ == "__main__":
    main(sys.argv[1:])
