# UI

> **Status:** HTML/CSS/JS interface works for all main game screens; the project's CURRENT focus is the UI split (screen blueprints UI0–UI2c done, UI2d/UI1/UI3 next) · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20)
> Languages: **English** · [Русский](../ru/ui.md) · [Українська](../ua/ui.md)

## Summary
The player interface is rendered by `xrUI`: RmlUi 6.3 (HTML/CSS-like RML and RCSS, data bindings) with QuickJS-ng 0.17.0 for scripts and FreeType for fonts (PT Sans and PT Mono, OFL). Documents, styles and scripts live in `gamedata/ui` (repository copy: `res/gamedata/ui`), so a modder needs no C++ and no Visual Studio. Drawing goes through the `IRmlRender` contract; the only implementation is the Diligent one (`dg_rml.cpp`) in the DG renderer; the server has a null render and does not start RmlUi or JS at all.

Game data reaches documents as named "view models" (JSON snapshots of data the client already receives from the server through `mp/protocol` and object replication); documents never change the world, they only send "intents" (the same server events or `mp/server` intents as the old menus; `intent_guard` validates them). All main screens are done this way: main menu and settings, load/save, message boxes, loading screen, HUD, PDA (tasks, journal, character, statistics, map), talk, inventory, trade and loot, upgrade and repair, sleep and keypad (Lua windows through a bridge). The old widget tree (`CUIWindow` and descendants, 160 XML files, bitmap fonts) still exists and still serves as the source of data for three screens.

Since net1436 (2026-11-19) the user decided to remove the old screens and old widgets and to build the new interface on a new blueprint family, the screen blueprint. Steps UI0 to UI2c (net1436–net1443) are done; this is the current focus of the whole project.

## Code map
| Path | What |
|---|---|
| `src/Engine/UI/xrUI/html/html_ui.h/.cpp` | the presenter: open/close documents, `OpenScreen`/`CloseScreen`/`IsScreenOpen`/`ReloadScreens`/`LogScreens`, screen access check |
| `src/Engine/UI/xrUI/html/js_bind.h/.cpp` | QuickJS <-> RmlUi binding: DOM subset, `ui.model`, `ui.game.model`, `ui.game.act`, timers, modules, 0.25 s interrupt guard, document-owned timers and subscriptions |
| `src/Engine/UI/xrUI/html/engine_link.cpp` | link to the engine (`IUserInterface`), console commands `ui_*`, model `keybinds` |
| `src/Engine/UI/xrUI/screen/screen_blueprint.h` | screen blueprints: parsing of ltx with prototype inheritance, registry, rights (models and intents), check against the registered ones |
| `src/Engine/UI/xrUI/` (other directories: `Buttons`, `Windows`, `ListBox`, `XML`, `FontManager`, `Cursor`, ...) | OLD widget mechanisms (63 units, about 18 000 lines); scheduled for removal (UI6) |
| `src/Game/xrGame/ui/rml_game.cpp/.h` | game-side view models (15 here) and intent handlers; still contains hard-coded behaviour that moves into blueprints |
| `src/Game/xrGame/ui/` (everything else) | OLD game screens (114 units, about 40 000 lines); scheduled for removal (UI3) |
| `src/Engine/xrEngine/api/render/RmlRender.h` | `IRmlRender` contract (meshes, textures by engine name and own RGBA, scissor, transform) |
| `src/Engine/Render/xrRender/dg/dg_rml.cpp` | Diligent implementation of `IRmlRender` (the same way as the ImGui backend `dg_imgui.cpp`) |
| `res/gamedata/ui/` | documents (`hud`, `loading`, `dialogs`, `inventory`, `pda`, `talk`, `trade`, `upgrade`, `menu`, `sleep`, `numpad`, `test`), fonts, scripts; `screens.ltx` — 14 screen blueprints |
| `Externals/rmlui-proj`, `Externals/quickjs-proj`, `Externals/freetype-proj` | own library projects over the submodules `Externals/RmlUi`, `Externals/quickjs-ng`, `Externals/freetype` |
| `src/Tests/xrTests/test_ui_rml.cpp`, `test_ui_screen.cpp` | tests (suite `ui_screen`: 5 cases, 86 checks) |
| `stand_ui.bat`, `tools/bench/ui_screens.bench`, `tools/bench/ui_check.py` | the UI stand (net1439) |
| `tools/ui_proto/` (`proto.cpp`, `u3/`) | cloud prototype and stand for documents on fake models |
| `tools/deps/ui_census.py` -> `doc/ui_census.md` | census of old and new UI units (UI0) |

