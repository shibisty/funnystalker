# Tools, SDK, testing and CI

> **Status:** active; test coverage grows bottom-up by module layer, SDK and benches in daily use · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20)
> Languages: **English** · [Русский](../ru/tools.md) · [Українська](../ua/tools.md)

## Summary

Everything around the engine that is not the engine itself: the Python/PyQt6 SDK that embeds the engine into a Qt
window (`sdk-python/` + the C ABI libraries `xrSdk` and `xrPreview`), the console server `xrServer`, the offscreen
frame tool `xrFrame` (single frame, frame-on-demand `--serve` mode, scripted `--bench` stands), the PyQt5 `NewLauncher`,
the unit tests (`xrTests`, doctest), static gates and GitHub Actions CI, the render/UI bench stands (`stand*.bat`,
`tools/bench`), and the dependency/layer scanners (`tools/deps`).

Main choices: the main platform is Windows x64, Visual Studio 2022 (v143), built via `src/engine.sln`; third-party code
is git submodules in `Externals/`; CMake is kept for Linux and is a manual, non-blocking CI job. Tests are a single
doctest executable split into named suites (`-ts=...`). Anything that needs a GPU, game data or a running level is a
bench or a manual checklist, not CI. Since net1402 coverage is raised bottom-up through the module layers (xrCore,
xrEngine, xrAICore, xrGame outside `mp/`, xrRenderNG); engine bugs found while writing tests are fixed in the same step.

## Code map

| Path | What |
|---|---|
| `src/engine.sln` | Main Windows solution (45 projects after net773, 28 of them own). CMake root: `CMakeLists.txt`, `cmake/` |
| `src/Apps/xrSdk/` | `xrSdk.dll` - C ABI (`xrSdk.h`, 136 `xrsdk_*` mentions) that lets a host (Python/ctypes) own the window and the frame loop |
| `src/Apps/xrPreview/` | `xrPreview` - model preview library (`ogf.cpp`, `xrPreview.h`, `xrp_*`): parses .ogf/.omf, skeleton, animation, GPU data; draws nothing |
| `src/Apps/xrServer/` | `xrServer.exe` - console server (net1172): no window, null renderer, log to stdout, console commands from stdin |
| `src/Apps/xrFrame/` | `xrFrame.exe` - frame without a screen (net1173, F5.2): `--level --pos --hpb --look --npc --visual --serve --bench --hud` |
| `src/Apps/xr_3da/` | the game executable (`xrEngine`), SDK mode `-sdk` (ImGui panel and editing tools) |
| `src/Apps/editors/xrSdkControls/` | old C# editor controls; the C++/CLI weather editor (`xrWeatherEditor`, `xrWeatherEngine`) was removed from the solution in net773 |
| `src/Tests/xrTests/` | doctest tests: 57 `.cpp` files, 473 `TEST_CASE` occurrences by grep (counted 2026-12-10, not a run result); `main.cpp`, `ai_test_data.h`, `ai_test_space.h` |
| `sdk-python/` | PyQt6 SDK: `main.py`, `xray_sdk.py` (ctypes over xrSdk), `xray_preview.py`, `selfcheck.py`, `sdk/` (panels, zones, stages menu, GL model view, loading cache), `tests/` |
| `NewLauncher/` | PyQt5 launcher (`main.py`, `config.py`, `ui/`, `resources/`, `launcher.spec` for PyInstaller) |
| `stand.bat`, `stand_diag.bat`, `stand_hang.bat`, `stand_tests.bat`, `stand_ui.bat` | one-command stands (repo root) |
| `tools/bench/` | `*.bench` scripts, `bench_report.py`, `pair_check.py`, `ui_check.py`, `last_*.txt` reports |
| `tools/ci/` | `gates.py`, `sdk_abi_gate.py`, `luacheck_gate.py`, `run_checks.py`, `baseline/` (`gates.json`, `luacheck.txt`) |
| `tools/deps/` | include/layer scanners: `scan_includes.py`, `game_layers.py`, `world_layers.py`, `vcxproj_graph.py`, `link_deps.py`, `ui_census.py`, baselines |
| `tools/state/`, `tools/metrics/`, `tools/lua/`, `tools/assets/` | state-field inventory (`scan_state.py`), data censuses, luacheckrc generator, asset helpers |
| `.github/workflows/` | `build.yml`, `checks.yml`, `cmake.yml` |
| `Externals/` | submodules and vendored copies; pinned versions in `Externals/README.md` |
| `doc/launch_params.md`, `doc/console_commands.md` | reference lists of launch keys and console commands (Russian) |

