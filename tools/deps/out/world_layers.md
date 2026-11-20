# Слои игры: что есть в коде

Собрано `tools/deps/world_layers.py`. Принцип и порядок работ - `doc/world_layers_plan.md`.

## Объём слоёв

| Слой | Файлов | Блоки |
|---|---|---|
| Игрок | 349 | интерфейс (ui) 222, сессии и намерения (mp) 60, тело и ввод (actor) 36, камеры и эффекторы 19, худ оружия (items/hud) 10, учётная запись 2 |
| Симуляция | 1592 | НПС и монстры (ai) 896, A-Life 119, серверные сущности 109, предметы 105, физика объектов 82, объекты мира 81, инвентарь 52, сервер объектов 41, эффекты 39, транспорт 27, пространство ИИ 21, зоны и триггеры 20 |
| Мир | 53 | состояние режима (база) 18, погода и небо 15, мир на клиенте 6, перечень уровней (граф игры) 6, состояние мира (world) 5, часы мира 3 |
| Уровень | 136 | ИИ-сетка уровня 67, уровень игры (CLevel) 35, уровень движка 31, материалы и звук уровня 3 |
| Режим игры: сюжет | 69 | сюжет: задания, диалоги, новости 48, торговля 17, правила режима 4 |
| Каркас | 385 | каркас 385 |

## Склейки: нижний слой включает заголовки верхнего

| Откуда -> куда | Включений | Файлов | Кто тянет больше всех | Что тянут чаще всего |
|---|---|---|---|---|
| Симуляция -> Игрок | 185 | 114 | `generic_monster.cpp` 5; `controller_psy_hit.cpp` 4; `WeaponMagazined.cpp` 4; `CustomDetector.cpp` 4 | `Actor.h` 53; `CameraBase.h` 12; `player_hud.h` 12; `CameraManager.h` 11 |
| Игрок -> Режим игры: сюжет | 104 | 41 | `actor_communication.cpp` 8; `pda.cpp` 7; `rml_game.cpp` 6; `UITaskWnd.cpp` 5 | `GametaskManager.h` 12; `map_manager.h` 12; `map_location.h` 11; `GameTask.h` 9 |
| Уровень -> Симуляция | 98 | 25 | `Level.cpp` 19; `Level_network.cpp` 11; `level_script.cpp` 10; `Level_input.cpp` 9 | `xrServer.h` 11; `ai_space.h` 10; `xrMessages.h` 5; `player.h` 5 |
| Уровень -> Игрок | 50 | 16 | `level_script.cpp` 14; `Level.cpp` 9; `Level_input.cpp` 5; `IGame_Level.cpp` 4 | `XR_IOConsole.h` 6; `UIGameCustom.h` 5; `GameFont.h` 4; `xr_input.h` 3 |
| Мир -> Симуляция | 38 | 11 | `GamePersistent.cpp` 15; `level_game.cpp` 9; `game_base.h` 3; `game_sv_base.cpp` 3 | `game_base_space.h` 3; `ai_space.h` 3; `xrServer_Objects_ALife_Monsters.h` 2; `xrServer_Object_Base.h` 2 |
| Уровень -> Мир | 37 | 25 | `Level.cpp` 4; `level_script.cpp` 3; `renderer_switch_holder.cpp` 3; `Level_network_spawn.cpp` 3 | `IGame_Persistent.h` 12; `level_game.h` 5; `game_cl_base.h` 4; `game_graph_space.h` 4 |
| Симуляция -> Режим игры: сюжет | 36 | 21 | `alife_registry_container_composition.h` 6; `InventoryOwner_trade.cpp` 5; `character_info.h` 3; `generic_monster.cpp` 2 | `monster_community.h` 4; `relation_registry.h` 4; `game_cl_single.h` 4; `character_community.h` 3 |
| Мир -> Игрок | 34 | 7 | `level_game.cpp` 15; `GamePersistent.cpp` 12; `IGame_Persistent.cpp` 3; `GamePersistent.h` 1 | `UIGameCustom.h` 3; `XR_IOConsole.h` 3; `HUDManager.h` 2; `MainMenu.h` 2 |
| Уровень -> Режим игры: сюжет | 6 | 1 | `level_script.cpp` 6 | `game_cl_single.h` 1; `game_sv_single.h` 1; `map_manager.h` 1; `map_location.h` 1 |
| Мир -> Режим игры: сюжет | 5 | 2 | `level_game.cpp` 4; `GamePersistent.cpp` 1 | `map_manager.h` 1; `map_location.h` 1; `GametaskManager.h` 1; `trade_parameters.h` 1 |

## Обращения по имени

### актёр (g_actor / Actor())

| Слой | Обращений | Файлов | Положено | Где больше всего |
|---|---|---|---|---|
| Игрок | 68 | 19 | да | `UIActorInfo.cpp` 13; `Actor_Network.cpp` 8; `UITalkWnd.cpp` 7; `UICharacterInfo.cpp` 5 |
| Симуляция | 128 | 20 | нет | `generic_monster.cpp` 41; `controller_psy_hit.cpp` 31; `bloodsucker_alien.cpp` 9; `poltergeist_telekinesis.cpp` 9 |
| Мир | 21 | 1 | нет | `GamePersistent.cpp` 21 |
| Уровень | 18 | 1 | нет | `level_script.cpp` 18 |
| Режим игры: сюжет | 21 | 7 | да | `map_location.cpp` 6; `GameTask.cpp` 5; `PhraseScript.cpp` 4; `map_manager.cpp` 2 |
| Каркас | 43 | 4 | - | `xrGame.cpp` 21; `console_commands.cpp` 14; `script_game_object_inventory_owner.cpp` 7; `binder_player.cpp` 1 |

### симулятор (alife() / get_alife())

| Слой | Обращений | Файлов | Положено | Где больше всего |
|---|---|---|---|---|
| Игрок | 17 | 9 | нет | `rml_game.cpp` 3; `player_db_actor.cpp` 3; `player_profile.cpp` 3; `UICharacterInfo.cpp` 2 |
| Симуляция | 275 | 46 | да | `ef_primary.cpp` 56; `alife_dynamic_object.cpp` 33; `alife_online_offline_group.cpp` 21; `alife_group_abstract.cpp` 20 |
| Уровень | 14 | 4 | нет | `level_script.cpp` 10; `Level_load.cpp` 2; `Level_network_messages.cpp` 1; `autosave_manager.cpp` 1 |
| Режим игры: сюжет | 103 | 6 | да | `game_sv_single.cpp` 73; `game_cl_single.cpp` 19; `map_location.cpp` 5; `GameTask.cpp` 2 |
| Каркас | 41 | 6 | - | `console_commands.cpp` 20; `LevelGraphDebugRender.cpp` 8; `xrGame.cpp` 6; `script_game_object_inventory_owner.cpp` 4 |

