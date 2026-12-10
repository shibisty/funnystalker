# TODO and checkpoint

> **Updated:** 2026-12-10 · **Last logged step:** net1443 (2026-11-20) · **Current focus:** UI split (screen blueprints)
> Languages: **English** · [Русский](../ru/TODO.md) · [Українська](../ua/TODO.md)

This file is the project checkpoint. It answers three questions for a person or an AI agent picking up the work:
what is the project doing right now, what is done, and what comes next in each area. Details live in the area
documents (one per subsystem, same structure everywhere) and, deeper, in the Russian plans in `doc/`.

## How to use this checkpoint (AI agents read this first)

1. Read **Current focus** below, then the area document of the task you are about to touch.
2. Step numbers `netNNN` are global and sequential across the whole project. Take the next free number
   (`grep -o -E 'net1[0-9]{3}' doc/roadmap.md | sort -V | tail -1`), put it in code comments as a short reference
   and write the full entry (measurement, cause, fix, result) at the end of `doc/roadmap.md`.
3. Measure before changing; name the acceptance criterion before the change. Mark "not built" / "not run"
   honestly in the log — several recent steps are in that state (see *Unverified* below).
4. When a step is finished, update: the **Done / In progress** sections of the area document (EN), this file,
   and the detailed plan in `doc/` if the step belongs to one. Translations in `ru/` and `ua/` follow the English
   text; if you cannot update them in the same change, add `> Translation lags behind EN since netNNNN.` at their top.
5. Never edit generated files by hand (`modules.md`, `game_census.md`, `ui_census.md`, `d0_census.md`,
   `render_pipelines.md`, `rhi_inventory.md`, the SVG diagrams): rerun their scripts in `tools/deps` / `tools/*`.

## Current focus

| # | Work | Area | State |
|---|---|---|---|
| 1 | **UI split: screen blueprints** — UI0, UI2a–UI2c closed (net1436–net1443, `stand_ui.bat` PASS 17/17). Next: UI2d (RmlUi on GL), UI1 part 2 (fate of 114 old screen units), UI3 (move remaining screens) | [UI](ui.md) | active |
| 2 | **Player-first and world layers** — profiles for every player (net1430–1433), weather/world tick owned by the world (net1427–1429); next: simulation does not wait for the player, mp maps as world levels | [Network](network.md), [World](world.md), [Game](game.md) | active |
| 3 | **Test coverage bottom-up** — 19 packages in net1435 (xrCore → xrEngine → xrAICore → xrGame → render math); next: smoke run of all levels × DG/NG, benches as regression | [Tools](tools.md) | active |
| 4 | **NG renderer** — clustered lights and shadow cache accepted (NG3a, NG4a, net1378–1401); next NG3b (Forward+ comparison) | [Render](render.md) | paused after net1402 |
| 5 | **Game into blueprints** — G0–G4 closed, G5 monsters partly; next G5a abilities as components | [Game](game.md) | paused |

## Status by area