## Done

### SDK (Python, PyQt6)
- **Engine embedded in a Qt window** - game renders into a widget HWND, Qt drives the frame loop; one engine per
  process while `xrSdk.dll` is loaded; engine restart = resource-set switch (`sdk-python/README.md`, ENGINE-CHANGES).
- **`xrSdk` C ABI and `xrPreview`** - `xrSdk.h` (115 functions at net1403) and `xrPreview.h` (16 functions, +7 for GPU in
  net1404); host-owned pointer, own camera (`SdkCamera`), pause, time/weather, spawning, light, staging.
- **Resource panel tabs** - gamedata, settings (console variables), world (time, weather), frame budget, light, staging,
  relations, Lua profiler, docs, levels, actor, saves; Spawner, Locations, Resources panels.
- **Zones layout** (net1406) - per-panel docks, left/right/bottom zones, layout auto-saved to `settings.ini`
  (`[window]`, `[zones]`), menu "Windows"; `sdk/zones.py`.
- **Saves and levels tabs** (net1406) - `.sav` and `.scop` saves; disk-only levels (`mp_*`) listed with a "no game" mark.
- **Frame stages menu** (net1407, net1410) - per-stage checkboxes from `r_stage_*` variables (31 stages in frame order),
  `ps_r_stage`/`ps_r_stage2`, phase skipping in `run_frame_phases`; `sdk/stages_menu.py`.
- **Frame buffer view** (net1409) - `r_view 0..6` (frame, albedo, normals, depth, gloss, light, shadow) via the
  `dg::frame_view` pass.
- **Level without simulation** (net1411, net1413-net1418, net1423) - free camera and save load on mp maps, actor on a
  level without A-Life, start kit, loading screen auto-dismiss, empty level graph (`CLevelGraph(no_ai_tag)`), disk levels
  appended to the game graph (`game_graph_extend`).
- **Weather belongs to the world** (net1427, net1429) - script weather applies on mp maps and under the SDK until
  weather is picked by hand on the World tab.
- **Per-player profile** (net1430-net1433) - `<save>.player.ltx` plus `players\<name>.player.ltx`, coop re-entry from
  profile, profile saved on disconnect and every 5 minutes (manual checklists in `test_plan.md` sections 14-17).
- **Tab data loading** (net1412) - background load, progress bar, on-disk cache `sdk-python/cache/`, re-read on file change.
- **Model preview on OpenGL 4.1** (net1404) - skinning in shader, DXT with mips, X-Ray bump maps, MSAA, wireframe,
  skeleton, grid; `sdk/model_view_gl.py`; fix: progressive parts drew all LODs at once.
- **ABI gate** (net1403) - `tools/ci/sdk_abi_gate.py` checks `xrSdk.h`/`xrPreview.h` against the .cpp definitions and
  ctypes `argtypes`/`restype`.
- **SDK test suite** - Python unittest in `sdk-python/tests` (zones, session panels, stages menu, loading, engine
  levels, model view); `selfcheck.py` verifies translations.

### xrServer, xrFrame, launcher
- **xrServer** (net1172, F5.1) - console application, same engine and game as `xr_3da -headless`, null renderer.
- **xrFrame** (net1173-net1177, F5.2) - frame without a screen: level, camera point, warm-up, PNG; `--software` (WARP);
  `--npc`/`--anim`/`--visual` (net1174, net1176); `--serve` frame on demand via stdin (net1177).
- **Bench scripts** (net1382, `--bench`) - camera places, console commands, warm/measure, `r__step_pair`, shots.
- **`stand.bat`** (net1383) and bench set: `ng3b`, `ng_combine`, `ng_spot`, `dg_spot`, `dg_spot2`, `ng_shadow` (net1389,
  net1394), `hang_base` (net1396), `ng_shadow_cache2` (net1397), `ng_shadow_cache_pair` (net1398).
