# World

> **Status:** weather/conditions/wind layer (W1–W3) done and synchronised; world-layers refactor (L0–L3) in progress; water (W), vegetation (V) and big-world streaming (GD6) are plans only · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20)
> Languages: **English** · [Русский](../ru/world.md) · [Українська](../ua/world.md)

## Summary
"World" is the render-independent model of the environment: what the weather, air, wind, light and indoor/outdoor state are
at a point P. It lives in `xrEngine/world` (namespace `world`, `IWorld`-style queries on class `world::World`), has no
dependency on the renderer or sound, and gives the same answer on the server and on every client. The key choice
(`world_plan.md` 2.1, decision 2026-09-30): the world is a **deterministic function of synchronised inputs** — game time,
weather cycle and effect, a world seed (derived from the level name), and events (blowout, script weather change) — so no
per-value network traffic is needed. Consumers: sound (air absorption, wind shadow), NPC senses (light, hearing), GPU
particles, grass/foliage, light Jolt bodies, scripts, the SDK "World" tab.

The second part of this area is the **game layering decision of 2026-11-18** (`world_layers_plan.md`): L0 level, L1 world
(time of day, weather, list of levels), L2 simulation (A-Life), L3 player; each layer exists without the upper ones. Game
mode is separate from layers (one mode so far: story, any number of players). The area also holds the (not started) plans
for water (W), vegetation (V) and big-world level streaming (GD6, after the far-view plan FP).

## Code map
| Path | What |
|---|---|
| `src/Engine/xrEngine/world/World.h`, `World.cpp` | `world::World`: `update()` each frame after weather, `conditions_at(P)`, `outdoor_at(P)`, light without render, `eye()` for SDK; wind override |
| `src/Engine/xrEngine/world/WorldModel.h` | `world::State`, `Climate`, `WindOverride`, pure evaluation functions (testable without engine) |
| `src/Engine/xrEngine/world/Celestial.h`, `FireModel.h` | Sun/moon mechanics and fire model headers of the same module |
| `src/Engine/xrEngine/Environment*.cpp/h` | `CEnvironment`: weather keys, cycles, rendering data (still shared with the world; W4 not done) |
| `res/gamedata/configs/openxray.ltx` (`[world]`), `res/gamedata/configs/environment/` | Climate defaults (temperature, humidity, wind), weather data |
| `src/Tests/xrTests/test_world.cpp`, `test_world_sound.cpp` | World suites (temperature/humidity, wind, indoors, light) |
| `src/Game/xrGame/mp/protocol/world_wind.h` | `WorldWindIntent` (client -> server manual wind, `GE_PLAYER_WORLD_WIND`) |
| `src/Game/xrGame/alife/alife_spawn_registry.cpp`, `src/Game/xrAICore/Navigation/game_graph_extend.h` | Game graph extension with levels from disk (layers step 1, net1423/net1434) |
| `src/Game/xrGame/actor/player_profile.*`, `player_db_actor.cpp` | Per-player profile (layer L3) and the world tick hook |
| `gamedata/scripts/level_weathers.script`, `world_layer.script` | Weather selection per level and server world tick (net1427). Not present in this repo's `res/`; they belong to the game's `gamedata` — verify location before editing |
| `tools/deps/world_layers.py`, `world_layers_svg.py` | Census of layers by code directory (net1422); output `tools/deps/out/world_layers.md`, diagram `doc/world_layers.svg` |
| `src/Engine/xrEngine/SdkCamera.*` | SDK free camera used on levels without a player (net1411–net1429) |

