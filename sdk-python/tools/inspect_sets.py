"""Что происходит в каждом из трёх наборов ресурсов.

Версий у нас три — Тень Чернобыля, Чистое небо, Зов Припяти, — и у каждой свой
`_appdata_`: свой user.ltx, свой лог, свои настройки. Разбираясь с очередной
жалобой, легко смотреть не в тот набор и делать выводы по чужим данным. Этот
скрипт отвечает на первый вопрос любого разбора: где вообще запускали в
последний раз и что там сейчас.

    python tools/inspect_sets.py                # все наборы
    python tools/inspect_sets.py --lean         # только строки наклона из лога
    python tools/inspect_sets.py --tail 40      # больше строк ~ sdk

Ничего не меняет: только читает.
"""

from __future__ import annotations

import argparse
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(r"C:\games\stalker")
SETS = ("Shadow of Chernobyl", "Clear Sky", "Call of Pripyat")

# Привязки, по которым видно, какая раскладка стоит. Пустая клавиша в раскладке
# SDK — это норма: так сняты «счёт» и выглядывание из-за угла.
WATCHED = ("use", "active_jobs", "map", "crouch", "accel", "sprint_toggle",
           "scores", "llookout", "rlookout")

# Переменные, которые чаще всего объясняют «странное поведение».
FLAGS = ("g_god", "g_unlimitedammo", "r3_msaa", "renderer", "rs_fullscreen")


def when(path: Path) -> str:
    try:
        return datetime.fromtimestamp(path.stat().st_mtime).strftime("%m-%d %H:%M")
    except OSError:
        return "—"


def read_lines(path: Path) -> list[str]:
    try:
        return path.read_text(encoding="cp1251", errors="replace").splitlines()
    except OSError:
        return []


def report(root: Path, tail: int, only_lean: bool) -> None:
    appdata = root / "_appdata_"
    user = appdata / "user.ltx"
    logs = appdata / "logs"

    print(f"\n=== {root.name} ===")
    if not root.is_dir():
        print("  набора нет на диске")
        return

    print(f"  user.ltx      {when(user)}")

    log = max(logs.glob("*.log"), key=lambda p: p.stat().st_mtime, default=None) \
        if logs.is_dir() else None
    print(f"  лог           {when(log) if log else '—'}"
          f"{'  ' + log.name if log else ''}")

    lines = read_lines(user)
    binds = {}
    flags = {}
    for line in lines:
        parts = line.split()
        if len(parts) >= 3 and parts[0] == "bind":
            binds.setdefault(parts[1], parts[2])
        elif len(parts) >= 2 and parts[0] in FLAGS:
            flags[parts[0]] = parts[1]

    print("  привязки:     " + ", ".join(
        f"{a}={binds.get(a) or 'снята'}" for a in WATCHED))
    if flags:
        print("  переменные:   " + ", ".join(f"{k}={v}" for k, v in sorted(flags.items())))

    sdk_ini = root / "sdk.ini"
    if sdk_ini.exists():
        mode = next((l.split("=", 1)[1].strip() for l in read_lines(sdk_ini)
                     if l.strip().startswith("mode")), "?")
        print(f"  sdk.ini mode  {mode}")

    if log is None:
        return

    marks = [l for l in read_lines(log) if l.startswith("~ sdk") and "imgui" not in l]
    if only_lean:
        marks = [l for l in marks if "lean" in l]
    if marks:
        print(f"  последние строки движка ({len(marks)} всего):")
        for line in marks[-tail:]:
            print("    " + line)
    else:
        print("  строк ~ sdk в логе нет")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(ROOT), help="где лежат наборы ресурсов")
    parser.add_argument("--tail", type=int, default=15, help="сколько строк ~ sdk показать")
    parser.add_argument("--lean", action="store_true", help="только строки автонаклона")
    args = parser.parse_args()

    root = Path(args.root)
    for name in SETS:
        report(root / name, args.tail, args.lean)

    print("\nСвежее всего тот набор, у которого позже лог — в нём и запускали.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