- **GPU hang diagnostics** (net1396) - `stand_hang.bat`, `stand_diag.bat`, keys `-dg_no_capture`, `-dg_no_fp4`,
  `-dg_no_probe`, `-dg_dred`, `-dg_gpu_serial`.
- **UI stand** (net1439-net1443) - `stand_ui.bat` + `ui_screens.bench` + `ui_check.py`; PASS 17/17 at net1443.
- **NewLauncher** - PyQt5 launcher with "PDA" page: single player, continue (latest `.scop`/`.sav`), settings, `ru/ua/eng`.

### Tests and CI
- **Unit-test infrastructure** (net185, R0) - doctest `xrTests`, run in `build.yml` and (CMake) `ctest`.
- **Test plan and coverage assessment** (net1402) - `doc/test_plan.md`; no line-coverage tool yet.
- **`stand_tests.bat`** (net1405) - xrTests, gates, `sdk_abi_gate.py`, luacheck (if present), `selfcheck.py`, Python unittest;
  summary in `tools/bench/last_tests.txt`; missing tools count as "skipped".
- **SDK tests, C++ part** (net1403-net1404) - `test_sdk_preview.cpp` (25 cases, 528 checks); two memory-safety bugs fixed in
  `xrPreview/ogf.cpp` (bone index out of range, u32 overflow in index-list length).
- **Coverage packages** (net1434, net1435), bottom-up through layers - see the table below.
- **Static gates** (`tools/ci/gates.py`) - `mp/` without `IsPuppetClient`/`IsGameTypeSingle`/`VERIFY`, no new `namespace netNNN`
  outside `mp/diag`, `db.actor` per file does not grow, ODE absent (net744).
- **CI replaced** (net174, I1) - inherited ~50-job OpenXRay workflow replaced by one Windows x64 Release build;
  GNS/protobuf became solution projects (net176); `checks.yml` (spacing, encoding, clang-format, gates, luacheck);
  `cmake.yml` Ubuntu x86_64 and ARM64 (net177), manual.
- **Workflow fixes** - a run of commits titled "fix actions" in git history, plus net1358 (patching `Externals/xrLuaFix`
  paths on a clean checkout) and net1403 (SDK ABI step).
- **Layering guard** (`tools/deps/scan_includes.py --check`) - PreBuildEvent of `xrCore.vcxproj`; baseline of upward includes
  is empty since architecture step 2; `game_layers.py --check` (net1179, G1a) for the xrGame mechanism/domain boundary.

### Coverage packages (net1434 - net1435)

| Layer | Packages | Cases | Engine bugs fixed along the way |
|---|---|---:|---|
| xrCore | 1-5 | 53 | `_TrimRight`; ppmd lock (ppmd disabled on x64); `_compressLZ` export; `Register` (drive letter); `XMLDocument::Set`; `Collector::add_face` |
| xrEngine | 6-9 | 44 | `CCC_Token::Info`; `RemoveCamEffector`, `CCameraManager` destructor; `MessageRegistry::Resort`; `CEvent::Signal`; bounds in `IsBinded`/`GetActionDik` |
| xrAICore | 10-13 | 32 | `CPatrolPathStorage` (second path name: bad iterator, double delete; reload leak); `CPatrolPoint` unfilled graph vertex |
| xrGame outside `mp/` | 14-16 | 27 | `split_time` (last day of 400-year cycle); `CQuadTree::clear` (nodes from freed memory) |
| xrRenderNG | 17-18 | 12 | - |
| xrRender | 19 | 5 | - (shadow-map allocator, 359 checks) |

Plus `game_graph_extend` (net1434, 7 cases, 86 checks) and `ui_screen` (net1437, 5 cases, 86 checks).

## In progress

- [ ] Coverage of xrAICore/xrGame beyond what is done - next package order is xrAICore remainder, then xrGame outside `mp/`
  (`doc/test_plan.md` section 19, "Дальше по порядку слоёв"); no package after 19 is logged.