## Done
- **W0 reconnaissance** (2026-09-30) — weather scattered over `CEnvironment`, sound probe and NPC light estimates; plan in `world_plan.md`.
- **W1 weather without render and conditions** (net370, accepted 2026-09-30) — `world::Weather/Conditions`: temperature and humidity from sun height and rain (day 12 C / 60 %, night 4 C / 85 %, heavy rain -4 C / 95 %), wind from weather key or default 2 m/s + 6 m/s x rain with direction drift +-30 degrees and gusts +-35 %; numbers in `[world]` of `openxray.ltx`; `-world_diag`; server and client print identical conditions.
- **W2 indoor/outdoor and light** (net371, accepted 2026-09-30) — `world::Probe` (25 rays as in the sound probe, 2 m cell cache), `outdoor_at(P)`; `headless_luminocity` replaced by world light; room defaults 14 C / 60 % and wind x0 indoors.
- **W3 wind at consumers** — manual wind `world_wind <m/s> [deg] [gusts]` synced to all (net372); wind pushes light Jolt bodies (net373); grass and foliage, grass flattening, rain, sound wind shadow (net375); rain no longer goes behind the player, more grass, bodies tumble (net376).
- **Calendar** (net564) — world date = game clock date + `env_date_offset`, both directions, SDK picker. Limitation: offset in `user.ltx`, not in saves.
- **Sky and weather rendering by world data** — clouds from weather table, fields in keys, smooth transitions (net576), clouds moved by world wind and on time scrubbing (net585), sky and fog by time of day and weather physics (net1038), light of the sky in the SDK "World" tab (net1034).
- **Test ocean and buoyancy** (net957) — water plane at `g_ocean_level`, level water shader, Jolt buoyancy `ApplyBuoyancyImpulse`; console `g_ocean`, `g_ocean_level`, `g_ocean_buoyancy`. This is W0 of the water plan.
- **Level water rendering** — absorption by thickness, scattering, refraction, caustics (net666), swamp water (net667), puddles in terrain depressions (net1053), Priority-Flood height map for puddles (net1371).
- **Layers plan, decision and census** — four layers decided 2026-11-18 (net1421); code census `tools/deps/world_layers.py` (net1422).
- **Layers step 1: level exists by itself** (net1423–net1426) — game graph extended at load with levels found on disk; at 2026-11-18 run: 17 levels added (levels 5 -> 22, vertices 934 -> 951); `level.ai` optional, empty AI graph for such levels; actor spawns on an mp map under simulation. Logic extracted to `game_graph_extend.h` and covered by `test_game_graph_extend.cpp` (net1434).
- **Layers step 2 (start): weather belongs to the world** (net1427–net1429) — levels with `[default]` weather get the world one (`[world] weathers` in `game.ltx`, else `dynamic_default`; closed/indoor levels keep theirs); server calls `world_layer.update()` once per second; fixes for the world tick running before the actor exists; under the SDK, scripts drive weather until the operator picks one by hand.
- **Layers step 4 mostly done through GS** — player profile, per-name profiles `players/<name>.player.ltx`, entering/exiting players (net1276–net1282, net1430–net1433); see `game.md`.
- **Player-first groundwork** (net1411–net1420) — levels without simulation, free SDK camera, server-created player, `db.actor` as local player context, loading screen without key wait.
- **Far view prerequisites for the big world** — grass on GPU (net503–net512), far bushes FP1 and far ground FP2 (net909), far terrain beyond the level edge FP6.2–FP6.3 (see `far_plan.md`), GPU-driven static culling GD1–GD5 (`gpu_driven_plan.md`).

## In progress
- [ ] Layers step 2 — world clock and weather/blowout owned by the world layer: weather and tick started (net1427–net1429); remaining: game time kept by world, not by the A-Life time manager; split of `bind_stalker.script` into "world" and "player" parts (`world_layers_plan.md`).
- [ ] Layers step 3 — simulation does not wait for the player: remove `hold_world_binder_update` (net208); world scripts must tolerate an empty player list; the headless server (`-headless`) is the check.
- [ ] Layers step 4 tail — quests/relations/PDA marks in the player profile; world snapshot as a separate server file without players; the host created by the server also under simulation (`world_layers_plan.md`).