| Area | Done (main) | In progress | Next |
|---|---|---|---|
| [Core, framework, threading](core.md) | One framework (F1–F5), xrServer, xrFrame, embed API; error catching E0–E6; xrJobs stages T0–T3; xrResources RS0–RS2; xrCompute C0–C2 | T4–T6 frame pipeline, RS3/RS4.2, F6 offscreen frame | `EngineDesc` instead of `strstr(Core.Params)`, F7–F8, Linux build in CI |
| [Render](render.md) | DG on Diligent (D3D12 default), classic/new pipelines in one module, GPU-driven GD0–GD5, VG0–VG5, far plane FP1–FP6, POM, GI G1–G6 written, Vulkan runs the game, NG prototype | Vulkan V3→V4, GI in-game verification, NG3b | Vulkan V4–V6 then drop D3D11, VG6–VG8, GI G7–G9, O3–O6, fresh measurement |
| [Physics and destruction](physics.md) | Jolt only (ODE removed net744), CharacterVirtual with Source-style movement, ragdolls, vehicles, glass, buoyancy | — (maintenance) | Destruction D0.2, D2 explosions, D3 panels |
| [Animation](animation.md) | ozz sampling/blending default, extra motion packs (FC2/Metro via MF-A) | MF-A face track | M3 blend-space locomotion, pose codec for puppets, M2.2 pose batch |
| [Audio](audio.md) | miniaudio + null backend, any format, 7.1, acoustics from geometry, world sound from server | — | `ISoundOutput` (A4) |
| [Network and multiplayer](network.md) | Headless server, puppet clients, GNS transport, `mp/` protocol with tests, co-op `/listen`, refactor R0–R6 | Player-first P1–P6, mp maps into the world, RL1 check | RL2–RL3, pose-frame codec, `db.actor` retirement |
| [AI and A-Life](ai.md) | A-Life in simulation, stalker brain only on server, schedule fixes, server-side vision light | — (idle since net1204) | AI0 stuck diagnostics, AI1–AI3 avoidance and shelter, AI4–AI6 stealth |
| [Game](game.md) | Domain folder layout, `xrGameplay` mechanisms, blueprints for items/zones/monsters (G0–G4) | G5 monsters, GS profiles rest | G5a, G6 Lua hooks, G9 content linter |
| [World](world.md) | Weather and conditions at a point, indoor/outdoor, wind (W1–W3), synced server/client | Layers steps 2–4 | W4 split `CEnvironment`, W5 NPC light, W6 weather schedule |
| [UI](ui.md) | All game screens on RmlUi + QuickJS (U2–U7), screen blueprints UI0–UI2c | UI split | UI2d, UI1 part 2, UI3 |
| [Effects](fx.md) | GPU particles, world fire F7, rain/wetness/puddles, hit effects | Puddle flow, cracks | F5 volumetric fog, anomalies, barrels, barrel heat |
| [Assets and modding](assets.md) | B3 pipeline, `level.b3` / `level.vg`, imposters; MF-A animation import | MF-A combat/cover checks, VG5 verification | IM1 image decoders, IM4–IM5 glTF, IM7 motion import |
| [Tools, SDK, tests, CI](tools.md) | PyQt6 SDK, xrPreview, NewLauncher, benches and `stand*.bat`, xrTests (~57 files), CI with gates | SDK checks of unbuilt steps, coverage | Smoke run all levels, benches as regression, WARP render tests, Lua tests |

## Unverified (written, not built or not run)

These steps are in the log but were not built or run by the author at the time; check them before building on them.

- SDK frame stages and `r_view` (net1407–net1410), several SDK steps net1411–net1433 — [tools.md](tools.md).
- World/weather ownership and player profiles (net1427–net1433) — [world.md](world.md), [network.md](network.md).
- RL1, SDK right on the server (net1074) — [network.md](network.md).
- GI G4–G6 in game (net1105–1107) — [render.md](render.md).
- VG5 streaming on all levels (net1095–1096) — [render.md](render.md), [assets.md](assets.md).
- UI2b/UI2c code (net1438, net1442, net1443) was verified only by the stand run, not by a separate build.

## Known debts across areas

- `FATAL: Too many lmap-textures` loading Jupiter; DG leak on exit (457 references) — net1402.
- `res/gamedata/shaders/dg` and the game's copy diverge — cost days twice (net998, net1069); sync both.
- Two static geometry paths (`level.vg` and old `normal`) and tessellation T1–T7 live until VG6–VG8.
- Walls behind a sector portal on the ladder to the Zaton barge hatch flicker for a frame.
- Many `doc/*.bak_net*` files are local backups (ignored by git); `tools/cleanup/cleanup.py --keep-from` removes them.

## Cleanup candidates in `doc/`

Judged superseded while writing the area documents. Not deleted yet — waiting for the owner's decision.

| File | Why |
|---|---|
| `status-2026-09-23.md`, `-10-01`, `-10-08`, `-10-16`, `-11-01` | Snapshots; replaced by this checkpoint and the area documents |
| `render_pipelines.md`, `rhi_inventory.md` | Generated inventories for finished work (R4/DG merge, D3D11 removal) |
| `diligent_components.md` | Written when only D3D11 DiligentCore was present |
| `architecture-step2-deps.svg` | Old step-2 diagram; `architecture-layers.svg` is the current one |
| `xrgame_layout.md`, `refactor_mp.md` | Finished plans (kept as reference by code comments: 1 and 23 references) |
| `design/task_list.txt`, `design/task_history.txt`, `procedure/*.txt` | Upstream OpenXRay files, not this project's process |
| `sdk-python/AUDIT.md` | 2026-09-04 snapshot, advice no longer applies |
