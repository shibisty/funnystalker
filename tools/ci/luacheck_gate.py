#!/usr/bin/env python3
"""luacheck по скриптам res/ с базовой линией (R0, doc/refactor_mp.md §5.9).

Стоковые скрипты ТЧ/ЧН/ЗП, лежащие в res/ как правки, уже содержат
обращения к необъявленным глобальным (GSC писал `result, section = ...` без
local). Чинить их все разом - не задача R0, поэтому проверка сравнивает с
базовой линией: новое предупреждение в файле (или больше одинаковых, чем было)
- ошибка; исчезнувшее - подсказка обновить линию.

    python tools/ci/luacheck_gate.py            # проверить
    python tools/ci/luacheck_gate.py --update   # переписать базовую линию

Номера строк в линию не входят: правка выше по файлу не должна ломать проверку.
"""
import collections
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RES = os.path.join(ROOT, "res")
BASELINE = os.path.join(ROOT, "tools", "ci", "baseline", "luacheck.txt")
LINE = re.compile(r"^\s*(?P<file>[^:]+):\d+:\d+: \((?P<code>[WE]\d+)\) (?P<msg>.*)$")


def run_luacheck():
    exe = shutil.which("luacheck")
    if not exe:
        sys.exit("luacheck не найден (Windows: luacheck.exe из github.com/lunarmodules/luacheck/releases в PATH)")
    targets = [p for p in ("gamedata/scripts", "games") if os.path.isdir(os.path.join(RES, p))]
    out = subprocess.run([exe, "--no-color", "--codes", "--formatter", "plain", *targets],
                         cwd=RES, capture_output=True, text=True, encoding="utf-8", errors="replace")
    found = collections.Counter()
    for line in out.stdout.splitlines():
        m = LINE.match(line)
        if m:
            found["%s (%s) %s" % (m["file"].replace("\\", "/"), m["code"], m["msg"])] += 1
        elif line.strip():
            print(line)
    return found


def load_baseline():
    base = collections.Counter()
    if os.path.exists(BASELINE):
        for line in open(BASELINE, encoding="utf-8"):
            line = line.rstrip("\n")
            if line and not line.startswith("#"):
                n, key = line.split(" ", 1)
                base[key] = int(n)
    return base


def main():
    found = run_luacheck()
    if "--update" in sys.argv:
        with open(BASELINE, "w", encoding="utf-8", newline="\n") as f:
            f.write("# базовая линия luacheck: tools/ci/luacheck_gate.py --update\n")
            for key in sorted(found):
                f.write("%d %s\n" % (found[key], key))
        print("baseline: %d warnings" % sum(found.values()))
        return 0
    base = load_baseline()
    new = {k: found[k] - base.get(k, 0) for k in found if found[k] > base.get(k, 0)}
    gone = {k: base[k] - found.get(k, 0) for k in base if base[k] > found.get(k, 0)}
    for k, n in sorted(new.items()):
        print("NEW  x%d  %s" % (n, k))
    for k, n in sorted(gone.items()):
        print("gone x%d  %s  (можно --update)" % (n, k))
    print("luacheck: %d warnings, baseline %d, new %d" % (sum(found.values()), sum(base.values()), sum(new.values())))
    return 1 if new else 0


if __name__ == "__main__":
    sys.exit(main())
