#!/usr/bin/env python3
"""Все проверки R0 одной командой - то же, что CI (checks.yml + шаг тестов
build.yml), без сборки (net185, doc/refactor_mp.md §6).

    python tools/ci/run_checks.py

  gates      - tools/ci/gates.py (всегда)
  sdk_abi    - tools/ci/sdk_abi_gate.py (всегда): xrSdk.h / xrPreview.h против .cpp и ctypes в sdk-python
  luacheck   - tools/ci/luacheck_gate.py, если luacheck есть в PATH
  format     - clang-format --dry-run --Werror по src/xrGame/mp и src/xrTests,
               если clang-format есть в PATH (CI - версия 21)
  xrTests    - bin/x64/<cfg>/xrTests(.exe), если собран (cfg: Release, затем Debug)

Отсутствующий инструмент - пропуск с пометкой, не ошибка. Код возврата -
число упавших проверок.
"""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = sys.executable or "python3"


def run(name, cmd, cwd=ROOT):
    print("== %s: %s" % (name, " ".join(cmd)), flush=True)
    code = subprocess.call(cmd, cwd=cwd)
    print("== %s: %s\n" % (name, "ok" if code == 0 else "FAILED (%d)" % code), flush=True)
    return code == 0


def skip(name, why):
    print("== %s: пропуск - %s\n" % (name, why), flush=True)
    return True


def new_code_sources():
    for folder in (os.path.join("src", "Game", "xrGame", "mp"), os.path.join("src", "Tests", "xrTests")):
        for dp, _, files in os.walk(os.path.join(ROOT, folder)):
            for f in sorted(files):
                if f.endswith((".cpp", ".h", ".hpp", ".inl")):
                    yield os.path.relpath(os.path.join(dp, f), ROOT)


def find_tests():
    exe = "xrTests.exe" if os.name == "nt" else "xrTests"
    for cfg in ("Mixed", "Release", "Debug"):  # net1405: Mixed - рабочая конфигурация стендов
        p = os.path.join(ROOT, "bin", "x64", cfg, exe)
        if os.path.isfile(p):
            return p
    return None


def main():
    results = [run("gates", [PY, os.path.join("tools", "ci", "gates.py")])]
    # net1403: C-граница SDK - заголовки, реализация и привязки ctypes в sdk-python
    results.append(run("sdk_abi", [PY, os.path.join("tools", "ci", "sdk_abi_gate.py")]))

    if shutil.which("luacheck"):
        results.append(run("luacheck", [PY, os.path.join("tools", "ci", "luacheck_gate.py")]))
    else:
        results.append(skip("luacheck", "нет в PATH"))

    fmt = shutil.which("clang-format")
    if fmt:
        results.append(run("format", [fmt, "--dry-run", "--Werror", *new_code_sources()]))
    else:
        results.append(skip("format", "clang-format нет в PATH"))

    tests = find_tests()
    if tests:
        results.append(run("xrTests", [tests, "--no-colors", "--duration=false"]))
    else:
        results.append(skip("xrTests", "не собран (проект xrTests в engine.sln)"))

    failed = results.count(False)
    print("итого: %s" % ("все проверки прошли" if not failed else "упало %d" % failed))
    return failed


if __name__ == "__main__":
    sys.exit(main())