## Planned
### Next
- [ ] W4 (`world_plan.md`) — split `CEnvironment`: world data from `world::Weather`, client `CEnvironment` only for picture; server without the render factory for weather; modifiers (`env_mod`) by point not by camera.
- [ ] W5 / A5 — NPC light as a simulation quantity from the world (graph-vertex light: sun, hemisphere, roof); stealth independent of renderer.
- [ ] W6 (`world_plan.md` section 5) — weather over time: `world::WeatherSchedule` (chain over cycles with memory, seed + segments, server edits), cloud/precipitation field carried by wind, `rain_at(P)`, consumers (rain, thunder, NPC cover). Open: segment 1 h and horizon 24 h proposed; whether to replace random choice in `level_weathers.script`; rain "in bands" or one per level.
- [ ] Layers step 5 — cleanup: UI does not call story scripts directly; `load_level_free` in SDK only for viewing; `g_actor` only for the local player.
### Later
- [ ] Seasons S1–S6 (`world_plan.md` section 6): `world::Season` (day of year, latitude 51.4 N, monthly temperature norms, snow cover, foliage), snow/wetness shader, fog by humidity, lightning in DG clouds, eclipses (S4), rainbow/halo/lens drops, dust storms, hail, ice. Save of date/season offset into the save.
- [ ] Water plan W1–W8 (`water_plan.md`): W1 waves (heightfield ~256^2 on GPU, Gerstner background from wind), W2 currents, W4 underwater, W3 water volumes with flow, W5 swimming for actor/NPC, W6 splashes, W7 far ocean to horizon, W8 level-design config and SDK tool. Planned order W0 -> W1+W2 -> W4 -> W3 -> W5 -> W6 -> W7 -> W8. Reference behaviour: Hydrophobia-style living water.
- [ ] Big world / level streaming (GD6): cluster DAG LOD, page streaming by cells, visibility buffer, mesh shaders (`gpu_driven_plan.md`, `far_plan.md`; texture/cell streaming via the resource manager, `resources_plan.md` RS3/RS5); decision 2026-10-17: only after the far-view plan (FP4–FP5). Network side: cells and render from camera (`step3-network-plan.md`). Layers step 1 (levels joined into one graph) is the logical precondition.
### Ideas / not taken into work
- [ ] Vegetation plan V1–V6 (`vegetation_plan.md`, recorded 2026-10-16, "not taken into work"): reeds through the GPU grass path (V1), octahedral impostors (V2, same as FP4), geometric foliage (V3), GPU culling of trees (V4), hierarchical wind (V5), leaf shading (V6); SDK "forest" tool (area scatter, baked once into the level) and in-SDK tree preview. Open: own generator vs port of ez-tree; level format for forest instances. Part of V2/V4 is covered by FP4 and GD5 — current state unverified.
- [ ] Optional per-weather `temperature`/`humidity` keys in assets.
- [ ] Wind consumers still open from W3: campfire and particles, NPC hearing by wind (optional).
- [ ] Flood as water-level event (not for Pripyat); mirages, auroras (events only).

## Known issues and debts
- Date offset (`env_date_offset`) lives in `user.ltx`, not in the save (net564).
- `CEnvironment` still mixes world data and render data; server still needs render-side weather structures until W4 (`world_plan.md`).
- Under the SDK, `level.set_weather*` works only with the built-in editor closed, and the SDK has it open always, so scripts drive weather there (net1429).
- Some places in simulation may silently require an AI grid on a loaded level; found by runs (layers step 1 risk); `script_binder.cpp` creates no script binders without simulation (net1414, temporary).
- Layers glue still present: level list inside `all.spawn`'s game graph (L1 on L2), actor position chooses the level (L1 on L3/L2), game time via A-Life time manager, weather and blowout driven by the actor binder in `bind_stalker.script`, world binders held until the actor exists (net208), the host created from a simulation record with number 0 hard-wired, player state only inside the simulation save, UI asks story scripts (`UIRankingWnd.cpp`, `UIAchievements.cpp`). (Table in `world_layers_plan.md`, status of each after net1433 not fully verified.)
- Water: no waves, no underwater view, actor and NPC do not swim (only slowdown `ph_mv_water`, net249).
- Trees are half of the level triangles (Zaton 1.57 of 3.24 M at B3.0 measurement), billboard LOD with visible pop.
- Several net1427–net1433 entries are marked "not built" (not compiled in that session) — confirm the build state before relying on them.

