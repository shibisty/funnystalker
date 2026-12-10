# Core, framework and threading

> **Status:** the framework consolidation (F1–F5) and the error-catching block (E0–E6) are done; xrJobs frame stages T0–T3 and xrResources RS0–RS2 are done; T4–T7, RS3.1+, F6–F8 and the xrCompute components are open · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20)
> Languages: **English** · [Русский](../ru/core.md) · [Українська](../ua/core.md)

## Summary

The lowest layers of the engine. `xrCore` is the platform library: memory (mimalloc-based `xrMemory`), strings and
containers, the file system (`CLocatorAPI`, `.ini`, XML, compression), log, CDB collision, math, the game-network
transport (`net/`, GameNetworkingSockets), the resource manager (`resources/`) and threading (`Threading/`: `TaskManager`
and the `xrJobs` frame graph, locks with ranks, thread registry, flight recorder, ownership guards). Above it
`xrEngine` is the single framework DLL: public API headers (`api/`), device and frame, console, materials, animation
(ozz), particles, script engine, game protocol and the embedding API (`embed/`). Render, sound, physics and UI are
modules over the framework; the game (`xrGame`, `xrAICore`) and the apps sit on top.

On 2026-11-01 (net1161–net1178) the source tree was reorganised along the solution folders and the project count was
reduced: `xrCDB`, `xrMiscMath`, `Common`, `xrCommon`, `xrNetServer` (transport) and `xrResources` moved into
`xrCore`; `xrMaterialSystem`, `xrAnimation`, `xrParticles`, `xrScriptEngine` and the `Include/*` headers moved into
`xrEngine`. Naming rule (net1165): only a solution project carries the `xr` prefix and builds to a `.dll`/`.exe` of the same
name; everything else is a folder. Layer dependencies are guarded: `tools/deps/scan_includes.py` runs as a PreBuildEvent
of `xrCore`, with a baseline of 0 upward includes. Apps are small hosts over one embedding API: `xr_3da` (game),
`xrServer` (console server, no window, null render), `xrFrame` (a frame from parameters, hidden window or software
adapter), `xrSdk`.

Error catching is built into the build: Crashpad (via sentry-native) with annotations and attachments, a per-thread
flight recorder, lockdep-style lock ranks, ownership/phase guards, `-jobs_serial` bisection, an ASan configuration, TSan
in CMake and Tracy in Mixed builds. Heavy off-frame computation is planned as `xrCompute` (CPU / Diligent GPU / CUDA
backends behind one interface); the CPU, GPU and dispatcher base is done, consumers are not yet connected.

## Code map

