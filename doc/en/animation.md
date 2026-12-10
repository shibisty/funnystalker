# Animation

> **Status:** ozz-animation sampling and blending are the default (M0-M2.1/M2.3 done); pose command buffer, blend-space locomotion and ozz-based IK are not done · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20); last animation-specific entries: net1194-net1200 (extra motion packs), net787 (IK zero-dt fix)
> Languages: **English** · [Русский](../ru/animation.md) · [Українська](../ua/animation.md)

## Summary

Character animation in this engine is the X-Ray skeleton/blend system (`CKinematicsAnimated`, `CBlend`, parts, channels,
FX, motion marks, callbacks) with **ozz-animation 0.16.0** as the sampling and blending core. The skeleton and pose code
was moved out of the renderer into its own module in step M1b (net232-net233), so a headless server or a tool can compute
bones without a renderer; in net1168 that module (formerly `xrAnimation`) became `src/Engine/xrEngine/animation/`.
Motion sets (`.omf`) are converted to ozz animations lazily, one motion at a time at first play, inside the motion set
object (`motions_value::m_backend`); no offline step is needed, so mods with new `.omf` files work unchanged.

The game still sees only the interface `IKinematicsAnimated` (about 48 methods, used in 65+ files of xrGame), so the
ozz core can be replaced behind it. By default `anim_ozz 1` and `anim_ozz_blend 1` (net331): keys come from ozz
`SamplingJob` and per-channel blending runs on ozz `BlendingJob`; the old X-Ray path remains as a fallback with the
launch key `-anim_xray`. Bone matrices are still produced by X-Ray's recursive `Bone_Calculate` with game callbacks
(physics, root, head and torso rotation, IK), under a global `UCalc_Mutex`.

From net406-net407 a `poses` stage of the frame graph (runs on the main thread) computes poses that were requested
in the previous frame before render, so render and shadow workers no longer compute bones. Foot IK is still the original
X-Ray IK in `src/Game/xrGame/ik` (not ozz `TwoBoneIKJob`). Locomotion blend-space (roadmap 15.2) and the command buffer
(15.1) have not been implemented; puppets on the client still play animation slots received from the server.

## Code map

| Path | What |
|---|---|
| `src/Engine/xrEngine/animation/SkeletonPose.*` | pose core (from `SkeletonCustom`/`SkeletonRigid`): bones, `CalculateBones`, `CalculateWantedPoses`, host hooks (`ISkeletonHost`, `HostExtraMotions`) |
| `src/Engine/xrEngine/animation/SkeletonAnimated.*`, `AnimationChannels.*`, `AnimationKeyCalculate.h` | blends (`CBlend`, pool of 256, up to 16 per bone), parts, channels 0-3, FX, `UpdateTracks`, motion callbacks |
| `src/Engine/xrEngine/animation/OzzMotions.*` | `OzzMotionSet` (lazy `.omf` to ozz conversion, cache in the set), `OzzSampler`, `OzzPoseBlend` (wrapper of `BlendingJob`); ozz types do not leak out of this unit |
| `src/Core/xrCore/Animation/` | motion and bone data: `SkeletonMotions.*` (`.omf` loading, motion maps), `Motion.*`, `Envelope.*`, `Bone.*`, `interp.cpp` |
| `src/Engine/Render/xrRender/SkeletonCustom.*`, `SkeletonX.cpp` | render-side facade (`CKinematics`/`CKinematicsAnimated` forward to the pose core) and skinning, which stays in the renderer |
| `Externals/ozz-animation/` | ozz 0.16.0, a copy (not a submodule) of base, runtime, offline; `XRAY.md` in the directory lists what is kept; `Externals/ozz-proj/` is the project (`ozz.vcxproj`, CMake `xrOzz`) |
| `src/Game/xrGame/ik/` | foot/limb IK: `IKLimbsController`, `IKLimb`, `IKFoot`, `ik_foot_collider`, `ik_object_shift`, solvers (`eulersolver`, `Dof7control`, `limb`) |
| `src/Game/xrGame/physics/character/` | `CharacterPhysicsSupport`, `animation_movement_controller` (animation-driven movement), `physics_shell_animated` (animated collision) |
| `src/Game/xrGame/ai/stalker/` | stalker animation manager (`stalker_animation_manager*`, with SEH diagnostics added in net1197), animation pools |
| `src/Game/xrGame/mp/protocol/` | network messages; `serialize()` codec in `codec.h` (the puppet pose/animation slot wire format lives in the object `net_update`/slot code, not in a dedicated animation codec) |
| `src/Apps/xrFrame/`, `src/Apps/xrPreview/` | `xrFrame --npc/--anim/--visual/--at` for single frames of animated models (net1174, net1176); preview library parses `.omf` for the SDK |
| `src/Tests/xrTests/test_skeleton.cpp` | skeleton tests: model without render, stalker motions without render, ozz sampling and pose against X-Ray |

