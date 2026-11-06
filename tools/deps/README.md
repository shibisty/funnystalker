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

## Layers (top to bottom) and the state after step 2

| layer      | projects                                                        |
|------------|-----------------------------------------------------------------|
| tools      | xrSdk, editors, utils                                           |
| entry      | xr_3da, xrPreview                                               |
| game       | xrGame, xrServerEntities                                        |
| services   | xrAICore                                                        |
| framework  | xrUICore, xrPhysics — engine-dependent toolkits the game is built from |
| core       | xrEngine                                                        |
| subsystems | Layers/xrRender*, Include/xrRender, Include/xrEngine, xrScriptEngine, xrSound, xrParticles, xrMaterialSystem, xrCDB, xrNetServer, xrGameSpy |
| platform   | xrCore, xrCommon, Common, Layers/xrAPI, Include/xrAPI           |

Step 2 (architecture roadmap) ended with **0 upward includes**, so the baseline
is empty and `--check` now means "none allowed". Definitions shared across
layers live where their *lowest* consumer can see them: renderer/engine
contracts in `Include/xrRender` and `Include/xrEngine` (host interface,
plain-data structs, the `*_space.h` enum headers, `GameTypes.h`), collision
contracts in `xrCDB` (`ICollisionForm`, `ICollidable`), physics net state in
`xrPhysics`, shared file formats in `Common` (`LevelStructure.hpp`, `R_light.h`).
Old paths are kept as one-line stubs.

Link-level check: `link_deps.py <consumer.lib> <provider.lib>` lists the
symbols one static library needs from another (needs objects built without
`/GL`; Release uses LTCG, so run it on a build with WholeProgramOptimization
off for the libraries under test).

## Editing the PreBuildEvent (two MSBuild traps)

- `&` must be written `&amp;` inside the `.vcxproj` XML (`2>&1` → `2>&amp;1`).
- MSBuild unescapes `%XX` when XX are two hex digits: `%DEPS_DIR%` becomes
  `ÞPS_DIR%` (`%DE` = 0xDE). Name variables so the character after `%` is not
  a hex digit — that is why they are `GUARD_*`, not `DEPS_*`.

## game_layers.py (net1179, G1a)

Граница «механизм / домен» внутри `xrGame` (план `doc/game_plan.md`). `python3 tools/deps/game_layers.py` - отчёт
`out/game_layers.md` (швы MECH→DOMAIN по целям, парам каталогов, файлам); `--check` - новые швы валят сборку (зовётся из
`scan_includes.py --check`); `--write-baseline` - зафиксировать снятые швы в `game_layers_baseline.json`. Разметка
каталогов - списки `MECH`, `MECH_FILES`, `MECH_DIR_FILES`, `FILE_OVERRIDE` в самом скрипте. `g1_scope.py <каталоги>` -
замкнутость набора каталогов (что он включает из остатка xrGame).

