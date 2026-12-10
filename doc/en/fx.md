# Effects (FX)

> **Status:** active; GPU particles, world fire and rain/wetness work in DG; surface state for characters, fluids and anomaly/barrel effects not started · **Updated:** 2026-12-10 · **Last step:** net1371 (Nov 2026, puddles via Priority-Flood; last FX-specific feature step is net737, 2026-10-08)
> Languages: **English** · [Русский](../ru/fx.md) · [Українська](../ua/fx.md)

## Summary
The FX track ("track F", `doc/fx_plan.md`) builds effects that live in the same world as physics and weather: splashes,
dust and blood collide with the level instead of flying through walls, fire can spread, and surfaces get wet, dirty or
marked. The old CPU particle simulation (`xrParticles`, PAPI actions) is not developed further; it survives only for
legacy effects and the non-DG renders. New effects are written for the new system.

The split is deliberate. What affects the game is world state and is driven by the server (grass/body/campfire fire,
`GE_WORLD_FIRE`). What is only picture (splashes, dust, decals, drops, rain, fog) is computed by the client from events
that already arrive from the server (hit, explosion, step, weather). Three layers exist today: (1) event particles on the
CPU (blood drops, sparks, concrete chips) that cast Jolt rays in batches on xrJobs and leave decals at the landing point;
(2) mass GPU particles in DG (rain, splashes, hit dust/debris, smoke, flame, embers, steam) with data-driven kinds and
material classes from `gpu_particles.ltx`; (3) world surface state in DG shaders (wetness, puddles in real depressions,
wet masonry relief, water in terrain seams).

## Code map
| Path | What |
|---|---|
| `src/Game/xrGame/effects/event_particles.cpp/.h` | CPU event particles (`fx::` namespace): blood drops, sparks/chips, fire/ember/smolder particles; `fx::update_event_particles`, `fx::spawn_impact`, `fx::emit_fire`, `fx::push_force_fields` |
| `src/Game/xrGame/effects/world_fire.cpp/.h` | server-side fire model: 1x1 m cells, spread, damage, bodies, campfires; network sync |
| `src/Engine/xrEngine/world/FireModel.h` | pure fire-cell model (tested without the game, `test_fire.cpp`) |
| `src/Game/xrGame/mp/protocol/world_fire.h` | `GE_WORLD_FIRE` / `GE_PLAYER_WORLD_FIRE` packets (incl. campfire states) |
| `src/Game/xrGame/effects/ParticlesObject.cpp/.h` | old `CParticlesObject`; stage `particles` (F1/T3b) |
| `src/Engine/xrEngine/particles/` | old PAPI simulation (legacy, not developed) |
| `src/Engine/Physics/xrPhysics/ParticleRays.h` | `ph_particle_rays`: batch of Jolt rays for particles (from 64 rays on xrJobs); `IWorld::ray_particle` |
| `src/Engine/Render/xrRender/dg/dg_passes.cpp` | DG GPU particle pass `pass_gpu_particles` (shaders `cs_spawn`, `cs_emit`, `cs_update`, `cs_move` are embedded in this file), fog-move volume, rain/splash rings |
| `src/Engine/Render/xrRender/xrRender_console.cpp` | `dg_splash*`, `dg_rain_drops`, `dg_particles_test`, `dg_puddle_*`, `dg_fog_move` cvars |
| `src/Engine/Render/xrRender/DetailManager.cpp` | `dg_ground_h_build`: level ground-height map and Priority-Flood depressions (puddles) |
| `src/Core/xrCore/Math/PriorityFlood.hpp` | Priority-Flood (depressions, flow tree); tests in `src/Tests/xrTests/test_priority_flood.cpp` |
| `src/Engine/Render/xrRender/WallmarksEngine.cpp`, `dxWallMarkArray.cpp` | static/dynamic wallmarks (decals) of the old pipeline; `IRender::impact_particles` redirects hits to GPU particles |
| `src/Engine/Render/xrRender/dxRainRender.cpp`, `dx11RainBlender.cpp` | rain pass; old CPU rain is not drawn in DG when `dg_rain_drops > 0` |
| `res/gamedata/shaders/dg/dg_ground.h`, `dg_wet_relief.h`, `rain_patch_normal.ps` | puddles by ground depressions, wet masonry relief, rain normal patches |
| `res/gamedata/configs/fx/fire.ltx` | fire model, ignition, limits, picture, bodies, campfires (`[fire]`, `[fire_fuel]`) |
| `res/gamedata/configs/fx/event_particles.ltx` | event particles: `blood_drops`, `[flame]`, `[smoke]`, `[embers]`, `[smolder]`, sparks/chips |
| `res/gamedata/configs/fx/gpu_particles.ltx` | GPU particle kinds (`[kind_*]`, up to 14) and material classes (`[class_*]`, up to 7); re-read once per second by file date |
| `src/Tests/xrTests/test_fire.cpp` | fire model tests (spread, wind, rain, firebreaks) |