| Path | What |
|---|---|
| `src/Core/xrCore/` | Platform DLL: `xrMemory.*` (mimalloc; modes `-mem_check`, `-sysalloc`), `xrstring.*`/`shared_str`, `xr_ini.*`, `xr_trims.*`, `FS.*`/`LocatorAPI.*` (virtual file system, `$alias$` paths), `log.*`, `xrDebug.*`, `CrashReport.*`, `xrCore.cpp` (init), `xrAPI.*` (`GEnv`, global environment table) |
| `src/Core/xrCore/Threading/` | `TaskManager`, `Jobs.*` (`xrJobs::Graph`: stages, dependencies, affinity), `ParallelFor*`, `Lock` (name + rank, lockdep), `Guards.*` (`XR_EXCLUSIVE`, `XR_ASSERT_MAIN`, phase checks), `ThreadRegistry.*`, `FlightRecorder.*`, `ThreadSafety.h` (Clang annotations) |
| `src/Core/xrCore/Memory/`, `Containers/`, `Text/`, `Compression/`, `Crypto/`, `XML/` | Allocator helpers, associative containers, string conversion, LZ/lzo/ppmd, XML wrapper |
| `src/Core/xrCore/cdb/` | Collision database and spatial tree (former `xrCDB`; OPCODE is a static lib linked into xrCore) |
| `src/Core/xrCore/Math/`, `common/` | Vector/matrix math (former `xrMiscMath`), `Noise.hpp`, `PriorityFlood.hpp`, shared headers, file-format definitions (`B3Format.hpp`, `VgFormat.hpp`), platform macros |
| `src/Core/xrCore/net/`, `net/transport/` | Network transport: client/server, GNS transport, compression, ports, IP filter, rights (former `xrNetServer` transport) |
| `src/Core/xrCore/resources/` | `xrResources` module: single entry for textures, models, sound, async prewarm and file cache (moved from `Engine/` in net1169) |
| `src/Core/xrMiscMath/`, `src/Core/xrCommon/`, `src/Core/Include/` | Remaining folders of the old Core layer (some content already moved into `xrCore` and `xrEngine/api`; verify before editing) |
| `src/Engine/xrEngine/` | The framework DLL: `device*`, `x_ray.cpp`, `XR_IOConsole*`, `xr_object*`, `xrSheduler.*`, `IGame_*`, `world/`, `materials/`, `animation/`, `particles/`, `script/` |
| `src/Engine/xrEngine/api/{engine,render,sound,editor}` | Public contracts (former `Include/xrEngine`, `xrRender`, `xrAPI`), `ISoundModule` |
| `src/Engine/xrEngine/embed/` | Embedding API: `xr::EngineDesc`, `xr::Engine` |
| `src/Engine/xrCompute/` | `Compute.hpp` (`ICompute`, `CpuCompute`, `KernelRegistry`), `JobsCompute.hpp` (xrJobs adapter), `Dispatcher.hpp`, `gpu/GpuCompute.*`, `gpu/GpuApi.hpp` |
| `src/Apps/xr_3da`, `xrServer`, `xrFrame`, `xrSdk`, `xrPreview` | Hosts built on the embedding API (`xrPreview` still has its own OGF reader) |
| `src/Tests/xrTests/` | doctest suites; `test_core_*` (strings, ini, streams, compression, fs, xml, cdb), `test_compute*`, `test_gpu_compute`, `test_noise`, `test_priority_flood`, `test_frame_census`, `test_diag` |
| `tools/deps/` | `scan_includes.py` (layer guard, `upward_baseline.json`), `vcxproj_graph.py` (-> `doc/modules.md`), `render_svg.py`/`render_target.py`/`render_runtime.py` (diagrams), `link_deps.py`, `game_layers.py` |
| `tools/ci/` | `gates.py`, `run_checks.py`, `sdk_abi_gate.py`; baseline in `tools/ci/baseline/` |
| `tools/restructure/` | `move_src.py` and one-off scripts of net1161–net1175 (repeatable, `--dry-run`) |
| `Externals/` | Third-party libraries (see "Third-party libraries" below); `Externals/README.md` is the licence list |

## Done

### Layers and dependency guard
- **Layer scanner and dependency guard** — `scan_includes.py` with a per-layer table, baseline, PreBuildEvent in `xrCore`; roadmap section 1 (done by the first autumn steps; 0 upward includes since the render decoupling, section 2).
- **Render decoupled from the engine** — contracts `IRenderHost`, `RenderView`, `RenderFrame`, `RenderCVar`, `IEnvironmentState` in the API headers; upward includes 24 pairs / 204 includes -> 0 (roadmap section 2).
- **Solution folders by layer** — A1 (net755); module inventory and graph `doc/modules.md` generated from `.vcxproj` (A0, net773).
- **Cleanup** — `dummy`, `xrWeatherEditor`, `xrWeatherEngine` removed; `xrAPI` abolished, `GEnv` lives in xrCore (A2, net773). Discord kept but only with `-discord` (decision 12.10).
- **Source tree follows solution folders** — `src/Core`, `Engine`, `Game`, `Apps`, `Tools`, `Tests`; one include root (`$(SolutionDir)`) with full paths (A6, net1161; script `tools/restructure/move_src.py`).
- **Repository cleanup script** (net1162) and architecture diagrams `doc/architecture-target.svg` (net1164), refreshed on 2026-11-01 (net1142).
- **Naming rule** — `xr*` = solution project = `.dll`/`.exe`; the rest are folders (net1165).

