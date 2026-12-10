# Physics and destruction

> **Status:** Jolt-only, ODE removed (P0-P9 closed); maintenance mode, destruction (plan D) is at the census stage only · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20); last physics-specific entries: net1337 (gravi zone pull), net1273 (NaN capsule cast)
> Languages: **English** · [Русский](../ru/physics.md) · [Українська](../ua/physics.md)

## Summary

All physics runs on **Jolt Physics 5.6.0** (git submodule `Externals/JoltPhysics`, project glue in `Externals/jolt-proj`).
ODE was the original backend; it was frozen on 2026-09-26, made non-default in net284 and deleted from the solution,
CMake and the repository in net744 (P9.4e). There is no backend switch any more: the Jolt world is always created
(failure to create it is FATAL). The whole level static is one Jolt `MeshShape` built from the xrCDB collision data
and cached on disk (`jolt/LevelStatic.*`, decision 9 of `physics_plan.md`).

The game talks to physics through the old X-Ray interfaces (`CPhysicsShell`, `IPHWorld`, `ph::IWorld`,
`IPHCharacter`); the Jolt implementation sits behind them (`PHJoltWorld`, `PHJoltShell`, `jolt/JoltWorld`).
Actor and NPC movement is a Jolt `CharacterVirtual` driven by Source/CS-style rules (`jolt/SourceMove.h`: acceleration,
friction, air strafing, step-up, floor stick); characters have no rigid body. Corpses and knocked-down living characters
are Jolt ragdolls built from bone shapes and joint limits (custom `EulerJoint` for `jtJoint`, because Jolt `SixDOF`
diverges from ODE Euler limits by up to 40 degrees), with optional joint motors that pull the body to the animation
pose ("active ragdoll"). Cars are Jolt `VehicleConstraint` with tuning derived from engine power
(`jolt/VehicleTuning.h`). The solver step runs on the xrJobs `TaskManager` as a stage of the frame graph (net401-405).
Contact callbacks are split into immediate "decisions" (may run on solver threads) and "consequences" (damage, sound,
glass) which are queued and run on the main thread after the step.

Destruction (walls, fences, crumpling metal) is only a plan (`destruction_plan.md`, plan D). Step D0 (census, net963) is
done; D0.2 and later are not started. Glass (`breakable_object`) and breakable bone-skeleton models (net276) already
work on Jolt.

## Code map

| Path | What |
|---|---|
| `src/Engine/Physics/xrPhysics/` | `xrPhysics` module: interfaces (`PhysicsShell.h`, `IPHWorld.h`, `IPHCharacter.h`, `IPhysicsShellHolder.h`), world (`PHWorld.*`, `PHJoltWorld.*`), shells (`PHJoltShell.*`), characters (`PHSimpleCharacter`, `PHActorCharacter`, `PHAICharacter`), capture (`PHCapture*`), contact/damage (`PhysicsContact.*`, `collisiondamagereceiver.*`), console vars (`console_vars.cpp`), camera collision (`ActorCameraCollision.cpp`), activation box (`MovementBoxDynamicActivate.cpp`) |
| `src/Engine/Physics/xrPhysics/jolt/` | `JoltWorld.*` (`ph::IWorld` implementation: bodies, joints, queries, vehicles, job pool `RunnerJobSystem`), `LevelStatic.*` (level MeshShape + disk cache), `SourceMove.h` (movement rules), `VehicleTuning.h` (car parameters "by power") |
| `src/Engine/Physics/xrPhysics/PHJoltProbe.*` | probes of the Jolt world (rays, sense queries for characters) |
| `src/Game/xrGame/physics/` | game-side physics: `physics_game.*`, `PHShellCreator.*`, `PHSoundPlayer.*`, `Hit.*`, `DamagableItem.*`, `PhysicsGamePars.*` |
| `src/Game/xrGame/physics/character/` | `CharacterPhysicsSupport.*` (ragdoll, knock-down, get-up), `PHMovementControl.*` (actor/NPC movement on Jolt), `physics_shell_animated.*` (animation collision), `animation_movement_controller.*` |
| `src/Game/xrGame/objects/physics/` | `PhysicObject.*` (skeleton/box physic objects, chains as skeleton), `BreakableObject.*` (glass), `PhysicsShellHolder.*`, destroyable objects |
| `src/Game/xrGame/vehicles/car/` | `Car.*` (`CCar::JoltDrive`, doors, camera, fuel, lights), other vehicles in `vehicles/` |
| `src/Tests/xrTests/test_physics_jolt.cpp` | 55 doctest cases: `physics:`, `character:`, `joint:`, `vehicle:`, `sleep:`, `move:`, `bench:` and query cases |
| `tools/destruction/d0_census.py` | D0 census script (materials, wall thickness, explosives, spawn objects) |
| `Externals/JoltPhysics`, `Externals/jolt-proj` | Jolt submodule (v5.6.0, shallow) and its VS/CMake project |

