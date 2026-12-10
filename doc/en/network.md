# Network and multiplayer

> **Status:** transport, headless server, puppet clients and the player-intent protocol work (co-op via `/listen`); pose-frame codec, `xrAiHost`, SDK rights RL2–RL5 and per-player story phasing are not done · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20)
> Languages: **English** · [Русский](../ru/network.md) · [Українська](../ua/network.md)

## Summary

The engine follows one model: **the whole A-Life lives in the simulation on the server; "online" is only a level of
detail inside the player's frame; the client plays back and draws.** A second player is simply another client of the
same simulation, and ownership of an NPC is never handed to a client. The server can run headless (`-headless`, or the
console application `xrServer`): no window, null renderer, null sound device. Clients are *puppet* clients
(`CLevel::IsPuppetClient()`): no Lua binders, no stalker brain; NPCs and monsters are interpolated/extrapolated from
server key frames and their animation is derived from movement.

Transport is Valve **GameNetworkingSockets** (GNS) with two channels: *unreliable no-delay* for the stream of pose key
frames (a lost frame is healed by the next one or by extrapolation) and *reliable* for spawn/destroy, discrete state
changes, intents and views. The old `xrNet2` layer was merged into `xrNetServer` (now `src/Core/xrCore/net`). On top
of the transport sits the **player model "17a"**: world logic and scripts run on the server; the client sends *intents*
(use, talk, trade, upgrade, PDA actions, vehicle input, world-fire/wind commands) and receives *views* (dialogue state,
PDA registry deltas, camera/post-process effects, tutorials, world sound). This code lives in
`src/Game/xrGame/mp/{core,protocol,server,client,diag}` and was reorganised in the refactoring 17R (R0–R6, net174–net194).
Process roles (`none/server/client`) and authority tokens (`ServerAuthority`, `ClientView`) make server-only logic
fail to compile on client paths. Since net1061/net1074 a player can additionally hold the **SDK right** (RL1).

## Code map
| Path | What |
|---|---|
| `src/Core/xrCore/net/` | Transport and protocol base: `NET_Server.*`, `NET_Client.*`, `NET_Messages.h` (`MSYS_HELLO`, `MSYS_RIGHTS`, ...), `NET_Rights.h` (SDK-right policy), `NET_Compressor.*`, `NET_Common.*`, `ip_filter.*` |
| `src/Core/xrCore/net/transport/` | `transport.h` (interface: two channels, zero-copy receive, stats) and `transport_gns.cpp` (GNS backend) |
| `src/Game/xrGame/mp/core/` | Roles and authority tokens (`role.h/.cpp`), strong ids (`ids.h`: `ObjectId`, `ActorId`, `ItemId`), client-actor session (`session.*`: `owner_client`, `send_to_owner`), `player_context.h`, `expect.h` (`XR_EXPECT` instead of `VERIFY` in `mp/`) |
| `src/Game/xrGame/mp/protocol/` | Message structs with one `serialize()` for read and write, registry `messages.h` (`PlayerMsg`, `msg_traits`), `codec.h`; messages: `use`, `talk`, `trade`, `upgrade`, `pda`, `present`, `vehicle`, `condition`, `item_effect`, `tutorial`, `world_fire`, `world_wind`, `world_sound` |
| `src/Game/xrGame/mp/server/` | Intent dispatcher (`intents.cpp`), sender/rights checks (`intent_guard.*`), decision rules with tests (`rules.h`), handlers (`use`, `talk`, `trade`, `upgrade`, `vehicle`, `present`, `pda`, `world_sound`) |
| `src/Game/xrGame/mp/client/` | Sending intents (`intents.*`) and applying views (`views.*`, `talk`, `upgrade`, `pda`, `present`, `world_sound`); the UI calls only this layer |
| `src/Game/xrGame/mp/diag/` | `diag.*` (counters, rate-limited log, `-mp_diag` channels, lines `~ diag.<channel>:`), `census.*` (event census, off by default), `hang_watchdog.*` |
| `src/Game/xrGame/mp/README.md` | Rules of the directory and the 6-step recipe "how to add a player message" |
| `src/Game/xrGame/server/xrServer_process_event.cpp`, `src/Game/xrGame/level/network/Level_network.cpp` | Server event routing and level-side network code (whitelist is generated from the registry) |
| `src/Game/xrGame/game/game_sv_single.cpp` | Single/co-op game server: `OnPlayerConnect/Disconnect`, `spawn_player_actor`, `hand_alife_actor` (net156), respawn, player profile loading |
| `src/Game/xrGame/net/` | Remaining old pieces: `NET_Queue.h`, `traffic_optimization.*`, `secure_messaging.*` |
| `src/Game/xrGame/ai/monsters/common/CustomMonster.cpp` | Puppet key-frame queue (`net_update`, `NET`), interpolation/extrapolation |
| `src/Apps/xrServer/` | Console server application (net1172): same engine and game as `xrEngine.exe -headless`, log to stdout, commands from stdin |
| `src/Apps/xrSdk/` | SDK client (`-sdk`), requests the SDK right in `MSYS_HELLO` |
| `src/Tests/xrTests/` | `test_protocol.cpp`, `test_mp_core.cpp`, `test_net_packet.cpp`, `test_net_rights.cpp`, `test_intent_rules.cpp`, `test_pda.cpp`, `test_player_context.cpp`, `test_world_sound.cpp` |