### One framework (framework_plan.md, F1–F5)
- **F1a** — `xrCDB`, `xrMiscMath`, `Common`, `xrCommon` inside `xrCore` (net1166); **F1b** — `Include/*` -> `xrEngine/api`, `xrNetServer` -> `xrCore/net`, `xrServerEntities` -> `xrGame/entities` (net1167).
- **F2** — `xrAnimation`, `xrParticles`, `xrScriptEngine`, `xrMaterialSystem` merged into `xrEngine` (net1168).
- **F3** — `xrResources` -> `xrCore/resources`, `xrPhysicsJolt` inside `xrPhysics`, `xrUICore` -> `xrUI` (net1169). **F3b** — sound is a module over the framework: `ISoundModule`, `xrSound_Module()`, `xrEngine` does not link `xrSound` (net1175).
- **F4a/F4b** — render reduced to two projects `xrRender` (DG) and `xrRenderNull`; `USE_OGL` and `XR_RENDER_DG` removed from the code, 780 blocks / -4124 lines (net1170, net1171). `USE_DX11` remains until the Vulkan step V6.
- **F5.1** — embedding API `xrEngine/embed` (`xr::EngineDesc`, `xr::Engine`) and the console server `xrServer` (`CStdioConsole`, `-console_stdio`) (net1172).
- **F5.2** — `-hidden`, `-dg_software`, `xrFrame` (camera + screenshot; hidden window / WARP) (net1173); **F5.3** — `xrFrame --npc/--anim` (net1174), `--visual <ogf>` raw OGF on a stand section (net1176), `--serve` (frames on console commands, level stays loaded) (net1177).
- **Measured result expected by the plan** — ~30 own projects -> ~18; 22 own DLLs -> 11 (plan estimate of 2026-11-01; actual list in `doc/modules.md`).
- **Layers extended for new apps** — `xrServer` and `xrFrame` placed in the `entry` layer of the scanner (net1172/1173).

### Threading and frame stages (threads_plan.md)
- **xrJobs frame graph** — stages with dependencies, level partition by longest path, cycle detection with culprit names, main-thread affinity, `AssertMainThreadStage`, per-stage timing, schedule dump; first consumer is `parallel_seq` + `render [main]` (roadmap section 3).
- **T0** — census and inventory of the frame, who does what and when (net400). **T1** — game logic split into graph stages named after the real `seqFrame` order (net401).
- **T2** — Jolt step on xrJobs (P6); A/B bench `ph_jolt_ab`, thresholds by body count (<48 one thread, 48–191 four, from 192 up to eight; `ph_jolt_threads 0` = auto) (net402–net405, closed).
- **T3 step 1** — stage `poses` between `move_late` and `render` on the main thread; poses moved out of the renderer (net406–net407, accepted 2026-10-01: 0.12–0.18 ms per frame). **T3b** — particles as stage `particles` (net408).
- **Shadow bone work** moved off render; sound warm-up on workers removed the 200 ms NPC freezes (roadmap "Done").
- **Deferred contexts decision** — DX11 deferred contexts won only for old sun maps (net348) and lost for grass (net349, rolled back).
- **Frame instrumentation** — `FrameProfile` zones, scheduler stats per object, `QueryThreadCycleTime` discriminator, SDK frame panel, `stat_dump`, `frame_census` (net224 and later).