## Done

### Backend and architecture
- **Jolt-only physics, ODE removed** - P9.1 collision-by-animation as kinematic Jolt shells and chains as skeleton (net738),
  P9.2 fallback paths and hand-made shells on Jolt (net739), P9.3 keys `-ph_ode`, `-ph_char_ode` and cvars `ph_car_jolt`,
  `ph_actor_move`, `ph_npc_move` removed (net740), P9.4b shells (net741), P9.4c characters and activation box (net742),
  P9.4d world and island (net743), P9.4e ODE project, `Externals/ode` and CI gate baseline gone (net744).
- **Jolt default** - P7, ODE kept behind `-ph_ode` for comparison (net284); ODE leftovers removed one by one: rockets and
  VOG (net304), activation box (net305), ladders and character senses (net306), actor camera (net307), characters
  without ODE contacts (net308), exotics (net309), ODE census and `modding_physics.md` (net310), glass shards (net323),
  characters without an ODE body (net324), nothing permanent left in ODE (net325, P8).
- **Seam first** - P1: `ph::Contact`, `ph::GeomData`, `ph::MassTensor`, `IPHCharacter`, no ODE types outside xrPhysics,
  grep gate in CI (net237-net240); gate line empty since net240.
- **Jolt world, level static, items** - P2: one MeshShape per level with disk cache, per-triangle materials and X-Ray
  winding, items, sleep, contact hook with queued consequences (P2.x, see `physics_plan.md` 2.6); sleep fix for air drag
  resetting the sleep timer (net266).
- **Module layout** - `xrPhysicsJolt` folded into `xrPhysics` (net1169); sources now under `src/Engine/Physics/xrPhysics`.
- **Libraries as submodules** - Jolt v5.6.0 and others pinned as git submodules, history cleaned (net745).

### Characters
- **Actor on `CharacterVirtual`, Source movement rules** - P4.1 (net248), whole actor on Jolt, crouch at step speed (net249),
  landing fix (net250), thrown grenade/bolt ignores the thrower (net251), actor height and ramp stairs (net273-net274),
  slope limit 55 degrees (net283), doors `ph_door` and steep "fake" ramps, ladders exit/openings (net656), jump with
  crouch and grating ladders (net674), `ph_mv_radius`, `ph_mv_fake`.
- **NPCs on Jolt** - P4.2: movement measurement (net278), NPC `CharacterVirtual` (net279), `TryPosition` without statics
  (net280), monster jumps (net281), puppets on the client are kinematic (net303).
- **Item hits on characters** - damage and push from a Jolt body to a character, `CharacterObjectImpact` (net252).
- **Capture** - P5: actor drags corpse, monster drags prey (net282); telekinesis and damage of thrown bodies (net299);
  camera collision with Jolt bodies (net299, net307).
- **Animation collision** - kinematic Jolt shell from bones for `physics_shell_animated` and interactive animations (net738).

### Ragdolls, joints, shells
- **Joints in the Jolt world** - P3.1: `create_joint` ball/hinge/full/slider/fixed, group filter, ODE sign convention
  verified against ODE rig (net263; the rig was deleted in net744).
- **Corpses on Jolt** - P3.2 (net264), `FlyTo` with animation velocity (net265), corpses sleep again (net270), weapon in a
  corpse hand (net275, net288), friction like ODE `ph_rd_friction` (net289, net293), standing-up and death animation
  against ground (net285-net287).
- **Level physic objects on Jolt** - P3.3 with joint motors (net267), animated physic objects P3.5 (net270), items,
  artifacts, lamps P3.7 (net272), fracture (breakable bones) P3.4 (net276), fall-through-level fixes (net277).
- **Knock-down and active ragdoll** - living stalker goes ragdoll on strong impact and gets up (net290-net292, `ph_knock_speed`),
  motor-driven active ragdoll `ph_rd_drive` (net294), dropped weapon `ph_knock_drop` (net295-net296), mutant jump knock-down
  (net297-net298, `ph_knock_jump`).

