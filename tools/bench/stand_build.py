#!/usr/bin/env python3
"""mm2: сборка одной командой - её зовёт stand_build.bat из корня.

    stand_build.bat [что] [ключи]

  что:
    lib          быстрая проверка компилятором: тесты, которым движок не нужен (src/Tests/xrTests/test_library_*.cpp),
                 отдельной программой с теми же ключами компилятора, что у проектов; собирает и сразу запускает. Секунды
    tests        проект xrTests со всем, от чего он зависит (первый раз - долго). По умолчанию
    sdk, frame, game, server, preview, assets    xrSdk, xrFrame, xrGame, xrServer, xrPreview, xrAssetsBuild
    all          всё решение src/engine.sln
    <проект>     любой проект решения по его пути в решении: Core\\xrCore, Engine\\Render\\xrRender

  ключи:
    -cfg <имя>       конфигурация: Mixed, Release, Debug (по умолчанию - переменная STAND_CFG, иначе Mixed)
    -run [фильтр]    после сборки tests запустить xrTests; фильтр doctest по имени случая: -run "library*"
                     (для lib - только фильтр: lib запускает тесты всегда)
    -only            только сам проект, без проектов, от которых он зависит (когда они уже собраны)
    -rebuild         пересобрать, а не дособрать
    -restore         заново восстановить пакеты NuGet (без ключа - только если папки src/packages нет)
    -j <n>           число процессов сборки (по умолчанию - сколько даст msbuild)

  Итог - в tools/bench (в git не идут):
    last_build.txt           сводка: что собиралось, чем, код возврата, ошибки и предупреждения, хвост вывода тестов;
                             копия на цель - last_lib_build.txt, last_tests_build.txt и т.д.
    last_build_full.txt      полный журнал сборки
    last_build_tests.txt     вывод тестов целиком
  Код возврата: 0 - собралось (и тесты прошли, если запускались).

  Переменные (необязательно): STAND_CFG - конфигурация; STAND_VS - папка Visual Studio, если нужна не последняя.
"""
import glob
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BENCH = os.path.join(ROOT, "tools", "bench")
SUMMARY = os.path.join(BENCH, "last_build.txt")
FULL = os.path.join(BENCH, "last_build_full.txt")
TESTS = os.path.join(BENCH, "last_build_tests.txt")
ERRORS = os.path.join(BENCH, "last_build_errors.txt")
WARNINGS = os.path.join(BENCH, "last_build_warnings.txt")
WINDOWS = os.name == "nt"

# что - цель решения (путь проекта в решении; спецсимволы в имени цели msbuild сам меняет на "_")
ALIASES = {
    "tests": "Tests\\xrTests", "sdk": "Apps\\xrSdk", "frame": "Apps\\xrFrame", "game": "Game\\xrGame",
    "server": "Apps\\xrServer", "preview": "Apps\\xrPreview", "assets": "Tools\\xrAssetsBuild", "all": "",
}
# ключи компилятора проектов (src/xray_build.props): язык, строгость, предупреждения - ошибки
CL_CXX = ["/nologo", "/c", "/std:c++20", "/permissive-", "/W2", "/WX", "/EHsc", "/MD", "/O2", "/fp:fast", "/GR",
          "/wd4201", "/wd4251", "/wd4275", "/wd4458", "/DNDEBUG", "/DWIN32", "/DMSVC"]
CL_C = ["/nologo", "/c", "/W0", "/O2", "/MD", "/DNDEBUG"]
GNU_CXX = ["-c", "-std=c++20", "-O1", "-pthread", "-Wall", "-Wextra", "-Wconversion", "-Werror"]
GNU_C = ["-c", "-O2", "-w"]


COMPILER_OUTPUT = []  # вывод компилятора цели lib: из него берутся ошибки для сводки
TESTS_TAIL = []       # конец вывода тестов - тоже в сводку


class Usage(Exception):
    pass