Game copies of `res/gamedata/configs/fx/*.ltx` exist in the game folder; edit `res/gamedata` and sync both.

## Done
- **Measurement F0** (net408): `particles.xr` of CoP has 921 effects / 350 groups; only 81 effects collide, 2 collide with objects; the table is in `fx_plan.md` §1a.
- **F1 = T3b: `particles` frame stage** (net408) — old particle `OnFrame` runs in its own stage before render; `pfx_frame` is 0 in render and shadow workers.
- **F2/F3: blood drops by ballistics and Jolt rays** (net409) — `fx_blood_drops 1`, 3–12 drops per hit, batch rays through `IWorld::ray_particle`, a wallmark at the landing point (floor, wall, ceiling).
- **F3: sparks off metal and chips off concrete** (net410) — bounce by Jolt rays, picture by sprites of the old effect.
- **F7 world fire, server model** (net411–417, closed 02.10) — 1x1 m cells with fuel from ground material; spread by heat, wind (downwind faster), humidity and rain; burn time ~8 s; spread budget per ignition (default 1500 m2, net413); damage in burning cells.
- **F7 in game** (net412, 414, 415) — network `GE_WORLD_FIRE`, fire/smoke at the client, embers, smoldering, scorch marks (static wallmarks), `fire_ignite` / `fire_clear` / `fire_world_enable` console.
- **F7 burning bodies** (net416) — a living or dead body standing in fire ~1 s ignites (10 s / 25 s), burning body ignites grass beneath; `eHitTypeBurn` damage honors suit protection.
- **F7 campfires** (net417) — campfire state goes from server to puppet clients; explosions near a burning campfire scatter embers into grass; fire lights an extinguished campfire.
- **Fire light** (net530) — clusters of burning cells and bodies get pooled point lights without shadow, visible in volumetric fog.
- **GPU particles F4.0 rain splashes** (net721) — first DG GPU particles: ring of 65536, depth-buffer collision, spawn from rain map (nothing under cover).
- **Particle lighting from fog grid** (net718) — old particles are lit by the fog-grid cell light (sun with cascades/clouds, sky, lamps); also used by F4 particles.
- **F4.1 shared GPU buffer and hit particles** (net723–724) — 81920-particle buffer (rain 65536 + hits 16384); hits come from `CBulletManager::FireShotmark` through `IRender::impact_particles`, static and dynamic; chunks/splinters/sparks bounce on frame depth, dust/smoke grow and fade.
- **Data format for GPU particles** (net725, F2 for F4) — `configs\fx\gpu_particles.ltx`: material classes (name parts -> up to 3 kinds with counts) and kinds (shape streak/puff/diamond, colour, life, size, gravity, drag, buoyancy, growth, bounce, friction, glow, cone, speed, spread, opacity, smear, shift, rotation); built-in fallback text if file is missing; hot reload.
- **A1 persistent emitters** (net726) — `IRender::particles_stream(pos, dir, kind, rate)` per frame, up to 64 sources; probe cvar `dg_particles_test`.
- **A2 wind and force fields** (net727–728) — world wind with gusts; up to 32 per-frame force fields: living bodies within 30 m (capsule push) and gravity anomalies (funnel, 1.5 radius); crash fix for fields taken from the game frame (net728).
- **A3 volumetric smoke puffs** (net729) — puff shape with 4-octave noise edge, fog-grid lighting, depth-bucket sort (256 log buckets, up to 8192 puffs, far first); kinds `smoke_black`, `smoke_wood`, `steam`.
- **A4 flame** (net730) — tongue shape by velocity, temperature gradient white->yellow->orange->red, heat-haze distortion kind (`haze`); kinds `flame`, `flame_small`.
- **B: fire on GPU particles** (net731) — cell fire, bodies, embers, smoldering and campfires (`CZoneCampfire::gpu_emit`) use GPU kinds; campfire goes out in rain (steam 10 s) and strong wind, relit after 1–3 min if a living creature is near.
- **C: falling rain on GPU particles** (net734–736) — third ring (32768), drizzle/downpour sizes and speeds, wind drift, cover by rain map; roof-edge drips (net735); ripple rings on water (net736). Old CPU rain not drawn in DG.
- **D1: moving fog** (net737) — 64x16x64 fog volume around the camera advected by wind and force fields; bodies carve holes, gravity anomalies swirl/thicken; cvar `dg_fog_move`.
- **Dust motes in sun beams** (net719, net873–895) — procedural motes (`pass_motes`), not GPU particles; later by footprints instead of per-pixel march.
- **Rain/wetness shading in DG** (net478–483, net613–625, net1026–1034) — wet roughness, SSR after rain, dry area under roofs by sky visibility, wet masonry by relief, GGX highlights on wet surfaces (details: `dg_plan.md` §3.20a).
- **Puddles by ground depressions** (net1053, net1371) — level ground-height map; puddles/streams from real depressions found by Priority-Flood (`dg_puddle_fill`), water in terrain seams in rain (net1011).
- **Footsteps in puddles** (net1031) — no water rings (sound only), particles follow the surface under the foot.