### Error catching (architecture_plan.md, block E, closed)
- **E0** — sentry-native + Crashpad as the main crash handler, BugTrap kept as fallback (`-bugtrap`, or no `sentry.dll`); verified on Windows, hang dumps (net755, net764). BugTrap is **not** removed until sentry-native builds on every target (ARM64).
- **E1** — thread roles and names, Crashpad annotations; a task shows "for which stage" it works (`Task::Data::origin`) (net758, net764).
- **E2** — solution configuration `Debug ASan`; first run found the sun-cascade crash (bone race in DG), static-init light, cp1251 `isctype`, comparators and others (net759–net764). ASan report goes to the log, a "Fatal error" window and a Crashpad dump.
- **E3** — flight recorder `Threading/FlightRecorder.{h,cpp}`: per-thread ring buffers, lock-free, dumped on crash/hang (`crashdb\local\flight_recorder.txt`), console `flight_dump [N]`, off with `-no_flight` (net765–net766).
- **E4** — `-jobs_serial`: all pools in one thread, immediate task execution, Jolt single-threaded (net769).
- **E5** — ownership and phase guards: `ExclusiveGuard`/`XR_EXCLUSIVE`, `XR_ASSERT_FREE`, `XR_ASSERT_MAIN`, `XR_ASSERT_NOT_DURING_RENDER`, `-strict_phase` (net770). Placed on the render context list, Jolt world, spatial register/move, object list.
- **E6** — `Lock(name, rank)`: lockdep (order inversion, rank inversion, `-strict_locks`), Tracy lockables in Mixed, Clang Thread Safety macros `XR_GUARDED_BY`/`XR_REQUIRES`/`XR_ACQUIRE`, CMake `-Wthread-safety` and `-DXRAY_USE_TSAN=ON` (net771).
- **Allocator diagnostics** — mimalloc by default; `-mem_check` (free of a foreign pointer is logged with a stack and skipped), `-sysalloc` / `XRAY_MEM=sys` (Windows heap, usable with PageHeap) (net507, net545).
- **Crash-on-reset and device-loss fixes** found by these tools (for example dead resource in the DG deferred list, net1021).

### Resource manager xrResources (resources_plan.md)
- **Plan and principle** — "better a late pop-in than a frame freeze": after level load the frame never reads disk synchronously (net910, decision 2026-10-17).
- **RS0/RS1** — module `xrResources`, single point for textures, models and sound, sync only (net911).
- **RS2** — file cache and look-ahead warm-up of objects before they go online (net918); async textures with a placeholder, monster sounds after warm-up (net919); HUD models ahead of time (net921, net922, net929); precache frames count as loading (net923); background save (compress, write, picture) (net925–net928); one-shot sounds: source built in background, play when ready (net930).
- **RS3.0 / RS4.0** — measurement: Zaton has 1563 textures, 770 MB, 21 at 2048 px; a 1024 cap would free only 41 MB; model-load timing line `~ model load` (net932–net933).
- **RS4.1** — base models are built in the background (`CModelPool::AsyncRequest`, `AsyncPoll`; GPU buffers, geometry, shaders and motions are finished on the main thread); HUD models in-frame cost fell to 1–4 ms (net934–net936).

### Tests and gates for the core (test_plan.md §19, net1435)
- **xrCore coverage** — packages 1–5: strings/lists, `CInifile` from memory, streams (18 cases), compression and crc (10), file system on a temp folder (8), XML and log (8), CDB (7). A real bug was fixed (`CLocatorAPI::Register` lost the drive letter).
- **xrEngine coverage** — console (12), scheduler and camera (15), events (9; `MessageRegistry::Resort` now `std::stable_sort`), input (8).
- **One-command test stand** — `stand_tests.bat` (xrTests + gates + SDK Python tests) (net1405).
- **CI gates** — `tools/ci/gates.py` (no ODE, mp rules, namespace/db.actor baselines), `sdk_abi_gate.py`.

