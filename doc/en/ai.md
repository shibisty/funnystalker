# AI and A-Life

> **Status:** the "think on the simulation side, play back on the client" split works for stalkers and monsters; local-avoidance, stealth, squad combat and the detail director (AI0–AI18) are written as plans and not started · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20) — no AI-specific step after net1204 (AI7a note); the area is idle
> Languages: **English** · [Русский](../ru/ai.md) · [Українська](../ua/ai.md)

## Summary

All A-Life lives in the simulation on the server (`-headless`), and "online" is only a level of detail inside the
player's frame, not a hand-over of ownership. The detailed behaviour that already exists in the engine — GOAP planners
(`ai/stalker`, `xrAICore` solver), visual/sound/hit/danger memory, cover manager, smart covers, movement with
obstacle avoidance, the A-Life schedule and smart terrains — was left where it is and moved to the *server side of the
seam*: `stalker_sim::tick` (called from `CAI_Stalker::UpdateCL/shedule_Update`, implemented in `ai_stalker.cpp`, runs
`CAI_Stalker::simulate()`) holds everything that thinks. A puppet client (`Remote()`) only interpolates key frames and
derives the animation from movement. The behaviour of an online stalker in Shadow/Clear Sky/Call of Pripyat is mostly
**Lua schemes** (`xr_walker`, `xr_kamp`, `xr_patrol`, `xr_meet`, `xr_wounded`, ...) that sit on top of the C++ GOAP
skeleton, so the server runs LuaJIT; the client does not.

Perception that used to depend on the renderer was moved into the engine world model: the light at an object's
position (`world::light_at`, `src/Engine/xrEngine/world/WorldModel.h`, from the old `headless_luminocity`, net191/net371)
and "indoor/outdoor" probes work without a GPU, so NPCs on the headless server see the player. The area then continues
with a written but not started plan (`ai_plan.md`): obstacle avoidance and separation (AI0–AI3), stealth and sound
(AI4–AI6, Dishonored/KCD), squad and three-sided combat (AI8–AI9, F.E.A.R.), and a *detail director* (AI13–AI18,
Far Cry encounter system) that replaces the online/offline radius with detail levels and a CPU budget.

## Code map
| Path | What |
|---|---|
| `src/Game/xrGame/ai/stalker/` | Stalker: planners and actions (`stalker_*actions*.cpp`, `stalker_property_evaluators.cpp`), `ai_stalker.cpp` (`stalker_sim::tick`, `simulate()`, side census), `smart_cover_planner_*`, `stalker_voice_warmup.*` |
| `src/Game/xrGame/ai/monsters/` | Monsters and `common/CustomMonster.cpp` (puppet key-frame queue `NET`, interpolation/extrapolation) |
| `src/Game/xrGame/ai/memory/` | Memory managers: `visual_memory_manager` (cone, accumulating visibility; `visual_memory_params`), `sound_memory_manager` (typed sounds, threshold, stun net221), `hit_memory_manager`, `danger_manager`, `enemy_manager`, `item_manager`, `vision_client` |
| `src/Game/xrGame/ai/cover/` | Cover points/manager, `smart_cover.cpp` (smart covers of CoP: animations in cover, loopholes) |
| `src/Game/xrGame/ai/moving_objects/`, `ai/movement/` | Dynamic obstacle prediction (`ai_obstacles_avoiding`), static obstacles by bone OBB (`ai_obstacles_avoiding_static`, off by default), `stalker_movement_manager_obstacles` |
| `src/Game/xrGame/ai/object_handler/`, `ai/sight/`, `ai/agent_manager/` | Weapon/item planner (`object_handler_planner_weapon.cpp`), gaze, squad agent manager (squad coordinator that exists today) |
| `src/Game/xrGame/alife/` | A-Life simulator: `alife_simulator.cpp`, `alife_update_manager.cpp` (schedule, anchors), `alife_switch_manager.cpp` (online/offline), objects, registries |
| `src/Game/xrGame/entities/alife_monster_brain.cpp`, `xrServer_Objects_ALife.cpp` | Brains and server-side A-Life objects (`alife_online_update` key, `select_task`) |
| `src/Game/xrAICore/` | AI core library: `Navigation/` (level graph `level.ai`, game graph, A*, Dijkstra, patrol paths), `Components/` (planner/problem solver), `AISpaceBase.cpp` (graph engine) |
| `src/Game/xrGame/ai/ai_space.cpp` | `CAI_Space`: loads the AI map and game graph, LuaJIT script engine; levels without an AI grid get an empty graph (net1423–net1426) |
| `src/Engine/xrEngine/world/WorldModel.h` | Server/client-identical world: `light_at`, `outdoor_at`, `conditions_at`, rain (`doc/world_plan.md`); inputs of stealth (AI4) and rain shelter (AI3) |
| `src/Tests/xrTests/test_ai_*.cpp` | `ai_game_graph`, `ai_level_graph`, `ai_path_search`, `ai_patrol`, `ai_solver` suites (net1435, packages 10–13) |
| `traces/` (in `doc/`) | Intent traces and measurements: `cs-alife-online-update.txt`, `cs-intents-remote0.txt`, `cs-intents-remote2.txt`, `cop-*.txt` |
| (game folder) `gamedata/scripts/` | Lua schemes `xr_*.script`, `xr_danger.script` (`ignore_distance`), `sim_board`, `smart_terrain`; not in this repository |