## Done
- **GNS transport** — submodules turned into solution projects, protobuf 21.12, OpenSSL crypto backend, two channels (step 7, net175–net176; first loopback exchange 8 Sept: ~55 B/packet of which ~43 B overhead, so one packet per tick rather than one per NPC).
- **`xrNet2` merged into `xrNetServer`** (stage I2, net175–net176) and later moved to `xrCore/net` (net1167); GameSpy, old OpenXRay MP modes (DM/TDM/AHunt/CTA), MP demo and anti-cheat removed (stage I3, net181).
- **`xrNetServer` rewritten on GNS** (9 Sept): public `IPureServer`/`IPureClient` API kept, DirectPlay host enumeration replaced by a three-message handshake, thread model kept.
- **`/listen` for single-player** — host client stays in memory (`psNET_direct_connect`) while the socket is open to further clients (9–10 Sept).
- **Second player on the map (10 Sept)** — handshake carries `game_type`/`spawn_name`; game graph for a client without A-Life; puppet client (no script binders, class factory builds scripted classes from C++ bases); second actor `LOCAL|ASPLAYER` spawned by `game_sv_Single::OnPlayerConnect`; `SendUpdatesToAll` active when more than one network client; game clock corrected only above a 500 ms threshold.
- **Puppet clients for NPCs** — `stalker_sim::tick` seam (step 8a): stalker brain, GOAP and memory run on the simulation side; key `ai_stalker_remote`; behaviour equality checked by intent traces (`tools/state/diff_intents.py`, 0 divergences on 32 named stalkers); puppets without `agent_manager` (net138, net147), head/aim playback (net137), animation from movement.
- **Client clock sync** — `MSYS_PING` once a second and resync on outliers (net139).
- **Headless server** — `-headless` (net140–net150): no render sequence, no texture loading, `rsDisableObjectsAsCrows` so monsters get `UpdateCL` every frame (net150); null renderer by default (B2.5, net357–net366); no window (net363, net762); `xrServer` console app (F5.1, net1172).
- **Step 1b (first half)** — A-Life actor #0 handed to the first live client of a headless server (`hand_alife_actor`, net156); owner of #0 and its children rewritten, returned to the server on disconnect.
- **Monster puppets** — restart counter `u8 seq` per animation slot (net151), movement direction mirror bug (net152), bones forced in `UpdateCL` for smooth pose (net148/net149), kinematic puppets (net303).
- **Player UI as a projection of the simulation (step 17, 17.1–17.5)** — `player_context` and Lua `level.acting_actor()`, `level.player_count()`, `level.player_actor(i)` (net158); intent `GE_PLAYER_USE_OBJECT` (net158); census of `GE_*` events (net153); PDA start kit and contacts (net155); player views, dialogues, trade, upgrade, PDA registry projections (net158–net169, net166/net167 PDA wire layout).
- **Decision 23 Sept (17a)** — the interface and scripts are built for N players at once; per-player session `client ↔ actor ↔ registries ↔ UI state`; `db.actor` is a *context* value (player code) and an error in world code. PDA/tasks are not synchronised between players; each player has his own registries.
- **Refactoring 17R (`refactor_mp.md`)**: I1 CI (net174), I2 network (net175–net176), I3 GameSpy (net181), **R0** doctest + `xrTests` + strict flags for `mp/` + gates (net185), **R1** protocol of all `GE_PLAYER_*`, registry, tests (net186), **R2** session, roles, tokens, `owner_client` 3 → 1 (net187), **R3** server dispatcher and `intent_guard` (net190), **R4** client intents/views (net192), **R5** PDA sections with pure encoders (net193), **R6** diagnostics: probes removed, census/watchdog in `mp/diag`, `-mp_diag` channels (net194). R7 (split `actor_binder`) was folded into the player-first work, see In progress.
- **Co-op features over the intent/view channels** — vehicles (net253–net262), story doors (net271), healing/food/medicine for the client (net313), actor condition changes from host scripts (net316), sleep (net318, net320), tutorials of the remote player (net319), world fire (F7, net411–net415), wind (net372), world sound over the network (net1222), eaten item in co-op (net1215).
- **Typed ids and roles** — `mp::ObjectId` etc. (`mp/core/ids.h`); `Role none/server/client`, tokens `ServerAuthority`/`ClientView` (`mp/core/role.h`).
- **Client console limited to own settings (RL0, net1061)** — column "Access" in `console_commands.md`.
- **RL1 — SDK right of a player on the server (net1074, code only, not built/verified in game)** — `-sdk` process sets `NET_HELLO_WANT_SDK` and optional `sdkpsw=`; server policy `netrights::decide_sdk_grant` (password match -> granted; no password -> loopback only; else denied but stays a player); `IClient::rights`, `MSYS_RIGHTS`, console `sv_sdk_grant/revoke`, `cl_rights`, `sdk_players`, `sdk_goto`, `sdk_follow` (RL1b).
- **Network audit and status table (net1073)** in `step3-network-plan.md`.
- **Player-first server (decision 18 Nov, net1414–net1420)** — one server path creates the body of the host without simulation, a second player and a respawn (`game_sv_Single::spawn_player_actor`, net1415); `db.actor` outside a player context is the local player (net1418); PDA works on a map without simulation (net1419); host respawns after 5 s without simulation (net1420); interface of single player no longer waits for a key at load (net1416).
- **World layers (net1421–net1433)** — levels exist on their own (game graph extended with levels from disk, net1423–net1426, verified 18 Nov: 17 levels added), weather belongs to the world (net1427–net1429), per-player profiles `players/<name>.player.ltx` read on entry and written on leave/disconnect (net1430–net1433).
- **Tests** — `-tc` suites for protocol round-trips, PDA wire format, intent rules, `test_net_rights.cpp` (4 cases), packet tests; whole set via `stand_tests.bat`.

