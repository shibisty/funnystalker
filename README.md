# xray-1.7

## Status: experimental

An engine for the S.T.A.L.K.E.R. games (Shadow of Chernobyl, Clear Sky, Call
of Pripyat). It is based on X-Ray 1.6.02 as maintained by
[OpenXRay](https://github.com/OpenXRay/xray-16), by way of the
[TmLev/xray-16](https://github.com/TmLev/xray-16) fork. Since September 2026
the project has followed its own path and is no longer a fork of OpenXRay in
the usual sense: the runtime architecture, networking, build and several
subsystems have been rewritten around a single goal.

Documentation: [`doc/en`](doc/en/README.md) (English, main),
[`doc/ru`](doc/ru/README.md), [`doc/ua`](doc/ua/README.md); the detailed working
plans and the change log in `doc/` are in Russian. Commit messages are in
English.

This is a hobby project and is not affiliated with GSC Game World. Mods and
builds based on it must follow the GSC [EULA](https://www.gsc-game.com/eula/)
and [fan content guidelines](https://www.gsc-game.com/guidelines/).

## Related projects

* **Game resource viewer** – [Game Model Viewer](https://chromewebstore.google.com/detail/game-model-viewer/fekpkhcdiimdfjhiamaadhpmfiikknof?authuser=0&hl=en) (Chrome extension)
* **Game save viewer** – [shibisty/ext-gs](https://github.com/shibisty/ext-gs)
* **Render museum** – [shibisty/blender-xray](https://github.com/shibisty/blender-xray)
* **X-Ray 1.0 development history** – [shibisty/xray-vss-archive](https://github.com/shibisty/xray-vss-archive)
* **Terrain for Godot** – [shibisty/godot-terra](https://github.com/shibisty/godot-terra)
* **Particle editor** – [shibisty/particles-editor](https://github.com/shibisty/particles-editor)
* **Material editor** – [shibisty/material-editor](https://github.com/shibisty/material-editor)
* **Shader editor** – [shibisty/shader-editor](https://github.com/shibisty/shader-editor)
* **Sound generator** – [shibisty/sound-generator](https://github.com/shibisty/sound-generator)

[![Patreon](https://c5.patreon.com/external/logo/become_a_patron_button.png)](https://www.patreon.com/cw/shibisty)

## Goal

**The whole of A-Life lives in the simulation; "online" is only the level of
detail inside the player's view. The client plays back the world, it does not
think for it. A second player is just another client of the same simulation.**

Everything else follows from this. The world and its logic (A-Life, AI,
scripts, authoritative physics, inventory, quests) run on the server; the
client receives views, interpolates them and sends the player's intents.
Single player is the same server with one client.

## Architecture

### Runtime: server and clients

```
            ┌───────────────── server (-headless) ───────────────┐
            │ A-Life · stalker and monster AI · Lua schemes      │
            │ physics · inventory, trade, quests · sound events  │
            │ for AI · mp/server: intents → validation → world;  │
            │ views and PDA projection → owner                   │
            └───────────────┬─────────────────────▲──────────────┘
    pose frames (unreliable │                     │ player intents
    channel), spawn, events │  GameNetworking-    │ (use, talk, trade,
    and views (reliable)    ▼  Sockets, 2 channels│  upgrade)
            ┌───────────────── client (player) ──┴───────────────┐
            │ render · sound · UI · input                        │
            │ NPCs and monsters are puppets: frame queue,        │
            │ 100 ms interpolation, animation codec              │
            │ mp/client: applying views, sending intents         │
            └────────────────────────────────────────────────────┘
```

* **Headless server** (`-headless`): no window, no image, no sound device;
  A-Life and AI work exactly as in the game. Lighting for NPC vision is
  estimated on the server from weather and geometry, not from the renderer.
* **Puppet client.** The stalker brain runs only on the server (the
  `stalker_sim::tick` seam); on the client, NPCs and monsters play back pose
  and animation frames.
* **The `src/Game/xrGame/mp/` module** holds all multiplayer-model logic and is
  built with strict compiler flags:
  * `protocol/` – player messages (`GE_PLAYER_*`) with a single
    `serialize()` function for writing, reading and size, the message
    registry, PDA sections; fully covered by tests;
  * `core/` – process roles and "authority tokens" (`ServerAuthority`,
    `ClientView`: server logic cannot be called from a client path – it will
    not compile), the client ↔ actor session, strong ids;
  * `server/` – intent dispatcher with checks (`intent_guard`), dialogue,
    trade, upgrades, player view, PDA collection;
  * `client/` – applying views and sending intents; the UI calls only this;
  * `diag/` – censuses behind `-mp_diag`, hang watchdog.
* **SDK** (`-sdk`) – a privileged client with tools (`xrSdk`, weather
  editor) on top of the same world.

### Build: layers

Projects are arranged in layers (platform → core → subsystems → framework →
services → game → entry points), and "upward" dependencies are forbidden:
`tools/deps/scan_includes.py` checks this on every `xrCore` build (currently
0 upward dependencies). Diagrams
(regenerated by scripts in `tools/deps`):
[`doc/architecture-layers.svg`](doc/architecture-layers.svg) (build layers),
[`doc/architecture-runtime.svg`](doc/architecture-runtime.svg) (runtime) and
[`doc/architecture-render.svg`](doc/architecture-render.svg) (the DG renderer:
layers down to the graphics API and which parts of the frame run on the CPU
or the GPU).

### Renderer

```
xrEngine            IRender, frame phases rp_*/cb_* with GPU timings
  → xrRender, xrRender_R2   level loading, sectors/HOM, dsgraph, shaders per pipeline
  → xrRenderDX11      CBackend, StateManager, rhi::* types (Diligent objects in DG)
  → xrRenderPC_DG     PSO/SRB cache, indirect draws, compute passes, bindless tables
  → Diligent Engine   D3D12 (default) | Vulkan (V4 in progress) | D3D11 (fallback, to be dropped) | WebGPU (planned)
```

* **One render module, two pipelines.** "Classic" reproduces the R4 image
  (`-r4`), "new" is the DG renderer (`-rdg`); `r_pipeline` switches them on a
  running level. The old R4 DLL is no longer built.
* **Everything goes through Diligent.** The engine's render code speaks
  `rhi::*` types, which in the DG module are Diligent objects; there are no
  direct D3D11 calls left in it. D3D12 is the default backend (DXC, shader
  model 6.6–6.8 from the device, bundled Agility SDK, deferred contexts,
  DLSS); D3D11 remains as a fallback.
* **GPU-driven static geometry** (`doc/gpu_driven_plan.md`). Level geometry is
  stored in pages referenced as {page, offset} – the format meant for very
  large worlds; materials are bindless (texture and material tables, lightmaps
  as table indices); static level geometry is culled on the GPU and drawn with
  indirect draws per shader program, and so is the static geometry of the sun
  shadow cascades.

### Subsystems

| `src/` directory | Contents |
|---|---|
| `xrCore` | memory, strings, file system, `xrJobs` – the frame graph with stages and dependencies |
| `xrEngine` | device, frame, console, level, input; render contracts in `Include/` |
| `Engine/Render` | renderers: **DG** (one module: the "classic" pipeline = R4 image, `-r4`; the "new" pipeline, `-rdg`), GL, null (server); switching on a loaded level (`doc/renderer-hot-switch.md`). DG runs on Diligent Engine – D3D12 by default, Vulkan (V4 in progress), D3D11 as a fallback – with GPU culling and bindless materials for level geometry; the "new" pipeline has its own shader set `gamedata/shaders/dg`: G-buffer with linear depth, TAA, DLSS-SR/DLAA, GTAO, AgX and histogram exposure, PBR-lite (GGX, metal), SSR, water with absorption and caustics, 4 cached sun cascades and contact shadows, Hillaire atmosphere, volumetric clouds, volumetric fog and epipolar light shafts, irradiance probes and SSGI (`doc/dg_plan.md`) |
| `Engine/Render/xrRenderNG` | NG, the next-generation renderer prototype (`-rng`, net1199+): clustered point and spot lights, static-layer shadow cache for lamps; reference – the Godot fork for Mariner and Spartan Engine (`doc/ng_plan.md`) |
| `Engine/xrCompute` | computations in several paths (CPU jobs, GPU compute) behind one interface; first consumer – Priority-Flood for puddles (`doc/libs_plan.md` §3b) |
| `xrNetServer` | transport on GameNetworkingSockets (reliable and unreliable channels), protocol client and server |
| `xrGame` | the game: A-Life, AI, actor, inventory, UI; `mp/` – the multiplayer model; mechanisms are built as `xrGameplay.dll`, and items, zones and monsters are assembled from blueprints (`doc/game_plan.md`) |
| `xrSound` | sound: miniaudio with a custom mixer (OpenAL removed, net626); without a device – null (server, sends world sound to clients); `.ogg`, `.wav`, `.flac`, `.mp3`, output up to 7.1; listener environment from geometry – reverb, echo, occlusion, deafening (`doc/sound_plan.md`, `doc/modding_sound.md`) |
| `xrPhysics` | physics on Jolt only (ODE removed from the project, net744): items, joints, ragdolls and knockdowns, vehicles, destruction; actor and NPCs use `CharacterVirtual` with Source-style rules (steps, ground snapping, ladders) (`doc/physics_plan.md`, `doc/modding_physics.md`) |
| `xrEngine/animation` | skeleton and pose without a GPU, ozz-animation (inside xrEngine since net1168) |
| `xrEngine/world` | the world without a renderer: weather and conditions at a point, indoor/outdoor, wind – identical on server and clients (`doc/world_plan.md`) |
| `xrUI` | the whole interface module (xrUICore renamed, net1169): windows and widgets, plus the new RmlUi + QuickJS-ng + FreeType presentation (`doc/ui_plan.md`); screens are described by blueprints in `gamedata/ui/screens.ltx` (`doc/ui_split_plan.md`) |
| `xrCore/cdb`, `xrCore/net`, `xrCore/resources`, `xrEngine/{script,particles,materials}`, `xrGame/entities`, `xrAICore` | collision, network transport and protocol, resource queue, Lua (LuaJIT + luabind), particles, materials, server objects, navigation — folded into xrCore / xrEngine / xrGame by the framework plan (`doc/framework_plan.md`, net1166–1169) |
| `xrServer` | the server as a console application (net1172): same engine and game as `xrEngine.exe -headless`, no window, null renderer, log to stdout, console commands from stdin, Ctrl+C quits; built on the embedding API `xrEngine/embed` (`doc/framework_plan.md` §3.5–3.6) |
| `xrFrame` | a frame on demand from the console, no screen (net1173): hidden window, DG renderer, `--level --pos --hpb --fov --frames --out`, `--software` for a machine without a GPU (WARP); `--npc/--visual/--anim` put a game object or a raw `.ogf` with an animation in front of the camera (net1174/1176); `--serve` keeps the level loaded and renders further frames from `frame ...` lines on stdin (net1177); like Godot `--headless` + a screenshot |
| `xrSdk`, `sdk-python/`, `editors/` | SDK: the engine inside a PyQt6 window (`sdk-python`, `xrSdk.dll` via ctypes) – object selection and moving, spawning, weather, time, capture; weather editor |
| `xrTests` | unit tests (doctest), bottom-up by layer: core, engine, AI, game outside `mp/`, protocol, PDA, intent rules, physics, sound formats, render math, UI blueprints (`doc/test_plan.md`) |

## Status

As of December 10, 2026 (log up to net1443, November 20). The full checkpoint –
current focus, every area's done / in progress / next, unverified steps – is
[`doc/en/TODO.md`](doc/en/TODO.md).

* **Now: interface split.** All game screens already run on RmlUi + QuickJS
  (menu, HUD, PDA with map, dialogue, inventory, trade, mechanic, load/save).
  Screens are now described by blueprints (`gamedata/ui/screens.ltx`): a
  document reads only the game models and sends only the intents its blueprint
  allows (UI0–UI2c, `stand_ui.bat` 17/17). Next: RmlUi on GL (UI2d), the fate of
  the 114 old screen units (UI1), moving the remaining screens (UI3), then
  removing the old windows ([`doc/en/ui.md`](doc/en/ui.md)).
* **World and networking.** A `-headless` server (also as the console app
  `xrServer`) and puppet clients; co-op (`/listen`); combat, dialogue, trade,
  upgrades and the PDA go through the server. In progress: "player first" and
  game layers – every player has a profile, weather and the world tick belong to
  the world, the simulation must not wait for a player, mp maps become world
  levels ([`doc/en/network.md`](doc/en/network.md), [`doc/en/world.md`](doc/en/world.md)).
* **Game into blueprints.** Gameplay mechanisms live in `xrGameplay.dll`; items,
  zones and monsters are assembled from blueprints (G0–G4, G5 partly)
  ([`doc/en/game.md`](doc/en/game.md)).
* **Renderer.** DG on Diligent: D3D12 by default, Vulkan renders the game (V3
  done, V4–V6 next, then D3D11 is dropped). GPU-driven static geometry
  (GD0–GD5), baked virtual geometry `level.vg` (VG0–VG5), far plane with tree
  imposters and terrain beyond the level edge (FP1–FP6), parallax on all
  materials; SDF GI (G1–G6) is written and awaits in-game checks. **NG**
  (`-rng`), the next-generation prototype: clustered lights and a static shadow
  cache for lamps (Jupiter `rp_lights` CPU 10 → 2.4 ms)
  ([`doc/en/render.md`](doc/en/render.md)).
* **Physics** – Jolt only (ODE removed); **sound** – miniaudio with acoustics
  from geometry; **animation** – ozz. These areas are stable; destruction
  (plan D) is at the census stage.
* **Quality** – `xrTests` grows bottom-up through the module layers (19 test
  packages in net1435), benches and `stand*.bat` runs, CI with gates; Debug/ASan
  builds, Crashpad + Sentry, flight recorder, lockdep, Tracy, TSan
  ([`doc/en/tools.md`](doc/en/tools.md)).

Known issues: `FATAL: Too many lmap-textures` loading Jupiter, a DG leak on exit,
walls behind a sector portal on the ladder to the Zaton barge hatch flicker for a
frame.

## Documentation

Every area has one document with the same sections (summary, code map, done, in
progress, planned, known issues, how to verify, detailed documents, notes for AI
agents). English is the source; Russian and Ukrainian are translations.

| Area | English | Русский | Українська |
|---|---|---|---|
| Checkpoint and TODO | [TODO](doc/en/TODO.md) | [TODO](doc/ru/TODO.md) | [TODO](doc/ua/TODO.md) |
| Core, framework, threading | [core](doc/en/core.md) | [core](doc/ru/core.md) | [core](doc/ua/core.md) |
| Render | [render](doc/en/render.md) | [render](doc/ru/render.md) | [render](doc/ua/render.md) |
| Physics and destruction | [physics](doc/en/physics.md) | [physics](doc/ru/physics.md) | [physics](doc/ua/physics.md) |
| Animation | [animation](doc/en/animation.md) | [animation](doc/ru/animation.md) | [animation](doc/ua/animation.md) |
| Audio | [audio](doc/en/audio.md) | [audio](doc/ru/audio.md) | [audio](doc/ua/audio.md) |
| Network and multiplayer | [network](doc/en/network.md) | [network](doc/ru/network.md) | [network](doc/ua/network.md) |
| AI and A-Life | [ai](doc/en/ai.md) | [ai](doc/ru/ai.md) | [ai](doc/ua/ai.md) |
| Game | [game](doc/en/game.md) | [game](doc/ru/game.md) | [game](doc/ua/game.md) |
| World | [world](doc/en/world.md) | [world](doc/ru/world.md) | [world](doc/ua/world.md) |
| UI | [ui](doc/en/ui.md) | [ui](doc/ru/ui.md) | [ui](doc/ua/ui.md) |
| Effects | [fx](doc/en/fx.md) | [fx](doc/ru/fx.md) | [fx](doc/ua/fx.md) |
| Assets, import, modding | [assets](doc/en/assets.md) | [assets](doc/ru/assets.md) | [assets](doc/ua/assets.md) |
| Tools, SDK, tests, CI | [tools](doc/en/tools.md) | [tools](doc/ru/tools.md) | [tools](doc/ua/tools.md) |

Detailed working documents (Russian) stay in `doc/`: the change log
[`doc/roadmap.md`](doc/roadmap.md) (`netNNN`: measurement, cause, fix), per-track
plans `doc/*_plan.md`, modder references `doc/modding_*.md`, console commands and
launch parameters ([`doc/console_commands.md`](doc/console_commands.md),
[`doc/launch_params.md`](doc/launch_params.md)), the SDK
([`sdk-python/README.md`](sdk-python/README.md)) and third-party libraries
([`Externals/README.md`](Externals/README.md)).

## Building

**Windows** (main platform): Visual Studio 2022 (v143), x64.

```
git clone --recursive https://github.com/shibisty/funnystalker.git
nuget restore src\engine.sln
msbuild src\engine.sln /m /p:Configuration=Release /p:Platform=x64
bin\x64\Release\xrTests.exe
```

Third-party libraries are git submodules (see
[`Externals/README.md`](Externals/README.md)). If you cloned without
`--recursive`, or after pulling a change to the submodules, run:

```
git submodule update --init --recursive
```

GameNetworkingSockets and protobuf are built as projects of the solution.
Binaries go to `bin\x64\<configuration>`.

**CMake** (Linux): supported; in CI it is a manual, non-blocking Ubuntu
build. The main check is Windows.

**CI** (`.github/workflows`): build and `xrTests` on every push; checks –
whitespace and encoding, clang-format for `src/Game/xrGame/mp` and `src/Tests/xrTests`,
luacheck for scripts, and "gates" (`tools/ci/gates.py`: no game-mode checks
or `VERIFY` in `mp/`, the number of `db.actor` uses in world scripts does not
grow, ODE does not come back).

## Running

An installed copy of the game is required (GSC resources); the game key is
`-soc`, `-cs` or `-cop`.

```
:: server
xrEngine.exe -cop -headless -i -nosound -noprefetch -nosplash -start server(all/single/alife/listen) client(localhost)
:: client (its own fsgame with a separate _appdata_client folder)
xrEngine.exe -cop -nosplash -start client(127.0.0.1) -fsltx fsgame_client.ltx
```

Renderer: `-rdg` (the DG "new" pipeline; shaders in `gamedata/shaders/dg`),
`-r4` (the same module with the "classic" pipeline) or `-rgl`; graphics API:
`-r_api d3d12` (default) or `d3d11`; `-d3d_debug` (Debug/Mixed builds) enables the D3D debug layer. SDK:
`python sdk-python/main.py` (see [`sdk-python/README.md`](sdk-python/README.md)).
Full lists: launch parameters – [`doc/launch_params.md`](doc/launch_params.md),
console commands – [`doc/console_commands.md`](doc/console_commands.md).

Diagnostics: `-mp_diag all` (network and frame censuses, `~ diag.*` lines),
`-snd_diag` (sound census), `-hang_ms <ms>` / `-no_hang_watchdog` (hang
watchdog).

## How we work

* Measure before changing; the acceptance criterion is named before the change.
* Every change gets a `netNNN` number in the code (a short reference) and an
  entry in `doc/roadmap.md` (history, measurement, cause).
* `VERIFY` is empty in Release and does not count as a check; `mp/` uses
  `XR_EXPECT`.
* A refactoring step does not change behaviour: build, tests and a
  "server + client" run pass before the next step starts.

## License

[`License.txt`](License.txt): the project is a derivative work based on the
X-Ray Engine source code (GSC Game World) and is not an official GSC product.
Changes and new code by OpenXRay and contributors are under the MIT license;
when making modifications, follow the GSC EULA and fan content guidelines.
Third-party libraries in `Externals/` are under their own licenses (for
example, miniaudio – public domain or MIT No Attribution).

## Thanks
* [OpenXRay](https://github.com/OpenXRay/xray-16) – for the engine this project grew out of: x64, years of fixes and refactoring, the build system and the renderers. Everything listed below is their work and their community.
* [TmLev](https://github.com/TmLev) and the [TmLev/xray-16](https://github.com/TmLev/xray-16) fork – the direct starting point of this repository.
* [GSC Game World](https://gsc-game.com/) – for creating S.T.A.L.K.E.R. and supporting the community.
* Loxotron – for making the engine sources available.
* [All the OpenXRay contributors](https://github.com/OpenXRay/xray-16/graphs/contributors) – for making the project what it is:
  * The OpenXRay team:
    * [nitrocaster](https://github.com/nitrocaster) – original project founder and former project leader (2014-2018).
    * [Kaffeine](https://github.com/Kaffeine) – initial work on the Linux port, refactoring, polishing.
    * [CrossVR](https://github.com/CrossVR) (Armada651) – creation of the OpenGL renderer, work on the build system, other project maintenance work.
    * [andrew-boyarshin](https://github.com/andrew-boyarshin) – work on the build system.
    * [CasualDev242](https://github.com/CasualDev242) (Swartz27) – work on renderer features.
    * [awdavies](https://github.com/awdavies) – project maintenance work.
    * [Xottab_DUTY](https://github.com/Xottab-DUTY) – former project leader (2018-2026), gathering a new team, creation of the community (GitHub, Discord, VK), defining project guiding principles and goals, working on many areas of tasks (core, renderering, AI, gameplay, UI), SOC/CS/COC support.
    * [intorr](https://github.com/intorr) – work on the project quality, memory leaks, refactoring and optimizations.
    * [eagleivg](https://github.com/eagleivg) – main part of the work on Linux port.
    * [q4a](https://github.com/q4a) – main part of the work on Linux port.
    * [SkyLoader](https://github.com/SkyLoaderr) – OpenGL renderer improvements, stabilization and polishing, other project work.
    * [qweasdd136963](https://github.com/qweasdd136963) – supporting the [OXR_COC](https://github.com/qweasdd136963/OXR_CoC) project (Call of Chernobyl port to latest OpenXRay), other project work on new features, refactoring and bug fixing.
    * [JohnDoe_71Rus](https://github.com/johndoe71rus) – our regular tester.
    * [Chip_exe](https://github.com/007exe) – work on Linux port, maintaining AUR package, our regular tester.
    * [a1batross](https://github.com/a1batross) – work on Linux port.
    * [The Sin!](https://github.com/FreeZoneMods) – new features, refactoring, bug fixing polishing.
    * [Zegeri](https://github.com/Zegeri) – work on Linux port, code quality, fixes, polishing.
    * [drug007](https://github.com/drug007) – work on Linux port.
    * [vTurbine](https://github.com/vTurbine) – work on renderer multithreading, improvements and refactoring.
    * [Zigatun](https://github.com/Zigatun) – work on ARM port.
    * [Masterkatze](https://github.com/Masterkatze) – work on the build system, bug fixing.
    * [Chugunov Roman](https://github.com/ChugunovRoman) – work on [porting Call of Chernobyl to latest OpenXRay](https://github.com/ChugunovRoman/xray-16), extending functionality for modmakers.
    * [yohjimane](https://github.com/yohjimane) – lead developer (2026-current), work on introducing many new features, fixing original engine bugs
  * Other contributors:
    * [alexgdi](https://github.com/alexgdi) – work on organizing project infrastructure, external dependencies.
    * [Shoker](https://github.com/ShokerStlk) – contributing new features, bug fixing.
    * [Alundaio](https://github.com/revolucas) – useful new features, bug fixes and optimizations.
    * [NeoAnomaly](https://github.com/NeoAnomaly) – help with debug functionality on Windows.
    * [RainbowZerg](https://github.com/RainbowZerg) – work on the renderer features, bug fixing.
    * [FozeSt](https://github.com/FozeSt) – help with some fixes and features.
    * [justtails](https://github.com/justtails) (mrnotbadguy) – work on gamepads support and bug fixing.
    * [devnexen](https://github.com/devnexen) – work on FreeBSD support and portability.
    * [vamit611](https://github.com/vamit611) – work on code quality and bug fixes.
    * [ZeeWanderer](https://github.com/ZeeWanderer) – work on the build system.
    * [GeorgeIvlev](https://github.com/GeorgeIvlev) – work on the build system, bug fixing.
    * [r-a-sattarov](https://github.com/r-a-sattarov) – work on portability and E2K support.
    * [TmLev](https://github.com/TmLev) – work on code quality and Docker support.
    * [Plotja](https://github.com/Plotja) – work on new gameplay features, bug fixes, portability, polishing.
    * [jjdredd](https://github.com/jjdredd) – work on various useful features.
    * [dimhotepus](https://github.com/dimhotepus) – work on code quality.
    * [HeapRaid](https://github.com/HeapRaid) – work on renderer cleanup, code quality, portability.
    * [OPNA2608](https://github.com/OPNA2608) – maintaining NixOS package, work on portability.
    * [kosumosu](https://github.com/kosumosu) – work on portability, including E2K support, and renderer features.
    * [Graff46](https://github.com/Graff46) – work on various scripting features.
    * [vertver](https://github.com/vertver) – work on macOS support.
    * [Lnd-stoL](https://github.com/Lnd-stoL) – work on macOS support.
    * [GermanAizek](https://github.com/GermanAizek) – work on code quality, finding and fixing vanilla bugs.
    * [dasehak](https://github.com/dasehak) – work on FreeBSD support, finding and fixing vanilla bugs.
    * [Hrust](https://github.com/Hrusteckiy) – work various features, including UI, CS/SOC support and bug fixes.
    * [johncurley](https://github.com/johncurley) – work on EFX, bugs and portability.
    * [v2v3v4](https://github.com/v2v3v4) – work on physics, useful help with the engine and showing sexy screenshots and videos about his X-Ray fork, but refusing to send pull requests :D
    * [Neloreck](https://github.com/Neloreck) – work on extending Lua scripting features.
    * [sobkas](https://github.com/sobkas) – work on code quality and bug fixing.
    * [AMS21](https://github.com/AMS21) – work on CMake, code quality, and project standards and infrastructure.
    * [olefirenque](https://github.com/olefirenque) – work on multithreading and code optimization.
    * [tsmp](https://github.com/tsmp) – work on performance and code optimization.
  * Individuals, whose work was used, merged or imported:
    * [Im-Dex](https://github.com/Im-dex/xray-162) – x64 support, work on the engine.
    * [tamlin-mike](https://github.com/tamlin-mike) – work on the build system.
    * [Vincent](https://github.com/0xBADEAFFE) – work on the Linux port.
    * [abramcumner](https://github.com/abramcumner) – useful fixes and additions.
    * [Morrey](https://github.com/morrey) (nouverbe, [viventaje](https://github.com/viventaje)) – work on DX12 renderer, Clear Sky support and his Return to Clear Sky mod.
    * [avoitishin](https://github.com/avoitishin) – work on scripting features expansion, other improvements and fixes.
  * Financial supporters:
    * [nitrocaster](https://github.com/nitrocaster), Lukas Friedrich, Luke Jones, NekoIt, Igor Polyakov,
    * Incognito, PJ, RazDva, astral jellybean, Kirill Reprintsev,
    * [John Curley](https://github.com/johncurley), The ParaziT, [clayne](https://github.com/clayne), [sobkas](https://github.com/sobkas), MANfromMOON,
    * Valevicor, Nac, Midiy, Vadim Balashov, Jacob Arms,
    * CatWMuttonChops, Reed777, Interpreter_, nexusasx10, [Egor Olefirenko](https://github.com/olefirenque),
    * Igor Zharenko, SLF, Dmitriy Terletskiy, Alex Brodskiy, Neizvestniy Chelovek,
    * LinuxNerd, [tyabus](https://github.com/tyabus), [Sevenfortyseven](https://github.com/Sevenfortyseven), 777yur0k, ItzVladik,
    * @psistore, @forealdo25, Tech Racoon
* Particular projects and their contributors:
  * [Oxygen](https://github.com/xrOxygen) – for being our friends and giving tips and help with new features, optimizations, bug fixes, etc.
  * [Shoker Weapon Mod](https://github.com/ShokerStlk/xray-16-SWM) – for first introducing 3D (PiP) scopes and implementing new features to overall improve the weaponry of the game.
  * [OGSR](https://github.com/OGSR/OGSR-Engine) – for amazing work on Shadow of Chernobyl.
  * [Call of Chernobyl](https://github.com/revolucas/CoC-Xray) – for useful new features, bug fixes and optimizations.
    * [Anomaly](https://www.moddb.com/mods/stalker-anomaly) – for pushing the boundaries, adding new features and enhancing player experience.
  * [Lost Alpha](https://www.moddb.com/mods/lost-alpha) – for their effort on restoring the old game concept.
    * Lost Alpha DC – for continuing work on Lost Alpha and mastering it.
  * [Living Zone](https://vk.com/projektx) – for pushing the limits of our engine past the edge.
  * [OpenXRay Gunslinger](https://www.moddb.com/mods/openxray-gunslinger) – for introducing new fascinating features and enhancing the game experience with players-approved weapon pack on top of OpenXRay.
  * [IX-Ray](https://github.com/ixray-team) – for being at the edge of technology.
* Companies:
  * [CoderGears](https://www.cppdepend.com) – thanks for providing a [free Pro Licence for CppDepend](https://www.cppdepend.com/cppdependfoross), an amazing and powerful tool for C and C++. <br>
    [![CppDepend logo](https://www.cppdepend.com/images/cppdependlogo.png)](https://www.cppdepend.com)
  * [PVS-Studio LLC](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) – thanks for proving us a [free licence](https://pvs-studio.ru/ru/order/open-source-license/?utm_source=website&utm_medium=github&utm_campaign=open_source) for PVS-Studio, a static analyzer for C, C++, C#, and Java code.

* Third-party libraries (git submodules in `Externals/`) and their authors:
  * [Jolt Physics](https://github.com/jrouwe/JoltPhysics) by Jorrit Rouwe – the physics engine behind all of xrPhysics.
  * [miniaudio](https://github.com/mackron/miniaudio) by David Reid – audio decoding and output for xrSound.
  * [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut – debug and tool UI.
  * [AMD GPU Services (AGS) SDK](https://github.com/GPUOpen-LibrariesAndSDKs/AGS_SDK) by AMD – GPU and driver information.
  * [GLI](https://github.com/g-truc/gli) by Christophe Riccio (g-truc) – image and texture loading.
  * [LuaJIT](https://github.com/OpenXRay/LuaJIT) by Mike Pall, in the OpenXRay fork – the Lua runtime for game scripts.
  * [luabind-deboostified](https://github.com/OpenXRay/luabind-deboostified) – C++ bindings for Lua, maintained by OpenXRay.
  * [xrLuaFix](https://github.com/OpenXRay/xrLuaFix) – Lua extensions (including LuaFileSystem), maintained by OpenXRay.
  * [sse2neon](https://github.com/DLTcollab/sse2neon) by DLTcollab – SSE intrinsics on ARM NEON.
  * [sentry-native](https://github.com/getsentry/sentry-native) by Sentry, with [Crashpad](https://chromium.googlesource.com/crashpad/crashpad) by the Chromium authors – out-of-process crash reports and minidumps.
  * [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets) by Valve – the network transport.
  * [Protocol Buffers](https://github.com/protocolbuffers/protobuf) by Google – required by GameNetworkingSockets.
  * [RmlUi](https://github.com/mikke89/RmlUi) by Michael R. P. Ragazzon and contributors – the HTML/CSS user interface library behind the new UI.
  * [QuickJS-ng](https://github.com/quickjs-ng/quickjs) by the QuickJS-ng team, based on QuickJS by Fabrice Bellard and Charlie Gordon – the JavaScript engine for UI scripts.
  * [FreeType](https://freetype.org) by David Turner, Robert Wilhelm, Werner Lemberg and contributors – font rendering for the new UI. Portions of this software are copyright © 2026 The FreeType Project (www.freetype.org). All rights reserved.
  * [PT Sans and PT Mono](https://www.paratype.com/public) by ParaType – the default UI fonts (SIL Open Font License 1.1).
  * Also included as copies: [Diligent Engine](https://github.com/DiligentGraphics/DiligentCore) (DG renderer), [NVIDIA DLSS](https://github.com/NVIDIA/DLSS), [Tracy](https://github.com/wolfpld/tracy), [ozz-animation](https://github.com/guillaumeblanc/ozz-animation), [meshoptimizer](https://github.com/zeux/meshoptimizer), [doctest](https://github.com/doctest/doctest), OPCODE by Pierre Terdiman, Discord Game SDK.

If your work is being used in this project and you are not mentioned here or in the [OpenXRay contributors page](https://github.com/OpenXRay/xray-16/graphs/contributors), please open an issue or send a pull request adding yourself to this list.

---

[![Patreon](https://c5.patreon.com/external/logo/become_a_patron_button.png)](https://www.patreon.com/cw/shibisty)

If this project helps you, consider supporting its development on Patreon ❤️