## Done
- **Prototype and measurements (U0, net746, 2026-10-09)** — RmlUi + QuickJS prototype: frame of 50 elements costs 0.03 ms, 500 elements 0.4–0.6 ms (long lists need a virtual list); JS event 2.3 microseconds.
- **Module in the build (U1, net747)** — three own library projects, module `xrUI` (DLL), fonts PT Sans/PT Mono (OFL), `-noui_rml` switches the new UI off; the server does not start it.
- **Drawing and input (U2, net965)** — `IRmlRender`, Diligent backend, context `main` with `dp-ratio` = height / 1080 (replaces `*_16.xml` pairs), input order: console -> RmlUi -> old UI -> game; console `ui_test`, `ui_open`, `ui_close`, `ui_reload`, `ui_debugger`. Only DG draws the new UI; in R4/GL `IRmlRender::Available()` is false (decision of 2026-09-30).
- **QuickJS binding (U3, net966, net968)** — ES modules from `gamedata/ui`, DOM subset (about 50 element properties, weak references: a dead element gives `TypeError`, not a crash), `ui.model` with deep Proxy, timers, Promise jobs per frame, 0.25 s per-call guard, `ui_reload` for hot reload, own cursor and keyboard (net968).
- **View models and intents (U4 part 1, net969)** — decision: view models are not sent as a separate server channel; they are JSON snapshots of the client's replicated data, built on the client; actions are the same server events as the old menus. `ui.game.model(name)` polls 10 times per second and after each action, only changed JSON goes to JS.
- **Screens one by one (U5, net971–net983)** — main menu and settings (net971, net994 all-render-variables tab), message boxes (net973), HUD (net975), PDA tasks/journal/character (net977), talk (net978), inventory (net979), trade and loot (net980), save/load (net981), upgrade and repair (net982), loading screen, PDA statistics, boosters (net983). Thread rule: data the game mutates and anything that calls Lua is snapshotted in the game frame (`rml_game::game_frame`); JS actions touching windows or the world are deferred to that frame.
- **Special elements (U6, net984–net988)** — PDA map (net984–987), crosshair, target caption, minimap, noise, artifacts (net988), bridge for Lua windows `rml_bridge.script` with `lua.call`, sleep and keypad (net988). Decision: map, minimap and crosshair are markup and JS; a C++ RmlUi element is needed only for the 3D preview.
- **One interface module (U7.0, U7.1, U7.2a, net989–net991)** — `xrUI` merged into `xrUICore/html/` (net990; the tree later has it again as `src/Engine/UI/xrUI`), the engine calls it through `IUserInterface`; mirror of old HUD labels and pictures (net989); transitions to the old menu and old PDA removed (net991).
- **Settings polish (net1001, net1004, net1028)** — remembers section, search, expanded groups, scroll; key repeat; world keeps rendering under the menu; mouse wheel no longer changes sliders.
- **Decision of 2026-11-19 (net1436, UI0)** — old screens and old widgets will be removed; screen becomes a blueprint; census `tools/deps/ui_census.py` -> `doc/ui_census.md`: NEW 4 units (5 707 lines), WIDGET 63 units (18 071 lines), SCREEN 114 units (40 161 lines); 14 RmlUi documents, 4 JS scripts, 160 old XML files.
- **Screen blueprints, descriptions and registry (UI2a, net1437)** — `screen_blueprint.h`, `res/gamedata/ui/screens.ltx` (14 screens), test `test_ui_screen.cpp` (MSVC: 5 cases, 86 checks first run). Decisions: no mirror of old windows is built; Lua mod windows come when mods exist.
- **Presenter reads blueprints (UI2b, net1438–net1442)** — screens open by name (`OpenScreen("inventory")`) instead of document paths; the 11 hard-coded document names left `rml_game.cpp`; console `ui_screens`; UI stand `stand_ui.bat` (net1439, PASS 16 of 16 at net1442). Fixed on the way: crash in `CGameFont::get_actions_text_length` on log byte 27 (net1440), xrFrame started with `-noui_rml` (net1441), timers and model subscriptions of closed documents kept firing — `element is dead` errors (net1442, `js_bind.cpp`: owner document per timer/subscription).
- **Screen rights (UI2c, net1443)** — a document reads only the models and sends only the intents listed in its own screen blueprint (`set_game_access`, checks in `__gameGet` and `__gameAct`); refusal is a `TypeError` in JS plus `! [ui] screen ... has no right to ...` in the log; `ui_screens` cross-checks descriptions against what the game registered. Stand: PASS 17 of 17; 16 models, 9 intent namespaces, 0 remarks. Code that is not from a document, and documents without a blueprint, are not checked.