### xrCompute (libs_plan.md §3b)
- **Decision** — heavy off-frame work goes to a low-level module with several execution paths; data location, not kernel speed, picks the path (2026-11-14).
- **C0** — census/measurement of the frame, game without SDK, `xrAssetsBuild`, cloud, RmlUi (net1363–net1365); the only candidate found is `vg` baking.
- **C1** — `ICompute`, `CpuCompute`, `KernelRegistry`, `JobsCompute` adapter; `xrAssetsBuild` bakes `vg` windows in chunks on `CpuCompute` with `-threads N` (56.4 s before, x4.5 faster, byte-identical to `-threads 1`) (net1366–net1368). Shared CPU/GPU noise header `Noise.hpp` + HLSL twin (net547).
- **C2** — `GpuCompute` over Diligent (HLSL compute, tested on WARP against the CPU reference within 2e-4) (net1369).
- **C4 core** — `Dispatcher` with `Auto/Cpu/Gpu` modes, micro-benchmark on first call, cache serialisation, fallback to CPU (net1370).
- **First consumer** — Priority-Flood for the ground height map: `Math/PriorityFlood.hpp`, puddle depth in channel G of `$user$ground_h`, ~0.5 s for 1436² (net1371).

### Third-party libraries (libs_plan.md)
- **Already in `Externals`** — DiligentCore, JoltPhysics, meshoptimizer, Tracy, ozz-animation, doctest, sse2neon, DirectXTex, gli, GameNetworkingSockets, LuaJIT, luabind, RmlUi, imgui, miniaudio, quickjs-ng, protobuf, zlib, sentry-native, OPCODE, freetype, DiscordGameSDK, renderdoc, DLSS, AGS_SDK (folder listing; licence check at connection time is required by the plan).
- **Analysis 2026-10-27** — per-library decisions: take with the destruction work D3 (xatlas, Manifold, V-HACD, Eigen/libigl), zstd for new caches, Tracy zones, PCG shared header; not needed (FastNoise2, LERC, GDAL/PROJ, Landlab). FidelityFX SDK review (net1091).

## In progress

- [ ] **Frame pipeline for DG: T4–T6** — snapshot of the render world (`extract`), multi-threaded command recording, render N || game N+1; planned only inside DG/NG, not started in the old renderer (T4–T6, `threads_plan.md`). The next frame-graph work happens in NG (`ng_plan.md`, NG1b net1374: extensible frame graph and resource lifetimes).
- [ ] **Resource streaming: RS3.1–RS3.3 and RS4.2** — decided (net933) that mip streaming waits for HD textures/FP4/big world; RS4 (models in background) is the active line, `request_model` with callback not finished (RS4.2, `resources_plan.md`).
- [ ] **Framework F6** — offscreen frame without a swapchain (`RT_frame`), `Device::Software` as an option for server use; `xrFrame` works with a hidden window and `-dg_software` but the plan's gate (PNG on a machine without GPU, pixel test in `gates.py` on WARP) is not closed (F6, `framework_plan.md`).
- [ ] **xrCompute connection to the engine** — deliberately postponed until the first component needs off-frame compute (`diligent_device()`, console `compute_backend`, cache in `user.ltx`, async GPU fence, a second kernel) (C4 rest, `libs_plan.md`).

## Planned

### Next
- [ ] Preview on `embed` and removal of `xrPreview.dll`'s own OGF reader (F5 rest) — a viewer built on `xr::Engine`/`xrFrame --serve`; the SDK already keeps one `xrFrame --serve` in mind (net1177).
- [ ] Inventory of `strstr(Core.Params, ...)` and move to `EngineDesc` (F5 rest) — gate: zero outside `xr_3da`.
- [ ] F7 — move `xrLC_Light`, `xrAssets*`, `xrTests` to the new paths and, where they need the engine, to `embed` (`gates.py` green, `modules.md` and SVGs rebuilt).
- [ ] F8 — refresh `modules.md`, `architecture-layers.svg`, README; remove `.bak_*` before F with `cleanup.py --keep-from` (net1162 script).
- [ ] Enable a Linux build in `checks.yml` before F6 (server and `xrFrame` are Linux-first by plan; only Windows is checked now).
- [ ] T3 step 2 — pose batch on xrJobs (`UCalc_Mutex` -> per-skeleton lock; own `Random` per IK controller); deferred by measurement until dozens of NPCs are in frame.