## Done

### Measurement and module split
- **M0 measurement** (net230, `physics_plan.md` 9.1): 879 skeleton models (263 animated), 5 409 motions in 116 `.omf`
  (94 MB), 30 fps, motion marks on 844 motions; conversion of all 5 606 motions to ozz takes 2.4 s (keys 91.5 MB to 46.3 MB
  with a 1 mm optimizer tolerance); one stalker pose on ozz is about 2.4 microseconds.
- **M1b skeleton leaves the renderer** - pose core and animated skeleton moved into their own module with a facade in the
  renderer; `-headless` server no longer needs a real R4 for bones (net232-net233; acceptance net233 and 26.09 run; test
  7.6 microseconds per stalker pose without a render).
- **Module moved** into the engine - `Engine/xrAnimation` became `Engine/xrEngine/animation/` (net1168, F2 of the framework plan).
- **Null render models** are built over the same core, with no xrRender or D3D/GL classes (net358).

### ozz sampling and blending
- **M1.1 ozz in the build + conversion + test** (net234): ozz 0.16.0 as `Externals/ozz-animation`, `OzzMotionSet`,
  test "ozz sampling matches x-ray" over all of `stalker_animation`: rotation error up to 0.93 degrees (mean 0.04), offset up to 5.3 mm.
- **M1.2 ozz sampling in the game** behind `anim_ozz` (net235), translation per motion at first play with a per-frame
  budget `anim_ozz_budget` (2 ms) removes stutter (net236); M1 closed.
- **M2.1 blending on ozz `BlendingJob`** behind `anim_ozz_blend` (net330): each blend is a layer with a joint mask (part
  or FX subtree) and weight `blendAmount`; channels 2-3 are additive (difference to frame 0); channel merge by `MixChannels`
  kept. Measured: poses are rigid in all frames, deviation from X-Ray in transitions up to 12.5 mm, pose time 11.8 vs
  10.1 microseconds. Finding: X-Ray `Fquaternion::slerp` (via polynomial `_acos_`) shrinks bones during transitions; ozz
  output is normalized (nlerp). Not "fixed" in X-Ray because it changes the reference path.
- **M2.3 ozz by default** (net331): `anim_ozz 1`, `anim_ozz_blend 1`; `-anim_xray` returns the whole X-Ray path.
  FX as additive layers was left as a separate decision (X-Ray FX are lerp; a change alters the look).

### Pose scheduling
- **Frame stage `poses`** (T3 step 1, net406-net407): poses requested last frame are computed before render on the main
  thread with the same exactness flag; `UpdateTracks` and game callbacks leave render and shadow workers. After net407:
  `bones_by: poses` 750-1030 per second (0.12-0.18 ms per frame), render 0-21 per second, workers about 0.
- **M2.2 batch of poses on xrJobs - postponed by measurement** (net331, T3 step 2): bones cost 0.1-0.4 ms per frame; return
  when there are tens of NPCs in frame.
- **Puppet bones forced** every update so a puppet's pose is smooth (net148-net149; the root problem "whoever calls
  `CalculateBones` first computes the pose" is addressed by `poses`).

### Network puppets
- **Client NPCs are puppets** that only play: interpolation of `net_update` to animation from movement, no brain on the
  client (net130-net152; monster restart counter per animation slot `u8 seq` in net151; "running backwards/sideways"
  mirrored heading fix in net152; head/aim of puppet stalkers net137).
- **Animation slots** (net132) carry non-locomotion animation; locomotion blend-space is planned to replace them for
  walking (`roadmap.md` 15.2) - not done.

### Physics link (details in `physics.md`)
- **Death from pose, no snap** - ragdoll takes the current pose and bone velocities (net285-net287); active ragdoll with
  motors pulling to the animation pose (`ph_rd_drive`, net294); knock-down and get-up (net290-net292, net297-net298).
- **Animation collision** for NPC shells: kinematic Jolt shell from bones (net738); animation-driven movement
  (`animation_movement_controller`).
- **IK robustness** - frozen frames (`frame_hold` with `fTimeDelta = 0`) no longer divide by zero in IK shift, animation
  movement controller and AI character (net786-net787).

### Extra motion packs (MF-A, `mod_formats_plan.md` 6)
- **Packs by data** - `animation_packs.ltx` (`[packs]`: model motion ref to extra sets) with `HostExtraMotions` hook; extra
  sets docked after the model's own sets (net1194).
