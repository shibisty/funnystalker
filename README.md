# xray-1.7

An engine for the S.T.A.L.K.E.R. games (Shadow of Chernobyl, Clear Sky, Call
of Pripyat). It is based on X-Ray 1.6.02 as maintained by
[OpenXRay](https://github.com/OpenXRay/xray-16), by way of the
[TmLev/xray-16](https://github.com/TmLev/xray-16) fork. Since September 2026
the project has followed its own path and is no longer a fork of OpenXRay in
the usual sense: the runtime architecture, networking, build and several
subsystems have been rewritten around a single goal.

Documentation (`doc/`) and commit history are in Russian.

This is a hobby project and is not affiliated with GSC Game World. Mods and
builds based on it must follow the GSC [EULA](https://www.gsc-game.com/eula/)
and [fan content guidelines](https://www.gsc-game.com/guidelines/).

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
* **The `src/xrGame/mp/` module** holds all multiplayer-model logic and is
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
0 upward dependencies). Diagrams:
[`doc/architecture-layers.svg`](doc/architecture-layers.svg) (layers) and
[`doc/architecture-runtime.svg`](doc/architecture-runtime.svg) (runtime).

### Subsystems

| `src/` directory | Contents |
|---|---|
| `xrCore` | memory, strings, file system, `xrJobs` – the frame graph with stages and dependencies |
| `xrEngine` | device, frame, console, level, input; render contracts in `Include/` |
| `Layers/` | renderers: R2 (r2/r2.5), R4 (r3/r4, DX11), GL, null (server); switching on a loaded level (`doc/renderer-hot-switch.md`). **DG** (`-rdg`, Diligent Engine on top of DX11) has its own shader set `gamedata/shaders/dg`: G-buffer with linear depth, TAA, DLSS-SR/DLAA, GTAO, AgX and histogram exposure, PBR-lite (GGX, metal), SSR, water with absorption and caustics, 4 cached sun cascades and contact shadows, Hillaire atmosphere, volumetric clouds, volumetric fog and epipolar light shafts, irradiance probes and SSGI (`doc/dg_plan.md`) |
| `xrNetServer` | transport on GameNetworkingSockets (reliable and unreliable channels), protocol client and server |
| `xrGame` | the game: A-Life, AI, actor, inventory, UI; `mp/` – the multiplayer model |
| `xrSound` | sound: miniaudio with a custom mixer (OpenAL removed, net626); without a device – null (server, sends world sound to clients); `.ogg`, `.wav`, `.flac`, `.mp3`, output up to 7.1; listener environment from geometry – reverb, echo, occlusion, deafening (`doc/sound_plan.md`, `doc/modding_sound.md`) |
| `xrPhysics` | physics on Jolt only (ODE removed from the project, net744): items, joints, ragdolls and knockdowns, vehicles, destruction; actor and NPCs use `CharacterVirtual` with Source-style rules (steps, ground snapping, ladders) (`doc/physics_plan.md`, `doc/modding_physics.md`) |
| `xrAnimation` | skeleton and pose without a GPU, ozz-animation |
| `xrEngine/world` | the world without a renderer: weather and conditions at a point, indoor/outdoor, wind – identical on server and clients (`doc/world_plan.md`) |
| `xrCDB`, `xrAICore`, `xrServerEntities`, `xrScriptEngine`, `xrUICore`, `xrParticles`, `xrMaterialSystem` | collision, navigation, server objects, Lua (LuaJIT + luabind), UI, particles, materials |
| `xrSdk`, `sdk-python/`, `editors/` | SDK: the engine inside a PyQt6 window (`sdk-python`, `xrSdk.dll` via ctypes) – object selection and moving, spawning, weather, time, capture; weather editor |
| `xrTests` | unit tests (doctest): protocol, PDA, intent rules, roles, strings, diagnostics, physics, sound formats |

## Status

As of October 9, 2026 (changes up to net745):

* **World and networking.** A `-headless` server (null renderer, no window or
  sound device) and a client on the same machine – tested on CoP and SoC;
  co-op (`/listen`): vehicles, healing, sleep, doors. NPCs and monsters on the
  client are puppets; combat, dialogue, trade, upgrades and the PDA go through
  the server. The network layer refactoring (R0–R6) is complete.
* **Physics** – Jolt on both server and client; ODE has been removed from the
  project entirely (plan P9). Actor movement on `CharacterVirtual` is being
  tuned from play-throughs (steps, ledges, thresholds, crouch-jumping).
* **Sound** – miniaudio with environmental acoustics; `sound_plan.md` is done.
* **DG renderer** – the main current work: stages 1–3 of `dg_plan.md`
  (foundation, DLSS, materials and atmosphere) are done; lights – source
  shadows by distance and on-screen size; stage 5 "environment" is in progress
  (probes learn wall colour from the screen). SoC and CS on DG come after CoP.
* **SDK** – a PyQt6 host with mouse capture via Raw Input.

Next – see [`doc/roadmap.md`](doc/roadmap.md) and
[`doc/dg_plan.md`](doc/dg_plan.md): DG environment (local reflections, light
leak protection), light-source shadow cache and clustered lighting, removing
`db.actor` from world scripts (the player as a context rather than a global
variable). Known issue: on the ladder to the barge hatch (Zaton) the walls
behind a sector portal disappear for a frame or two – postponed.

## Documentation

All documents are in Russian.

| File | About |
|---|---|
| [`doc/roadmap.md`](doc/roadmap.md) | roadmap and change log (`netNNN`): measurement, cause, fix |
| [`doc/status-2026-10-01.md`](doc/status-2026-10-01.md) | summary as of 01.10: done, where we are, what is left (previous – [`status-2026-09-23.md`](doc/status-2026-09-23.md)) |
| [`doc/dg_plan.md`](doc/dg_plan.md) | DG renderer: what is outdated, what to add, stage order, progress |
| [`doc/render_plan.md`](doc/render_plan.md) | rendering: frame phases, asset pipeline (B3), move to Diligent (B4) |
| [`doc/diligent_components.md`](doc/diligent_components.md) | what Diligent Core/FX/Samples offer and what to take |
| [`doc/physics_plan.md`](doc/physics_plan.md), [`doc/modding_physics.md`](doc/modding_physics.md) | physics on Jolt: plan and tuning for mods |
| [`doc/world_plan.md`](doc/world_plan.md) | world without a renderer: weather, light, wind, cloud field |
| [`doc/fx_plan.md`](doc/fx_plan.md), [`doc/modding_fire.md`](doc/modding_fire.md) | effects and fire |
| [`doc/assets_plan.md`](doc/assets_plan.md), [`doc/modding_assets.md`](doc/modding_assets.md) | asset pipeline (`xrAssets`, `*.b3`) |
| [`doc/modding_sound.md`](doc/modding_sound.md) | sound for mods: environments, parameters, diagnostics |
| [`doc/threads_plan.md`](doc/threads_plan.md), [`doc/ui_plan.md`](doc/ui_plan.md), [`doc/xrgame_layout.md`](doc/xrgame_layout.md) | threads, interface, `xrGame` layout by domain |
| [`doc/console_commands.md`](doc/console_commands.md), [`doc/launch_params.md`](doc/launch_params.md) | console commands and launch parameters |
| [`sdk-python/README.md`](sdk-python/README.md) | the PyQt6 SDK: installation, launch, tools |
| [`doc/refactor_mp.md`](doc/refactor_mp.md) | the multiplayer model and its refactoring (R0–R7) |
| [`doc/step3-network-plan.md`](doc/step3-network-plan.md) | networking: transport, channels, clocks |
| [`doc/sound_plan.md`](doc/sound_plan.md) | sound: backends, formats, acoustics (S0–S7) |
| [`doc/renderer-hot-switch.md`](doc/renderer-hot-switch.md) | switching renderers on the fly: invariants |
| [`Externals/README.md`](Externals/README.md) | third-party libraries: submodules, pinned versions, local changes |
| `doc/procedure/` | code, comment and commit rules |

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
whitespace and encoding, clang-format for `src/xrGame/mp` and `src/xrTests`,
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

Renderer: `-r4` (DX11), `-rdg` (the new DG renderer; shaders in
`gamedata/shaders/dg`, cache in `_appdata_/shader_cache/dg`) or `-rgl`. SDK:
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
