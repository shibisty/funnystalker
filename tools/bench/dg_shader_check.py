#!/usr/bin/env python3
"""mm15: проверка шейдеров неба и облаков DG, зашитых строками в dg_passes.cpp, без Windows и без видеокарты.

    python3 tools/bench/dg_shader_check.py [корень движка]

Достаёт из src/Engine/Render/xrRender/dg/dg_passes.cpp строки kSkySource и kCloudsSource (склейка кусков R"(...)" и
строковых макросов), прибавляет res/gamedata/shaders/dg/dg_noise.h - как это делает clouds_create - и
1) меряет куски: у MSVC один кусок литерала - не больше 16380 байт (C2026), вся строка после склейки - 65535;
2) если стоит пакет slangpy (pip install slangpy), отдаёт каждый вход (cs_clouds, cs_cshadow, cs_cresolve, cs_ccache,
   cs_env с облаками и без, cs_tone) разбору HLSL компилятора Slang: синтаксис и типы. Это не DXC движка - принятое
   здесь DXC может не принять (и наоборот), но опечатку, не тот тип и забытую точку с запятой ловит до сборки.
Код возврата: 0 - всё прошло; 1 - кусок велик или вход не разобран; 2 - не нашлось файлов."""
import ctypes
import os
import re
import sys

PIECE_LIMIT = 16380      # MSVC C2026: один строковый литерал до склейки
TOTAL_LIMIT = 65535      # MSVC C1091: строка после склейки
ENTRIES = (("cs_clouds", True, ""), ("cs_cshadow", True, ""), ("cs_cresolve", True, ""), ("cs_ccache", True, ""),
           ("cs_env", True, "#define DG_ENV_CLOUDS\n"), ("cs_env", False, ""), ("cs_tone", False, ""))


def pieces(cpp, i, end):
    """куски литерала от места i до знака end: [(строка файла, текст)]; строковый макрос раскрывается своими кусками"""
    out = []
    while True:
        while cpp[i] in (" \t\r" if end == "\n" else " \t\r\n"):
            i += 1
        if cpp.startswith('R"(', i):
            j = cpp.index(')"', i + 3)
            out.append((cpp.count("\n", 0, i) + 1, cpp[i + 3:j]))
            i = j + 2
        elif cpp[i] == end:
            return out
        else:
            m = re.match(r"[A-Z_][A-Z0-9_]*", cpp[i:])
            if not m:
                raise ValueError("не литерал и не макрос: %r" % cpp[i:i + 40])
            d = re.search(r"#define %s " % m.group(0), cpp)
            if not d:
                raise ValueError("нет макроса %s" % m.group(0))
            out += pieces(cpp, d.end(), "\n")
            i += m.end()


def literal(cpp, name):
    m = re.search(r"constexpr char %s\[\] = " % re.escape(name), cpp)
    if not m:
        raise ValueError("нет строки %s" % name)
    return pieces(cpp, m.end(), ";")


def sources(root):
    cpp = open(os.path.join(root, "src", "Engine", "Render", "xrRender", "dg", "dg_passes.cpp"), encoding="utf-8").read().replace("\r\n", "\n")
    lib = open(os.path.join(root, "res", "gamedata", "shaders", "dg", "dg_noise.h"), encoding="utf-8-sig").read().replace("\r\n", "\n")
    return lib, literal(cpp, "kSkySource"), literal(cpp, "kCloudsSource")


def slang():
    """C-интерфейс компилятора Slang из пакета slangpy; None - пакета нет"""
    try:
        import slangpy
    except ImportError:
        return None
    folder = os.path.dirname(slangpy.__file__)
    names = [n for n in sorted(os.listdir(folder)) if n.startswith(("libslang-compiler", "slang-compiler")) and (".so" in n or n.endswith((".dll", ".dylib")))]
    if not names:
        return None
    lib = ctypes.CDLL(os.path.join(folder, names[0]))
    for f, res, args in (("spCreateSession", ctypes.c_void_p, [ctypes.c_char_p]), ("spCreateCompileRequest", ctypes.c_void_p, [ctypes.c_void_p]),
                         ("spSetCodeGenTarget", None, [ctypes.c_void_p, ctypes.c_int]),
                         ("spAddTranslationUnit", ctypes.c_int, [ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p]),
                         ("spAddTranslationUnitSourceString", None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_char_p]),
                         ("spAddEntryPoint", ctypes.c_int, [ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_int]),
                         ("spCompile", ctypes.c_int, [ctypes.c_void_p]), ("spGetDiagnosticOutput", ctypes.c_char_p, [ctypes.c_void_p]),
                         ("spDestroyCompileRequest", None, [ctypes.c_void_p])):
        getattr(lib, f).restype = res
        getattr(lib, f).argtypes = args
    return lib, lib.spCreateSession(None)


def compile_hlsl(tool, text, entry):
    """-> (разобран ли, строки ошибок)"""
    lib, session = tool
    req = lib.spCreateCompileRequest(session)
    lib.spSetCodeGenTarget(req, 5)                           # SLANG_HLSL: весь разбор, генератор кода не нужен
    unit = lib.spAddTranslationUnit(req, 2, b"unit")         # SLANG_SOURCE_LANGUAGE_HLSL
    lib.spAddTranslationUnitSourceString(req, unit, b"dg_passes.hlsl", text.encode("utf-8"))
    lib.spAddEntryPoint(req, unit, entry.encode(), 6)        # SLANG_STAGE_COMPUTE
    code = lib.spCompile(req)
    diag = (lib.spGetDiagnosticOutput(req) or b"").decode("utf-8", "replace").splitlines()
    lib.spDestroyCompileRequest(req)
    errors = [n for n, s in enumerate(diag) if "error" in s.split(":")[0] or ": error" in s]
    return code >= 0, ["\n".join(diag[n:n + 6]) for n in errors[:4]]


def main(argv):
    root = argv[1] if len(argv) > 1 else os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    try:
        lib, sky, clouds = sources(root)
    except (OSError, ValueError) as e:
        print("не прочитано: %s" % e)
        return 2
    bad = 0
    for name, ps in (("kSkySource", sky), ("kCloudsSource", clouds)):
        sizes = [len(t.encode("utf-8")) for _, t in ps]
        print("%s: кусков %d, наибольший %d байт (предел %d), всего %d (предел %d)" % (name, len(ps), max(sizes), PIECE_LIMIT, sum(sizes), TOTAL_LIMIT))
        for (line, _), size in zip(ps, sizes):
            if size > PIECE_LIMIT:
                print("  ! кусок со строки %d - %d байт: MSVC обрежет его (C2026), нужен разрыв литерала" % (line, size))
                bad += 1
        if sum(sizes) > TOTAL_LIMIT:
            print("  ! строка длиннее предела MSVC после склейки")
            bad += 1
    tool = slang()
    if not tool:
        print("разбор HLSL пропущен: нет пакета slangpy (pip install slangpy)")
        return 1 if bad else 0
    sky_text, clouds_text = "".join(t for _, t in sky), "".join(t for _, t in clouds)
    for entry, with_clouds, head in ENTRIES:
        ok, errors = compile_hlsl(tool, head + lib + sky_text + (clouds_text if with_clouds else ""), entry)
        print("%-12s %s: %s" % (entry, "небо и облака" if with_clouds else "небо", "разобран" if ok else "НЕ РАЗОБРАН"))
        for e in errors:
            print("    " + e.replace("\n", "\n    "))
        bad += 0 if ok else 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