## In progress
- [ ] Player-first refactor P1–P6 (decision 18 Nov) — P1a done (net1415), P5 started (net1418); open: single creation path for the host *with* simulation (P1b, deferred until P6), spawn point owned by level/session (P2), actor section without story binder (P3), start kit/PDA issued by the session server (P4), `g_actor`/`Actor()` only as "local player of this process" (30 and 97 files, P5), player state saved separately from the world save (P6). (`world_layers_plan.md`, `roadmap.md` net1402 note)
- [ ] World layers steps 2–5 — weather ownership continues (net1427–net1429 done), step 3 "simulation does not wait for the player" (hold of world binders until an actor appears, net208), step 4 remainder (tasks/relations/PDA marks into the profile, world snapshot without players), step 5 cleanup. (`world_layers_plan.md`)
- [ ] Add mp-map levels to the world with a tool (`tools/world`, W1–W3 of the 18 Nov evening decision): record of the level and a game-graph vertex in `all.spawn`, then `jump_to_level` to an mp map from a normal game. Not started in code beyond net1423. (`roadmap.md` net1402 section)
- [ ] RL1 verification — written in net1074, "not built, not checked in game"; check list is in the net1074 entry (server + second `-sdk` process with `start client(127.0.0.1)`; log `sdk right: granted (loopback, no sdkpsw)`; `sv_listplayers` shows `sdk: yes`).
- [ ] Step 10 "players on one map" — eight open points after the first walk (stalker animations beyond movement-derived, PDA registries of the second player, disconnect handling, host-disconnect behaviour, player model choice per player); several were closed by 17.x, the rest is not re-verified. (`roadmap.md` step 10)
- [ ] Step 1b rest — death of actor #0 on a client (no game over/respawn path via `m_bALifeControl`), items created by scripts with parent #0 arrive non-local, script effects on the actor executed in the server UI. Respawn without simulation was solved in net1420; with simulation it remains open.

