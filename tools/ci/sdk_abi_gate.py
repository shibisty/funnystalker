#!/usr/bin/env python3
"""net1403: сверка C-границы SDK - заголовок, реализация и привязки ctypes в Python.

    python tools/ci/sdk_abi_gate.py [-v]

Граница между PyQt и движком - плоские C-функции (xrSdk.dll: xrsdk_*, xrPreview.dll: xrp_*). Компилятор её
не проверяет: Python описывает сигнатуры сам (argtypes/restype), и расхождение - это мусор в аргументах или
падение в рантайме. Здесь без сборки и без запуска движка проверяется:

  1. каждая функция заголовка определена в .cpp с той же сигнатурой (и наоборот - нет «лишних» экспортов);
  2. каждая функция, к которой обращается Python, есть в заголовке;
  3. у каждой такой функции заданы argtypes и restype (по умолчанию ctypes шлёт int - float и указатели
     на 64 битах при этом портятся молча) и они совпадают с объявлением C.

Функции заголовка без привязки в Python - не ошибка, список печатается с -v.
Код возврата - число проблем.
"""
import ast
import ctypes
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

BRIDGES = [
    {
        "name": "xrSdk",
        "prefix": "xrsdk_",
        "api": "XRSDK_API",
        "header": "src/Apps/xrSdk/xrSdk.h",
        "source": "src/Apps/xrSdk/xrSdk.cpp",
        "python": ["sdk-python"],
    },
    {
        "name": "xrPreview",
        "prefix": "xrp_",
        "api": "XRPREVIEW_API",
        "header": "src/Apps/xrPreview/xrPreview.h",
        "source": "src/Apps/xrPreview/xrPreview.cpp",
        "python": ["sdk-python"],
    },
]

# Тип C (нормализованный) -> допустимые типы ctypes. Первый - основной.
P = ctypes.POINTER
C_TYPES = {
    "void": [None],
    "int": [ctypes.c_int],
    "unsigned": [ctypes.c_uint],
    "float": [ctypes.c_float],
    "uint32_t": [ctypes.c_uint32],
    "xrp_model": [ctypes.c_uint32],
    "void*": [ctypes.c_void_p],
    "const char*": [ctypes.c_char_p],
    "char*": [ctypes.c_char_p, P(ctypes.c_char)],
    "float*": [P(ctypes.c_float)],
    "const float*": [P(ctypes.c_float)],
    "int*": [P(ctypes.c_int)],
    "unsigned*": [P(ctypes.c_uint)],
    "uint16_t*": [P(ctypes.c_uint16)],
}


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


def norm_type(t):
    t = re.sub(r"\s+", " ", t.strip())
    t = t.replace("unsigned int", "unsigned")
    t = re.sub(r"\s*\*\s*", "*", t)
    return t


def split_param(p):
    """'const float* in9' -> 'const float*'; '(void)' и пусто -> None."""
    p = p.strip()
    if not p or p == "void":
        return None
    m = re.match(r"^(.*?)(\b[A-Za-z_]\w*)?$", p, flags=re.S)
    base, name = m.group(1), m.group(2)
    # имя параметра необязательно: 'int' целиком - это тип, а не имя
    if not base.strip():
        return norm_type(p)
    return norm_type(base)


def signatures(text, prefix, api=None):
    """{имя: (тип результата, [типы параметров])} для объявлений/определений функций с префиксом."""
    text = strip_comments(text)
    lead = (re.escape(api) + r"\s+") if api else r"(?:^|\n)\s*"
    pattern = re.compile(lead + r"((?:const\s+)?[A-Za-z_]\w*(?:\s+int)?\s*\*?)\s*(" + re.escape(prefix) +
                         r"\w+)\s*\(([^)]*)\)\s*([;{])")
    out = {}
    for m in pattern.finditer(text):
        ret, name, params, end = m.groups()
        if api is None and end != "{":
            continue  # в .cpp интересны определения
        if norm_type(ret) in ("return", "else"):
            continue
        types = [t for t in (split_param(p) for p in params.split(",")) if t is not None]
        out[name] = (norm_type(ret), types)
    return out