- **Far Cry 2 behaviour clips in stalker slots** (`--slots`, root mover, parts) (net1195-net1200): hit reactions, falls,
  get-up, wounded; pools of variants `<name>_vN`. Engine fixes found on the way: motion numbering follows the order of
  descriptions in `S_SMPARAMS`, so alias descriptions in an `.omf` pointed at wrong clips (net1198); over-long description
  lists are now cut with a log line; SEH/C++ exception diagnostics in the stalker animation manager (net1197).
- **Metro 2033 face survey** (net1192): the human skeleton is the same Biped with X-Ray names plus 40 face bones `bn_*`.
- **`xrFrame --npc/--anim`** renders a single frame of an animated model (net1174, net1176) - used to check clips.

## In progress
- [ ] **MF-A face track (A4/A5)** - head as separate part with face bones, additive ozz layer, Metro heads; A0-A3 are done
  for body clips; A4 not started. Needs M2 (done) and a bone-count limit check in DG skinning (`mod_formats_plan.md` 6).
- [ ] No other animation step is open in code. Last engine-level animation work: net1194-net1200 (data packs) and net787 (IK).

## Planned
### Next
- [ ] **M3 blend-space locomotion** (roadmap 15.2) - locomotion from speed and heading (parametric sampler over
  `BlendingJob`) for NPCs and puppets; "run sideways/backwards" disappears by construction; a puppet needs only
  position and heading from the wire. Planned before the animation part of the frame codec (A4 of the roadmap).
- [ ] **Frame and discrete-state codec for puppets** (roadmap 8) - key frame of pose now is `net_update` (26 bytes raw, 8-10 bytes
  after quantization); discrete states (weapon, smart-cover pose, throw, reload, scripted animation) on the
  reliable channel; to be sized after M3 so it does not encode what is derived from movement.
- [ ] **M2.2 pose batch on xrJobs** (T3 step 2) - `UpdateTracks` on main thread, `CalculateBones` batched; global
  `UCalc_Mutex` to a per-skeleton lock; the `Random` call in foot IK (`unstuck_time`) to own state. Start when NPCs in frame reach tens.
### Later
- [ ] **M4 IK on ozz** - legs, gaze, aim from `xrGame/ik` over `TwoBoneIKJob`/`AimIKJob`; acceptance: feet on stairs, gaze like before.
  Leg IK probes are already in the `game` stage; the solve reads ready probes, so M4 is a quality step, not required for threading.
- [ ] **M5 ragdoll and pose** - formal item; practical parts exist (death from pose, active ragdoll). Open: blend ragdoll back to
  animation on get-up through ozz (needs M3), hit reaction through motors.
- [ ] **FX as additive layers** in ozz instead of lerp (decision after side-by-side comparison).
- [ ] **Compressed controllers and shared animation database** for hundreds of NPCs (roadmap 15 point 3).
- [ ] **Command buffer of pose commands** (roadmap 15.1): per character list of commands (layers, blend, additive, look/aim
  IK as pose modifier) executed in batch on xrJobs; `CalculateBones` stops being a point that has to be forced (about 90
  forcing calls `CalculateBones(TRUE)` in the game).
- [ ] **Disk cache of converted ozz animations** only if load time grows in practice (decision 8 of the plan).
### Ideas / not taken into work
- [ ] Face animation: morph targets, per-head content, lip-sync driver; a cheap first step is jaw and lip bones driven by the
  voice envelope as an additive layer (`physics_plan.md` 5). deformxfer only as a possible pipeline tool.
- [ ] Motion matching, inertialization, trained active ragdoll (sources in `import_plan.md` 4.5).
- [ ] Normalize quaternion in X-Ray `KEY_Interp` (changes the reference path; separate decision).
- [ ] Reference only (read, never copy): CryEngine 5.6.7 command buffer, parametric sampler, DBA compression - license of
  CryEngine forbids reuse (`roadmap.md` 15).

## Known issues and debts
- X-Ray and ozz poses differ by design when two or more blends mix; expected deviation grows with the angle between keys
  (0.02 cm below 30 degrees, up to 19 cm above 135 degrees for the worst bones, mean 0.45 cm for random pairs). Tests allow
  1 mm without blending and 5 cm in transitions (net330).
- `UCalc_Mutex` is global and game callbacks run inside it; `CalculateBones` is also called from shadow workers when
  `r2_mt_calculate` is on. `PhysicsShellAnimator` recomputes the full pose per bone.
- The pose batch (M2.2) and the command buffer are absent, so bones cost 0.1-0.4 ms of main thread per frame at the 2026-09
  measurement; fine now, to be re-measured with hundreds of NPCs.