## Planned
### Next
- [ ] **RL2** — a client connects to a foreign server: `start client(<address>)` without starting its own world, puppet client plus entry by save/snapshot (`step3-network-plan.md` §3f).
- [ ] **RL3** — privileged console commands and SDK tools of a player with the right go to the server as intents with the `sdk` right checked in `intent_guard`; a client without the right gets a refusal.
- [ ] **A4 / step 8 pose-frame codec** — quantised key frame (position, heading, health, discrete states: weapon, smart-cover pose, throw, reload, scripted animation) in **one packet per tick**; target less than 100 bytes per NPC per tick on average, measured by replaying a recording **before** the transport work. Preceded by A3 (blend-space locomotion on the client) so locomotion is not encoded. Status in code: the old `net_update` plus `u8 seq` is still the only pose carrier (net1073 audit: ✘).
- [ ] 17.6 `db.actor` retirement by module (metric: the 1163 occurrences in 116 files at 23 Sept) and moving all players' actors into A-Life (partly delivered through player-first).
### Later
- [ ] **RL4** — two SDK players in one session see each other's edits (snapshot plus edit journal, conflicts by object id).
- [ ] **RL5** — forbid `start server(...)` for a client outside single player; server rules for client "advantages" (`fov`, grass).
- [ ] Generation-checked handles instead of bare ids (needed for the codec; only a typed `u16` exists now) and the wider object id (step 5b).
- [ ] Step 3d `xrAiHost` as a separate process (step 9): the name is historical, it is the *world owner* the game connects to; needs the server/client halves of `object_factory_register.cpp` split, LuaJIT with a restricted binding surface, process-crash tolerance (3e: stale intents dropped by sequence number; NPCs idle if the host dies).
- [ ] Interest management per player (4c) — mainly so a client does not know what it cannot see; bandwidth on one level is not the limit (22-39 creatures online, ~31 KB/s raw at 30 Hz).
- [ ] Authoritative weather and time over the reliable channel (4b, `EnvDescriptorData`) — partly done via world layers.
- [ ] Physics "scenario" (N0–N7, `physics_plan.md` §2.14, net898): server pre-computes destruction/knockdowns in a Jolt sandbox on a worker and sends inputs, T0, duration, sparse key poses and the result; client plays with catch-up; fallback to the pose stream. Do after RL1–RL3 and after the frame format (A4).
- [ ] Big world: cells of the merged map, render from the camera, world cell streaming; the network side (interest by cells, same zone for ai-level of detail and resource warm-up) depends on the world-cell work (`status-2026-11-01.md`: "RL2+ after RL1; big world — cells and render from camera"). No network-specific design exists yet.
### Ideas / not taken into work
- [ ] From "co-op" to "multiplayer" — each player goes to his own ending: respawn by time, per-player phasing of story objects, or a mix (decision pending; do nothing in 17 that assumes a single shared ending).
- [ ] Per-player Lua state on xrJobs workers (17.7) — only if a measurement shows the player-script part is noticeable.
- [ ] Reflection layer for codec/serialisation (step 11) and ECS (step 12) — after the network defines the data layout.
- [ ] Mariner-style host panel for rights (idea in `step3-network-plan.md` §3f).

