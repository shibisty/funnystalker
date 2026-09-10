#!/usr/bin/env python3
"""Inventory of the engine binding surface used by Lua scripts.

Reads lua_help.script (the engine's own dump of luabind exports) to learn
which methods belong to which C++ class, then walks the given scripts and
counts every `receiver:method(` and `namespace.func(` call.

Every method name is classified against the export table:
  go     - exists on game_object (client-side object) only
  se     - exists on the cse_alife_* chain (server entity) only
  both   - same name on both sides
  lua    - not an engine export at all (call into another script module or a
           Lua class method)

The receiver name is also used as a hint, because a bare name can't be
resolved statically: `se_obj`, `sobj`, `server_obj`, `alife():object(...)`
read as server side, everything else as whatever the export table says.

Usage: scan_scripts.py --help-file lua_help.script [--set behaviour|all | --only a,b,c] scripts_dir
"""
import argparse
import collections
import os
import re
import sys

CLASS_RE = re.compile(r"^C\+\+ class (\w+)(?: : ([\w,]+))?\s*\{")
FUNC_RE = re.compile(r"^\s*function (\w+)\s*\(")
PROP_RE = re.compile(r"^\s*property (\w+);")
NS_RE = re.compile(r"^\s*namespace (\w*)\s*\{")

METHOD_CALL_RE = re.compile(r"([A-Za-z_][\w\.\(\)]*?):(\w+)\s*\(")
NS_CALL_RE = re.compile(r"(?<![\w:\.])(level|game|alife\(\)|relation_registry|db|game_graph\(\)|ini_file)[\.:](\w+)\s*\(")

SERVER_RECEIVER_HINTS = ("se_", "sobj", "server", "sim_", "squad", "smart", "alife()", "board")

BEHAVIOUR_SET = [
    "bind_stalker", "bind_monster", "xr_logic", "xr_motivator", "xr_abuse", "xr_camper",
    "xr_combat", "xr_combat_camper", "xr_combat_ignore", "xr_combat_monolith",
    "xr_combat_zombied", "xr_companion", "xr_cover", "xr_danger", "xr_death",
    "xr_guide", "xr_gulag", "xr_heli_hunter", "xr_hit", "xr_kamp", "xr_meet",
    "xr_patrol", "xr_reach_task", "xr_remark", "xr_sleeper", "xr_smartcover",
    "xr_sound", "xr_sounds", "xr_state", "xr_surge_hide", "xr_use", "xr_walker",
    "xr_wounded", "xr_zones", "post_combat_idle", "stalker_generic", "move_mgr",
    "state_mgr", "state_mgr_animation", "state_mgr_animation_list",
    "state_mgr_animstate", "state_mgr_bodystate", "state_mgr_direction",
    "state_mgr_goap", "state_mgr_mental", "state_mgr_movement", "state_mgr_weapon",
    "state_lib", "xr_conditions", "xr_effects", "xr_info",
]


def parse_help(path):
    classes = {}      # name -> (bases, methods)
    namespaces = collections.defaultdict(set)
    cur = None
    ns_stack = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = CLASS_RE.match(line)
            if m:
                cur = m.group(1)
                bases = m.group(2).split(",") if m.group(2) else []
                classes[cur] = (bases, set())
                continue
            m = NS_RE.match(line)
            if m:
                ns_stack.append(m.group(1) or "_G")
                cur = None
                continue
            if line.startswith("};") or line.strip() == "};":
                if cur:
                    cur = None
                elif ns_stack:
                    ns_stack.pop()
                continue
            m = FUNC_RE.match(line) or PROP_RE.match(line)
            if m:
                if cur:
                    classes[cur][1].add(m.group(1))
                elif ns_stack:
                    namespaces[ns_stack[-1]].add(m.group(1))
    return classes, namespaces


def all_methods(classes, name, seen=None):
    seen = seen or set()
    if name in seen or name not in classes:
        return set()
    seen.add(name)
    bases, methods = classes[name]
    out = set(methods)
    for b in bases:
        out |= all_methods(classes, b, seen)
    return out