### Glass, vehicles, environment
- **Glass in the Jolt world** - whole glass as static box with impact energy `m*v^2/2` (net300), shards on Jolt (net323);
  acceptance run 2026-10-02 (boxes, shards, sound, no ODE).
- **Vehicles on Jolt** - prototype in xrTests "by power" (net301: Niva 0-100 in 24 s, 135 km/h, 0.8 g brake, 4.2 m turn,
  25 degree slope), in game `P_create_VehicleShell` + `P_create_Vehicle` (net302), network (net253-net257, net261-net262),
  always Jolt since net740.
- **Wind on light bodies** - `apply_wind`, `ph_wind`, `ph_wind_mass` (net373).
- **World ocean buoyancy** - `ph::IWorld::apply_ocean`, `Body::ApplyBuoyancyImpulse`, buoyancy `g_ocean_buoyancy x 1000 /
  density` clamped to [0.2, 3]; crates and barrels float, heavy bodies sink; actor and NPC not yet (net957).
- **Moving fog by bodies** and gravity anomalies reading physics bodies (net737, render side).
- **Gravi-zone pull on actor** - `AddPull` accumulator because external push is discarded for a Jolt actor (net1337).

### Threads
- **Physics step on xrJobs** - T2/P6: `JobSystemWithBarrier` over xrJobs, consequence callbacks after the step, step as
  the `physics` stage (net401-net402); A/B measurement (net403), thresholds by bench: under 48 bodies one thread, 48-191
  four threads, from 192 up to eight (`ph_jolt_threads`, `ph_jolt_mt_bodies`, net404-net405; 1000 bodies 2.6 -> 0.65 ms).
- **Stage `poses` before render** (net406-net407) - bones read by physics shells are fresh without forced
  `CalculateBones` (animation side in `animation.md`).
- **Particle rays by Jolt in a batch** for blood drops and sparks (net409-net410).

### Robustness
- **Exit crash** with removed shells fixed (net950); NaN capsule cast hardened with `SafeClosest` collector (net1273);
  zero-time frame division in IK shift (net786-net787).

### Destruction plan (D)
- **D0 census** - `tools/destruction/d0_census.py`, report `d0_census.md` (net963): walls with thickness are 8 % of vertical
  statics (~63 thousand m2), fences (chain-link, boards) tens of thousands m2, `O_DSTR_S` 806, `O_BRKBL` 96, explosive
  damage radii 3-10 m; decisions: terrain never breaks, building walls only when the building has an interior, fences
  yes; soft bodies and metal on own XPBD + libigl in the Jolt world; network from the first step via a precomputed
  "scenario" (`physics_plan.md` 2.14).
- **Modder reference** - `modding_physics.md` written in net310 (partly outdated, see below).

## In progress
- [ ] Nothing is open in code as of net1443. The last physics work was bug fixing (net1273, net1337). The physics track is
  in maintenance mode; the active directions in the project are rendering, game layer and UI.
- [ ] Vehicle polish (`physics_plan.md` 2.9 steps 3-4) - recorded design: drive train (RWD/FWD/AWD/part-time), diff locks,
  brake bias and handbrake, drift tests, Ackermann; not started in code (only `CCar::JoltDrive` basics from net302).

## Planned
### Next
- [ ] **D0.2** buildings and fences selection (`destruction_plan.md` 4) - pick "building with interior" (closed static
  volume with `level.ai` nodes or dynamic/spawn inside) vs "box shell", fences as thin vertical strips; report with a level
  picture; user checks 5-10 places.
- [ ] **D2** explosion model after Rainbow Six Siege - shape from config (sphere/cone/elongated), Jolt shape query, rays to
  targets, material block/attenuate/pass metadata, damage through destructibles.
- [ ] **D3** destructible panels (2D, brittle) with cells ~10-20 cm, rebuilt render mesh and Jolt shape, debris bodies and
  particles (with D6 network and D9 effects from the first step).
- [ ] Material properties for destruction in `gamemtl.xr` / config: strength threshold, "blocks explosion", cell size,
  debris kind, sound (new fields; `fShootFactor` exists).
### Later
- [ ] **D1** XPBD test bench (wall slicing + support graph, metal sheet, barrel under a car, chain-link tear) - measure ms
  per step at 1/4/12 threads.
- [ ] **D4** fragile 3D objects: Voronoi slicing in `xrAssetsBuild`, support graph, stress, replaces `CPHFracture` for new models.
- [ ] **D5** metal: tetrahedra (fTetWild), plasticity, tearing, skinning of render mesh, soft body falls asleep as rigid
  with a new rest shape; cars as panel sets afterwards.