## In progress
- [ ] UI split plan: UI0, UI2a, UI2b, UI2c closed. The next executable step is UI2d (RmlUi backend for GL) and UI1 part 2 (table "old screen -> fate" for 114 units); see Planned / Next. (`ui_split_plan.md`)
- [ ] Deployment note from net1438: `res/gamedata/ui/screens.ltx` must be copied into the game's `gamedata\ui` (`stand_ui.bat` copies it; without it the log has `! [ui] no screen blueprints`).
- [ ] Verification state: net1438, net1442 and net1443 code changes were not built by the author before the stand run; the stand run at net1443 (PASS 17 of 17) is the last verified state.

## Planned
### Next
Exact order from `ui_split_plan.md` after UI2c (closed at net1443):
- [ ] **UI2d — RmlUi backend for GL** — `IRmlRender` for the GL renderer (decision of 2026-11-19: the interface is needed on GL); required before UI4; gate: 14 screens visible on GL. Note: the earlier decision (2026-09-30, U2) said only DG draws the new UI and R4/GL are not developed, so confirm the scope with the owner before starting.
- [ ] **UI1 part 2 — border and census of the live code** — take `rml_game.cpp` apart into "view model / intent / hard-coded screen description"; for each of the 114 old screen units: does it show anything now, does it feed a document with data, who opens it. Result: table "screen -> fate". Add a guard modelled on `game_layers.py`: new code must not include headers of old windows (guard with a baseline). Part 1 (how the new presenter works now, table of 14 screens) is written in `ui_split_plan.md` section 8.
- [ ] **UI2 (rest) — family `screen` finished** — gate: a new empty screen is added without C++; remaining parts: move names and opening conditions out of `rml_game.cpp` (only models and intents stay there).
- [ ] **UI3 — move the remaining screens**, simplest first: death screen and "press a key" -> logos and credits -> hint videos -> rating and faction war in PDA -> game log and chat -> selection wheel, car panel -> network menu. Each gets a model (if none), a document, a blueprint; the old screen goes to `_to_delete`. Acceptance per screen: open, press everything, close; second player in co-op has own state; log is clean; no "both old and new" for the same screen.
### Later
- [ ] **UI4 — remove old drawing** — `IUIRender`, `IUIShader`, `dxUIRender`, `dxUIShader`, null-render stubs, `CUIStaticItem`, `Draw()`, `CUICursor`. Condition: UI3 closed and the question on Lua windows resolved. Gate: project builds without `Include/xrRender/UIRender.h`.
- [ ] **UI5 — engine text without bitmap fonts** — console as an RmlUi document; statistics and demo recording as ImGui or RmlUi; then `IFontRender`, `CGameFont`, `.dds` + `.ini` fonts (former U7.4).
- [ ] **UI6 — remove old windows and XML** — `Engine/UI/xrUI` without `html` and `screen`; `configs/ui/*.xml`; export of old classes to Lua.
- [ ] **UI7 — SDK screen editor** — SDK reads the screen and model registry, shows a screen with fake data, edits the description; gate: a new screen built in the SDK opens in the game without restart.
- [ ] 3D preview as a custom RmlUi C++ element (U6.4) and the global map in PDA — left from U6.
- [ ] Virtual list for long lists (trade, PDA logs) — noted at U0 for U5.
### Ideas / not taken into work
- [ ] Lua mod windows (`CUIScriptWnd`) — postponed until such mods exist (decision 2026-11-19); old export to Lua leaves with the old windows (UI6).
- [ ] Light framework such as Preact over the DOM subset — only after the subset is stable (U0 notes).
- [ ] npm modules via `esbuild` into an ES module under `gamedata/ui` — one command for modders; QuickJS does not resolve `node_modules`.
- [ ] Embedding a browser (CEF, Ultralight) — explicitly not planned; automatic XML-to-RML translation — not planned; Lua in the new UI — not planned, JS only.

