#!/usr/bin/env python3
"""Перенос файлов корня src/xrGame по доменам (doc/xrgame_layout.md, net326+).

    python tools/refactor/move_xrgame.py utils net debug      # перенести пачку (префиксы папок)
    python tools/refactor/move_xrgame.py --dry-run utils      # только отчёт

Таблица - tools/refactor/xrgame_layout.tsv (файл корня -> папка). Для каждого #include "..." во
всём src/ цель ищется так же, как у компилятора (папка файла, затем пути проекта: у xrGame и
xrServerEntities - src/xrGame, src, src/xrServerEntities; у остальных - src), до и после
переноса. Если после переноса путь указывает не туда же (цель переехала, файл переехал и путь
был относительным) - пишется путь от корня xrGame ("actor/Actor.h"), из других проектов -
"xrGame/...". Любое включение, которое не удаётся сохранить, - ошибка, ничего не пишется.
Правятся CMakeLists.txt, xrGame.vcxproj, xrGame.vcxproj.filters (виртуальные папки VS не
меняются). Отчёт - tools/refactor/moves.log.
"""
import argparse
import os
import posixpath
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXTS = (".cpp", ".h", ".hpp", ".inl", ".c", ".cxx", ".hxx", ".ipp")
INC = re.compile(rb'^([ \t]*#[ \t]*include[ \t]*")([^"\r\n]+)(")', re.M)
GAME = "src/xrGame"
GAME_LIKE = ("src/xrGame/", "src/xrServerEntities/")


def rel(p):
    return os.path.relpath(p, ROOT).replace(os.sep, "/")


def universe():
    out = []
    for dp, dirs, files in os.walk(os.path.join(ROOT, "src")):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for f in files:
            if f.lower().endswith(EXTS):
                out.append(rel(os.path.join(dp, f)))
    return out


def inc_dirs(path):
    if path.startswith(GAME_LIKE):
        return ["src/xrGame", "src", "src/xrServerEntities"]
    return ["src"]


class Layout:
    def __init__(self, files):
        self.low = {f.lower(): f for f in files}

    def resolve(self, path, text):
        text = text.replace("\\", "/")
        for d in [posixpath.dirname(path)] + inc_dirs(path):
            cand = posixpath.normpath(posixpath.join(d, text))
            hit = self.low.get(cand.lower())
            if hit:
                return hit
        return None


def load_map(prefixes):
    moves = {}
    tsv = os.path.join(ROOT, "tools", "refactor", "xrgame_layout.tsv")
    for line in open(tsv, encoding="utf-8"):
        f, t = line.rstrip("\n").split("\t")[:2]
        if t == "." or not any(t == p or t.startswith(p + "/") for p in prefixes):
            continue
        old = f"{GAME}/{f}"
        new = f"{GAME}/{t}/{f}"
        if os.path.exists(os.path.join(ROOT, old)):
            moves[old] = new
        elif not os.path.exists(os.path.join(ROOT, new)):
            sys.exit(f"! {old}: нет ни в корне, ни в {t}/")
    return moves


def plan(moves, files):
    before = Layout(files)
    after_files = [moves.get(f, f) for f in files]
    after = Layout(after_files)
    edits, errors, expect = {}, [], []
    for fo in files:
        fn = moves.get(fo, fo)
        data = open(os.path.join(ROOT, fo), "rb").read()
        changed = False

        def fix(m):
            nonlocal changed
            text = m.group(2).decode("latin-1")
            t_old = before.resolve(fo, text)
            if not t_old:
                return m.group(0)
            want = moves.get(t_old, t_old)
            if after.resolve(fn, text) == want:
                expect.append((fn, text, want))
                return m.group(0)
            cands = []
            if fn.startswith(GAME_LIKE) and want.startswith(GAME + "/"):
                cands.append(posixpath.relpath(want, GAME))
            if want.startswith("src/"):
                cands.append(posixpath.relpath(want, "src"))
            cands.append(posixpath.relpath(want, posixpath.dirname(fn)))
            for c in cands:
                if after.resolve(fn, c) == want:
                    changed = True
                    expect.append((fn, c, want))
                    return m.group(1) + c.encode("latin-1") + m.group(3)
            errors.append(f"{fo}: #include \"{text}\" -> {want}: нет пути")
            return m.group(0)

        new = INC.sub(fix, data)
        if changed:
            edits[fo] = new
    return edits, errors, expect


