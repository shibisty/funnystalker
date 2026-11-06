#!/usr/bin/env python3
"""Dependency map for the X-Ray source tree (architecture step 1).

Scans every #include under src/, attributes each file to a project, builds the
project -> project dependency graph and classifies every edge against the
TARGET layer order below (index 0 = top). A module may include only its own
layer or anything BELOW it. An include from a lower layer into a higher one is
an UPWARD dependency - exactly what the new architecture forbids.

Usage
  scan_includes.py                 write report/graph/baseline candidate to tools/deps/out/
  scan_includes.py --check         exit 1 if an upward include is not in the baseline
  scan_includes.py --write-baseline  (re)write tools/deps/upward_baseline.json from the tree

The layer table is the one editable thing here: move a project between layers
and re-run - the report follows.
"""
import argparse, json, os, re, sys
from collections import defaultdict

# ---- TARGET LAYERS (top -> bottom). Edit freely. ---------------------------
# Top to bottom. A project may include only from its own layer or below.
#  tools/entry  - hosts of the engine (SDK, exe, editors, offline tools)
#  game         - gameplay: xrGame + the entity definitions shared with utils
#  services     - engine-dependent services the game consumes (AI core)
#  framework    - engine-dependent toolkits the game is built from: the UI
#                 framework and gameplay physics (shells, characters, capture).
#                 Both need the engine (input, fonts, console, objects) and are
#                 needed by the game - a layer of its own, not a subsystem
#                 under the engine.
#  core         - xrEngine
#  subsystems   - what the engine drives through contracts: render, sound,
#                 collision, particles, script VM, network transport (+GameSpy)
#  platform     - xrCore/Common and the global environment table (xrAPI)
LAYERS = [
    ("tools",      ["Apps/xrSdk", "Apps/editors", "Tools", "Tools/xrAssets", "Tools/xrAssetsBuild", "Tools/xrCompress", "Tools/xrLC_Light", "Tests/xrTests"]),  # net399: xrTests - тесты, как инструмент
    ("entry",      ["Apps/xr_3da", "Apps/xrPreview", "Apps/xrServer", "Apps/xrFrame"]),  # net1172/1173: консольные сервер и кадр
    ("game",       ["Game/xrGame"]),
    ("services",   ["Game/xrAICore"]),
    # net1167: рендеры - модули над фреймворком (ссылаются на xrEngine проектом и включают его заголовки), как
    # xrPhysics и xrUICore; ниже xrEngine остаются звук, анимация, материалы, частицы, скрипты (их xrEngine линкует сам)
    ("framework",  ["Engine/UI/xrUI", "Engine/Physics/xrPhysics", "Engine/Sound/xrSound",  # net1175: звук - модуль над фреймворком
                    "Engine/Render/xrRender", "Engine/Render/xrRender/rhi", "Engine/Render/xrRenderGL",
                    "Engine/Render/xrRenderPC_GL", "Engine/Render/xrRender/pipeline", "Engine/Render/xrRender/dg",
                    "Engine/Render/xrRender/pipeline", "Engine/Render/xrRenderNull"]),
    ("core",       ["Engine/xrEngine"]),
    ("subsystems", ["Engine/xrEngine/api"]),  # net1167: интерфейсы фреймворка; net1168/1175: остальное - внутри xrEngine или над ним
    ("platform",   ["Core/xrCore"]),
    ("externals",  ["Externals"]),
]
SKIP_DIRS = {"packages", "dummy", ".git", "build", "bin"}
EXTS = {".h", ".hpp", ".inl", ".cpp", ".c", ".cxx", ".hxx"}
INC_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')

LAYER_OF = {}
for i, (_, projs) in enumerate(LAYERS):
    for p in projs:
        LAYER_OF[p] = i
LAYER_NAME = [n for n, _ in LAYERS]