- [ ] Manual verification of SDK engine changes made without a build: frame stages (net1407, net1410), `r_view` (net1409), free
  camera on no-sim levels (net1411/net1413), actor on no-sim level (net1414-net1418), mp map in story mode (net1423), weather
  (net1427), profiles (net1430-net1433) - checklists in `doc/test_plan.md` sections 9-17.
- [ ] UI renderer tests - the UI stand (`stand_ui.bat`) is green at net1443; UI3+ steps continue in `doc/ui_split_plan.md` (see `ui.md`).

## Planned

### Next
- [ ] Smoke run of all 5 levels x DG/NG in one command (load, N frames, exit; fail on `device removed`, `FATAL`, Lua error, new `!` log lines) - top item of `test_plan.md` section 3.
- [ ] Benches as regression: one run of all `.bench` with return code, `r__step_compare`/`pair_check.py` as pass/fail, `rp_*` times vs. a reference with tolerance.
- [ ] Render unit tests on WARP D3D12: SRB binding (unset slot gets `default_srv()`), PSO key, `SMAP_Allocator`, light packing.
- [ ] NG logic tests without GPU: `batch_hash`, cache slot search/eviction, modes 2 and 3 (needs `ng_lights.cpp` split from `RImplementation`).
- [ ] Lua runtime tests: load all 334 scripts in LuaJIT with engine API stubs; "level change" scenario for managers.
- [ ] Line coverage measurement (OpenCppCoverage over xrTests in CI).
- [ ] Remaining gaps listed in test_plan: free camera without actor (`CCameraManager` Attach -> Get before first Update), empty level grid test (done in package 11), `tools/deps/world_layers.py` ratchet (like `game_layers.py --check`).
### Later
- [ ] SDK C++ bridge tests: `xrsdk_*` behaviour before engine start, buffer contract of `xrsdk_*_list`/`_dump`, `SdkDumpSettings`/`SdkConsoleList` formats.
- [ ] SDK Python tests: pytest + pytest-qt, `ogf.py`, `dds.py`, `gamedata.py`, settings, panels with an `XRaySdk` stub.
- [ ] Model preview (gmv level): body-part animations together, PBR, levels (`level` + `level.geom`), refractive glass, ray picking.
- [ ] Offscreen render in `xrRenderPC_R4`: fixed record resolution and per-frame capture from the back buffer (replaces gdigrab recording).
- [ ] SDK tabs: script and XML viewers, mission/dialog editors; reuse weather editing (see Open questions).
- [ ] `-sdk` editor mode (ImGui-IDE) staged plan in `sdk-python/SDK-EDITORS.md`: stage 0 key and mode (days), stage 1 object editor (weeks), stage 2 rawdata and geometry (months).
### Ideas / not taken into work
- [ ] "Engine as module host" architecture (`sdk-python/ARCHITECTURE.md`): context instead of globals, module ABI, scene as source of truth, frame as pass graph, hooks - a direction, not scheduled.
- [ ] CI smoke run with WARP D3D12 (open question: GPU/WARP and game data are needed; may stay local-only).
- [ ] Per-machine bench references vs. A/B comparison inside one run only.

## Known issues and debts

- ppmd does not work on x64 and is disabled; lzo with dictionary (`rtc9`) not covered (net1435).
- Animation keys in `xrPreview/ogf.cpp` are read via unaligned `int16_t*` (UBSan misaligned load; fine on x86, formally UB) (net1403).
- `selfcheck.py` found 7 untranslated strings before net1404; fixed in net1405. xrPreview error strings are read as cp1251 in Python (net1404).
- Several engine changes of net1407-net1418 and net1423-net1433 were built/tested only by hand or not built at all when logged (see In progress).
- `CGameLevelCrossTable` destructor calls `FS.r_close` even for a table read from memory; `CGraphEngine::search` (const-ref overload) validates vertex ids against the level grid regardless of the graph searched; `CPathManager<CGameVertexParams>::setup` reads `m_start_is_accessible` before assignment - observed, not tested/fixed (net1435, packages 10 and 12).
- Bench reports `last_*.txt` of some stands were empty; comparison of pair 3 in `ng_shadow_cache_pair` not re-verified; `FATAL: Too many lmap-textures` on Jupiter passes unnoticed (net1402).
- Bench timings depend on the machine; GPU and game data (`STAND_GAME`, default `C:\games\stalker\Call of Pripyat`) are required, so benches are not in CI.
- `xrCore.vcxproj` PreBuildEvent traps: `&` must be `&amp;`; avoid variable names whose second char after `%` is a hex digit (`%DE...`) - hence `GUARD_*` names (`tools/deps/README.md`).
- `sdk-python/README.md` and `AUDIT.md` contain hard-coded paths (`BIN_DIR`, `GAME_DIR` in `main.py`) and a 2026-09-04 audit snapshot; both predate the net1161 source reorganisation.
- SDK embedded mode renders DX11 only (`renderer_r4` in `user.ltx`); the SDK recording is a gdigrab screen capture, not an engine capture.
- Test-plan section 2 still shows the net1402 estimate (32 files/263 cases); the current tree has 57 test files.

