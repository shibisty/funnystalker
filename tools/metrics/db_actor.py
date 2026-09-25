#!/usr/bin/env python3
"""Метрика шага 17.6: сколько раз скрипты читают db.actor (doc/refactor_mp.md §5.10).

В модели 17a db.actor - это "действующий игрок" (контекст net172), а в коде
мира (схемы НПС, смарты, аномалии) такого игрока нет. 17.6 уменьшает число
db.actor в модулях мира; метрика показывает, сколько осталось, и не даёт
расти (ворота tools/ci/gates.py по файлам res/).

    python tools/metrics/db_actor.py                       # только res/
    python tools/metrics/db_actor.py "C:/games/stalker/Call of Pripyat"   # + стоковые скрипты игры

Комментарии (--) не считаются. Модуль игрока - интерфейс, диалоги, задания,
ПДА (PLAYER_MODULES); остальное - мир.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PATTERN = re.compile(r"\bdb\.actor\b")
PLAYER_MODULES = re.compile(r"^(ui_|dialogs|pda|task|inventory_upgrades|xr_meet|travel_manager|dialog_manager)")


def count_file(path):
    n = 0
    for line in open(path, encoding="cp1251", errors="replace"):
        code = line.split("--", 1)[0]
        n += len(PATTERN.findall(code))
    return n


def scan(folder, rel_to=None):
    result = {}
    for dp, _, files in os.walk(folder):
        for f in files:
            if f.lower().endswith(".script"):
                p = os.path.join(dp, f)
                n = count_file(p)
                if n:
                    result[os.path.relpath(p, rel_to or folder).replace("\\", "/")] = n
    return result


def repo_counts():
    return scan(os.path.join(ROOT, "res"), ROOT)


def is_player_module(path):
    return bool(PLAYER_MODULES.match(os.path.basename(path)))


def main(games):
    sets = [("res", repo_counts())] + [(g, scan(os.path.join(g, "gamedata", "scripts"))) for g in games]
    for name, counts in sets:
        world = {k: v for k, v in counts.items() if not is_player_module(k)}
        player = {k: v for k, v in counts.items() if is_player_module(k)}
        print("== %s: db.actor world=%d (%d files) player=%d (%d files)" % (
            name, sum(world.values()), len(world), sum(player.values()), len(player)))
        for k, v in sorted(world.items(), key=lambda kv: -kv[1])[:25]:
            print("  %5d  %s" % (v, k))


if __name__ == "__main__":
    main(sys.argv[1:])