def python_bindings(folders, prefix):
    """Обращения к функциям моста в Python: {имя: {'argtypes': ..., 'restype': ..., 'used': [файл:строка]}}."""
    found = {}
    env = {"ctypes": ctypes, "POINTER": ctypes.POINTER}
    env.update({k: getattr(ctypes, k) for k in dir(ctypes) if k.startswith("c_")})
    problems = []
    for folder in folders:
        for dp, dirs, files in os.walk(os.path.join(ROOT, folder)):
            dirs[:] = [d for d in dirs if d not in ("venv", "__pycache__", ".git")]
            for fn in sorted(files):
                if not fn.endswith(".py"):
                    continue
                path = os.path.join(dp, fn)
                rel = os.path.relpath(path, ROOT).replace("\\", "/")
                try:
                    tree = ast.parse(open(path, encoding="utf-8").read())
                except SyntaxError as e:
                    problems.append("%s: не разбирается (%s)" % (rel, e))
                    continue
                # локальные сокращения (u32p = ctypes.POINTER(ctypes.c_uint); f32, i32 = ctypes.c_float, ctypes.c_int),
                # по порядку строк - чтобы вычислить таблицу привязок
                local = dict(env)
                assigns = [n for n in ast.walk(tree) if isinstance(n, ast.Assign) and len(n.targets) == 1]
                for node in sorted(assigns, key=lambda n: n.lineno):
                    target = node.targets[0]
                    try:
                        value = eval(compile(ast.Expression(node.value), rel, "eval"), dict(local))
                    except Exception:
                        continue
                    if isinstance(target, ast.Name):
                        local[target.id] = value
                    elif (isinstance(target, ast.Tuple) and isinstance(value, tuple) and
                            len(value) == len(target.elts) and all(isinstance(e, ast.Name) for e in target.elts)):
                        for e, v in zip(target.elts, value):
                            local[e.id] = v
                for node in ast.walk(tree):
                    if isinstance(node, ast.Attribute) and node.attr.startswith(prefix):
                        found.setdefault(node.attr, {"used": []})["used"].append("%s:%d" % (rel, node.lineno))
                    # имя строкой: self._has("xrsdk_x"), self._dump("xrsdk_x", ...)
                    if (isinstance(node, ast.Constant) and isinstance(node.value, str) and
                            re.fullmatch(re.escape(prefix) + r"\w+", node.value)):
                        found.setdefault(node.value, {"used": []})["used"].append("%s:%d" % (rel, node.lineno))
                    # таблица привязок: ("xrsdk_x", [argtypes], restype)
                    if (isinstance(node, ast.Tuple) and len(node.elts) == 3 and
                            isinstance(node.elts[0], ast.Constant) and isinstance(node.elts[0].value, str) and
                            node.elts[0].value.startswith(prefix)):
                        entry = found.setdefault(node.elts[0].value, {"used": []})
                        for key, expr in (("argtypes", node.elts[1]), ("restype", node.elts[2])):
                            try:
                                entry[key] = eval(compile(ast.Expression(expr), rel, "eval"), dict(local))
                                entry[key + "_at"] = "%s:%d" % (rel, node.lineno)
                            except Exception as e:
                                problems.append("%s:%d: %s.%s не вычисляется статически (%s)" %
                                                (rel, node.lineno, node.elts[0].value, key, e))
                    if not isinstance(node, ast.Assign):
                        continue
                    for target in node.targets:
                        if (isinstance(target, ast.Attribute) and target.attr in ("argtypes", "restype") and
                                isinstance(target.value, ast.Attribute) and target.value.attr.startswith(prefix)):
                            entry = found.setdefault(target.value.attr, {"used": []})
                            try:
                                value = eval(compile(ast.Expression(node.value), rel, "eval"), dict(local))
                            except Exception as e:  # выражение не из одних ctypes - сверить не можем
                                problems.append("%s:%d: %s.%s не вычисляется статически (%s)" %
                                                (rel, node.lineno, target.value.attr, target.attr, e))
                                continue
                            entry[target.attr] = value
                            entry[target.attr + "_at"] = "%s:%d" % (rel, node.lineno)
    return found, problems