def parse(argv):
    o = {"what": "tests", "cfg": os.environ.get("STAND_CFG") or "Mixed", "run": False, "filter": "", "only": False,
         "rebuild": False, "restore": False, "jobs": 0}
    i, named = 0, False
    while i < len(argv):
        a = argv[i]
        key = a.lower()
        if key in ("-h", "--help", "/?", "help"):
            raise Usage("")
        if key in ("-cfg", "-j"):
            if i + 1 >= len(argv):
                raise Usage("у ключа %s нет значения" % a)
            i += 1
            if key == "-cfg":
                o["cfg"] = argv[i]
            else:
                try:
                    o["jobs"] = max(1, int(argv[i]))
                except ValueError:
                    raise Usage("-j ждёт число, а не %r" % argv[i])
        elif key == "-run":
            o["run"] = True
            if i + 1 < len(argv) and not argv[i + 1].startswith("-"):
                i += 1
                o["filter"] = argv[i]
        elif key in ("-only", "-rebuild", "-restore"):
            o[key[1:]] = True
        elif a.startswith("-"):
            raise Usage("неизвестный ключ %s" % a)
        elif named:
            raise Usage("лишнее слово %r: цель одна (%s)" % (a, o["what"]))
        else:
            o["what"], named = a, True
        i += 1
    if o["what"].lower() in ALIASES or o["what"].lower() == "lib":
        o["what"] = o["what"].lower()
    return o


# ---------------------------------------------------------------------------------------------- журнал
class Report:
    def __init__(self):
        self.lines, self.started = [], time.time()
        os.makedirs(BENCH, exist_ok=True)
        for p in (SUMMARY, FULL, TESTS, ERRORS, WARNINGS):  # журналы прошлого запуска опустошаются
            if os.path.isfile(p):
                try:
                    open(p, "wb").close()
                except OSError:
                    pass

    def say(self, text=""):
        self.lines.append(text)
        try:
            print(text, flush=True)
        except OSError:                                     # окно закрыли или вывод оборван: сводка всё равно пишется
            pass

    def note(self, text):                                   # только в сводку
        self.lines.append(text)

    def save(self, what):
        """Сводка - last_build.txt и копия на цель (last_lib_build.txt, last_tests_build.txt...): её не затирает
        запуск другой цели."""
        name = "".join(c if c.isalnum() else "_" for c in what).strip("_").lower() or "all"
        for path in (SUMMARY, os.path.join(BENCH, "last_%s_build.txt" % name)):
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write("\n".join(self.lines) + "\n")


def read_text(path):
    if not os.path.isfile(path):
        return ""
    with open(path, "rb") as f:
        data = f.read()
    for enc in ("utf-8-sig", "cp1251"):
        try:
            return data.decode(enc)
        except UnicodeDecodeError:
            pass
    return data.decode("utf-8", "replace")


def distinct(lines):
    seen, out = set(), []
    for line in lines:
        line = line.strip()
        if line and line not in seen:
            seen.add(line)
            out.append(line)
    return out