## Known issues and debts
- Pose codec missing: pose key frame is still the old 26-byte `net_update`; no delta coding, no quantisation, no per-player interest (net1073).
- No `xrAiHost` and no crash tolerance of a peer (3d/3e); the server is one process.
- RL1 (net1074) was never built or tested in game; `MSYS_HELLO` format changed there, server and client must be built together.
- Remaining `IsGameTypeSingle()` (218 uses at the 24 Sept census) and `OnServer()` (137) answer "mode" instead of "role" in code outside `mp/`; `mp/` itself is gated by `tools/ci/gates.py`.
- `db.actor` is still used in 1163 places of the story scripts (measured 23 Sept); world scripts treat the first player as "the" actor. Story state is shared (co-op, not multiplayer).
- Not verified after the first co-op walk: server shutdown with a live client (client should return to the main menu), host-side cleanup of a disconnected second player, choice of visual per player.
- Linux/CMake of the network library was not converted at the time of `/listen` (note of 9 Sept); `portcl=` is accepted and ignored; `OnCL_QueryHost` (LAN browser) has no transport.
- `q_remote` of GNS stats stayed at -1.000 in the first loopback test (cause unknown).
- Scripted death of actor #0 on a client and script-created items owned by the host (step 1b remainder).
- Level without AI grid and NPCs on former network maps: NPCs and AI-grid on mp maps belong to the AI section, not to world-layers (`world_layers_plan.md`).
- Uncommitted work at net1402: net1396–net1401 (default_srv, hang diagnostics, shadow cache, `diffSec` guard, stands); check `git status` before assuming state.