def ctype_name(t):
    return "None" if t is None else getattr(t, "__name__", repr(t))


def matches(c_type, py_type):
    allowed = C_TYPES.get(c_type)
    if allowed is None:
        return None
    return any(py_type is a for a in allowed)


def check(bridge, verbose):
    problems = []
    header = signatures(read(bridge["header"]), bridge["prefix"], bridge["api"])
    source = signatures(read(bridge["source"]), bridge["prefix"])
    bound, py_problems = python_bindings(bridge["python"], bridge["prefix"])
    problems += py_problems
    tag = bridge["name"]

    if not header:
        problems.append("%s: в %s не найдено ни одного экспорта" % (tag, bridge["header"]))

    for name, sig in sorted(header.items()):
        if name not in source:
            problems.append("%s: %s объявлена в заголовке, но не определена в %s" % (tag, name, bridge["source"]))
        elif source[name] != sig:
            problems.append("%s: %s - заголовок %s(%s), реализация %s(%s)" % (
                tag, name, sig[0], ", ".join(sig[1]), source[name][0], ", ".join(source[name][1])))
    for name in sorted(set(source) - set(header)):
        problems.append("%s: %s определена в %s, но не объявлена в заголовке" % (tag, name, bridge["source"]))

    for name, entry in sorted(bound.items()):
        where = entry["used"][0] if entry["used"] else "?"
        if name not in header:
            problems.append("%s: Python зовёт %s (%s), в заголовке такой функции нет" % (tag, name, where))
            continue
        ret, params = header[name]
        for t in [ret] + params:
            if t not in C_TYPES:
                problems.append("%s: %s - тип C '%s' не описан в C_TYPES шлюза" % (tag, name, t))
        if "argtypes" not in entry:
            problems.append("%s: %s (%s) - не заданы argtypes (C: %s)" % (tag, name, where, ", ".join(params) or "void"))
        else:
            got = list(entry["argtypes"])
            if len(got) != len(params):
                problems.append("%s: %s (%s) - аргументов %d, в C %d (%s)" % (
                    tag, name, entry["argtypes_at"], len(got), len(params), ", ".join(params) or "void"))
            else:
                for i, (c, py) in enumerate(zip(params, got)):
                    if matches(c, py) is False:
                        problems.append("%s: %s (%s) - аргумент %d: C '%s', Python %s" % (
                            tag, name, entry["argtypes_at"], i + 1, c, ctype_name(py)))
        if "restype" not in entry:
            if ret != "int":  # int - значение по умолчанию ctypes, но явное лучше; не ошибка
                problems.append("%s: %s (%s) - не задан restype (C: %s)" % (tag, name, where, ret))
        elif matches(ret, entry["restype"]) is False:
            problems.append("%s: %s (%s) - результат: C '%s', Python %s" % (
                tag, name, entry["restype_at"], ret, ctype_name(entry["restype"])))

    unbound = sorted(set(header) - set(bound))
    print("%s: экспортов %d, определено %d, используется в Python %d, без привязки %d" % (
        tag, len(header), len(set(header) & set(source)), len(set(bound) & set(header)), len(unbound)))
    if verbose and unbound:
        print("  без привязки в Python: " + ", ".join(unbound))
    return problems


def main():
    verbose = "-v" in sys.argv[1:]
    problems = []
    for bridge in BRIDGES:
        problems += check(bridge, verbose)
    for p in problems:
        print("! " + p)
    print("sdk_abi_gate: %s" % ("ok" if not problems else "проблем: %d" % len(problems)))
    return min(len(problems), 255)


if __name__ == "__main__":
    sys.exit(main())