## Known issues and debts
- `! [ui] no UI context yet` at the start of level loading: the loading screen is requested before the renderer creates the RmlUi context, so `loading_draw` returns false and the first loading frames are drawn by the old screen. Will go with the old loading screen (UI3); the context must exist before the first loading frame (net1443, `ui_split_plan.md` section 9).
- Three screens (`message_box`, `talk`, `trade`) still take data from live old windows (`CUIMessageBox`, `CUITalkDialogWnd`, `CUIActorMenu`); their models must be detached from the windows before the windows are deleted (UI3).
- 11 document names are hard-coded in `rml_game.cpp` as of net1437; the UI2b step replaced them with screen names, but the models and opening conditions are still in C++ (UI1/UI2).
- Where the view models live: in `rml_game.cpp` (game domain); by rule 2 of the plan they are mechanisms and candidates for `xrGameplay` (open question 1 in `ui_split_plan.md`, decided after UI1).
- Screen rights are a client-side border and documentation; whether the server must also know which screen is open (a UI session, U4 part 2) is open question 2, to be decided together with step 17.
- Server-side UI session (U4 part 1 deliberately did not build it): needed only for shared state like a lock on a corpse or box ("occupied" for the second player); not found in code (`PlayerSession`/`ui_session` search is empty). Section 17a of `roadmap.md` (2026-09-23) describes the N-player model: player session = client <-> actor <-> registries <-> UI state, with a reliable intent channel client -> server and a presentation channel server -> client; status of its implementation is not verified here.
- Still shown only by the old UI (census net989): tutorials and videos (`CUISequencer`: game over, "press a key", logos, credits, outro, 13 hint videos), PDA rating/achievements/faction war, game log and chat, network menu, selection wheel, car panel, console and statistics (`CGameFont`).
- Screens that need Lua data cannot call Lua from the render thread; the snapshot-in-game-frame rule applies (U5).
- The stand does not see: correctness of appearance (only screenshots), screens with live data (talk, trade need a partner), keyboard and mouse input.
- Not verified after net1443: whether the UI stand and `xrTests -ts=ui_screen` are green after later non-UI steps (net1444+ do not exist yet).

