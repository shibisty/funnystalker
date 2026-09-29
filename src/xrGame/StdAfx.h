#pragma once
// XXX: Identify what parts of xrGame requires only "core", ui, ai, and finally script.
// Split up source (PCH-wise) accordingly.
// This will likely for a long time be WIP.

#include "Common/Common.hpp"

#include "xrEngine/stdafx.h" // XXX: This seems bad. PCH's are for internal (building) use.
// DPlay/dplay8.h отсюда ушёл вместе с транспортом (шаг 7): флаги DPNSEND_*
// теперь определяет xrNetServer/NET_Messages.h, и второе определение из
// заголовка DirectPlay давало C4005 на всю игру.
// xrEngine src file count is ~1100.
// Comments following individual includes refers to number of times they are included in xrEngine as a whole.
//#include <assert.h> // ~440 - but it has no include guard! Perhaps that's intentional?
#include <math.h>
#include <queue> // ~360
#include "xrServerEntities/smart_cast.h" // a lot
#include "xrScriptEngine/script_space_forward.hpp" // ~765 // XXX: See to it this goes to pch_script
#include "Common/LevelStructure.hpp" // ~730
#include "xrCommon/misc_math_types.h" // ~770
#include "xrEngine/ISheduled.h" // ~740
#include "xrCDB/ISpatial.h" // ~700
#include "xrCore/xrPool.h" // ~700
#include "xrEngine/ICollidable.h" // ~700
#include "xrEngine/IObjectPhysicsCollision.h" // ~700
#include "xrEngine/IRenderable.h" // ~700
#include "xrEngine/xr_object.h" // ~700
#include "xrEngine/PS_instance.h" // ~650
#include "xrPhysics/IPhysicsShellHolder.h" // ~640
#include "level/Level.h" // ~550
#include "Common/GUID.hpp" // ~530
#include "Common/object_broker.h" // ~500
#include "Common/object_cloner.h" // ~500
#include "Common/object_comparer.h" // ~500
#include "Common/object_destroyer.h" // ~500
#include "Common/object_loader.h" // ~500
#include "Common/object_saver.h" // ~500
#include "Include/xrRender/animation_blend.h" // ~500
#include "Include/xrRender/animation_motion.h" // ~500
#include "Include/xrRender/Kinematics.h" // ~360
#include "Include/xrRender/KinematicsAnimated.h" // ~500
#include "Include/xrRender/RenderVisual.h" // ~370
#include "Include/xrRender/UIRender.h" // ~450
#include "Include/xrRender/UIShader.h" // ~490
#include "xrCore/_plane2.h" // ~450
#include "xrAICore/AISpaceBase.hpp" // ~650
#include "xrAICore/Navigation/game_graph.h" // ~600
#include "xrPhysics/xrPhysics.h" // ~400
#include "xrServerEntities/xrServer_Objects.h" // ~500
#include "xrServerEntities/xrServer_Objects_ALife.h" // ~500
#include "xrServerEntities/xrServer_Objects_ALife_Items.h" // ~500
#include "objects/base/Entity.h" // ~490
// net181: раньше приходили транзитом через game_cl_mp.h/Spectator.h (удалены с режимами MP)
#include "game/game_cl_base.h"
#include "actor/Actor_Flags.h"
#include "xrEngine/Feel_Touch.h"
#include "ai/components/damage_manager.h" // ~490
#include "objects/base/EntityCondition.h" // ~490
#include "xrUICore/ui_defs.h" // ~450
#include "objects/base/entity_alive.h" // ~430
#include "xrCore/XML/XMLDocument.hpp" // ~400
#include "xrEngine/Feel_Sound.h" // ~400
#include "xrAICore/Navigation/graph_edge.h" // ~380
#include "xrAICore/Navigation/graph_abstract.h" // ~380
#include "loki/EmptyType.h" // ~380
#include "loki/NullType.h" // only ~50, so small it's OK.
#include "xrPhysics/PhysicsShell.h" // ~350
#include "xrServerEntities/ShapeData.h" // ~330
#include "xrServerEntities/specific_character.h" // ~330
#include "xrServerEntities/shared_data.h" // ~330
#include "xrServerEntities/xml_str_id_loader.h" // ~330
#include "xrServerEntities/character_info.h" // ~320
#include "xrServerEntities/ai_sounds.h" // ~320
#include "inventory/attachment_owner.h" // ~320
#include "ai/movement/step_manager.h" // ~370
#include "inventory/physic_item.h" // ~330
#include "items/pda/pda_space.h" // ~330
#include "gameplay/dialogs/PhraseDialogManager.h" // ~300
#include "script/entities/script_entity.h" // ~290
#include "xrEngine/Feel_Vision.h" // ~270
#include "ai/monsters/common/CustomMonster.h" // ~265
#include "xrUICore/ui_base.h" // ~260
#include "xrPhysics/MathUtils.h" // ~260
#include "items/weapons/WeaponAmmo.h" // ~250
#include "xrEngine/GameFont.h" // ~250
#include "ai/movement/detail_path_manager.h" // ~120 + 120 for its inlines
#include "xrPhysics/MovementBoxDynamicActivate.h" // ~240
#include "xrPhysics/PHItemList.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Windows/UIWindow.h" // ~225
#include "xrUICore/UIMessages.h" // ~225  one single enum
#include "xrScriptEngine/Functor.hpp" // ~225 // XXX: See to it this goes to pch_script
#include "actor/fire_disp_controller.h" // ~220
#include "actor/Actor.h" // ~220
#include "xrEngine/CameraDefs.h" // ~210
#include "xrEngine/CameraManager.h" // ~190
#include "xrCore/PostProcess/PPInfo.hpp" // ~190
#include "xrScriptEngine/script_engine.hpp" // only ~200, VERY heavy! // XXX: See to it this goes to pch_script
#include "xrCore/_fbox2.h" // ~155
#include "xrCore/_vector3d_ext.h"
#include "xrCore/buffer_vector.h"
#include "xrCore/Crypto/xr_dsa_signer.h" // ~70, very heavy to compile
#include "xrCore/Crypto/xr_dsa_verifyer.h" // ~70, very heavy to compile
#include "xrServerEntities/restriction_space.h" // only ~110, so small it's worth it
#include "xrAICore/Components/condition_state.h" // only ~100, but it includes more
//#include "xrCore/dump_string.h" // ~260
//#include "xrCore/Math/Random32.hpp" // ~220
//#include "xrEngine/LightAnimLibrary.h" // ~200
#include "xrUICore/Cursor/UICursor.h"
#include "ui/UIDialogHolder.h" // ~135, somewhat heavy to compile
#include "xrUICore/Static/UIStaticItem.h" // ~190, and quite heavy to compile
#include "xrGame/ui/Restrictions.h"
#include "xrUICore/InteractiveBackground/UI_IB_Static.h" // ~60, very heavy to compile
#include "xrUICore/Buttons/UI3tButton.h" // ~60, very heavy to compile
#include "xrGame/ui/UIActorMenu.h"
#include "xrUICore/Buttons/UIButton.h" // ~80, very heavy to compile
#include "xrGame/ui/UICellItem.h"
#include "xrUICore/EditBox/UICustomEdit.h"
#include "xrGame/ui/UIDialogWnd.h" // ~100
#include "xrGame/ui/UIDragDropListEx.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrUICore/Hint/UIHint.h"
#include "xrGame/ui/UIInventoryUtilities.h"
#include "xrUICore/Static/UILanimController.h" // ~190
#include "xrUICore/Lines/UILine.h" // ~190
#include "xrUICore/Lines/UILines.h" // ~190
#include "xrUICore/ListBox/UIListBox.h"
#include "xrUICore/Options/UIOptionsItem.h" // ~60, somewhat heavy to compile
//#include "xrUICore/Options/UIOptionsManager.h" // ~60, somewhat heavy to compile
#include "xrUICore/ProgressBar/UIProgressBar.h" // ~23, very heavy to compile
#include "xrUICore/ScrollView/UIScrollView.h" // ~70, quite heavy to compile
#include "xrUICore/Static/UIStatic.h" // ~190
#include "xrUICore/Lines/UISubLine.h" // ~190
#include "xrUICore/Callbacks/UIWndCallback.h" // 135, somewhat heavy to compile
#include "xrGame/ui/UIXmlInit.h" // ~105, somewhat heavy to compile
#include "ai/cover/smart_cover.h" // ~30, VERY heavy to compile
#include "ai/hierarchy/team_hierarchy_holder.h" // ~35, but quite heavy to compile
#include "items/weapons/ballistics/Tracer.h" // ~60, somewhat heavy to compile
//#include "xrCore/_fbox2.h" // ~155
#include "utils/xr_time.h" // only ~125, includes "alife_space.h" !
#include "xrServerEntities/alife_movement_manager_holder.h" // only ~120, small and self-contained
#include "xrServerEntities/xrServer_Objects_ALife_Monsters.h" // only ~120, very heavy to compile
#include "xrServerEntities/clsid_game.h" // only ~20, only macros
//#include "xrServerEntities/xrServer_Objects_ALife_Monsters.h" // ~120
#include "xrPhysics/PHUpdateObject.h" // ~95 - includes PHItemList.h
//#include "xrPhysics/PHItemList.h" // ~110 - template class, so better include in pch
#include "items/weapons/Weapon.h" // ~125, VERY heavy to compile
#include "xrEngine/StringTable/StringTable.h" // ~100, somewhat heavy to compile
#include "items/weapons/WeaponMagazined.h" // ~70, VERY heavy to compile
#include "ai/memory/visual_memory_manager.h" // only ~40, quite heavy to compile
#include "xrNetServer/NET_Messages.h" // only ~60, defines the DPNSEND_* flags
#include "xrPhysics/DamageSource.h" // only ~65, very small
#include "xrPhysics/debug_output.h" // only ~60, quite heavy to compile
#include "xrServerEntities/alife_monster_brain.h" // only ~30, very heavy to compile
#include "xrServerEntities/object_factory.h" // only ~15, very heavy to compile
#include "xrServerEntities/xrServer_Objects_ALife_All.h" // only ~25, very heavy to compile
#include "xrServerEntities/xrServer_script_macroses.h" // only ~13, very heavy to compile
#include "xrEngine/CameraBase.h" // only ~40, pretty heavy to compile
#include "xrEngine/Effector.h" // ~80, very heavy to compile
#include "effects/CameraEffector.h" // ~75, very heavy to compile
#include "alife/alife_simulator.h" // ~80
#include "alife/alife_update_manager.h"
#include "physics/character/animation_utils.h"
#include "items/artefacts/Artefact.h" // ~50
#include "physics/character/character_hit_animations.h"
#include "physics/character/character_shell_control.h" // ~65
#include "physics/character/CharacterPhysicsSupport.h" // ~65
#include "ai/memory/danger_object.h"
#include "inventory/Inventory.h" // ~120
#include "ui/MainMenu.h"
#include "gameplay/map/map_location.h"
#include "gameplay/map/map_location_defs.h"
#include "ai/agent_manager/member_order.h"
#include "ai/memory/memory_manager.h"
#include "items/weapons/Missile.h"
#include "ai/movement/movement_manager_space.h"
#include "ai/memory/object_manager.h"
#include "debug/PHDebug.h"
#include "objects/physics/PHDestroyable.h"
#include "objects/physics/PHDestroyableNotificate.h"
#include "objects/physics/PHSkeleton.h"
#include "ai/decision/property_evaluator.h"
#include "ai/decision/property_evaluator_const.h"
#include "utils/quadtree.h"
#include "utils/Random.hpp" // ~150
#include "xrScriptEngine/script_callback_ex.h" // ~120, VERY heavy to compile
#include "ai/hierarchy/seniority_hierarchy_holder.h"
#include "ai/components/setup_manager.h"
#include "ai/sight/sight_action.h"
#include "ai/sight/sight_manager.h"
#include "ai/cover/smart_cover.h"
#include "ai/stalker/smart_cover_animation_planner.h"
#include "ai/sound/sound_player.h"
#include "zones/space_restrictor.h"
#include "ai/hierarchy/squad_hierarchy_holder.h"
#include "ai/stalker/stalker_animation_manager.h"
#include "ai/stalker/stalker_animation_pair.h"
#include "ai/stalker/stalker_animation_script.h"
#include "ai/stalker/stalker_planner.h"
#include "ai/stalker/static_obstacles_avoider.h" // ~60, VERY heavy to compile
#include "ai/stalker/stalker_movement_manager_obstacles.h" // ~60, INCREDIBLY heavy to compile
#include "ai/stalker/stalker_movement_manager_smart_cover.h" // ~60, INCREDIBLY heavy to compile
#include "ai/stalker/stalker_base_action.h" // ~30, INCREDIBLY heavy to compile
#include "ai/stalker/stalker_decision_space.h" // ~60, only enum's
#include "ai/monsters/steering/steering_behaviour.h" // ~30, measurable compile time
#include "xrEngine/xr_level_controller.h"
#include "ui/game/UIGameCustom.h" // ~85, quite heavy to compile
#include "ui/game/UIGameSP.h"
#include "items/explosives/wallmark_manager.h" // ~60, measurable compile time
#include "items/weapons/WeaponCustomPistol.h" // ~30, INCREDIBLY heavy to compile
#include "ai/decision/wrapper_abstract.h"
#include "xrGame/ai/monsters/ai_monster_utils.h" // ~130, quite heavy to compile
#include "xrGame/ai/monsters/control_animation.h"
#include "xrGame/ai/monsters/control_animation_base.h"
#include "xrGame/ai/monsters/control_com_defs.h"
#include "xrGame/ai/monsters/control_combase.h" // ~130
#include "xrGame/ai/monsters/control_direction.h" // ~130
#include "xrGame/ai/monsters/control_jump.h" // ~130
#include "xrGame/ai/monsters/control_manager.h" // ~130
#include "xrGame/ai/monsters/control_manager_custom.h" // ~130
#include "xrGame/ai/monsters/control_melee_jump.h" // ~130
#include "xrGame/ai/monsters/control_movement.h" // ~130
#include "xrGame/ai/monsters/control_path_builder.h" // ~130
#include "xrGame/ai/monsters/monster_corpse_manager.h" // ~130
#include "xrGame/ai/stalker/ai_stalker.h"
#include "Include/xrRender/WallMarkArray.h" // ~80
#include "xrEngine/profiler.h" // START_PROFILE zones (release-enabled, see FrameProfile.h)
//#include "xrAICore/Navigation/ai_object_location.h" // ~95, very heavy to compile
#include "xrAICore/Navigation/graph_engine.h" // ~80, VERY heavy to compile
#include "xrAICore/Navigation/PatrolPath/patrol_path.h" // ~80, VERY heavy to compile
#ifdef DEBUG
#include "Include/xrRender/DebugRender.h"
#endif