# net1161 (A6): дерево src повторяет папки решения - проект лежит на глубине 2 (Core/xrCore) или 3 (Engine/Render/xrRender,
# Engine/Physics/xrPhysics); Engine/xrEngine/api - свой «проект» интерфейсов (бывш. Include/<x>, net1167)
CATEGORY_DIRS = ("Core", "Engine", "Game", "Apps", "Tools", "Tests")
SUBCATEGORY_DIRS = ("Engine/Render", "Engine/Physics", "Engine/Sound", "Engine/UI")

def project_of(rel):
    parts = rel.replace("\\", "/").split("/")
    if parts[0] == "Externals":
        return "Externals"
    if parts[0] in CATEGORY_DIRS and len(parts) > 2:
        two = parts[0] + "/" + parts[1]
        # net1167 (F1b): интерфейсы фреймворка (бывш. Include/*) - свой «проект» ниже подсистем: их включают
        # рендеры, звук, анимация, а сам xrEngine стоит выше них
        if two == "Engine/xrEngine" and len(parts) > 3 and parts[2] == "api":
            return "Engine/xrEngine/api"
        if two in SUBCATEGORY_DIRS and len(parts) > 3:
            return two + "/" + parts[2]
        return two
    return parts[0]


def walk_sources(root, rel_prefix=""):
    out = []
    for dp, dns, fns in os.walk(root):
        dns[:] = [d for d in dns if d not in SKIP_DIRS]
        for fn in fns:
            if os.path.splitext(fn)[1].lower() in EXTS:
                full = os.path.join(dp, fn)
                rel = os.path.relpath(full, root).replace("\\", "/")
                out.append((full, (rel_prefix + rel) if rel_prefix else rel))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    ap.add_argument("--out", default=None)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--write-baseline", action="store_true")
    ap.add_argument("--examples", type=int, default=6)
    a = ap.parse_args()

    repo = os.path.abspath(a.repo)
    src = os.path.join(repo, "src")
    ext = os.path.join(repo, "Externals")
    outdir = a.out or os.path.join(repo, "tools", "deps", "out")
    baseline_path = os.path.join(repo, "tools", "deps", "upward_baseline.json")

    files = walk_sources(src)                       # (abs, rel-from-src)
    ext_files = walk_sources(ext, "Externals/")      # for resolution only

    # Everything is matched case-insensitively so Windows (case-insensitive FS)
    # and Linux produce the same graph and the same baseline keys.
    known = {}                                      # rel(lower) -> project
    by_base = defaultdict(set)                      # basename(lower) -> {rel(lower)}
    for _, rel in files:
        rl = rel.lower()
        known[rl] = project_of(rel)
        by_base[os.path.basename(rl)].add(rl)
    ext_known = set(rel.lower() for _, rel in ext_files)

    def resolve(abs_file, rel_file, inc, angle=False):
        inc = inc.replace("\\", "/")
        proj = project_of(rel_file)
        proj_dir = os.path.join(src, *proj.split("/")) if proj != "Externals" else None
        cands = [os.path.normpath(os.path.join(os.path.dirname(abs_file), inc)),
                 os.path.normpath(os.path.join(src, inc))]
        if proj_dir:
            cands.append(os.path.normpath(os.path.join(proj_dir, inc)))
        cands.append(os.path.normpath(os.path.join(ext, inc)))
        cands.append(os.path.normpath(os.path.join(repo, inc)))
        for c in cands:
            try:
                r = os.path.relpath(c, src).replace("\\", "/").lower()
            except ValueError:
                continue
            if r in known:
                return known[r], r, False
            try:
                re_ = os.path.relpath(c, repo).replace("\\", "/").lower()
            except ValueError:
                continue
            if re_ in ext_known:
                return "Externals", re_, False
        # bare name: unique owner elsewhere in src? (never for <...> - those are
        # system/external headers; a same-named shim in utils/ must not count)
        if angle:
            return None, None, False
        base = os.path.basename(inc).lower()
        owners = {known[r] for r in by_base.get(base, ()) if r.endswith(inc.lower())}
        owners.discard(proj)
        if len(owners) == 1:
            return next(iter(owners)), None, False
        if len(owners) > 1:
            return None, None, True   # ambiguous
        return None, None, False      # system / unresolved

    edges = defaultdict(lambda: defaultdict(list))   # from -> to -> [(rel,line,inc)]
    ambiguous = []
    files_per_proj = defaultdict(int)
    for abs_file, rel in files:
        proj = known[rel.lower()]
        files_per_proj[proj] += 1
        try:
            with open(abs_file, "r", encoding="utf-8", errors="replace") as fh:
                for ln, line in enumerate(fh, 1):
                    m = INC_RE.match(line)
                    if not m:
                        continue
                    inc = m.group(2).strip()
                    to, _, amb = resolve(abs_file, rel, inc, angle=(m.group(1) == "<"))
                    if amb:
                        ambiguous.append((rel, ln, inc))
                        continue
                    if to and to != proj:
                        edges[proj][to].append((rel, ln, inc))
        except OSError:
            pass

    def cls(frm, to):
        lf, lt = LAYER_OF.get(frm), LAYER_OF.get(to)
        if lf is None or lt is None:
            return "unassigned"
        if lf < lt:
            return "down"
        if lf == lt:
            return "same"
        return "UP"

    upward_keys = set()
    for frm, tos in edges.items():
        for to, refs in tos.items():
            if cls(frm, to) == "UP":
                for rel, _, inc in refs:
                    upward_keys.add(f"{rel.lower()} -> {to}")

    # ---------------- check / baseline modes ----------------
    if a.write_baseline:
        os.makedirs(os.path.dirname(baseline_path), exist_ok=True)
        with open(baseline_path, "w", encoding="utf-8") as fh:
            json.dump(sorted(upward_keys), fh, indent=1, ensure_ascii=False)
        print(f"baseline written: {len(upward_keys)} upward file->project pairs -> {baseline_path}")
        return 0

    if a.check:
        base = set()
        if os.path.exists(baseline_path):
            with open(baseline_path, encoding="utf-8") as fh:
                base = set(json.load(fh))
        new = sorted(upward_keys - base)
        fixed = sorted(base - upward_keys)
        if fixed:
            print(f"[deps] {len(fixed)} baseline upward include(s) no longer present - "
                  f"run --write-baseline to lock the gain")
        if new:
            print(f"[deps] ERROR: {len(new)} NEW upward include(s) (lower layer -> higher layer):")
            for k in new:
                print("   ", k)
            print("[deps] fix the include, or move the project in tools/deps/scan_includes.py LAYERS.")
            return 1
        print(f"[deps] OK: no new upward includes ({len(upward_keys)} known, baselined)")
        # net1179 (G1a): граница механизм/домен внутри xrGame - тот же храповик, свой baseline
        try:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import game_layers
            return game_layers.main_check()
        except Exception as e:  # сторож не должен валить сборку своей ошибкой
            print(f"[game] WARNING: game_layers check skipped: {e}")
            return 0

    # ---------------- full report ----------------
    os.makedirs(outdir, exist_ok=True)
    projs = sorted(set(list(files_per_proj) + [t for tos in edges.values() for t in tos]),
                   key=lambda p: (LAYER_OF.get(p, 99), p))

    graph = {"layers": LAYER_NAME,
             "projects": {p: {"layer": LAYER_NAME[LAYER_OF[p]] if p in LAYER_OF else None,
                              "files": files_per_proj.get(p, 0)} for p in projs},
             "edges": []}
    for frm, tos in edges.items():
        for to, refs in tos.items():
            graph["edges"].append({"from": frm, "to": to, "count": len(refs), "class": cls(frm, to)})
    with open(os.path.join(outdir, "deps_graph.json"), "w", encoding="utf-8") as fh:
        json.dump(graph, fh, indent=1, ensure_ascii=False)

    # DOT
    with open(os.path.join(outdir, "deps.dot"), "w", encoding="utf-8") as fh:
        fh.write("digraph deps {\n rankdir=TB; node [shape=box, fontname=Helvetica];\n")
        for i, name in enumerate(LAYER_NAME):
            members = [p for p in projs if LAYER_OF.get(p) == i]
            if members:
                fh.write(f' subgraph cluster_{i} {{ label="{name}"; style=dashed;\n')
                for p in members:
                    fh.write(f'  "{p}";\n')
                fh.write(" }\n")
        for e in graph["edges"]:
            style = {"UP": 'color=red, penwidth=2', "same": 'color=gray60, style=dashed',
                     "down": 'color=gray30', "unassigned": 'color=orange'}[e["class"]]
            fh.write(f' "{e["from"]}" -> "{e["to"]}" [label="{e["count"]}", {style}];\n')
        fh.write("}\n")

    # Markdown report
    L = []
    L.append("# Dependency map (src/)\n")
    L.append(f"Files scanned: {len(files)}. Layers (top→bottom): " + " → ".join(LAYER_NAME) + "\n")
    up_total = sum(len(r) for f_, tos in edges.items() for t, r in tos.items() if cls(f_, t) == "UP")
    up_pairs = sum(1 for f_, tos in edges.items() for t in tos if cls(f_, t) == "UP")
    L.append(f"**Upward dependencies: {up_pairs} project pairs, {up_total} include lines, "
             f"{len(upward_keys)} distinct file→project pairs.**\n")

    L.append("## Projects\n")
    L.append("| project | layer | files | depends on (down) | same layer | UPWARD (violations) |")
    L.append("|---|---|---:|---|---|---|")
    for p in projs:
        tos = edges.get(p, {})
        down = ", ".join(f"{t}({len(r)})" for t, r in sorted(tos.items()) if cls(p, t) == "down")
        same = ", ".join(f"{t}({len(r)})" for t, r in sorted(tos.items()) if cls(p, t) == "same")
        up = ", ".join(f"**{t}({len(r)})**" for t, r in sorted(tos.items()) if cls(p, t) == "UP")
        layer = LAYER_NAME[LAYER_OF[p]] if p in LAYER_OF else "UNASSIGNED"
        L.append(f"| {p} | {layer} | {files_per_proj.get(p,0)} | {down} | {same} | {up} |")

    L.append("\n## Upward dependencies (lower layer → higher layer)\n")
    L.append("Each is a debt item for the layering work. Examples are `file:line: include`.\n")
    ups = [(f_, t, r) for f_, tos in edges.items() for t, r in tos.items() if cls(f_, t) == "UP"]
    ups.sort(key=lambda x: -len(x[2]))
    for frm, to, refs in ups:
        L.append(f"### {frm} → {to}  ({len(refs)} includes, "
                 f"{LAYER_NAME[LAYER_OF[frm]]} → {LAYER_NAME[LAYER_OF[to]]})\n")
        by_inc = defaultdict(list)
        for rel, ln, inc in refs:
            by_inc[inc].append((rel, ln))
        for inc, where in sorted(by_inc.items(), key=lambda kv: -len(kv[1])):
            ex = "; ".join(f"{r}:{l}" for r, l in where[:a.examples])
            more = f" … +{len(where)-a.examples}" if len(where) > a.examples else ""
            L.append(f"- `{inc}` ×{len(where)} — {ex}{more}")
        L.append("")

    unassigned = [p for p in projs if p not in LAYER_OF]
    if unassigned:
        L.append("## Unassigned projects (add to LAYERS)\n")
        L.append(", ".join(unassigned) + "\n")
    if ambiguous:
        L.append(f"## Ambiguous bare includes (not counted): {len(ambiguous)}\n")
        for rel, ln, inc in ambiguous[:40]:
            L.append(f"- {rel}:{ln}: `{inc}`")
        if len(ambiguous) > 40:
            L.append(f"- … +{len(ambiguous)-40}")

    with open(os.path.join(outdir, "deps_report.md"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(L) + "\n")
    print(f"report: {os.path.join(outdir, 'deps_report.md')}")
    print(f"upward: {up_pairs} pairs / {up_total} includes / {len(upward_keys)} file->project keys")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception:  # noqa: BLE001 - a tool bug must be visible in the build log, not silent
        import traceback
        print("[deps] INTERNAL ERROR in scan_includes.py:")
        traceback.print_exc()
        sys.exit(2)