## Done
- **Target model fixed (7 Sept)** — A-Life in the simulation, online = detail level, ownership of an NPC never passes to a client; worst case (jitter on a bad link) accepted in advance (roadmap "Целевая модель").
- **Step 4 "pure evaluators" closed partially** — of six suspect places three were wrong after trace analysis (`doc/traces/README.md`); the one that fitted, `danger_unknown_cover_actual`, now prepares cover in `prepare()` before `solve()` and no longer reserves or writes inside a predicate.
- **Step 4a — A-Life schedule for online objects** — online creatures are back in the schedule registry and their locomotion is split from it (`CALifeMonsterBrain::update()` exits before `movement().update()` when online); under key `alife_online_update` (default 0). Measured: registry +6.7 %, 3900 `select_task()` calls, 0 reached the search (every online creature already has a smart terrain). The key stays off until the brain moves (step 8a). Three fix-attempts landed on the wrong path (`add_online` of the base class) — the origin of "verify the branch taken".
- **Step 5 — AI state representable outside the process** — re-measured: 25 `net_Find` calls in 16 files, 0 stale cover pointers in 350 checks, 0 stale object refs in 93 800 checks; one real hole (`stalker_movement_params::m_cover`) closed. Real motive of handles is serialisation, not liveness.
- **Step 5a — A-Life to UI dependency cut** — 5 of 7 UI includes were dead, `ITEM_DATA::_xml` now `XMLDocument*`; `xrServerEntities → xrUICore` includes 3 → 1. Remainder: client half of `object_factory_register.cpp` (belongs to step 9).
- **Step 8a mechanical half — `stalker_sim::tick` seam and puppet stalkers** — key `ai_stalker_remote`; `CAI_Stalker::simulate(DT)`; intent trace (`ai_trace`, `intent;action=<id>`) compared by `tools/state/diff_intents.py`: 47 stalkers, 32 of 32 named ones identical, 0 divergences (9 Sept, shallow: peaceful base, one minute).
- **Puppet NPC fixes** — head/aim of puppets (net137); puppet without `agent_manager` (net138, net147); bones forced in `UpdateCL` (net148/net149); monster `UpdateCL` rate on headless (net150); restart counter for repeated animation (net151); movement-direction mirror (net152); client `VERIFY(!NET.empty())` and `net_Relcase` (net151, net767).
- **Server-side vision lighting** — on `-headless` the renderer-based luminosity was always 0, so NPCs saw only at point-blank range (zat_b20, net191); light moved into the world model (`world::light_at`, net371), 500 ms cache per object stays in NPC vision; NPC hearing stun uses world "outdoor" probe (net221, net371).
- **Anchors of online** — several anchors (second player net114, SDK free camera net492 `alife_freecam`); online distance measured to the nearest anchor; online switch deferred while the client double of the object is still on the level (net768).
- **Headless server** — NPC logic runs without a renderer (null renderer by default, net366); `rsDisableObjectsAsCrows` (net150).
- **Metro/FC2 animation transfer for stalkers** (MF-A, net1193–net1206): clips in behaviour slots by data, root mover, face parts, head variants; Metro cover mismatch with X-Ray smart covers noted (net1204).
- **Stalker voice warm-up** moved to `ai/stalker/stalker_voice_warmup` (net168, net194); NPC dependency on UI and weapon classes reduced by interfaces `IWeapon`, `IThrowable`, domain/mechanism split (G2/G3, net1182–net1222).
- **Server entity schema, A-Life registries and stalker "NPC-human" mechanism** moved behind seams (G1b/G2, net1242–net1250, net1187); stalker trade/dialogue as components.
- **Game graph extended with levels from disk** and empty AI grid for such levels (world layers step 1, net1423–net1426); AI-solver, patrol, level/game graph and path-search covered by tests (net1435).
- **Plan of references written (17 Oct, net897-era)** — `ai_plan.md` §4–§8: KCD (daily routine through smart objects, level of detail, navmesh + local avoidance), Dishonored (readable stealth states, awareness meter, sound as player tool), F.E.A.R. (GOAP, squad coordinator, markup, barks), Far Cry encounter system (budget director). User decisions of 08 Oct: rain threshold for shelter `rain >= 0.5`, story NPCs with own logic are not touched.
- **AI7a note (04 Nov, net1204)** — obstacle crossing (climb, jump, drop) via off-mesh connections of a future navmesh; clips (`climbup/climbdown`, `jump_down`, stairs) already transferred.