## How to run and verify
- Diagnostics: `-world_diag` prints conditions each time (server and client must match); console `world_wind <m/s> [deg] [gusts]` or `world_wind auto`; ocean: `g_ocean`, `g_ocean_level`, `g_ocean_buoyancy`.
- Tests: xrTests suite from `test_world.cpp` (temperature and humidity, wind determinism, indoors, light) via `-ts=world` (run name as registered in the test file — check with the test list); `-ts=game_weather_rule`, `-ts=game_calendar` for game-side weather rule and calendar; `stand_tests.bat` runs everything.
- Layer scenarios (every layers step): Zaton (new game, save, level change), an mp map (`jump_to_level mp_atp` from a normal game), co-op; log line to expect: `* world: 17 level(s) from disk added to the game graph`, `ai space: level '<name>' has no AI map - empty level graph`.
- Census of layers: `python tools/deps/world_layers.py` (writes `tools/deps/out/world_layers.md`), `world_layers_svg.py` for `doc/world_layers.svg`.
- Headless check of "simulation without player": run the server with `-headless`.

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`world_plan.md`](../world_plan.md) | xrWorld plan W0–W6, seasons/phenomena S1–S6, decisions 2026-09-30 | active (W1–W3 done; W4–W6, S1–S6 open) |
| [`world_layers_plan.md`](../world_layers_plan.md) | Layers L0–L3, glue table, steps 1–5 (2026-11-18) | active; supersedes the old "player first" (P1–P6) and "level into world" (W1–W3) lists in the roadmap |
| [`world_layers.svg`](../world_layers.svg) | Layer diagram generated from code census | reference (generated) |
| [`water_plan.md`](../water_plan.md) | Water plan W0–W8 (note: its W-numbers are not the world plan's W-numbers) | planned; only W0 (net957) done |
| [`vegetation_plan.md`](../vegetation_plan.md) | Vegetation plan V1–V6 and SDK forest tool | planned, not taken into work |
| [`far_plan.md`](../far_plan.md) | Far view FP1–FP6 (prerequisite of big world) | active (FP1, FP2, FP6.2–6.3 done) |
| [`gpu_driven_plan.md`](../gpu_driven_plan.md) | GD1–GD6 including DAG/streaming for the big world | active (GD6 not started) |
| [`resources_plan.md`](../resources_plan.md) | RS stages, streaming of textures and world cells (RS3, RS5) | active |
| [`sound_plan.md`](../sound_plan.md), [`physics_plan.md`](../physics_plan.md) | Rules and consumers of world data | reference |
| [`roadmap.md`](../roadmap.md) | Work log; net370–376, 564, 957, 1411–1443 | active (log) |

## Checkpoint notes for AI agents
- Never send world values over the network when they follow from synchronised inputs; if you add a world quantity, make it a pure function of game time, weather, world seed and point, and add an xrTests case that proves server/client equality.
- Numeric climate defaults are data (`[world]` in `openxray.ltx`); do not hard-code them in `World.cpp`. Assets of the original game are not edited.
- Two different "W" series exist: `world_plan.md` W0–W6 (weather) and `water_plan.md` W0–W8 (water); layers plan also used "W1–W3" for level-to-world steps (now folded into the layers steps). Always name the document.
- Every layers step is checked on three scenarios (Zaton, mp map, co-op); write the run result in the roadmap. Branches "without simulation" from net1414–net1420 stay as protection.
- Dependency direction rule: lower layers must not know upper ones. When adding code, check which layer it sits in (`world_layers.py` census) and do not add a call from L1/L2 into the actor.
- Shaders for sky, fog, clouds are in `res/gamedata/shaders/dg`, the game copy differs — sync both. Net numbers are global; log each step in `doc/roadmap.md`, keep `.bak_netNNNN`, and update this document and `doc/en/TODO.md`.