def strip_comments(src):
    src = re.sub(r"--\[\[.*?\]\]", "", src, flags=re.S)
    return "\n".join(l.split("--", 1)[0] for l in src.splitlines())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--help-file", required=True)
    ap.add_argument("--set", default="behaviour", choices=["behaviour", "all"])
    ap.add_argument("--only", help="comma-separated module names instead of --set")
    ap.add_argument("scripts_dir")
    args = ap.parse_args()

    classes, namespaces = parse_help(args.help_file)
    go = all_methods(classes, "game_object")
    se = set()
    for c in classes:
        if c.startswith("cse_"):
            se |= all_methods(classes, c)
    sim = all_methods(classes, "alife_simulator")

    def classify(method, receiver):
        in_go, in_se = method in go, method in se
        server_hint = any(h in receiver for h in SERVER_RECEIVER_HINTS)
        if receiver.endswith("alife()") and method in sim:
            return "sim"
        if server_hint and in_se:
            return "se"
        if in_go and in_se:
            return "se" if server_hint else "both"
        if in_go:
            return "go"
        if in_se:
            return "se"
        if method in sim:
            return "sim"
        return "lua"

    files = sorted(f for f in os.listdir(args.scripts_dir) if f.endswith(".script"))
    if args.only:
        only = set(args.only.split(","))
        files = [f for f in files if f[:-7] in only]
    elif args.set == "behaviour":
        files = [f for f in files if f[:-7] in BEHAVIOUR_SET]

    per_file = {}
    totals = collections.Counter()
    method_use = collections.defaultdict(collections.Counter)   # (cls, method) -> file -> n
    ns_use = collections.defaultdict(collections.Counter)
    for fn in files:
        with open(os.path.join(args.scripts_dir, fn), encoding="cp1251", errors="replace") as f:
            src = strip_comments(f.read())
        counts = collections.Counter()
        for m in METHOD_CALL_RE.finditer(src):
            recv, meth = m.group(1), m.group(2)
            cls = classify(meth, recv)
            counts[cls] += 1
            method_use[(cls, meth)][fn] += 1
        for m in NS_CALL_RE.finditer(src):
            ns, fnname = m.group(1), m.group(2)
            counts["ns:" + ns] += 1
            ns_use[(ns, fnname)][fn] += 1
        per_file[fn] = counts
        totals.update(counts)

    print(f"files: {len(files)}  set={args.set}")
    print(f"game_object methods exported: {len(go)}  cse_* union: {len(se)}  overlap: {len(go & se)}")
    print()
    print(f"{'file':34} {'go':>5} {'both':>5} {'se':>5} {'sim':>4} {'lua':>5} {'level':>6} {'db':>4} {'alife':>6}")
    for fn in files:
        c = per_file[fn]
        print(f"{fn[:-7]:34} {c['go']:5} {c['both']:5} {c['se']:5} {c['sim']:4} {c['lua']:5} "
              f"{c['ns:level']:6} {c['ns:db']:4} {c['ns:alife()']:6}")
    print(f"{'TOTAL':34} {totals['go']:5} {totals['both']:5} {totals['se']:5} {totals['sim']:4} {totals['lua']:5} "
          f"{totals['ns:level']:6} {totals['ns:db']:4} {totals['ns:alife()']:6}")

    def dump(title, cls, limit=None):
        rows = [(sum(fc.values()), meth, len(fc), fc) for (c, meth), fc in method_use.items() if c == cls]
        rows.sort(reverse=True)
        print()
        print(f"== {title}: {len(rows)} distinct, {sum(r[0] for r in rows)} calls")
        for n, meth, nfiles, fc in rows[:limit]:
            top = ", ".join(f"{f[:-7]}:{k}" for f, k in fc.most_common(3))
            print(f"  {n:5}  {meth:36} files={nfiles:2}  {top}")

    dump("game_object ONLY (no server-side equivalent by name)", "go")
    dump("BOTH sides by name", "both")
    dump("server entity (cse_*)", "se")
    dump("alife_simulator", "sim")

    print()
    print("== namespace calls")
    rows = sorted(((sum(fc.values()), ns, fnname, len(fc)) for (ns, fnname), fc in ns_use.items()), reverse=True)
    for n, ns, fnname, nfiles in rows:
        exported = "" if fnname in namespaces.get(ns.rstrip("()"), set()) or ns in ("db", "alife()", "game_graph()") else "  (not in lua_help)"
        print(f"  {n:5}  {ns}.{fnname:32} files={nfiles:2}{exported}")


if __name__ == "__main__":
    main()