## In progress
- [ ] Nothing is actively worked in this area at 2026-12-10. Closest adjacent work: player-first/world layers (`doc/en/network.md`), where the AI grid of former network maps and "NPCs on mp maps" are explicitly deferred to "the AI section" (`world_layers_plan.md`).
- [ ] Step 8a "state cut" — detailed movement (`movement().on_frame()`, physical capsule) must stay authoritative on the simulation side with its own per-frame tick and level collision; interpolation from `NET` and the brain's perception of `Position()` still share one object (feedback loop absent only with two processes). Needs a same-save comparison with a firefight before cutting (`roadmap.md` step 8a).

## Planned
### Next
- [ ] **AI0** — stuck counter (wants to move, speed < 0.2 m/s for > 1 s: who, where, against what; summary every 10 s), console `ai_stuck_diag`, scenes: boxes/barrels, corpse in a doorway, two NPCs face to face, squad at a campfire (`ai_plan.md` §1). No code or log entry found for it — unverified that it is untouched.
- [ ] **AI1** — avoidance of physics objects and corpses: corpses and large items as obstacles (OBB), low (< ~0.35 m) passable; cheap static avoidance (corridor of ~8 m, not more than 4 times a second per NPC), tangent steering instead of grid rebuild, step back and re-path when stuck > 2 s.
- [ ] **AI2** — local avoidance by velocity (ORCA/RVO, neighbours within 4 m, horizon 2 s, keep right), yielding rules, reservation of narrow passages (doors), squad formation.
- [ ] **AI3** — rain: shelter map of the level (nodes under roof by ray up, ceiling >= 2 m, cached like B3 proxies), service `level.shelter_find(pos, radius)` with reservation, rain-threshold decision on free work, return to campfire after 1–3 min; uses world `rain`.
- [ ] **AI4 + AI5** — stealth start: two vision cones and an awareness meter per NPC-target pair (light from `world::light_at`, pose, speed, distance, flashlight, shot flash); sound events with loudness, path-based attenuation and occlusion (reuse acoustics S0–S7 on the server), habituation, rewrite of `xr_danger.ignore_distance` (`enemy_sound = 0` at present ignores enemy sounds at any distance).
- [ ] **AI6** — "check / search" behaviour chain calm -> alert -> check -> search -> alarm -> search -> calm, last known place, lines of speech, optional HUD indicator. Without it AI4/AI5 do not give gameplay.
### Later
- [ ] **AI8** — squad blackboard, tactics, roles, barks; pairs ("one shoots, one reloads/moves") from three members; **AI12** fire discipline by magazine together with AI8; **AI11** target prediction and fire through penetrable material after AI5.
- [ ] **AI9** — combat as a world entity, threat maps per faction, decisions for a third side (wait, flank, retreat), crossfire avoidance; worker-side computation with a per-frame budget.
- [ ] **AI10** — markup: observation, ambush and flank points, "smart objects" of daily routine as an extension of smart-terrain jobs.
- [ ] **AI7 / AI7a** — two navigation layers: keep `level.ai`, add Recast/Detour tiles per world cell built in `xrAssetsBuild` with the big world and destruction; off-mesh links for climb/jump/drop; interim bridge on `level.ai` possible only for testing execution.
- [ ] **Detail director** — AI13 detail levels C0 (full AI) / C1 (simplified online) / C2 (offline graph) as a property of the same brain; AI14 CPU budget instead of radius (ms per frame by `frame_census`, demote the least important one level, not delete); AI15 transitions out of sight (Hi-Z of GD3 on the client, cone/ray on the server); AI16 look-ahead by direction and speed together with resource warm-up (RS2/RS4); AI17 clean-up out of sight; AI18 story objects and anchors (budget shared across anchors). Order AI13 -> AI14 -> AI15+AI16 -> AI17 -> AI18.
- [ ] Step 9 `xrAiHost` as a separate process (world owner), split of `object_factory_register.cpp`, GOAP/LuaJIT with a restricted binding surface; 3e crash tolerance (see `doc/en/network.md`).
- [ ] Re-enable the `alife_online_update` key when the brain actually moves to the simulation side (needs a firefight trace comparison first).
- [ ] Server scenario events: "scenario" of precomputed physics/destruction on the server (net898, `physics_plan.md` §2.14, N0–N7), consumers are physics objects rather than AI; kept here because it shares the "server computes ahead, clients replay" idea of the director.
### Ideas / not taken into work
- [ ] Monsters on the same avoidance rules "later" (AI2); multi-state NPC LODs for monsters; collision between puppet dog capsules (`ph chars: pairs=404`) — disable char-char for `Remote()` monsters (open item after net148).
- [ ] Spawning NPCs "from thin air" and hard population limits — explicitly **not** taken (the world exists without a player; population is a world value); also "objects vanish when the player looks away at small distances".
- [ ] State reflection/serialisation (steps 11–12) once the AI state has a defined layout; ECS after the network.