def patch_build(moves, dry):
    game_rel = {o[len(GAME) + 1:]: n[len(GAME) + 1:] for o, n in moves.items()}
    report = []
    cm = os.path.join(ROOT, GAME, "CMakeLists.txt")
    data = open(cm, "rb").read()
    n = 0
    for o, nw in game_rel.items():
        pat = re.compile(rb"^([ \t]+#?)" + re.escape(o.encode()) + rb"([ \t]*\r?)$", re.M)
        data, k = pat.subn(lambda m: m.group(1) + nw.encode() + m.group(2), data)
        n += k
    report.append(f"CMakeLists.txt: {n}")
    if not dry:
        open(cm, "wb").write(data)
    for name in ("xrGame.vcxproj", "xrGame.vcxproj.filters"):
        p = os.path.join(ROOT, GAME, name)
        data = open(p, "rb").read()
        n = 0
        for o, nw in game_rel.items():
            pat = re.compile(rb'Include="' + re.escape(o.encode()) + rb'"', re.I)
            repl = b'Include="' + nw.replace("/", "\\").encode() + b'"'
            data, k = pat.subn(lambda m, r=repl: r, data)
            n += k
        report.append(f"{name}: {n}")
        if not dry:
            open(p, "wb").write(data)
    return report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("prefixes", nargs="+")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--skip-locked", action="store_true", help="файлы, открытые на запись другим процессом, - пропустить (правка вручную)")
    a = ap.parse_args()
    moves = load_map(a.prefixes)
    files = universe()
    edits, errors, expect = plan(moves, files)
    print(f"files to move: {len(moves)}, sources to edit: {len(edits)}")
    if errors:
        print("\n".join(errors[:50]))
        sys.exit(f"! {len(errors)} includes cannot be kept - nothing written")
    report = patch_build(moves, True)
    print("\n".join(report))
    game_rel = {o[len(GAME) + 1:] for o in moves}
    cm = open(os.path.join(ROOT, GAME, "CMakeLists.txt"), encoding="utf-8", errors="replace").read()
    vx = open(os.path.join(ROOT, GAME, "xrGame.vcxproj"), encoding="utf-8", errors="replace").read().lower()
    print("not in CMake:", sorted(f for f in game_rel if not re.search(r"^\s+" + re.escape(f) + r"\s*$", cm, re.M)))
    print("not in vcxproj:", sorted(f for f in game_rel if f'include="{f.lower()}"' not in vx))
    if a.dry_run:
        return
    # net327: сначала проверить, что всё записывается (прогон пачки 2: UIRankingWnd.cpp занят -
    # записано 466 из 476, переносов не было)
    locked = []
    for f in list(edits) + list(moves):
        try:
            with open(os.path.join(ROOT, f), "r+b"):
                pass
        except OSError:
            locked.append(f)
    if locked:
        print("locked:", locked)
        if any(f in moves for f in locked) or not a.skip_locked:
            sys.exit("! файлы заняты - ничего не записано (закройте их или --skip-locked для правок)")
        for f in locked:
            edits.pop(f, None)
            print(f"! {f}: не записан - нужна ручная правка")
    for fo, data in edits.items():
        open(os.path.join(ROOT, fo), "wb").write(data)
    for o, n in sorted(moves.items()):
        os.makedirs(os.path.dirname(os.path.join(ROOT, n)), exist_ok=True)
        os.rename(os.path.join(ROOT, o), os.path.join(ROOT, n))
    patch_build(moves, False)
    with open(os.path.join(ROOT, "tools", "refactor", "moves.log"), "a", encoding="utf-8") as log:
        log.write(f"# {' '.join(a.prefixes)}: {len(moves)} files, {len(edits)} sources edited\n")
        for o, n in sorted(moves.items()):
            log.write(f"{o}\t{n}\n")
    # проверка после записи: каждое включение, найденное до переноса, - там же, где ожидалось
    lay = Layout(universe())
    bad = [(f, t, w) for f, t, w in expect if lay.resolve(f, t) != w]
    for f, t, w in bad[:30]:
        print(f"! {f}: \"{t}\" -> {lay.resolve(f, t)} (want {w})")
    print(f"checked {len(expect)} includes, {len(bad)} wrong")
    print("done")


if __name__ == "__main__":
    main()