def stream(cmd, env, cwd, log, echo=True):
    """Запустить, показывая вывод и дописывая его в журнал. -> (код, строки вывода)"""
    lines = []
    try:
        proc = subprocess.Popen(cmd, env=env, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    except OSError as e:
        return 127, ["не запустилось: %s" % e]
    with open(log, "ab") as f:
        for raw in proc.stdout:
            f.write(raw)
            for enc in ("utf-8", "cp866" if WINDOWS else "utf-8", "cp1251"):
                try:
                    text = raw.decode(enc)
                    break
                except UnicodeDecodeError:
                    text = None
            if text is None:
                text = raw.decode("utf-8", "replace")
            text = text.rstrip("\r\n")
            lines.append(text)
            if echo:
                print(text, flush=True)
    return proc.wait(), lines


# ---------------------------------------------------------------------------------------------- Visual Studio
def env_get(env, name):
    for k, v in env.items():
        if k.upper() == name.upper():
            return v
    return ""


def find_vs():
    """Папки Visual Studio по порядку предпочтения: STAND_VS, затем 2022, затем последняя.

    Проекты собираются набором v143 (src/xray_project_configuration.props), а это Visual Studio 2022 (17.x). Более
    новая берётся, только если 2022 нет: её компилятор (19.5x) не проходит doctest с /WX (C5285)."""
    given = os.environ.get("STAND_VS")
    if given:
        return [given]
    pf = os.environ.get("ProgramFiles(x86)") or os.environ.get("ProgramFiles") or "C:\\Program Files (x86)"
    exe = os.path.join(pf, "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if not os.path.isfile(exe):
        return []
    found = []
    for version in ("[17.0,18.0)", ""):
        cmd = [exe] + (["-version", version] if version else []) + [
            "-latest", "-products", "*", "-requires", "Microsoft.Component.MSBuild",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath", "-utf8"]
        try:
            out = subprocess.run(cmd, capture_output=True, timeout=60).stdout
        except (OSError, subprocess.SubprocessError):
            continue
        for row in out.decode("utf-8", "replace").strip().splitlines():
            if row.strip() and row.strip() not in found:
                found.append(row.strip())
    return found


def dev_env(vs):
    """Окружение командной строки разработчика x64 (в нём cl, msbuild, cmake) - как словарь."""
    bat = os.path.join(vs, "Common7", "Tools", "VsDevCmd.bat")
    if not os.path.isfile(bat):
        return None
    # одна строка для cmd: /s снимает внешние кавычки; chcp - чтобы set отдал значения в UTF-8
    line = '"%s" /d /s /c "chcp 65001>nul & call "%s" -arch=x64 -host_arch=x64 -no_logo >nul & set"' % (
        os.environ.get("ComSpec") or "cmd.exe", bat)
    try:
        out = subprocess.run(line, capture_output=True, timeout=180).stdout
    except (OSError, subprocess.SubprocessError):
        return None
    env = {}
    for row in out.decode("utf-8", "replace").splitlines():
        k, eq, v = row.partition("=")
        if eq and k and not k.startswith("="):
            env[k] = v
    # VCToolsInstallDir ставит только удачно отработавший VsDevCmd с компонентом C++
    return env if env_get(env, "PATH") and env_get(env, "VCToolsInstallDir") else None


def banner(cmd, env):
    """Первая непустая строка того, что программа говорит о себе."""
    try:
        got = subprocess.run(cmd, env=env, capture_output=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return ""
    for raw in (got.stderr + b"\n" + got.stdout).splitlines():
        for enc in ("utf-8", "cp866", "cp1251"):
            try:
                text = raw.decode(enc).strip()
                break
            except UnicodeDecodeError:
                text = ""
        if text:
            return text
    return ""


def toolchain(rep):
    """-> (окружение, msvc?)"""
    env = dict(os.environ)
    if not WINDOWS:
        cxx = shutil.which("c++")
        rep.say("компилятор: %s" % (banner([cxx, "--version"], env) if cxx else "нет c++ в PATH"))
        return env, False
    tried = find_vs()
    for vs in tried:
        got = dev_env(vs)
        if got:
            env = got
            rep.say("Visual Studio: %s, набор инструментов %s" % (vs, env_get(env, "VCToolsVersion") or "?"))
            break
    else:
        rep.say("окружение Visual Studio не получено (%s) - беру то, что есть в PATH" % (", ".join(tried) or "vswhere её не нашёл"))
    env["VSLANG"] = "1033"  # сообщения компилятора и msbuild по-английски: сводку читают не только глазами
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    cl = which("cl", env)
    if cl:
        rep.say("компилятор: %s" % banner([cl], env))
    return env, True


def which(name, env):
    return shutil.which(name, path=env_get(env, "PATH") or None)


# ---------------------------------------------------------------------------------------------- lib
def newer(target, *sources):
    if not os.path.isfile(target):
        return False
    t = os.path.getmtime(target)
    return all(os.path.getmtime(s) <= t for s in sources)


def build_lib(o, rep, env, msvc):
    """Тесты без движка - отдельной программой. -> код"""
    # своя папка на набор инструментов: объектные файлы разных компиляторов не смешиваются
    out = os.path.join(ROOT, "build", "stand_lib", (env_get(env, "VCToolsVersion") or "msvc") if msvc else "cxx")
    os.makedirs(out, exist_ok=True)
    tests = sorted(glob.glob(os.path.join(ROOT, "src", "Tests", "xrTests", "test_library_*.cpp")))
    if not tests:
        rep.say("нет src/Tests/xrTests/test_library_*.cpp")
        return 1
    main = os.path.join(out, "main.cpp")
    if not os.path.isfile(main):                            # пишется один раз: его объектный файл не пересобирается
        with open(main, "w", encoding="utf-8", newline="\n") as f:
            f.write('#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN\n#include "doctest/doctest.h"\n')
    cc = which("cl" if msvc else "c++", env)
    if not cc:
        rep.say("нет компилятора (%s) в PATH" % ("cl" if msvc else "c++"))
        return 1
    ext, exe = (".obj", os.path.join(out, "xrLibraryTests.exe")) if msvc else (".o", os.path.join(out, "xrLibraryTests"))
    inc = [os.path.join(ROOT, "src"), os.path.join(ROOT, "Externals")]
    zstd = os.path.join(ROOT, "Externals", "zstd", "zstddeclib.c")
    # модули движка без движка: только стандартная библиотека, их ведут те же тесты (test_library_render.cpp)
    modules = [m for m in (os.path.join(ROOT, "src", "Engine", "Render", "xrRender", "dg", "dg_library.cpp"),) if os.path.isfile(m)]
    units = [(zstd, True)] + [(t, False) for t in tests + modules] + [(main, False)]
    objs, failed = [], 0
    for src, is_c in units:
        obj = os.path.join(out, os.path.splitext(os.path.basename(src))[0] + ext)
        objs.append(obj)
        name = os.path.relpath(src, ROOT)
        # сторонний файл и main не меняются - не пересобираются; тесты собираются всегда (их заголовки не отслеживаются)
        if (is_c or src == main) and not o["rebuild"] and newer(obj, src):
            rep.say("  %s: готов" % name)
            continue
        if msvc:
            cmd = [cc] + (CL_C if is_c else CL_CXX) + ["/I" + d for d in inc] + ["/Fo" + obj, src]
        else:
            gcc = which("cc", env) or cc
            cmd = ([gcc] + GNU_C if is_c else [cc] + GNU_CXX + ["-I" + inc[0], "-isystem", inc[1]]) + ["-o", obj, src]
        t = time.time()
        code, lines = stream(cmd, env, ROOT, FULL)
        COMPILER_OUTPUT.extend(lines)
        rep.say("  %s: %s (%.1f с)" % (name, "ok" if code == 0 else "ОШИБКА, код %d" % code, time.time() - t))
        failed += code != 0
    if failed:
        return 1
    # cl сам зовёт свой link; потоки (тест владельца) у g++ - ключом
    cmd = [cc, "/nologo", "/Fe" + exe] + objs if msvc else [cc, "-pthread", "-o", exe] + objs
    code, lines = stream(cmd, env, ROOT, FULL)
    COMPILER_OUTPUT.extend(lines)
    rep.say("  линковка: %s" % ("ok" if code == 0 else "ОШИБКА, код %d" % code))
    if code:
        return 1
    return run_tests(exe, o["filter"], rep, env)


# ---------------------------------------------------------------------------------------------- решение
def restore(o, rep, env, msbuild, sln):
    if os.path.isdir(os.path.join(ROOT, "src", "packages")) and not o["restore"]:
        return True
    rep.say("пакеты NuGet: восстановление")
    code, _ = stream([msbuild, sln, "-nologo", "-t:Restore", "-p:RestorePackagesConfig=true", "-p:Configuration=" + o["cfg"],
                      "-p:Platform=x64", "-v:minimal"], env, ROOT, FULL)
    if code and which("nuget", env):
        code, _ = stream([which("nuget", env), "restore", sln], env, ROOT, FULL)
    if code:
        rep.say("пакеты NuGet не восстановились (код %d): nuget restore src\\engine.sln" % code)
    return code == 0


# net1358 (.github/workflows/build.yml, шаг "Patch xrLuaFix paths"): подмодуль Externals/xrLuaFix закреплён на апстриме,
# где пути ещё до переноса src/. Правки живут только в рабочей копии подмодуля, на чистом checkout их нет.
LUAFIX = [
    ("Logger.cpp", [(b'"Common/Common.hpp"', b'"Core/xrCore/common/Common.hpp"'), (b'"xrCore/xrCore.h"', b'"Core/xrCore/xrCore.h"')]),
    ("xrLuaFix.vcxproj", [(b"$(SolutionDir)\\xrCore\\xrCore.vcxproj", b"$(SolutionDir)Core\\xrCore\\xrCore.vcxproj")]),
]


def patch_xrluafix(rep):
    """Пути xrLuaFix под дерево src - то же, что делает CI. False - подмодуль не тот, на который рассчитана правка."""
    folder = os.path.join(ROOT, "Externals", "xrLuaFix")
    ok, patched = True, []
    for name, pairs in LUAFIX:
        path = os.path.join(folder, name)
        try:
            with open(path, "rb") as f:
                data = f.read()
        except OSError:
            rep.say("xrLuaFix: нет %s - подмодули не получены? git submodule update --init --recursive" % name)
            return False
        new = data
        for old, to in pairs:
            if to in new:
                continue                                    # уже поправлено
            if old not in new:
                rep.say("xrLuaFix: в %s нет ни старого пути, ни нового (%s) - подмодуль обновили?" % (name, old.decode()))
                ok = False
                continue
            new = new.replace(old, to)
        if new != data:
            with open(path, "wb") as f:
                f.write(new)
            patched.append(name)
    if patched:
        rep.say("xrLuaFix: пути поправлены под дерево src, как на CI (net1358): %s" % ", ".join(patched))
    return ok


def runtime_files(o, rep, env):
    """Готовые библиотеки рядом с программами (BugTrap, OpenSSL, Discord, DXC...) - их кладёт в bin проект XR_3DA
    (CopyFileToFolders), а при сборке одной цели он не собирается, и программа не стартует (0xC0000135).
    Список берётся из самого проекта: что он копирует, то и мы."""
    proj_dir = os.path.join(ROOT, "src", "Apps", "xr_3da")
    out = os.path.join(ROOT, "bin", "x64", o["cfg"])
    text = read_text(os.path.join(proj_dir, "xr_3da.vcxproj"))
    macros = {"$(PlatformShortName)": "x64", "$(PlatformArchitecture)": "64", "$(Platform)": "x64", "$(OutDir)": out + os.sep,
              "$(WindowsSdkDir)": env_get(env, "WindowsSdkDir")}
    copied, absent = [], []
    for include, body in re.findall(r'<CopyFileToFolders\b[^>]*?\bInclude="([^"]+)"[^>]*?>(.*?)</CopyFileToFolders>', text, re.S):
        dest = re.search(r"<DestinationFolders>(.*?)</DestinationFolders>", body, re.S)
        dest = dest.group(1).strip() if dest else out
        for key, value in macros.items():
            include, dest = include.replace(key, value), dest.replace(key, value)
        for src in include.split(";"):
            src = src.strip().replace("\\", os.sep)
            if not src or "$(" in src:
                continue
            src = os.path.normpath(src if os.path.isabs(src) else os.path.join(proj_dir, src))
            to = os.path.join(os.path.normpath(dest.replace("\\", os.sep)), os.path.basename(src))
            if not os.path.isfile(src):
                absent.append(os.path.basename(src))
                continue
            if os.path.isfile(to) and os.path.getsize(to) == os.path.getsize(src) and os.path.getmtime(to) >= os.path.getmtime(src):
                continue
            try:
                os.makedirs(os.path.dirname(to), exist_ok=True)
                shutil.copy2(src, to)
                copied.append(os.path.basename(src))
            except OSError as e:
                rep.say("не скопировалось %s: %s" % (os.path.basename(src), e))
    if copied:
        rep.say("готовые библиотеки в %s (как их кладёт проект XR_3DA): %s" % (os.path.relpath(out, ROOT), ", ".join(copied)))
    if absent:
        rep.note("готовых библиотек нет в дереве: %s" % ", ".join(absent))


def build_solution(o, rep, env):
    """-> код"""
    if not WINDOWS:
        rep.say("проекты решения собираются msbuild под Windows; под Linux - CMake (README, раздел Building) или цель lib")
        return 1
    msbuild = which("msbuild", env)
    if not msbuild:
        rep.say("нет msbuild: нужна Visual Studio 2022 (v143) с разработкой на C++")
        return 1
    sln = os.path.join(ROOT, "src", "engine.sln")
    target = ALIASES.get(o["what"], o["what"])
    if not patch_xrluafix(rep) or not restore(o, rep, env, msbuild, sln):
        return 1
    cmd = [msbuild, sln, "-nologo", "-m" if not o["jobs"] else "-m:%d" % o["jobs"], "-p:Configuration=" + o["cfg"],
           "-p:Platform=x64", "-v:minimal",
           "-flp:LogFile=%s;Append;Verbosity=minimal;Encoding=UTF-8" % FULL,
           "-flp1:LogFile=%s;errorsonly;Encoding=UTF-8" % ERRORS,
           "-flp2:LogFile=%s;warningsonly;Encoding=UTF-8" % WARNINGS]
    if target:
        cmd.append("-t:" + target + (":Rebuild" if o["rebuild"] else ""))
    elif o["rebuild"]:
        cmd.append("-t:Rebuild")
    if o["only"]:
        cmd.append("-p:BuildProjectReferences=false")
    rep.say("msbuild: %s" % " ".join(os.path.relpath(a, ROOT) if a == sln else a for a in cmd[1:] if not a.startswith("-flp")))
    try:
        code = subprocess.call(cmd, env=env, cwd=ROOT)          # вывод - прямо в окно: видно, что идёт
    except OSError as e:
        rep.say("msbuild не запустился: %s" % e)
        return 1
    rep.say("msbuild: код %d" % code)
    if code:
        return code
    runtime_files(o, rep, env)
    if o["what"] == "tests" and o["run"]:
        exe = os.path.join(ROOT, "bin", "x64", o["cfg"], "xrTests.exe")
        if not os.path.isfile(exe):
            rep.say("нет %s" % exe)
            return 1
        return run_tests(exe, o["filter"], rep, env)
    return 0


NT_STATUS = {
    0xC0000135: "рядом с программой нет нужной ей DLL",
    0xC0000139: "в DLL нет нужной функции - DLL от другой сборки",
    0xC000007B: "DLL не той разрядности или испорчена",
    0xC0000005: "обращение к чужой памяти",
    0xC00000FD: "переполнение стека",
    0xC0000409: "аварийное завершение (проверка стека или abort)",
    0x80000003: "точка останова (сработал assert)",
}


def exit_text(code):
    """Код возврата словами: коды Windows вида 0xC000... без расшифровки ничего не говорят."""
    code &= 0xFFFFFFFF
    if code < 0x80000000:
        return "код %d" % code
    return "код 0x%08X%s" % (code, " - " + NT_STATUS[code] if code in NT_STATUS else "")


def quiet_failures():
    """Без системных окон «не найдена DLL» и «программа не работает»: запуск не должен ждать щелчка по кнопке."""
    if WINDOWS:
        try:
            import ctypes
            ctypes.windll.kernel32.SetErrorMode(0x0001 | 0x0002 | 0x8000)
        except (ImportError, AttributeError, OSError):
            pass


def run_tests(exe, pattern, rep, env):
    cmd = [exe, "--no-colors", "--duration=false"] + (["-tc=" + pattern] if pattern else [])
    rep.say("тесты: %s%s" % (os.path.relpath(exe, ROOT), " -tc=" + pattern if pattern else ""))
    quiet_failures()
    code, lines = stream(cmd, env, ROOT, TESTS)
    TESTS_TAIL[:] = lines[-40:]
    rep.say("тесты: %s" % ("прошли" if code == 0 else "УПАЛИ, %s" % exit_text(code)))
    return code


def main(argv):
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    try:
        o = parse(argv)
    except Usage as e:
        if str(e):
            print("stand_build: %s\n" % e)
        print(__doc__)
        return 2 if str(e) else 0
    rep = Report()
    rep.say("stand_build %s: %s%s" % (time.strftime("%Y-%m-%d %H:%M:%S"), o["what"],
                                      "" if o["what"] == "lib" else ", конфигурация " + o["cfg"]))
    code = 1
    try:
        env, msvc = toolchain(rep)
        code = build_lib(o, rep, env, msvc) if o["what"] == "lib" else build_solution(o, rep, env)
    except KeyboardInterrupt:
        rep.say("остановлено")
        code = 130
    finally:
        took = time.time() - rep.started
        rep.say("ИТОГО: %s, %d:%02d" % ("ok" if code == 0 else "НЕ ПРОШЛО (%s)" % exit_text(code), took // 60, took % 60))
        context = []
        errors = distinct(read_text(ERRORS).splitlines())
        warnings = distinct(read_text(WARNINGS).splitlines())
        if o["what"] == "lib":                               # у cl своих журналов ошибок нет - из вывода
            rows = COMPILER_OUTPUT
            errors = distinct(r for r in rows if " error " in r or "error:" in r or " ошибка " in r)
            warnings = distinct(r for r in rows if " warning " in r or "warning:" in r)
            if code:                                         # и весь вывод упавшего шага: у ошибки шаблона важны примечания
                context = [r for r in distinct(rows) if r not in errors][-120:]
        if errors:
            rep.note("--- ошибки (%d)" % len(errors))
            for row in errors[:200]:
                rep.note(row)
        if context:
            rep.note("--- вывод компилятора, конец")
            for row in context:
                rep.note(row)
        if warnings:                                         # по кодам: сотня одинаковых LNK4099 не должна прятать одно новое
            groups = {}
            for row in warnings:
                m = re.search(r"warning\s+([A-Z]+\d+)", row)
                groups.setdefault(m.group(1) if m else "?", []).append(row)
            rep.note("--- предупреждения (%d, по кодам)" % len(warnings))
            for key, rows in sorted(groups.items(), key=lambda kv: len(kv[1])):
                rep.note("%s: %d" % (key, len(rows)))
                for row in rows[:3]:
                    rep.note("    " + row)
        if TESTS_TAIL:
            rep.note("--- тесты, конец вывода (целиком - last_build_tests.txt)")
            for row in TESTS_TAIL:
                rep.note(row)
        rep.save(o["what"])
        try:
            print("сводка: %s" % os.path.relpath(SUMMARY, ROOT), flush=True)
        except OSError:
            pass
    return code


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