## Known issues and debts
- Online stalkers' behaviour is Lua schemes: moving the brain out of the client process needs a LuaJIT with a controlled binding surface; a non-empty set of evaluators is impure (`stalker_property_evaluators.cpp` reading another NPC's `memory()` by pointer; `RayPick` in `stalker_combat_actions.cpp`).
- Monsters call `select_task()` from `CStateMonsterSmartTerrainTaskAbstract::check_start_conditions()` on every rest-state tick (~3540 of 3900 measured calls): hidden side effect inside a predicate (step 4 debt).
- Sound reaches NPCs along a straight line through walls, no occlusion; `xr_danger.script` ignores `enemy_sound` at any distance; thresholds make stalkers notice almost instantly, so there is practically no stealth (ai_plan §5).
- Corpses, items and doors are not obstacles (NPCs walk into them and are stopped by the Jolt capsule); no "who yields" rules in narrow places; in rain NPCs just sit.
- `SLocationKey` stores a raw `CMapLocation*` inside saved state (step 5a find); two `net_Find`-style identifiers instead of generation-checked handles (step 5b open).
- The step 8a "same behaviour" comparison is shallow (peaceful base, one minute); no firefight/wound/cover comparison yet.
- AI grid and NPCs on former network maps (empty level graph since net1423–net1426); NPCs on those maps are deferred.
- Parent plan text of `ai_plan.md` AI0–AI3 dates 08 Oct and does not mention the map of Metro-clip transfers; its status column is not maintained — the file has no done marks, so "not started" here is based on the absence of code, console keys (`ai_stuck_diag`, `shelter_find`) and roadmap entries.