- Third-party `.omf` sets: motion names are mapped by order of descriptions, not by the stored motion index (net1198).
- Facial animation does not exist: models have 0-4 face bones (stalkers 4: `jaw_1`, `eye_left`, `eye_right`, `eyelid_1`).
- `ozz-animation` is a copy of the source in `Externals/`, not a submodule; update by replacing directories.
- The `bones` family in the frame census is per frame of the main thread, not per call; do not compare with per-call numbers.
- An exit crash through removed shell during ragdoll pose update was fixed in net950 (physics side).
- Unverified: no `net` entry in the log covers blend-space locomotion (M3); it is treated as not started.

## How to run and verify
- Console variables: `anim_ozz 0/1`, `anim_ozz_blend 0/1`, `anim_ozz_budget` (ms per frame for conversion, 0 = unlimited).
  Launch key `-anim_xray` switches to the pure X-Ray path.
- Unit tests: `stand_tests.bat cpp -tc="skeleton*"` (cases: rigid model without render, stalker plays motions without
  render, ozz sampling matches x-ray, pose with `anim_ozz` matches x-ray, pose with `anim_ozz_blend` matches x-ray).
  Some cases read models and `.omf` from gamedata, so run them on a machine with game data.
- Frame census: `-frame_diag` (families `bones`, `anim`; fields `anim/ozz_blend`, `bones_by: poses|render`, `anim: poses_stage`).
- Single model frame: `xrFrame --visual <model> --anim <clip> --at <seconds>` or `--npc`, `--slots`, `--parts` (see
  `doc/en/tools.md` and `framework_plan.md` F5.3).
- Smoke after a change in animation: combat, deaths and ragdolls, HUD weapons (HUD is a skeleton too), doors, lamps, vehicle,
  stairs with foot IK, monsters, puppets on a client (coop).

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`physics_plan.md`](../physics_plan.md) | Section 4 "Animation on ozz" (M1b, M1, M2 with measurements and prototypes), section 7 table M0-M5, section 9.1 measurement M0; the rest is physics | reference; animation parts M0-M2.1/M2.3 done, M3-M5 open; the "face later" section 5 still valid |
| [`threads_plan.md`](../threads_plan.md) | T3 poses stage (net406-net407) and the open batch step; frame on xrJobs | active for T3 step 2 and T4-T7 |
| [`roadmap.md`](../roadmap.md) | Section 15 "Animation: pose command buffer and blend-space" (with CryEngine and 4A references), section 8/8a (codec, puppets), net130-net152, net230-net236, net330-net331, net406-net407, net1168, net1192-net1200 | active log; section 15 text is a plan |
| [`mod_formats_plan.md`](../mod_formats_plan.md) | Section 6 MF-A: behaviour animations from Far Cry 2 and face from Metro 2033 | active (A0-A3 done, A4-A5 face open) |
| [`framework_plan.md`](../framework_plan.md) | F2 move of `xrAnimation`, F5 `xrFrame` frame tool | reference / mostly done |
| [`import_plan.md`](../import_plan.md) | 4.5 sources for active ragdoll, motion matching, inertialization | reference (ideas) |
| [`console_commands.md`](../console_commands.md) | `anim_ozz`, `anim_ozz_budget`, `anim_ozz_blend` and animation/IK debug flags | reference |
| [`test_plan.md`](../test_plan.md) | coverage of skeleton and ozz tests (xrEngine layer) | active |

## Checkpoint notes for AI agents
- **Net numbers are global**: every change is a `### netNNN` entry in `doc/roadmap.md`. Plan step IDs: M0-M5 in
  `physics_plan.md` (section 7), T3 in `threads_plan.md`, MF-A A0-A5 in `mod_formats_plan.md`.
- **The seam is `IKinematicsAnimated`**; do not leak ozz types out of `OzzMotions.*`. xrCore knows nothing about ozz (the
  backend is a `shared_ptr<void>` in the motion set).
- **The X-Ray path is the reference**: `-anim_xray` must keep working; tests compare ozz against it with documented
  tolerances (net330). Do not "fix" X-Ray interpolation silently.
- **A second `CalculateBones` in the same frame time returns immediately** (`UCalc_Time`); in tests call
  `CalculateBones_Invalidate` before each computation or the test compares a pose with itself (found in net330).
- **Motion names come from the order of descriptions** in `S_SMPARAMS`; when writing an `.omf`, expand aliases into full
  motions (net1198).
- **Bone callbacks** (physics, head and torso rotation, IK, weapon attachments) run inside the pose computation; any new callback
  must be safe to call from a worker thread if the pose batch is done later (inventory is in `threads_plan.md` T3).
- **Frames with zero time step** (`frame_hold`, `fTimeDelta == 0`) must not divide in animation or IK code (net786-net787).
- **After finishing a step**: add `### netNNN` to `doc/roadmap.md`, update Done/In progress here, update `doc/en/TODO.md`
  if it exists, and update `doc/console_commands.md` if a variable changes.
- **Do not edit or delete** the Russian originals; `doc/*.md` paths are referenced from 267 source files.
