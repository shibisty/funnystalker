# tools/deps — dependency map and layering guard

Step 1 of the X-Ray Next architecture work: measure the real dependency graph
before changing it, and stop it from getting worse while it is being fixed.

## What is here

- `scan_includes.py` — scans every `#include` under `src/`, attributes files to
  projects, builds the project→project graph and classifies each edge against
  the target layer order (`LAYERS` at the top of the script; edit it to move a
  project between layers).
- `upward_baseline.json` — the known upward (lower layer → higher layer)
  `file -> project` pairs. This is the debt list. It only ever shrinks.
- `out/` — generated: `deps_report.md` (human), `deps_graph.json` (machine),
  `deps.dot` (Graphviz: `dot -Tsvg deps.dot -o deps.svg`).

## Commands

    python tools/deps/scan_includes.py                  # full report into out/
    python tools/deps/scan_includes.py --check          # 0 = no NEW upward includes, 1 = fail
    python tools/deps/scan_includes.py --write-baseline # lock the current state as the baseline

## Build guard

`xrCore.vcxproj` runs `--check` as a PreBuildEvent (before the git-info step).
A new include from a lower layer into a higher one fails the build and prints
the offending `file -> project`. Fix the include, or — if the project is
genuinely misplaced — move it in `LAYERS` and re-run `--write-baseline`.

When you remove an upward include, `--check` reports that a baseline entry is
gone; run `--write-baseline` to lock the gain so it cannot come back.

Rules: a project may include only its own layer or anything below. Skipping
layers downward is allowed; nothing may include upward.

## Editing the PreBuildEvent (two MSBuild traps)

- `&` must be written `&amp;` inside the `.vcxproj` XML (`2>&1` → `2>&amp;1`).
- MSBuild unescapes `%XX` when XX are two hex digits: `%DEPS_DIR%` becomes
  `ÞPS_DIR%` (`%DE` = 0xDE). Name variables so the character after `%` is not
  a hex digit — that is why they are `GUARD_*`, not `DEPS_*`.
