#!/usr/bin/env python3
"""Ворота CI (R0, doc/refactor_mp.md §5.10) - grep-проверки, которые нельзя
выразить типами.

  1. src/xrGame/mp/: нет IsPuppetClient / IsGameTypeSingle (роль спрашивают у
     mp/core, семейство дефектов №1) и VERIFY( (в Release пуст - XR_EXPECT).
     Жёстко, без базовой линии: каталог новый.
  2. namespace netNNN (зонды отдельных шагов) - вне mp/diag не прибавляются.
  3. db.actor в скриптах res/ - по файлам не растёт (метрика 17.6).
  4. net239 (P1, doc/physics_plan.md §2.5): типы и вызовы ODE вне src/xrPhysics
     (и включения заголовков xrPhysics, которые тянут ODE) - по файлам не растут.
     Цель P1 - пустая линия.
  5. net744 (P9.4e, doc/physics_plan.md §2.13): ODE удалён из проекта - жёстко, без
     базовой линии: нет включений <ode/...> в src, нет Externals/ode, ODE.vcxproj, xrODE
     в файлах сборки (.sln, .vcxproj, .props, CMakeLists.txt).

Для 2 и 3 - базовая линия tools/ci/baseline/gates.json:
    python tools/ci/gates.py            # проверить
    python tools/ci/gates.py --update   # переписать линию (после осознанной правки)
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "metrics"))
import db_actor  # noqa: E402

BASELINE = os.path.join(ROOT, "tools", "ci", "baseline", "gates.json")
SRC = os.path.join(ROOT, "src")
MP = os.path.join(SRC, "Game", "xrGame", "mp")  # net1161: дерево решения
MP_DIAG = os.path.join(MP, "diag")
SOURCES = (".cpp", ".h", ".hpp", ".inl", ".c")
MP_FORBIDDEN = re.compile(r"\b(IsPuppetClient|IsGameTypeSingle)\b|\bVERIFY\s*\(")
NET_NAMESPACE = re.compile(r"^\s*namespace\s+net\d+\b")
PHYSICS = os.path.join(SRC, "Engine", "Physics", "xrPhysics")  # net1161
ODE_TOKEN = re.compile(
    r"\b(dReal|dVector[34]|dMatrix[34]|dQuaternion|dMass|dContact(Geom)?|dSurfaceParameters|dInfinity"
    r"|d(Body|Geom|Joint|Space|World)ID|dx(Geom|GeomUserData|Body|Joint|Space|World)"
    r"|d(Body|Geom|Joint|Space|World|Mass)[A-Z]\w*)\b"
)
# заголовки xrPhysics, которые включают ODE (публичные PhysicsShell.h, IPHWorld.h,
# PhysicsGeomData.h, PhysicsContact.h, MathUtils.h - без ODE)
ODE_INCLUDE = re.compile(
    r'#\s*include\s*["<](Engine/Physics/xrPhysics/)?(ExtendedGeom|PHObject|PHCharacter|Geometry|ode_include|MathUtilsOde'
    r"|PHElement|PHShell|PHJoint|PHDynamicData|PHWorld|CalculateTriangle)\.h[\">]|<ode/"
)


BUILD_FILES = (".sln", ".vcxproj", ".props", ".targets", ".cmake")
ODE_BUILD = re.compile(r"Externals[\\/]ode\b|\bode[\\/]include\b|\bODE\.vcxproj|\bxrODE\b|\(xrExternals\)ode\b", re.I)
ODE_HEADER = re.compile(r'#\s*include\s*[<"]ode/')


def strip_comment(line):
    return line.split("//", 1)[0]


def walk_sources(folder):
    for dp, dirs, files in os.walk(folder):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for f in files:
            if f.endswith(SOURCES):
                yield os.path.join(dp, f)


def read(path):
    return open(path, encoding="utf-8", errors="replace").read().splitlines()


def gate_mp():
    errors = []
    if os.path.isdir(MP):
        for p in walk_sources(MP):
            for i, line in enumerate(read(p), 1):
                if MP_FORBIDDEN.search(strip_comment(line)):
                    errors.append("%s:%d: %s" % (os.path.relpath(p, ROOT), i, line.strip()))
    return errors


def net_namespaces():
    counts = {}
    for p in walk_sources(SRC):
        if p.startswith(MP_DIAG):
            continue
        n = sum(1 for line in read(p) if NET_NAMESPACE.match(line))
        if n:
            counts[os.path.relpath(p, ROOT).replace("\\", "/")] = n
    return counts


def ode_outside_physics():
    counts = {}
    for p in walk_sources(SRC):
        if p.startswith(PHYSICS):
            continue
        n = 0
        for line in read(p):
            code = strip_comment(line)
            n += len(ODE_TOKEN.findall(code)) + (1 if ODE_INCLUDE.search(code) else 0)
        if n:
            counts[os.path.relpath(p, ROOT).replace("\\", "/")] = n
    return counts


def gate_no_ode():
    errors = []
    for p in walk_sources(SRC):
        for i, line in enumerate(read(p), 1):
            if ODE_HEADER.search(strip_comment(line)):
                errors.append("%s:%d: %s" % (os.path.relpath(p, ROOT), i, line.strip()))
    for top in (SRC, os.path.join(ROOT, "Externals")):
        for dp, dirs, files in os.walk(top):
            dirs[:] = [d for d in dirs if not d.startswith(".")]
            for f in files:
                if not (f.endswith(BUILD_FILES) or f == "CMakeLists.txt"):
                    continue
                p = os.path.join(dp, f)
                for i, line in enumerate(read(p), 1):
                    if line.lstrip().startswith("#") and f == "CMakeLists.txt":
                        continue
                    if ODE_BUILD.search(line):
                        errors.append("%s:%d: %s" % (os.path.relpath(p, ROOT), i, line.strip()))
    if os.path.isdir(os.path.join(ROOT, "Externals", "ode")):
        errors.append("Externals/ode: каталог ODE вернулся")
    return errors


def compare(title, now, base):
    bad = []
    for k, v in sorted(now.items()):
        if v > base.get(k, 0):
            bad.append("%s: %s %d > %d" % (title, k, v, base.get(k, 0)))
    lower = [k for k in base if now.get(k, 0) < base[k]]
    return bad, lower


def main():
    current = {
        "net_namespaces": net_namespaces(),
        "db_actor": db_actor.repo_counts(),
        "ode_outside_physics": ode_outside_physics(),
    }
    if "--update" in sys.argv:
        with open(BASELINE, "w", encoding="utf-8", newline="\n") as f:
            json.dump(current, f, indent=2, sort_keys=True, ensure_ascii=False)
            f.write("\n")
        print("baseline updated")
        return 0
    base = json.load(open(BASELINE, encoding="utf-8")) if os.path.exists(BASELINE) else {}
    failures = ["mp: " + e for e in gate_mp()]
    failures += ["ode: " + e for e in gate_no_ode()]
    notes = []
    for key in current:
        bad, lower = compare(key, current[key], base.get(key, {}))
        failures += bad
        notes += ["%s: %s ниже линии (можно --update)" % (key, k) for k in lower]
    for n in notes:
        print("note  " + n)
    for f in failures:
        print("FAIL  " + f)
    print("gates: %d failures" % len(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