## How to run and verify

**Build (Windows, main):**
```
git clone --recursive https://github.com/shibisty/funnystalker.git
nuget restore src\engine.sln
msbuild src\engine.sln /m /p:Configuration=Release /p:Platform=x64
bin\x64\Release\xrTests.exe
```
After pulling submodule changes: `git submodule update --init --recursive`. Configurations: Debug, Mixed (Debug + optimisation + Tracy,
use for timings), Release, Release Master Gold; `XR_DIAG` is on only in Debug and Mixed. Build env vars: `XR_UNITY=1` (unity build, always on in CI),
`XR_RENDERERS=DG;Null` (which render modules to build), `XR_CL_MP=N` (cl processes in Debug). CMake (Linux):
`cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_UNITY_BUILD=ON && cmake --build build && ctest --test-dir build`.

**Everything at once:** `stand_tests.bat` (parts: `cpp [doctest keys]`, `py`, `checks`); exit code = number of failed steps; summary in
`tools\bench\last_tests.txt`. Without a build: `python tools/ci/run_checks.py`.

**xrTests suites (`xrTests.exe -ts=<suite>[,<suite>]`):** `core_strings`, `core_ini`, `core_streams`, `core_compress`, `core_hash`, `core_fs`
(Windows), `core_xml`, `core_log`, `core_cdb`, `engine_console`, `engine_sheduler`, `engine_camera`, `engine_messages`, `engine_events`,
`engine_input`, `engine_profile`, `ai_game_graph`, `ai_graph_abstract`, `ai_level_graph`, `ai_path_search`, `ai_patrol`, `ai_solver` (the last
four Windows-only), `game_profile`, `game_spawn_place`, `game_weather_rule`, `game_calendar`, `game_quadtree`, `game_cycle_storage`,
`game_ini_tables`, `game_matrix_utils`, `game_graph_extend`, `render_ng_cluster`, `render_ng_shadow_cache`, `render_smap`, `ui_screen`.
By test case: `-tc="sdk preview*"`.

**Static gates:** `python tools/ci/gates.py [--update]`, `python tools/ci/sdk_abi_gate.py`, `python tools/ci/luacheck_gate.py` (baseline `tools/ci/baseline/luacheck.txt`),
`python tools/deps/scan_includes.py --check` (layer guard, runs in the xrCore PreBuildEvent), `python tools/deps/game_layers.py --check`.

**Render and UI stands** (need GPU and game data; env `STAND_GAME`, `STAND_CFG` = Mixed, `STAND_LEVEL` = zaton, `STAND_RENDER` = -rng, `STAND_MODE` = -cop,
`STAND_DRED=1`, `STAND_DIAG=1`):
- `stand.bat` - list steps; `stand.bat ng3b` runs `tools\bench\ng3b.bench`, writes `tools\bench\last_ng3b.txt` (`bench_report.py` + `pair_check.py`).
- `stand_diag.bat <step>`, `stand_hang.bat` (five GPU-hang variants, summary `last_hang.txt`), `stand_ui.bat` (UI screens; report `last_ui_screens.txt`, return code 0/1/2).
- Steps (`*.bench`): `ng3b`, `ng_combine`, `ng_spot`, `dg_spot`, `dg_spot2`, `ng_shadow`, `ng_shadow_cache`, `ng_shadow_cache2`, `ng_shadow_cache_pair`, `ng_pair`, `ng_stress`, `dg_pair`, `hang_base`, `hang_min`, `ui_screens` and others in `tools/bench/`.
- Bench script commands: `cam`, `cmd`, `warm`, `wait`, `measure`, `mark`, `pair`, `shot`, `quit` (`tools/bench/README.md`).