### Later
- [ ] T7 part A — priority classes (`Critical`/`Frame`/`Background`) and LIFO tasks in xrJobs, when the first consumer (streaming or PSO warm-up) appears; measure first (`parallel_seq` p95 must not grow under full background load).
- [ ] RS3 mip streaming (logical texture, layered cache, CPU priority + GPU feedback `CalculateLevelOfDetail`) together with HD textures and FP4 imposters.
- [ ] RS5 world cells (geometry pages + lightmaps/probes + grass + sound, tied to A-Life online/offline) together with GPU-driven GD6 and a big world.
- [ ] `GEnv` -> `xr::Engine` migration (fill from the engine instead of removing; plan F2/F5, recommendation 5).
- [ ] Remove `USE_DX11` after Vulkan step V6; rename `dx11*` files to `rhi_*` only then (F4 rest).
- [ ] Layout cosmetics from F3b: `xrSound/{core,output/...}` and `backend/null` folders for physics.
- [ ] xrCompute C3 (CUDA pilot) when a heavy off-frame task appears (SDF/AO via OptiX, clustering, inference); C5 (HIP) only with an AMD card; Slang single-source kernels trial.
- [ ] Priority-Flood follow-ups: flow accumulation texture for streams and puddles in static cracks (net1371 note); a lib-by-lib order in `libs_plan.md` §4 (zstd for new caches, SPD pyramids, cyCodeBase rank tiles for GPU grass).
- [ ] `XR_GUARDED_BY` annotations module by module as Clang runs progress (E6 remainder).

### Ideas / not taken into work
- [ ] WASM/browser build and WebGPU/WebGL2 backends (architecture_plan §G, decided 2026-10-15, only analysis; render doc owns the details).
- [ ] mimalloc tuning, xxHash/BLAKE3 instead of MD5 for `.b3` checks, flat hash maps on hot `xr_map` (libs_plan §3, only by profile).
- [ ] Highway SIMD, Clipper2, nanoflann, Recast/Detour, Embree (with baking B7), tinyexr — "only by profile or task" (libs_plan §4).
- [ ] Devices for compute across a second GPU — rejected for frame tasks (PCIe cost), only async/offline (threads_plan T7 part B).
- [ ] World coordinate precision for a big map (double precision in Jolt, camera-relative render) — decision needed before level merging (roadmap "Дальше" table).
- [ ] Rust/Rapier backend behind `ph::IWorld`, miniaudio alternatives — placeholders in architecture A.5.

## Known issues and debts

- Old docs still use pre-net1161 paths (`Layers/xrRender`, `xr_3da`...); read them through the table in `architecture_plan.md` A6 or `git log` of `move_src.py` (net1161).
- `src/Core/xrMiscMath`, `src/Core/xrCommon`, `src/Core/Include` still exist as folders; whether they hold anything beyond what was moved is not verified here (net1166–net1167).
- `.bak_netNNNN` files lie next to sources throughout the tree (hundreds); cleanup is F8 (net1162 script).
- BugTrap fallback stays in the code until ARM64 sentry-native works (net755/net764).
- `-strict_phase` / `-strict_locks` are opt-in; default behaviour logs once and continues (net770, net771).
- xrTests packages 3 and 5 (`CLocatorAPI`, CDB) were written in a sandbox that could not build Windows code; later verified on MSVC (net1435: file system, CDB 16 of 17 then fixed).
- Old pre-DG renderer reads live game objects on the main thread by decision 2026-09-30; snapshot/render-thread work will not land there (threads_plan §2).
- Several parameter reads from the command line still happen in many modules (`strstr(Core.Params, ...)`, framework_plan §5).
- `UCalc_Mutex` is a global lock in bone calculation; IK ground probes must be moved to the `game` stage before pose batching (threads_plan §3a).
- Source-of-truth risk: shaders under `res/gamedata/shaders/dg` versus the game copy have drifted twice (net998, net1069; status 2026-11-01) — see the render doc.
- Linux-first claims for `xrServer`/`xrFrame` are not backed by a green Linux CI build yet (framework_plan §5).

## How to run and verify