- [ ] **D6** network protocol for destruction state (`mp/protocol`, one `serialize()`): cell masks, torn links, impact lists
  for metal, late-join snapshot.
- [ ] **D7** DG render: static in GPU buffers (GD3/GD5, LOD windows FP5, shadows GD4) with pieces that can be switched off;
  shadow and Hi-Z caches reset by region.
- [ ] **D8** AI: cover and passages update when a panel is shot out.
- [ ] **D9** effects and sound from the destruction event (particles F3/F4, sound by material and piece size).
- [ ] **N0-N7 "scenario" network precompute** (`physics_plan.md` 2.14): server simulates fast-forward and sends inputs,
  result and playback duration instead of pose stream; N5/N6 are destruction/deformation by scenario.
- [ ] Switch AI vision rays to Jolt queries from workers (P6 note based on the P0 measurement).
- [ ] Large-world precision: float step ~0.5 mm at 8 km; maybe `JPH_DOUBLE_PRECISION` - decide before merging levels
  (roadmap "Next" table, 2026-09-29).
### Ideas / not taken into work
- [ ] Wheel/tire visual deformation and tire pressure as friction and radius multiplier (`physics_plan.md` 2.9).
- [ ] NFS-style camera pull on gear shift, camera choice on entering a car (`physics_plan.md` 2.9).
- [ ] Euphoria-like active ragdoll, learned controllers, motion matching, inertialization - sources in `import_plan.md` 4.5.
- [ ] Ocean for actor and NPC (swimming/buoyancy), waves and underwater (net957 says "later").

## Known issues and debts
- Step back while aiming and crouching (net395) and walking through corpses with the actor/NPC kicking limbs (net397) -
  recorded as debts of `physics_plan.md` header; xrTests case "character: walks through a corpse, kicks its limbs" exists.
- Exotics (net309): stationary machine gun, `HolderEntityObject`, helicopter, crow corpse are Jolt only when the model
  fits; the activation box on other items; chains and models rejected by Jolt are built as Jolt skeletons since net739.
- Cars: drive/brake/drift/Ackermann design not implemented (see In progress); camera on entering a car is always first
  person.
- Ocean buoyancy does not act on actor and NPC (net957).
- Wind: sleeping bodies are woken by wind only when force exceeds static friction `0.3*m*g`; corpses
  (5-10 kg bones) do not wake below ~20 m/s - reduce `ph_wind_mass` if it matters (net373).
- X-Ray quirk: contact `fPHSpring`/`fPHDamping` of materials are not read by Jolt (`modding_physics.md` 2).
- `doc/console_commands.md` still lists `ph_iterations` (ODE solver iterations); I found no registration of it in
  `console_vars.cpp` - stale entry (unverified at runtime).
- `doc/modding_physics.md` still describes `-ph_ode`/`-ph_char_ode` and ODE fallbacks for models and the old path
  `src/xrPhysics/jolt/VehicleTuning.h`; these predate net740-net744.
- Real-time path checks: `-ph_diag` is described in the Russian docs, but a literal `ph_diag` is not found in `src`
  (unverified); `-ph_actor_diag` and `-ph_jolt_static` exist.

## How to run and verify
- Unit tests (doctest): `stand_tests.bat cpp -tc="physics*"` runs the physics group; other filters `"character*"`,
  `"joint*"`, `"vehicle*"`, `"sleep*"`, `"move*"`, `"bench*"`. All tests: `stand_tests.bat` (xrTests, gates, SDK unittests).
  Direct form: `xrTests.exe -tc="physics*"`. The suite `physics_jolt` is in `src/Tests/xrTests/test_physics_jolt.cpp`.
- Bench of the Jolt pool: test "bench: jolt step on a job pool by threads and active bodies" (net404); in game
  `ph_jolt_ab 1` switches A/B between pool and one thread (net403).
- Launch keys: `-ph_actor_diag` (one line per second with actor movement summary), `-ph_jolt_static` (level static in Jolt
  vs CDB measurement), `-frame_diag` (frame census, families `ph`, `bones`).