**xrFrame / xrServer:**
```
xrFrame.exe -cop --level zaton --pos 10,2,-30 --hpb 90,0,0 --fov 75 --frames 60 --size 1280x720 --out C:\tmp\z.png
xrFrame.exe -cop --level zaton --serve --out C:\tmp\first.png      :: then stdin: frame --pos ... --out ... / frame quit
xrFrame.exe -cop -rng -frame_diag --level zaton --bench tools\bench\ng3b.bench
xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)
```
`--software --api d3d12` uses WARP; return code 2 = actor/level did not come up within `--timeout`. `--hud` keeps the interface (needed for `stand_ui.bat`).

**SDK:** `cd sdk-python && venv\Scripts\activate && pip install -r requirements.txt && python main.py`; tests `python -m unittest discover -s tests -t .`, `python selfcheck.py`.
The engine is launched by the SDK as `-<mode> -sdk <extra_args> -start server(<spawn>/single/alife[/listen]) client(localhost)`; settings come from `sdk.ini`. Debug: console variable `sdk_trace 0/1`; freeze watchdog in menu "Windows".
Console variables of the SDK: `sdk_trace`, `sdk_spawn_budget`, `g_sdk_throw_speed`.

**Launcher:** `NewLauncher\venv\Scripts\python main.py`; exe via `pyinstaller launcher.spec`; config `launcher_config.json`.

**Reference lists:** launch keys - `doc/launch_params.md` (sections: builds and debug keys, game and mode, server and network, sound, window/input/log, render, Lua, file system, tools, Debug-only). Console commands - `doc/console_commands.md` (sections: general, window/video, render, sound, input/bindings, camera/HUD, game, UI, AI/A-Life, Lua, physics, network, SDK, statistics/diagnostics). Common keys: `-cop|-cs|-soc`, `-rdg`/`-r4`/`-rgl`/`-rng`, `-r_api d3d12|d3d11`, `-headless`, `-nosound`, `-mp_diag all`, `-snd_diag`, `-hang_ms`, `-no_hang_watchdog`, `-frame_diag`.

**CI (`.github/workflows`):**
- `build.yml` - on push to `main`, PR, manual: Windows 2022, recursive submodules, patches `Externals/xrLuaFix` paths, `nuget restore`, `msbuild` Release x64, then `xrTests.exe`.
- `checks.yml` - spacing (tabs, trailing spaces, final newline), encoding (UTF-8, no BOM, LF), clang-format 21 (mandatory for `src/Game/xrGame/mp` and `src/Tests/xrTests`, advisory for changed lines elsewhere), gates + SDK ABI gate, luacheck 1.2.0 vs. baseline. `Externals`, `sdk`, `sdk-python`, `res` are excluded from spacing/encoding checks.
- `cmake.yml` - manual only: Ubuntu 24.04 x86_64 and ARM64, `cmake` + `ctest`.

## Detailed documents (Russian)