## How to run and verify
- Host with co-op: `xrEngine.exe -cop -start server(all/single/alife/listen) client(localhost)`; headless: `xrEngine.exe -cop -headless -nosound -i -start server(all/single/alife/listen) client(localhost)`; console server: `xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)` (`-console_stdio`, net1172).
- Second player: `xrEngine.exe -cop -nosplash -fsltx fsgame_client.ltx -start client(127.0.0.1)` with its own `_appdata_client`. Server option `sdkpsw=` sets the SDK password; `-sdk` clients request the right.
- Server console: `sv_listplayers`, `sv_kick_id`, `sv_sdk_grant|sv_sdk_revoke <id|last>`, `net_sv_clearstats`, `net_sv_update_rate`; client: `cl_rights`; SDK: `sdk_players`, `sdk_goto <id>`, `sdk_follow <id|0>`. Full list with the "Access" column: `console_commands.md`.
- Diagnostics: `-mp_diag <channel>` (channels include `stalkers`; lines look like `~ diag.<channel>:`); `ai_trace 1` plus `tools/state/diff_intents.py` to compare intent sequences; hang watchdog in `mp/diag`.
- Unit tests: `stand_tests.bat cpp` (all of `xrTests`), or `xrTests.exe -tc="protocol*"`, `-tc="pda*"` and similar doctest filters (the `mp/` test files have no named suites; `-ts=` works for suites such as `ai_solver`); gates: `python tools/ci/gates.py` (no `IsPuppetClient`, `IsGameTypeSingle`, `VERIFY(` in `mp/`).
- Smoke run required after protocol/server changes: server plus two clients (rule of 17R: every stage builds, tests pass, smoke run unchanged). Checks used on 18 Nov: Zaton (new game, save, transition), co-op, mp map without simulation.

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`step3-network-plan.md`](../step3-network-plan.md) | Network step 3: GNS, snapshot size estimate, 3a–3f, roles RL0–RL5, audit table of 29 Oct, risks, physics scenario | active (status table dated 29 Oct; later items net1415+ are in roadmap) |
| [`refactor_mp.md`](../refactor_mp.md) | Refactoring 17R: target structure of `mp/`, what to remove/merge, compile-time checks, stages I1–R7 | reference (R0–R6 done; text predates later `mp/` files such as vehicle, world_sound) |
| [`roadmap.md`](../roadmap.md) | Work log; sections 4a, 5, 5a–5c, 7, 8, 8a, 9, 10, 11, 12, 14, 17, 17a; entries net1073/net1074 (audit, RL1), net1402 (18 Nov decisions: player-first, world layers) | active (log); numbered sections are historical decisions |
| [`world_layers_plan.md`](../world_layers_plan.md) | Layers level -> world -> simulation -> player, steps 1–5, two independent saves | active |
| [`world_plan.md`](../world_plan.md) | World model without renderer (weather, wind, light at a point): identical on server and clients | active (other area doc) |
| [`physics_plan.md`](../physics_plan.md) | §2.14 server-side precomputed "scenario" (N0–N7) | planned, not started |
| [`console_commands.md`](../console_commands.md) | All console commands with the "Access" column (client / SDK) | active reference |
| [`launch_params.md`](../launch_params.md) | Launch keys: `-headless`, `-start server(...)`, `-console_stdio`, `-sdk` | active reference |
| [`traces/README.md`](../traces/README.md) | Traces and analyses that corrected the plan of steps 4/5 (intent traces) | reference |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | All-time summary; network is in "Where we stand" and "Next" | reference (snapshot) |
| [`architecture-runtime.svg`](../architecture-runtime.svg) | Server / transport / client runtime map | reference (drawn by `tools/deps/render_runtime.py`, content as of mid-Oct) |
| [`status-2026-09-23.md`](../status-2026-09-23.md), [`status-2026-10-01.md`](../status-2026-10-01.md), [`status-2026-10-08.md`](../status-2026-10-08.md), [`status-2026-10-16.md`](../status-2026-10-16.md) | Earlier snapshots | superseded by `status-2026-11-01.md` |

## Checkpoint notes for AI agents
- **Net numbers are global.** Every step gets the next `netNNNN`, logged in `doc/roadmap.md`; code comments keep only the short tag `netNNN` (mechanism in code, history in roadmap). Back up edited files as `.bak_netNNNN` as the project does.
- **Adding a player message** follows `src/Game/xrGame/mp/README.md`: event in `xrMessages.h`, payload struct with `serialize()`/`operator==`, `PlayerMsg` + `msg_traits`, handler in `IntentHandlers` or `ViewHandlers` (a missing one does not compile), round-trip test in `test_protocol.cpp`. The server whitelist and log names are generated from the registry; do not edit them by hand.
- **Ask role, not mode.** In `mp/` never call `IsPuppetClient()`, `IsGameTypeSingle()` or `VERIFY(`; use `mp/core` roles/tokens and `XR_EXPECT`. Gates run in CI (`tools/ci/gates.py`).
- **Stage names:** R0–R7 = refactoring 17R, RL0–RL5 = rights/roles, N0–N7 = physics scenario, P1–P6 = player-first (18 Nov), W1–W3 = adding levels to the world. Do not mix them.
- **Server decides, client plays.** Do not start `bind_stalker`/`db.actor` on a puppet client; scripts run on the server and the client's action is an intent. Do not return NPC ownership to a client even for poor networks.
- **Format changes need matched builds.** `MSYS_HELLO` (net1074) and packet layouts change both sides; rebuild server and client together. Use the rule "measure before transport" for any codec work.
- **Verify the right file.** An edit that compiles but changes nothing is a repeated trap (stale copy of `xrServer.cpp` in Sept; the add_online path in step 4a); confirm the branch actually taken (counter or log) before claiming a result.
- After finishing a step update this document (Done / In progress), `doc/en/TODO.md` and the roadmap entry.