- **Build:** solution `src/engine.sln`, configurations Debug, Mixed (the build with Tracy named in the plans), Release, Master Gold, `Debug ASan`; CMake in parallel (`src/CMakeLists.txt`). `XR_UNITY=1` for unity builds; `XR_RENDERERS` selects render DLLs (net774).
- **Tests:** `bin\x64\Release\xrTests.exe` (doctest); a suite: `xrTests.exe -ts=<suite>`, a case: `-tc="name*"`; all test kinds together: `stand_tests.bat` (`cpp [doctest keys]`, `py`, `checks`; report in `tools\bench\last_tests.txt`). Core-related suites: `core_*` (strings, ini, streams, compress, fs, xml, cdb), `compute*`, `gpu_compute`, `noise`, `priority_flood`, `frame_census`.
- **Gates:** `python tools/ci/run_checks.py` (gates.py, sdk_abi_gate.py, luacheck, clang-format, xrTests); layer guard `python tools/deps/scan_includes.py --check`; module graph `python tools/deps/vcxproj_graph.py` (writes `doc/modules.md`).
- **Console server:** `xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)` (`doc/launch_params.md`); the older form is `xrEngine.exe -cop -headless -nosound -i -start ...`; `-rgpu` gives the headless server a real renderer.
- **Frame from parameters:** `xrFrame` with `--level`, `--pos`, `--hpb`, `--npc`, `--anim`, `--visual <ogf>`, `--out <png>`, `--hud`, `--serve` (then lines on stdin such as `frame --pos x,y,z --out 2.png`, `frame quit`); `-hidden`, `-dg_software` (WARP).
- **Threading diagnostics:** `-jobs_serial` (bisect races), `-strict_phase`, `-strict_locks`, `-no_flight`, console `flight_dump [N]`, `stat_dump`, `-frame_diag` / `-frame_diag_all`; Tracy in Mixed.
- **Crash analysis:** dumps and attachments in `crashdb\reports` (Windows); hang dumps `hang_*.dmp` (last five kept); `-bugtrap` for the old handler. ASan: build configuration `Debug ASan`. TSan: CMake `-DXRAY_USE_TSAN=ON` on Linux with `xrTests` and a headless server with bots.
- **Memory modes:** `-mem_check` or `XRAY_MEM=check`, `-sysalloc` or `XRAY_MEM=sys`; the active mode is written to the log at start.
- **Resources:** `-res_sync` and `res_dump` were designed (resources_plan §3) — confirm in `doc/console_commands.md` before use; `r_tex_report`/`t-report` print the texture inventory (RS3.0).
- **Stand scripts at repo root:** `stand.bat <step>`, `stand_diag.bat`, `stand_hang.bat`, `stand_ui.bat` (UI), `stand_tests.bat`.

## Detailed documents (Russian)