## In progress
- [ ] Puddles: flow accumulation (`flow`) is computed but not written to the map; streams still follow the smoothed-ground gradient (`dg_flow`) — next step is moving to flow, needs a channel or second texture (net1371, roadmap).
- [ ] Puddles in static cracks (`dg_wet_relief.h`) by the same depression depth; remove the `wet*(1-wet)*4` reflection boost; "worms" artifact at puddle edges (net1053 "Not done").
- [ ] Measure `pass_gpu_particles` CPU cost in rain (0.2–2.4 ms observed in net734; candidates: rain-map state transitions, 11 passes with bindings) (fx_plan.md §4a C).

## Planned
### Next
- [ ] **F5 volumetric fog/clouds** — froxel grid with density from world and particles (fx_plan.md F5; part of it already exists as DG fog, see `dg_plan.md`).
- [ ] **E. Anomalies** — particles and fog at anomalies via force fields A2: gravi pulls dust/leaves/debris, fire anomalies emit A4 flame jets, electra emits sparks (fx_plan.md §4a E).
- [ ] **H. Barrels and gas cylinders** — fuel level and bullet holes, leak jets and puddles, explosion by spark; gas jet from cylinder hit (server state, fx_plan.md §4a H).
- [ ] **G. Gun barrel heating** — heat per shot, cools in rain/wind, spread and wear thresholds, haze over barrel (fx_plan.md §4a G).
### Later
- [ ] **F6 surface state** — character masks of blood/dirt/water in suit UV, blood running down the model, wet/dry from world; world: footprints in mud, wet footprints on dry concrete. Entry point `dg_surface_layers` (S4.0c in `dg_plan.md`) exists but is empty (fx_plan.md F6).
- [ ] **F8 liquids** — small GPU SPH (Galaxy-Engine scheme, MIT) for jets/splashes/blood puddles, spreading on a surface grid shared with F7 (burning liquid); bottle liquid by shader only.
- [ ] **F9 cobwebs and signs of life** — server accumulates passability per cell; cobwebs grow in narrow openings and tear on passage.
- [ ] **F. Water** — wind-direction waves, gravi-anomaly distortion, ripple wave equation on GPU, bullet/step splashes (fx_plan.md §4a F; see also `water_plan.md`).
- [ ] **Condensate** — fogging and drops on glass/metal by temperature and humidity through `dg_surface_layers` (fx_plan.md §4a D).
- [ ] Fire gaps: AI flees fire/extinguishes itself, fire sound, charred corpses, burning trees/foliage/detail grass (F6 masks in DG), flammable liquids (F8).
### Ideas / not taken into work
- [ ] Convert old `particles.xr` effects to the new format in DG (default decision: leave as is until the old renders go).
- [ ] Fuel/explosion chains tied to F8 pools (burning puddle of a broken bottle).
- [ ] Dust in sun beams as real GPU particles (decided: procedural motes instead, net719).