## How to run and verify
- Intent trace: `ai_trace 1` on server for a minute with `ai_stalker_remote` 0 and 2, then `python tools/state/diff_intents.py <a> <b>` (traces in `doc/traces/`).
- Side census of stalkers/puppets: `-mp_diag stalkers` (lines `~ diag.stalkers: side [...]`, `puppet [...]`).
- A-Life anchors and online around the SDK free camera: `alife_freecam 1`, log `~ alife anchors: extra=…`; A-Life online cadence: `alife_online_update 0|1`, `al_switch_distance`, `al_switch_factor`.
- World perception: `-world_diag` prints `~ world at eye: outdoor=… light=…` (check light at the NPC head position).
- Headless server for AI: `xrEngine.exe -cop -headless -nosound -i -start server(all/single/alife/listen) client(localhost)` or `xrServer.exe`; compare with a client in `-start client(127.0.0.1)`.
- Tests: `xrTests.exe -ts=ai_solver,ai_patrol,ai_game_graph,ai_level_graph,ai_path_search` (the ai suites from net1435 packages 10–13); `stand_tests.bat cpp`.

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`ai_plan.md`](../ai_plan.md) | AI0–AI3 (avoidance, separation, rain shelter, 08 Oct), references KCD/Dishonored/F.E.A.R. §4–§7 with AI4–AI12, detail director AI13–AI18 §8, AI7a (net1204) | active (plan only, no code); a `.bak_net1204` copy exists |
| [`roadmap.md`](../roadmap.md) | Target model; steps 4, 4a, 5, 5a–5c, 8, 8a, 9, 10, 12; entries net137–net152, net191, net371, net492, net768, net1204, net897-era reference note | active (work log) |
| [`step3-network-plan.md`](../step3-network-plan.md) | Cut line "perception versus decision", impure evaluators table, traffic risk, `xrAiHost` plan (3d) | active; the traffic estimate (5–8 KB per NPC) was withdrawn in roadmap step 8 — the AI state does not travel |
| [`traces/README.md`](../traces/README.md) | Trace analyses that overturned parts of steps 4/5 | reference |
| [`world_plan.md`](../world_plan.md) | World model (rain, light at a point, indoor/outdoor) used by AI3/AI4 | active (other area doc) |
| [`world_layers_plan.md`](../world_layers_plan.md) | Simulation without the player; AI grid on mp maps deferred to the AI section | active |
| [`physics_plan.md`](../physics_plan.md) | §2.14 server "scenario" (N0–N7) | planned, not started |
| [`resources_plan.md`](../resources_plan.md) | §0 principle (object appears late rather than freeze), RS2/RS4 warm-up used by AI15/AI16 | active (other area doc) |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | Summary, lists AI0–AI3, stealth/combat, pairs, detail director under "Next" | reference (snapshot) |
| [`design/task_list.txt`](../design/task_list.txt) | Upstream OpenXRay task list — not ours | obsolete for this project |

## Checkpoint notes for AI agents
- **Net numbers are global**; log every step in `doc/roadmap.md` (`### netNNNN — title`), keep in code only the short `netNNN` tag, back up edited files as `.bak_netNNNN`. After a step update this document (Done / In progress) and `doc/en/TODO.md`.
- **Do not add a "spawn from nothing" director.** Population is a world value; "online" is detail level (AI13). The director manages cost (budget), never existence of NPCs.
- **Server decides.** Perception, memory, GOAP, cover and path stay on the server; the client plays back and draws. Stealth must not depend on the renderer (light via `world::light_at`, never from the GPU): this is why the brightness of the render pipeline can change without changing behaviour.
- **Check which branch was taken.** Measure the early-exit counters (`select_task()`), not a consequence; fix the correct path (`add_online` of the derived class, not `CSE_ALifeDynamicObject`). Compare behaviour by intent traces (`diff_intents.py`) before and after a cut; extend the trace scene to a firefight before step 8a state cut.
- **Scripts rule behaviour.** Most online behaviour is Lua (`xr_walker`, `xr_kamp`, ...), scripts live in the game's `gamedata/scripts`, outside this repository; edits there (for example `xr_danger.ignore_distance`) need the game folder.
- **Respect user decisions** from `ai_plan.md` §3: rain shelter at `rain >= 0.5`; story NPCs are not touched by shelter logic.
- Stage names: AI0–AI18 (this area), AI7a (obstacle crossing), N0–N7 (physics scenario), P/W (player-first, world-layers); do not reuse them for other steps.