| Document | Contents | State |
|---|---|---|
| [`framework_plan.md`](../framework_plan.md) | One framework instead of xrEngine/xrCore/xrAPI, naming rule, steps F1–F8, embed API, xrServer, xrFrame, risks, project/DLL count | active (F1–F5 done; F6–F8 open) |
| [`architecture_plan.md`](../architecture_plan.md) | Sections A (layers, A.5 target, A.6 steps, A.7 pointer) and E (error catching E0–E6), plus G (WASM) and H (shader models) | A.1–A.4 superseded by A.5/A.6; E reference (closed); G/H belong to the render area |
| [`threads_plan.md`](../threads_plan.md) | Physics, animation and render on xrJobs; frame graph T0–T7 | active (T4–T7 open) |
| [`resources_plan.md`](../resources_plan.md) | Resource manager RS0–RS5, principle, caches, measurements | active (RS3.1+, RS4.2, RS5 open) |
| [`libs_plan.md`](../libs_plan.md) | Third-party library analysis, FidelityFX (§3a), `xrCompute` (§3b, C0–C5, measurements) | §3b active; §1–§3 reference ("not taken into work"); §4 order is partly stale |
| [`modules.md`](../modules.md) | Generated module table and dependency graph | reference, regenerate with `tools/deps/vcxproj_graph.py` (generated file, do not edit by hand) |
| [`rhi_inventory.md`](../rhi_inventory.md) | Inventory of direct D3D11 use in the render module (A3.5.0, net790) | superseded (D3D11 types replaced by `rhi::*`, net840–net852); render area |
| [`roadmap.md`](../roadmap.md) | Work log; "Сделано" sections 1–3 (layers, render decoupling, xrJobs), net entries, "Дальше" | active as a log; the top "Дальше" is historical (September) |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | Last all-time summary | reference; superseded by the net1402 snapshot in `roadmap.md` and this document set |
| [`status-2026-10-16.md`](../status-2026-10-16.md), [`status-2026-10-08.md`](../status-2026-10-08.md), [`status-2026-10-01.md`](../status-2026-10-01.md), [`status-2026-09-23.md`](../status-2026-09-23.md) | Earlier summaries | superseded |
| [`launch_params.md`](../launch_params.md) | Command-line keys (`-jobs_serial`, `-hidden`, `-console_stdio`...) | active |
| [`console_commands.md`](../console_commands.md) | Console variables and commands | active |
| [`test_plan.md`](../test_plan.md) | Coverage by module layer; xrCore/xrEngine packages (§19) | active |
| [`architecture-layers.svg`](../architecture-layers.svg), [`architecture-target.svg`](../architecture-target.svg) | Layer and target diagrams (generated) | reference; the layers SVG pre-dates net1161 until rebuilt (F8) |
| [`architecture-runtime.svg`](../architecture-runtime.svg), [`architecture-render.svg`](../architecture-render.svg), [`architecture-step2-deps.svg`](../architecture-step2-deps.svg) | Runtime, render and step-2 dependency diagrams | runtime/render: reference; step2-deps: superseded |

## Checkpoint notes for AI agents

- **Net numbers are global.** Every step gets the next `netNNNN` and an entry in `doc/roadmap.md`; keep `.bak_netNNNN` copies of files you rewrite (repo convention). After a step update this document's Done/In progress and `doc/en/TODO.md`.
- **Paths:** the tree was reorganised in net1161–net1175. Old docs and old roadmap entries use old paths; map them with the table in `architecture_plan.md` A6. Includes use full paths from `src/` (for example `Core/xrCore/xrCore.h`, `Engine/xrEngine/...`).
- **Layer rule:** a module may include only its layer or below. Run `scan_includes.py --check` after moving code; do not add entries to `upward_baseline.json` to hide a problem. New hosts go to the `entry` layer.
- **No static-library projects** by the naming rule: what is not a DLL becomes a folder. A solution project name equals its binary name.
- **Thread safety defaults:** create locks with `Lock(name, rank)`, mark shared data with `XR_GUARDED_BY`, protect world mutation with `XR_EXCLUSIVE` / `XR_ASSERT_MAIN`; render must not mutate the spatial database (`XR_ASSERT_NOT_DURING_RENDER`). When a crash is not reproducible, try `-jobs_serial` first, then the ASan configuration and `flight_recorder.txt`.
- **No API without a consumer** (xrJobs priorities, xrCompute engine hookup): measure first, name the acceptance gate before editing, build and verify each step before the next (house rules of all plans).
- **Old renderer is not reworked** for snapshots or multi-thread recording; those live in DG/NG only. Do not add per-thread render work to the classic path.
- **Command line:** new keys belong in `EngineDesc`/`launch_params.md`, not in new `strstr(Core.Params, ...)` reads; document each new key in `doc/launch_params.md`.
- **Open questions / unverified:** exact state of RS3.1+ and RS4.2 after net936 (only roadmap entries up to net936 were checked for RS); contents of `src/Core/xrMiscMath`, `src/Core/xrCommon`, `src/Core/Include` after F1; whether `res_dump`/`-res_sync` exist in code; whether `xrPreview.dll` is still built on its own reader (framework_plan lists it as an open F5 item); the ru/ua translations are expected to be created by other agents.