## How to run and verify
- UI stand: `stand_ui.bat [engine keys]` — runs `xrFrame --hud` with `tools/bench/ui_screens.bench`, then `tools/bench/ui_check.py` reads the log; exit 0 = pass, 1 = failures, 2 = stand did not run. Variables: `STAND_GAME`, `STAND_CFG` (Mixed), `STAND_LEVEL` (zaton), `STAND_RENDER` (`-rng`; DG: `-rdg`), `STAND_MODE` (`-cop`), `STAND_NOCOPY=1` to skip copying `res\gamedata\ui` to the game. Output includes screenshots `ui_<screen>.png`.
- Tests: `xrTests.exe -ts=ui_screen` (5 cases, 86 checks), `test_ui_rml.cpp` (RmlUi prototype, needs the PT Sans font from `res`); whole binary: `stand_tests.bat cpp`.
- Cloud stand for documents on fake models: `tools/ui_proto/u3` (`run_all.sh`).
- Console: `ui_screens` (list and cross-check), `ui_screen <name>`, `ui_screen_close <name>`, `ui_open <path>`, `ui_close`, `ui_reload` (reloads documents, JS context and screen descriptions), `ui_debugger`, `ui_test`.
- Launch key `-noui_rml` disables the new interface entirely.
- Healthy log: `* [ui] RmlUi 6.3, QuickJS-ng 0.17.0: N font face(s), N ms`; errors look like `! [ui]`, `! [js]`.

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`ui_split_plan.md`](../ui_split_plan.md) | UI0–UI7: split into implementers and implementations, blueprints, rules, open questions, section 8 (how the presenter works), section 9 (stand) | active (current focus) |
| [`ui_census.md`](../ui_census.md) | generated census of NEW / WIDGET / SCREEN units by directory | active (regenerate with `tools/deps/ui_census.py`) |
| [`ui_plan.md`](../ui_plan.md) | track U (U0–U7): RmlUi + QuickJS, per-step results U0–U6, thread rule, old census net989 | reference; U7 superseded by `ui_split_plan.md` (note at the end of the file) |
| [`modding_ui.md`](../modding_ui.md) | modder reference: RML/RCSS, JS, models, game data, menus, HUD, inventory, PDA, talk, loading, upgrade, saves | active (does not yet cover screen blueprints; last section "what is not there yet" is stale) |
| [`roadmap.md`](../roadmap.md) sections 17, 17a | UI as a projection of simulation; N players; sessions, intents | reference (section 17 predates the RmlUi UI; the data channels it describes are what the models read) |
| [`game_plan.md`](../game_plan.md) | xrGame split into implementers and blueprints (G2, G10); sibling of the UI split | active |
| [`architecture-layers.svg`](../architecture-layers.svg) and `modules.md` | layer map | reference |

## Checkpoint notes for AI agents
- **This is the current focus.** Before touching anything, read `doc/ui_split_plan.md` sections 3–5 and 8–9; the last log entries are `net1436` to `net1443` at the very end of `doc/roadmap.md` (in the short "- netNNNN" list format).
- **Rule 1 of the split:** implementer C++ must not contain names of documents, screens or keys; they come from `gamedata/ui/screens.ltx`. Rules 6–7: an old screen is deleted entirely when its blueprint is accepted; an old widget when no screen references it. No "both old and new" for one screen.
- **A new screen** = a block in `res/gamedata/ui/screens.ltx` (document, models, intents, layer, input, open_on) + RML/RCSS/JS; it must also be added to `tools/bench/ui_screens.bench`, otherwise the stand fails. Copy `screens.ltx` and documents to the game's `gamedata\ui`.
- **Thread rule:** models in the UI frame only return ready strings; Lua and window-touching data are snapshotted in `rml_game::game_frame`.
- Libraries are included before engine headers in `xrUI` (engine macros `NONE`, `TRUE`, `CONST` break RmlUi). RmlUi runs head scripts before `<body>` is parsed, so models are created in `<head>` scripts and the DOM is touched on `load`. Scripts in `<body>` are not run.
- Only DG draws the new interface today; do not assume R4/GL show it until UI2d is done.
- Numbers (net) are global; log every step as an entry in `doc/roadmap.md`. After finishing a step update this file (Done / In progress), the status line in `ui_split_plan.md` (table in section 5) and `doc/en/TODO.md`.
- Do not edit old Russian docs unless the user asks; `ui_split_plan.md` has `.bak_net14xx` copies next to it, which are backups, not sources.