## Known issues and debts
- Burnt-out scorch marks are static wallmarks of the old renderer and expire like bullet holes (`r__wallmark_ttl`); permanent burnt ground needs DG masks (F6) (modding_fire.md §2.4).
- `add_StaticWallmark` is also called by blood drops, fire scorch and explosions; the GPU hit route was moved to `FireShotmark` to avoid blood-on-concrete producing hit dust (net723–724).
- Old (legacy) particles are still drawn alongside GPU hit particles; single-pass sort of dust is not done.
- Vulkan: volumetric smoke 3DFluid is disabled (net1129).
- Puddle depth map quantises depression depth to 2 m max (`kDgGroundDepthMax`); cache revision `DG_CACHE_REV` must be bumped on map format changes (net1371).
- Shaders: the game copy in `res/gamedata/shaders/dg` and the live game folder differ more than once cost days (net998, net1069) — sync both.

## How to run and verify
- Console (fire): `fire_world_enable 0/1`, `fire_ignite [radius]` (where you look, up to 60 m; from a client via server), `fire_clear`.
- Console (event particles/GPU): `fx_blood_drops 0/1`, `dg_particles_test <kind#>`, `dg_splash*`, `dg_rain_drops`, `dg_fog_move`, `dg_puddle_low`, `dg_puddle_low_radius`, `dg_puddle_low_depth`, `dg_puddle_fill`, `dg_flow`.
- Log lines: `* fx: event particles - blood drops ...`, `* fire: configs\fx\fire.ltx - cell ...`, server report every 10 s while burning (`* fire: burning N, ...`), exit summary (`scorch marks placed`, `bodies set on fire`, `campfires ... applied from server`), `* dg: ground depressions (Priority-Flood) ...`.
- `-frame_diag`: `fx: rays`, `ray_count`, `alive`, `fire_alive`, `ember_alive`; `fire: step`, `burning`, `spread_pct`, `drawn_cells`, `lights`; `pfx_frame` per stage.
- Tests: `stand_tests.bat cpp -tc="fire*"` (doctest filter) runs `test_fire.cpp`; `test_priority_flood.cpp` for depressions; protocol tests `WorldFire*`.
- Visual checks: shoot a stalker next to a wall (blood marks floor/wall), grenade near a campfire (embers in grass), `fire_ignite` on dry grass in wind, rain over asphalt (puddles in depressions, not on slopes).

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`fx_plan.md`](../fx_plan.md) | track F plan F0–F9, measurements, GPU particle step log (net718–737), §4a particles-and-world request (A–H) | active |
| [`modding_fire.md`](../modding_fire.md) | modder reference for world fire: `fire.ltx` keys, event particles, console, log lines | active (reference) |
| [`dg_plan.md`](../dg_plan.md) | renderer plan incl. wet surfaces §3.20a, surface classes, fog | active (shared with renderer area) |
| [`water_plan.md`](../water_plan.md) | water plan (ocean, waves, ripples) | active (shared) |
| [`world_plan.md`](../world_plan.md) | weather/world state W (wetness, wind, humidity inputs) | active (shared) |
| [`destruction_plan.md`](../destruction_plan.md) | destruction events that spawn F3/F4 particles (D9) | active (shared) |
| [`threads_plan.md`](../threads_plan.md) | T3b = F1; its §3a item 2 (particles on CPU forever) is overridden by `fx_plan.md` §0 | partly superseded on particles |

## Checkpoint notes for AI agents
- `netNNN` numbers are global across all tracks; log every step in `doc/roadmap.md` and keep `.bak_netNNN` backups the way the project does.
- Old renders are not fixed (decision 30.09): everything needing compute shaders, volumes or new passes (F4–F6) is DG only. Old particles stay on the CPU for legacy renders.
- Game vs picture: anything with consequences (fire, damage) is server state; the client only draws. Do not add client-side fire logic.
- Effect definition stays data-driven: new GPU effects mean new `[kind_*]` / `[class_*]` in `gpu_particles.ltx`, not new shader code; fire keys in `fire.ltx` / `event_particles.ltx` (copy to both `res/gamedata` and the game folder).
- Particle limits are shared: event particles 4096 total, `fire_alive_max` 1600, `ember_alive_max` 600 — blood/sparks rely on that headroom.
- Material of impact comes from `SGameMtl` (`xrMaterialSystem`); wetness, temperature and wind from the world (W).
- After finishing a step: add the entry to `doc/roadmap.md`, update Done/In progress here and `doc/en/TODO.md`.

## Open questions / unverified
- Whether FX paths (GPU particles, puddles) are ported to the newer `xrRenderNG` renderer is not confirmed; sources describe DG only.
- Status of F5 (froxel fog) vs. what exists as DG volumetric fog (net491, net737) was not reconciled; check `dg_plan.md` §3.4.
- F6 character blood/dirt masks: no log entries found; assumed not started.