| Document | Contents | State |
|---|---|---|
| [`test_plan.md`](../test_plan.md) | Coverage estimate by module (net1402), gaps, SDK sections 5-17 with manual checklists, coverage packages 1-19 (net1434-net1435) | active (the only live test log; section 2 table is the net1402 snapshot) |
| [`launch_params.md`](../launch_params.md) | All `xrEngine.exe`/`xrFrame` launch keys, build variables, typical runs (snapshot 2026-09-25 plus later net additions) | reference |
| [`console_commands.md`](../console_commands.md) | All console commands by area, build/access columns | reference (large; many `.bak_net*` copies beside it) |
| [`../sdk-python/README.md`](../../sdk-python/README.md) | SDK requirements, panels, rules (single GUI thread, one engine per process), half-done items, hotkeys, model preview, watchdog | active, partly stale (paths, tab list predates zones) |
| [`../sdk-python/ENGINE-CHANGES.md`](../../sdk-python/ENGINE-CHANGES.md) | Diary of engine changes made for the SDK (14+ sections) | reference (history) |
| [`../sdk-python/AUDIT.md`](../../sdk-python/AUDIT.md) | Map of SDK engine changes by file, risk and cleanup order (snapshot 2026-09-04) | superseded (written when work was uncommitted; the "commit baseline" advice is moot) |
| [`../sdk-python/ARCHITECTURE.md`](../../sdk-python/ARCHITECTURE.md) | Engine as module host: 7 layers, work order, risks | reference / idea (direction, not scheduled) |
| [`../sdk-python/SDK-EDITORS.md`](../../sdk-python/SDK-EDITORS.md) | Scouting for `-sdk` editor mode vs IX-Ray, stages and costs | reference / idea (nothing written at that time) |
| [`../tools/bench/README.md`](../../tools/bench/README.md) | Bench script commands, steps, stand variables | active |
| [`../NewLauncher/README.md`](../../NewLauncher/README.md) | Launcher buttons, config keys, structure | active |
| [`../tools/deps/README.md`](../../tools/deps/README.md) | Include scanner, layer table, PreBuildEvent traps, `game_layers.py` | active |
| [`../tools/state/README.md`](../../tools/state/README.md) | `scan_state.py` state-field inventory | reference |
| [`../Externals/README.md`](../../Externals/README.md) | Submodules, pinned versions, local changes | active |
| [`architecture_plan.md`](../architecture_plan.md) | Layers, `tools/deps` origin, A0-A2 | active (see architecture area doc) |
| [`roadmap.md`](../roadmap.md) | Work log; net1402-net1443 entries cover tests, SDK, stands | active (log) |

## Checkpoint notes for AI agents

- `net` numbers are global across all areas: every step gets the next `netNNNN`, is logged in `doc/roadmap.md`, and old file versions are saved as `<file>.bak_netNNNN` beside the file (ignore `.bak_*` when searching).
- Source tree since net1161 is `src/Apps`, `src/Core`, `src/Engine`, `src/Game`, `src/Layers`, `src/Tests`; older docs use pre-reorganisation paths (`src/xrGame`, `src/xrTests`). CI and gates use the new ones.
- A new test file must be added to both `src/Tests/xrTests/xrTests.vcxproj` and `CMakeLists.txt`; use a unique `-ts=` suite name (doctest `TEST_SUITE`) and mark Windows-only suites. Prove tests against the unfixed code when fixing an engine bug (the net1435 convention); engine changes made without a build must say so in the roadmap entry.
- New `mp/` code and `xrTests` must be clang-format 21 clean; new `namespace netNNN` outside `mp/diag` and new `db.actor` uses are blocked by `gates.py` (use `--update` only after a deliberate change).
- Do not fix tests by changing engine behaviour silently: record observed oddities in `test_plan.md` ("observed, not covered") as the packages do.
- Timing benches must run on Mixed (not Debug); delete stale `captures\step_*` (the stand does it) - a full disk silently drops pair snapshots (net1388).
- Adding a `.bench` stand: add the step to `tools/bench/`, and for UI screens add a line in `ui_screens.bench` for each new entry in `res/gamedata/ui/screens.ltx` (else `ui_check.py` fails "not checked").
- After a step: update this document's Done / In progress, `doc/en/TODO.md`, `doc/test_plan.md` (new package), and the roadmap entry.

## Open questions / unverified

- Whether `xrServer` and `xrFrame` have CMake targets that are built in the manual Ubuntu job - both have `CMakeLists.txt`, not confirmed in CI.
- Whether the "fix actions" commits correspond to specific steps - only their titles were seen; contents not inspected.
- The in-engine weather editing (SDK World tab, ImGui tools) replaced the removed C++/CLI `xrWeatherEditor`; `sdk-python/README.md` still lists reusing `xrWeatherEditor` as an open task, so that item is stale.
- Whether a package 20+ or further test steps exist after net1435 (none found in roadmap up to net1443 apart from `ui_screen`).
- The two doctest figures (57 files, 473 `TEST_CASE`) come from grep, not from a test run; the real count may differ (parametrised cases, `.bak` files excluded).
