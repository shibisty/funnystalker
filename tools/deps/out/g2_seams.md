# G2: швы по доменным целям - пустые включения и используемые символы

Целей 97, швов 298, из них пустых (символы цели не используются) 1.

| Доменный заголовок | Включений | Пустых | Что реально используют механизмы |
|---|---|---|---|
| `actor/Actor.h` | 46 | 0 | `CActor`×32, `VERIFY`×31, `Actor`×21, `Actor()`×20, `Load`×18, `inherited`×14, `reinit`×13, `load`×13 |
| `ai/stalker/ai_stalker.h` | 30 | 0 | `CAI_Stalker`×22, `inherited`×10, `movement`×10, `reload`×8, `Load`×7, `reinit`×6, `MonsterSpace`×6, `load`×5 |
| `items/weapons/Weapon.h` | 14 | 0 | `CWeapon`×12, `inherited`×4, `GetSuitableAmmoTotal`×3, `GetAmmoMagSize`×3, `GetAmmoElapsed`×3, `Action`×3, `Hit`×2, `reinit`×2 |
| `game/game_cl_base.h` | 13 | 0 | `OnRender`×4, `u_EventGen`×3, `inherited`×2, `u_EventSend`×2, `OnChatMessage`×2, `OnConnected`×2, `GetPlayerByGameID`×1, `OnGameMessage`×1 |
| `level/GamePersistent.h` | 9 | 1 | `GamePersistent`×8, `inherited`×1, `OnEvent`×1, `SetEffectorDOF`×1, `RestoreEffectorDOF`×1, `GetHudTuner`×1, `Start`×1 |
| `ai/stalker/cover_evaluators.h` | 7 | 0 | `inherited`×5, `object`×5, `accessible`×3, `setup`×3, `smart_cover`×3, `CCoverEvaluatorCloseToEnemy`×2, `evaluate_smart_cover`×2, `evaluate_cover`×2 |
| `ui/game/UIGameCustom.h` | 7 | 0 | `CurrentGameUI`×6, `AddCustomStatic`×2, `Load`×2, `Update`×2, `Render`×2, `StaticDrawableWrapper`×1, `wnd`×1, `OnInventoryAction`×1 |
| `game/game_sv_single.h` | 7 | 0 | `VERIFY`×6, `alife`×3, `game_sv_Single`×2, `OnPlayerConnect`×1, `hand_alife_actor`×1, `level_name`×1, `Create`×1, `type_name`×1 |
| `ai/stalker/stalker_movement_manager_smart_cover.h` | 6 | 0 | `remove_links`×4, `update`×4, `inherited`×2, `reinit`×2, `on_frame`×2, `stalker_movement_manager_smart_cover`×1, `in_smart_cover`×1 |
| `items/weapons/WeaponMagazined.h` | 6 | 0 | `CWeaponMagazined`×5, `inherited`×4, `StopedAfterQueueFired`×2, `Load`×2, `Action`×1, `SetQueueSize`×1 |
| `items/weapons/Missile.h` | 5 | 0 | `CMissile`×4, `inherited`×2, `destroy_time`×1, `eThrowEnd`×1, `eThrow`×1, `OnMotionMark`×1, `OnHiddenItem`×1, `OnH_B_Independent`×1 |
| `ai/stalker/ai_stalker_impl.h` | 5 | 0 | `VERIFY`×5, `agent_manager`×3 |
| `items/explosives/Explosive.h` | 4 | 0 | `CExplosive`×3, `CurrentParentID`×1 |
| `items/weapons/Grenade.h` | 4 | 0 | `CGrenade`×4, `cast_game_object`×2, `DiscardState`×1, `cast_hud_item`×1, `Useful`×1, `Action`×1, `DeactivateItem`×1, `cast_IDamageSource`×1 |
| `xrGame.h` | 4 | 0 | `xrGameSdkHeld`×1, `xrGameSdkFrame`×1, `xrGameSelectionRender`×1, `xrGameSdkNetLightsReset`×1, `xrGameSdkApplyRemoteEdit`×1, `xrGameSdkApplyRemoteLight`×1 |
| `ai/stalker/stalker_animation_manager.h` | 4 | 0 | `object`×4, `update`×3, `_condition_type`×2, `reinit`×2, `reload`×2, `torso`×1, `_value_type`×1, `strapped`×1 |
| `zones/space_restrictor.h` | 4 | 0 | `CSpaceRestrictor`×3, `restrictor_type`×2, `OnRender`×2, `inside`×1, `net_Spawn`×1, `inherited`×1 |
| `items/outfit/CustomOutfit.h` | 4 | 0 | `CCustomOutfit`×4, `Load`×3, `OnMoveToSlot`×1, `get_artefact_count`×1, `OnMoveToRuck`×1, `net_Spawn`×1, `HitThroughArmor`×1 |
| `ui/MainMenu.h` | 4 | 0 | `MainMenu`×3, `OnSessionTerminate`×2, `OnFrame`×2, `ErrNoError`×2, `OnRender`×1, `IsActive`×1, `GetErrorDialogType`×1, `ErrInvalidPassword`×1 |
| `objects/physics/PhysicObject.h` | 3 | 0 | `CPhysicObject`×2, `get_door_vectors`×1, `PH_A_CrPr`×1, `inherited`×1, `PH_I_CrPr`×1, `PH_B_CrPr`×1, `shedule_Update`×1, `UsedAI_Locations`×1 |
| `actor/actor_memory.h` | 3 | 0 | `inherited`×2, `camera`×1 |
| `zones/CustomZone.h` | 3 | 0 | `CCustomZone`×3, `load`×2, `Load`×2, `shedule_Update`×1, `net_Destroy`×1, `save`×1, `inherited`×1, `net_Spawn`×1 |
| `entities/xrServer_Objects_ALife_Monsters.h` | 3 | 0 | `inherited`×3, `VERIFY`×3, `register_member`×2, `g_Alive`×2, `base`×1, `update`×1, `CSE_ALifeMonsterAbstract`×1, `commander_id`×1 |
| `gameplay/relations/monster_community.h` | 3 | 0 | `set`×3, `inherited`×3, `MONSTER_COMMUNITY`×3, `team`×2 |
| `actor/actor_defs.h` | 3 | 0 | `ACTOR_DEFS`×3, `EMoveCommand`×2, `mcCrouch`×1, `mcAnyMove`×1 |
| `ui/UIInventoryUtilities.h` | 3 | 0 | `InventoryUtilities`×3, `GetTimeAsString`×2, `FreeRoom_inBelt`×1, `GetGameTimeAsString`×1, `etpTimeToSecondsAndDay`×1, `etpTimeToMinutes`×1, `GetDateAsString`×1, `EDatePrecision`×1 |
| `ui/hud/HUDManager.h` | 3 | 0 | `HUD`×2, `collide`×1, `GetCurrentRayQuery`×1, `RenderUI`×1, `OnEvent`×1, `OnFrame`×1, `CHUDManager`×1, `OnConnected`×1 |
| `mp/protocol/messages.h` | 3 | 0 | `name`×3, `find`×3, `client`×3, `server`×2, `upgrade`×2, `MsgInfo`×2, `event`×1, `receive`×1 |
| `ai/stalker/ai_stalker_space.h` | 2 | 0 | `MAX_HEAD_TURN_ANGLE`×1, `StalkerSpace`×1, `eStalkerSoundScript`×1 |
| `ai/stalker/stalker_voice_warmup.h` | 2 | 0 | `stalker_voice_warmup`×2, `finished`×1, `enqueue`×1, `on_level_create`×1, `on_level_destroy`×1 |
| `mp/client/world_sound.h` | 2 | 0 | `update`×2, `reset`×1, `on_event`×1 |
| `mp/server/world_sound.h` | 2 | 0 | `stop`×2, `set_position`×2, `set_frequency`×1, `set_volume`×1 |
| `gameplay/tasks/GameTaskDefs.h` | 2 | 0 | `CGameTaskRegistry`×1, `ETaskState`×1, `TASK_OBJECTIVE_ID`×1 |
| `gameplay/relations/relation_registry.h` | 2 | 0 | `RELATION_REGISTRY`×2, `ClearRelations`×1, `FightRegister`×1, `ATTACK`×1, `KILL`×1, `Action`×1 |
| `zones/team_base_zone.h` | 2 | 0 | `OnRender`×2, `CTeamBaseZone`×2, `inherited`×1, `feel_touch_contact`×1 |
| `zones/ZoneCampfire.h` | 2 | 0 | `CZoneCampfire`×2, `gpu_emit`×1, `turn_on_script`×1, `is_on`×1, `turn_off_script`×1 |
| `ui/UIActorMenu.h` | 2 | 0 | `inherited`×1, `mmDeadBodySearch`×1, `OnItemDrop`×1, `inventory`×1, `SetCurrentItem`×1, `Update`×1, `GetPartner`×1, `RefreshCurrentItemCell`×1 |
| `trade/trade.h` | 2 | 0 | `CanTrade`×1, `GetPartner`×1, `Set`×1, `CTrade`×1, `UpdateTrade`×1 |
| `items/pda/PDA.h` | 2 | 0 | `CPda`×2, `net_Destroy`×1, `save`×1, `net_Spawn`×1, `GetOriginalOwnerID`×1, `load`×1, `Load`×1, `ActiveContactsNum`×1 |
| `trade/trade_parameters.h` | 2 | 0 | `CTradeParameters`×2, `enabled`×2, `action_sell`×1, `process`×1, `clear`×1, `clean`×1 |
| `items/weapons/Bolt.h` | 2 | 0 | `CBolt`×1, `UsedAI_Locations`×1, `OnH_A_Chield`×1 |
| `gameplay/InfoPortion.h` | 2 | 0 | `VERIFY`×2, `RunScriptActions`×1, `info_data`×1, `CInfoPortion`×1, `DisableInfos`×1, `Load`×1 |
| `items/weapons/WeaponMagazinedWGrenade.h` | 2 | 0 | `CWeaponMagazinedWGrenade`×2, `Detach`×1, `install_upgrade_impl`×1, `PerformSwitchGL`×1, `load`×1, `PlayAnimIdle`×1, `GetCurrentHudOffsetIdx`×1 |
| `gameplay/map/map_manager.h` | 2 | 0 | `ResetStorage`×1, `CMapManager`×1, `Destroy`×1, `Update`×1, `Locations`×1 |
| `actor/player_db_actor.h` | 2 | 0 | `player_db_actor`×2, `server_update`×1, `hold_world_binder_update`×1, `world_actor_id`×1, `g_player_binder_updates`×1 |
| `ui/UIGameTutorial.h` | 2 | 0 | `CUISequencer`×2, `Update`×2, `OnFrame`×2, `R_ASSERT`×2, `OnRender`×1, `inherited`×1, `IsActive`×1, `Destroy`×1 |
| `ai/stalker/stalker_animation_data_storage.h` | 2 | 0 | `clear`×2, `object`×2, `stalker_animation_data_storage`×2 |
| `entities/xrServer_Objects_Alife_Smartcovers.h` | 1 | 0 | `shape`×1, `description`×1, `CSE_SmartCover`×1 |
| `entities/smart_cast.h` | 1 | 0 | `smart_cast`×1 |
| `actor/actor_input_handler.h` | 1 | 0 | `release`×1, `reinit`×1, `mouse_scale_factor`×1, `CActorInputHandler`×1, `authorized`×1, `install`×1 |
| `ai/monsters/controller/controller.h` | 1 | 0 | `CController`×1 |
| `ai/ai_monsters_misc.h` | 1 | 0 | `dwfChooseAction`×1 |
| `ai/monsters/dog/dog.h` | 1 | 0 | `CAI_Dog`×1 |
| `entities/xrServer_Objects_ALife.h` | 1 | 0 | `CSE_ALifeObject`×1, `inherited`×1, `flCanSave`×1, `load`×1, `enabled`×1 |
| `ai/monsters/snork/snork.h` | 1 | 0 | `inherited`×1, `reinit`×1, `UpdateCL`×1, `Load`×1 |
| `ai/monsters/burer/burer.h` | 1 | 0 | `shedule_Update`×1, `reinit`×1, `net_Destroy`×1, `inherited`×1, `Die`×1, `reload`×1, `net_Relcase`×1, `UpdateCL`×1 |
| `items/devices/Torch.h` | 1 | 0 | `can_use_dynamic_lights`×1, `CTorch`×1, `inherited`×1, `net_Spawn`×1, `Load`×1, `Switch`×1 |
| `items/pda/PdaMsg.h` | 1 | 0 | `TALK_CONTACT_VECTOR`×1 |
| `gameplay/encyclopedia/encyclopedia_article_defs.h` | 1 | 0 | `ARTICLE_VECTOR`×1 |
| `gameplay/relations/relation_registry_defs.h` | 1 | 0 | `RELATION_DATA`×1 |
| `gameplay/news/game_news.h` | 1 | 0 | `GAME_NEWS_VECTOR`×1 |
| `gameplay/map/map_location_defs.h` | 1 | 0 | `CMapLocationRegistry`×1 |
| `gameplay/statistics/actor_statistic_defs.h` | 1 | 0 | `CActorStatisticRegistry`×1 |
| `game/game_base.h` | 1 | 0 | `clear`×1 |
| `items/weapons/CameraRecoil.h` | 1 | 0 | `CameraRecoil`×1 |
| `mp/protocol/world_fire.h` | 1 | 0 | `clear`×1, `ignite`×1, `Campfire`×1, `WorldFire`×1, `burnt`×1, `FireCell`×1, `burning`×1, `FireObject`×1 |
| `mp/core/session.h` | 1 | 0 | `is_remote_player`×1, `send_to_owner`×1 |
| `mp/protocol/item_effect.h` | 1 | 0 | `ItemEffect`×1 |
| `gameplay/dialogs/AI_PhraseDialogManager.h` | 1 | 0 | `SetDefaultStartDialog`×1, `SetStartDialog`×1, `GetStartDialog`×1, `CAI_PhraseDialogManager`×1 |
| `gameplay/dialogs/PhraseDialog.h` | 1 | 0 | `data`×1, `VERIFY`×1, `Load`×1, `Init`×1 |
| `trade/purchase_list.h` | 1 | 0 | `deficit`×1, `CPurchaseList`×1, `process`×1 |
| `ui/game/UIGameSP.h` | 1 | 0 | `CUIGameSP`×1, `StartTalk`×1, `StartDialog`×1 |
| `ui/UITalkWnd.h` | 1 | 0 | `StopTalk`×1, `Update`×1, `Stop`×1 |
| `items/outfit/ActorBackpack.h` | 1 | 0 | `CBackpack`×1, `Load`×1 |
| `items/weapons/firedeps.h` | 1 | 0 | `firedeps`×1 |
| `items/weapons/WeaponAmmo.h` | 1 | 0 | `CCartridge`×1, `Load`×1 |
| `mp/core/role.h` | 1 | 0 | `as_server`×1, `server`×1, `ServerAuthority`×1, `client`×1, `as_client`×1, `ClientView`×1 |
| `mp/client/upgrade.h` | 1 | 0 | `begin`×1, `reset`×1, `find`×1 |
| `items/weapons/ShootingObject.h` | 1 | 0 | `Reset`×1 |
| `gameplay/tasks/GametaskManager.h` | 1 | 0 | `ResetStorage`×1, `CGameTaskManager`×1, `UpdateTasks`×1 |
| `objects/physics/ClimableObject.h` | 1 | 0 | `OnRender`×1, `CClimableObject`×1, `inherited`×1 |
| `vehicles/car/Car.h` | 1 | 0 | `Destroy`×1, `inherited`×1, `Update`×1, `OnEvent`×1 |
| `mp/server/pda.h` | 1 | 0 | `update`×1 |
| `items/devices/CustomDetector.h` | 1 | 0 | `clear`×1, `inherited`×1, `R_ASSERT`×1, `load`×1, `destroy`×1, `feel_touch_contact`×1, `CZoneList`×1, `TypesMapIt`×1 |
| `ui/UIMap.h` | 1 | 0 | `CUICustomMap`×1, `Draw`×1, `GetCurrentZoom`×1, `Fvector2`×1, `ConvertLocalToReal`×1, `ConvertRealToLocal`×1 |
| `ui/UIDialogWnd.h` | 1 | 0 | `HideDialog`×1, `Show`×1 |
| `ui/UIPdaWnd.h` | 1 | 0 | `Reset`×1, `Update`×1 |
| `items/artefacts/Artefact.h` | 1 | 0 | `CArtefact`×1, `MoveTo`×1 |
| `gameplay/map/map_location.h` | 1 | 0 | `destroy`×1, `CRelationMapLocation`×1 |
| `items/outfit/ActorHelmet.h` | 1 | 0 | `CHelmet`×1, `Load`×1, `HitThroughArmor`×1 |
| `objects/HangingLamp.h` | 1 | 0 | `shedule_Update`×1, `UsedAI_Locations`×1, `Center`×1, `net_Destroy`×1, `save`×1, `net_SaveRelevant`×1, `net_Save`×1, `net_Spawn`×1 |
| `items/weapons/CustomRocket.h` | 1 | 0 | `activate_physic_shell`×1, `net_Destroy`×1, `UpdateParticles`×1, `CCustomRocket`×1, `inherited`×1, `net_Spawn`×1, `deactivate_physics_shell`×1, `owner`×1 |
| `ai/monsters/poltergeist/poltergeist.h` | 1 | 0 | `CPoltergeist`×1, `Load`×1 |
| `items/weapons/WeaponShotgun.h` | 1 | 0 | `CWeaponShotgun`×1 |
| `mp/core/player_context.h` | 1 | 0 | `player_context`×1 |
| `game/game_sv_base.h` | 1 | 0 | `level_name`×1, `Update`×1, `game_sv_GameState`×1 |
| `ui/multiplayer/player_name_modifyer.h` | 1 | 0 | `modify_player_name`×1 |

## Пустые включения (кандидаты на снятие)

- `ai/memory/visual_memory_manager.cpp` -> `level/GamePersistent.h`
