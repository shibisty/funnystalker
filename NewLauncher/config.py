# -*- coding: utf-8 -*-
"""
config.py
Настройки лаунчера и построение командной строки xrEngine.exe (OpenXRay).

Как движок находит игру (src/Core/xrCore/LocatorAPI.cpp):
 - fsgame.ltx ищется в РАБОЧЕЙ папке процесса, поэтому запускаем с
   cwd = папка игры и без -fsltx (x_ray.cpp читает путь -fsltx через
   sscanf "%[^ ]", путь с пробелами там ломается).
 - часть серии: -cop / -cs / -shoc.
 - "-start server(<сейв>/single/alife/load) client(localhost)" выполняется
   как консольная команда (x_ray.cpp), это загрузка сохранения.
 - оконный режим — консольная переменная rs_fullscreen в user.ltx
   ($app_data_root$), флага командной строки для него нет.
"""

import glob
import json
import os
import re
import sys

APP_DIR = os.path.dirname(os.path.abspath(sys.argv[0]))
CONFIG_PATH = os.path.join(APP_DIR, "launcher_config.json")

GAME_MODES = ("cop", "cs", "shoc")
SAVE_EXT = {"cop": (".scop",), "cs": (".sav",), "shoc": (".sav",)}

_STALKER_ROOT = r"C:\games\stalker"


def _default_engine() -> str:
    repo_bin = os.path.normpath(os.path.join(APP_DIR, "..", "bin", "x64"))
    for cfg in ("Release", "Mixed"):
        p = os.path.join(repo_bin, cfg, "xrEngine.exe")
        if os.path.exists(p):
            return p
    return os.path.join(repo_bin, "Release", "xrEngine.exe")


DEFAULT_CONFIG = {
    "language": "ru",             # язык интерфейса лаунчера: ru | ua | eng
    "game_mode": "cop",           # cop | cs | shoc
    "engine_path": _default_engine(),
    "game_dirs": {
        "cop": os.path.join(_STALKER_ROOT, "Call of Pripyat"),
        "cs": os.path.join(_STALKER_ROOT, "Clear Sky"),
        "shoc": os.path.join(_STALKER_ROOT, "Shadow of Chernobyl"),
    },
    "window_mode": "keep",        # keep | windowed | fullscreen  (-> user.ltx)
    "extra_args": "-nosplash",
    "close_on_start": True,

    "window_width": None,
    "window_height": None,
    "zoom_factor": 1.0,
}

SUPPORTED_UI_LANGUAGES = ("ru", "ua", "eng")


def load_config() -> dict:
    cfg = json.loads(json.dumps(DEFAULT_CONFIG))
    if os.path.exists(CONFIG_PATH):
        try:
            with open(CONFIG_PATH, "r", encoding="utf-8") as f:
                data = json.load(f)
            if isinstance(data, dict):
                dirs = data.pop("game_dirs", None)
                cfg.update({k: v for k, v in data.items() if k in DEFAULT_CONFIG})
                if isinstance(dirs, dict):
                    cfg["game_dirs"].update(dirs)
        except Exception:
            pass
    if cfg.get("game_mode") not in GAME_MODES:
        cfg["game_mode"] = "cop"
    if cfg.get("language") not in SUPPORTED_UI_LANGUAGES:
        cfg["language"] = "ru"
    return cfg


def save_config(cfg: dict) -> bool:
    try:
        with open(CONFIG_PATH, "w", encoding="utf-8") as f:
            json.dump(cfg, f, indent=4, ensure_ascii=False)
        return True
    except Exception:
        return False


def game_dir(cfg: dict) -> str:
    return cfg.get("game_dirs", {}).get(cfg.get("game_mode", "cop"), "")


# ------------------------------------------------------------ fsgame.ltx
_FS_LINE = re.compile(r"^\s*(\$[\w]+\$)\s*=\s*(.*)$")


def _fs_paths(gdir: str) -> dict:
    """Разбирает fsgame.ltx: {$alias$: абсолютный путь}. Только то, что нужно лаунчеру."""
    result = {"$fs_root$": gdir}
    path = os.path.join(gdir, "fsgame.ltx")
    try:
        with open(path, "r", encoding="cp1251", errors="replace") as f:
            lines = f.readlines()
    except OSError:
        return result
    for line in lines:
        line = line.split(";", 1)[0]
        m = _FS_LINE.match(line)
        if not m:
            continue
        alias, rest = m.group(1), [p.strip() for p in m.group(2).split("|")]
        if len(rest) < 3:
            continue
        base = rest[2]
        sub = rest[3] if len(rest) > 3 else ""
        if base in result:
            base = result[base]
        elif not os.path.isabs(base):
            continue
        result[alias] = os.path.normpath(os.path.join(base, sub)) if sub else base
    return result


def app_data_dir(gdir: str) -> str:
    return _fs_paths(gdir).get("$app_data_root$", gdir)


def saves_dir(gdir: str) -> str:
    p = _fs_paths(gdir)
    return p.get("$game_saves$", os.path.join(p.get("$app_data_root$", gdir), "savedgames"))


def last_save(cfg: dict):
    """(имя без расширения, mtime) самого свежего сохранения или None."""
    gdir = game_dir(cfg)
    if not gdir:
        return None
    sdir = saves_dir(gdir)
    files = []
    for ext in SAVE_EXT.get(cfg.get("game_mode", "cop"), (".scop",)):
        files += glob.glob(os.path.join(glob.escape(sdir), "*" + ext))
    if not files:
        return None
    newest = max(files, key=os.path.getmtime)
    return os.path.splitext(os.path.basename(newest))[0], os.path.getmtime(newest)


# ------------------------------------------------------------- user.ltx
def apply_window_mode(cfg: dict) -> None:
    """Пишет rs_fullscreen on/off в user.ltx игры. "keep" — не трогаем."""
    mode = cfg.get("window_mode", "keep")
    if mode not in ("windowed", "fullscreen"):
        return
    want = "rs_fullscreen " + ("off" if mode == "windowed" else "on")
    path = os.path.join(app_data_dir(game_dir(cfg)), "user.ltx")
    if not os.path.exists(path):
        return
    with open(path, "r", encoding="cp1251", errors="surrogateescape") as f:
        lines = f.read().splitlines()
    out, found, changed = [], False, False
    for line in lines:
        if line.strip().startswith("rs_fullscreen"):
            found = True
            if line.strip() != want:
                line, changed = want, True
        out.append(line)
    if not found:
        out.append(want)
        changed = True
    if changed:
        with open(path, "w", encoding="cp1251", errors="surrogateescape", newline="\r\n") as f:
            f.write("\n".join(out) + "\n")


# --------------------------------------------------------- command line
def build_launch_args(cfg: dict, load_save: str = None) -> list:
    """Аргументы xrEngine.exe. load_save — имя сохранения для "Продолжить"."""
    args = ["-" + cfg.get("game_mode", "cop")]
    extra = (cfg.get("extra_args") or "").split()
    args += extra
    if load_save:
        # -start последним: движок исполняет всё после "-start " как консольную команду
        args.append(f"-start server({load_save}/single/alife/load) client(localhost)")
    return args


def resource_path(relative_path: str) -> str:
    """Путь к ресурсу и из исходников, и из собранного PyInstaller-EXE."""
    if hasattr(sys, "_MEIPASS"):
        base_path = sys._MEIPASS
    else:
        base_path = os.path.dirname(os.path.abspath(__file__))
    return os.path.join(base_path, relative_path)