- Console (see `console_commands.md` and `modding_physics.md` 6): `ph_frequency`, `ph_mv_accel`, `ph_mv_friction`,
  `ph_mv_stopspeed`, `ph_mv_airaccel`, `ph_mv_aircap`, `ph_mv_step`, `ph_mv_stick`, `ph_mv_maxspeed`, `ph_mv_smooth`,
  `ph_mv_grace`, `ph_mv_slope`, `ph_mv_water`, `ph_mv_fake`, `ph_mv_radius`, `ph_rd_friction`, `ph_rd_drive`,
  `ph_knock_speed`, `ph_knock_drop`, `ph_knock_jump`, `ph_wind`, `ph_wind_mass`, `ph_jolt_threads`, `ph_jolt_mt_bodies`,
  `ph_jolt_ab`, `ph_car_wheel_fix`; ocean: `g_ocean`, `g_ocean_level`, `g_ocean_buoyancy`.
- Log lines have prefix `[ph]` (activation box, camera, ladders, rockets, collision damage, glass hit).
- Manual smoke list after a change: items fall and roll, corpses lie without jitter and fall asleep, doors, car drive
  (Niva), glass breaks, interactive NPC animations, climbing ladders, crouch under a low ceiling.
- D0 census: `python tools/destruction/d0_census.py` (needs game data; writes `doc/d0_census.md`).

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`physics_plan.md`](../physics_plan.md) | Full physics plan P0-P9 and animation M0-M5, per-step history, decisions, measurements, vehicles design 2.9, network scenario idea 2.14, X-Ray to Jolt mapping | reference for history; physics part closed 2026-10-02 (P9 closed net744); header text still describes ODE as legacy backend - superseded by P9 |
| [`destruction_plan.md`](../destruction_plan.md) | Plan D0-D9: two phenomena, candidates, R6 network model, steps, decisions, D0 results | active (only D0 done) |
| [`d0_census.md`](../d0_census.md) | Generated census of materials, explosives and destructible spawn objects for 5 levels | reference (generated; regenerate with the script) |
| [`modding_physics.md`](../modding_physics.md) | Physics for modders: materials, joints, collision_damage, glass, cars, characters, console, keys | reference, partly outdated (ODE mentions, old vehicle path) |
| [`threads_plan.md`](../threads_plan.md) | Frame on xrJobs: T0-T7; T2 (physics) done net402-405, T3 (poses) step 1 done, rest render | active for T3b-T7, physics part done |
| [`console_commands.md`](../console_commands.md) | Console variables incl. `ph_*`, `anim_*` | reference, ODE entry `ph_iterations` stale |
| [`roadmap.md`](../roadmap.md) | Work log; section 18 "Physics: xrPhysics on Jolt" and net248-net325, net402-net405, net738-net744, net957, net963 | active log |
| [`fx_plan.md`](../fx_plan.md) | Particles and traces (F3/F4) used by destruction D9 | active, other area |
| [`dg_plan.md`](../dg_plan.md) | Ocean section 3.15 (render part of net957) | active, other area |

## Checkpoint notes for AI agents
- **Net numbers are global**: each change is logged as `### netNNN` in `doc/roadmap.md` (not in this file). Physics step IDs
  (P1.1, P3.2, P9.4e...) live in `physics_plan.md`; destruction IDs (D0...D9) in `destruction_plan.md`.
- **There is no ODE.** Never reintroduce `d*` ODE types or includes; the CI gate (`tools/ci/gates.py`, gate 5) forbids
  ODE includes. `PHOdeTypes.h` holds POD types that older interfaces still use.
- **Threading rule**: contact callbacks run on Jolt solver threads. Only "decision" callbacks (materials, friction, ignore)
  may run there; everything touching game objects must be registered as `ph_contact_callback_after_step` and runs on the
  main thread after the step. Queues in `CPHJoltWorld::Decide` are under locks; counters are atomic.
- **Characters have no body**: `CreateNoOde` characters keep position/velocity in their own fields (`m_jbody`); an external
  push for a Jolt actor is discarded in `CPHMovementControl::Calculate` (net1337 had to add `AddPull`).
- **Guard inputs to Jolt queries**: NaN or huge values trip `JPH_ASSERT` (net1273). Validate before `cast_*`.
- **Removed shells**: do not touch a shell that is not in the world (`!isFullActive()`, net950).
- **Do not compare ozz and X-Ray poses exactly**: expected deviations are documented in `animation.md`.
- **After finishing a step**: add a `### netNNN` entry to `doc/roadmap.md`, update Done/In progress here, and update
  `doc/en/TODO.md` if it exists; if a console variable or key changes also update `doc/console_commands.md` or
  `modding_physics.md`.
- **Do not edit or delete** the Russian originals; `doc/*.md` paths are referenced from 267 source files.
