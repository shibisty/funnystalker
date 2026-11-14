////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker.cpp
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "Core/xrCore/frame_census.h" // net224
#include "stalker_talk.h" // net1250 (G1b.18)
#include "level/spawn_census.h" // net229
#include "level/level_game.h" // net1218: SDK (правка на ходу), отладочная метка - домен уровня
#include "ai_stalker.h"
#include "Core/xrCore/Threading/TaskManager.hpp" // deferred voice loading
#include "Core/xrCore/Threading/ScopeLock.hpp"
#include "ai/ai_monsters_misc.h"
#include "inventory/weapon_api.h" // net1209: IWeapon/IThrowable вместо классов предметов
#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "script/actions/script_entity_action.h"
#include "Game/xrAICore/Navigation/game_level_cross_table.h"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "inventory/Inventory.h"
#include "items/hud/HudItem.h"
#include "physics/character/PHMovementControl.h"
#include "Game/xrGame/entities/xrServer_Objects_ALife_Monsters.h"
#include "cover_evaluators.h"
#include "server/xrServer.h"
#include "Engine/xrEngine/xr_level_controller.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
#include "Core/xrCore/common/xr_set.h"
#include "Game/xrGame/entities/character_info.h"
#include "objects/base/player.h" // net1211: игрок без CActor
#include "stalker_animation_manager.h"
#include "stalker_planner.h"
#include "script/game_object/script_game_object.h"
#include "ai/movement/detail_path_manager.h"
#include "ai/agent_manager/agent_manager.h"
#include "ai/hierarchy/seniority_hierarchy_holder.h" // net122
#include "ai/hierarchy/team_hierarchy_holder.h"      // net122
#include "ai/hierarchy/squad_hierarchy_holder.h"     // net122
#include "ai/hierarchy/group_hierarchy_holder.h"     // net122
#include "ai/agent_manager/agent_corpse_manager.h"
#include "ai/object_handler/object_handler_planner.h"
#include "ai/object_handler/object_handler_space.h"
#include "ai/memory/memory_manager.h"
#include "debug/ai/ai_trace.h"
#include "ai/sight/sight_manager.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Game/xrAICore/Navigation/ai_object_location_impl.h"
#include "stalker_movement_manager_smart_cover.h"
#include "objects/base/EntityCondition.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "ai_stalker_impl.h"
#include "ai/sound/sound_player.h"
#include "ai/sound/sound_collection_storage.h"
#include "stalker_sound_data.h"
#include "stalker_sound_data_visitor.h"
#include "ai_stalker_space.h"
#include "ai/mt_config.h"
#include "effects/EffectorShot.h"
#include "ai/memory/visual_memory_manager.h"
#include "ai/memory/sound_memory_manager.h"
#include "ai/memory/hit_memory_manager.h"
#include "ai/memory/enemy_manager.h"
#include "Engine/xrEngine/profiler.h"
#include "items/outfit/BoneProtections.h"
#include "stalker_animation_names.h"
#include "stalker_decision_space.h"
#include "ai/agent_manager/agent_member_manager.h"
#include "ai/movement/location_manager.h"
#include "smart_cover_animation_selector.h"
#include "smart_cover_animation_planner.h"
#include "smart_cover_planner_target_selector.h"

#ifdef DEBUG
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "level/Level.h"
#endif // DEBUG

#include "stalker_voice_warmup.h" // net168, net194
#include "mp/diag/diag.h" // net194

using namespace StalkerSpace;

extern XRGAMEPLAY_DATA int g_AI_inactive_time;

// Шаг 8a. Клиентская сторона сталкера как марионетка.
//
// 0 - как есть: Think() и биндер схем работают у всех локальных сталкеров.
// 1 - каждый сталкер на клиенте ведёт себя как Remote(): Think() не зовётся,
//     биндер схем (motivator_binder:update, переключение секций xr_logic)
//     приостановлен. Считать за него некому - первое состояние шага, нужно
//     ровно для того, чтобы перепись показала ноль Think() при живом уровне.
// 2 - то же на клиенте, но за сталкера считает сторона симуляции через шов
//     stalker_sim::tick -> CAI_Stalker::simulate(). В одном процессе это тот
//     же объект и тот же DT; проверяется, что мозг целиком вынимается из
//     клиентского тика без потерь (сталкеры ходят и воюют как при 0).
//
// Биндер выключается отдельно от Think(), потому что зовётся он не из ветки
// else, а из CGameObject::shedule_Update, то есть у Remote() он работал и
// раньше. Две стороны, переключающие секции наперегонки, - ровно то, чего
// перепись должна не допустить.
XRGAMEPLAY_DATA u32 g_ai_stalker_remote = 0;

namespace
{
// Перепись сторон. Признак приёмки 8a - "Think() на клиенте не вызывается ни
// разу за сессию" - это число, а не наблюдение. Счётчики накопительные за
// процесс; печатаются (канал -mp_diag stalkers) раз в 3000 тиков сталкеров
// прямо из shedule_Update и на net_Stop: SDK останавливает движок мимо
// net_Stop (в логе нет ни "- Disconnect", ни "- Destroying level").
u32 s_think_calls = 0;
u32 s_puppet_ticks = 0;
u32 s_binder_suspended_ticks = 0;
u32 s_simulate_calls = 0;
// net116: восприятие и групповой мозг - сколько раз отработали и сколько раз
// пропущены у марионетки.
u32 s_sense_calls = 0;
u32 s_sense_skipped = 0;
u32 s_ticks = 0; // все тики shedule_Update, только для шага печати
// Сторона проигрывания у второго игрока: сколько пакетов позы пришло с хоста
// (net_Import) и сколько тиков марионетка считала себя движущейся. Ноль в
// первом при живых сталкерах - обновления не доходят; ноль во втором при
// ненулевом первом - позиции не меняются, и ноги не при чём.
u32 s_puppet_imports = 0;
u32 s_puppet_moving_ticks = 0;
// Качество кадров позы, как они приходят в net_Import: путь по кадрам
// (net_path), кадры с той же позицией, что и предыдущий (dup_pos - хост
// прислал свежую метку со старым положением), скачки больше метра (jump_pos),
// кадры с не более новой меткой (stale - net_Import их выбрасывает) и сумма
// интервалов между метками соседних кадров (для среднего шага).
float s_puppet_net_path = 0.f;
u32 s_puppet_dup_pos = 0;
u32 s_puppet_jump_pos = 0;
u32 s_puppet_stale = 0;
u32 s_puppet_sample_dt = 0;
// Возраст кадра в момент прихода по часам клиента, мс, со знаком: сумма
// (timeServer() - метка кадра) по свежим кадрам. Среднее около нуля -
// часы клиента идут вровень с метками хоста; растущее от окна к окну - часы
// клиента отстают, и курсор проигрывания (timeServer - 100) уходит назад:
// модель едет замедленно, а при подтяжке часов прыгает вперёд.
s64 s_puppet_import_age = 0;
// Сторона хоста: сколько кадров позы ушло в net_Export и в скольких из них
// Position() не сдвинулась с прошлого кадра в NET.
u32 s_export_total = 0;
u32 s_export_dup_pos = 0;
} // namespace

extern u32 g_puppet_interp;
extern u32 g_puppet_extrap;
extern u32 g_puppet_gap;
extern u32 g_puppet_extrap_age;
extern u32 g_puppet_frames;
extern float g_puppet_vis_path;
extern float g_puppet_drift;
extern u32 g_puppet_anim_ctrl_frames;
extern u32 g_puppet_dead_frames;
extern u32 g_cl_update_packets;
extern XRGAMEPLAY_DATA u32 g_actor_imports;
extern XRGAMEPLAY_DATA u32 g_actor_interp_frames;
extern XRGAMEPLAY_DATA u32 g_actor_snap_frames;

namespace stalker_sim
{
void tick(CAI_Stalker& stalker, u32 DT);
}

void CAI_Stalker::report_side_census(pcstr when)
{
    if (!mp::diag::enabled(mp::diag::Channel::stalkers)) // net194: -mp_diag stalkers
        return;
    mp::diag::log(mp::diag::Channel::stalkers, "side [%s]: t=%u think=%u simulate=%u puppet_ticks=%u binder_suspended_ticks=%u "
        "ai_stalker_remote=%u imports=%u moving_ticks=%u update_packets=%u interp=%u extrap=%u gap=%u "
        "extrap_age_avg=%u actor_imports=%u actor_interp=%u actor_snap=%u sense=%u sense_skipped=%u",
        when, Device.dwTimeGlobal, s_think_calls, s_simulate_calls, s_puppet_ticks, s_binder_suspended_ticks,
        g_ai_stalker_remote, s_puppet_imports, s_puppet_moving_ticks, g_cl_update_packets, g_puppet_interp,
        g_puppet_extrap, g_puppet_gap, g_puppet_extrap ? g_puppet_extrap_age / g_puppet_extrap : 0, g_actor_imports,
        g_actor_interp_frames, g_actor_snap_frames, s_sense_calls, s_sense_skipped);
    const u32 fresh_imports = s_puppet_imports - s_puppet_stale;
    mp::diag::log(mp::diag::Channel::stalkers, "puppet [%s]: frame=%u tserver=%u frames=%u vis_path=%.1f net_path=%.1f drift=%.1f "
        "dup_pos=%u jump_pos=%u stale=%u sample_dt_avg=%u import_age_sum=%lld anim_ctrl=%u dead=%u export=%u "
        "export_dup=%u",
        when, Device.dwFrame, Level().timeServer(), g_puppet_frames, g_puppet_vis_path, s_puppet_net_path,
        g_puppet_drift, s_puppet_dup_pos, s_puppet_jump_pos, s_puppet_stale,
        fresh_imports ? s_puppet_sample_dt / fresh_imports : 0, s_puppet_import_age, g_puppet_anim_ctrl_frames,
        g_puppet_dead_frames, s_export_total, s_export_dup_pos);
}

CAI_Stalker::CAI_Stalker()
    : m_sniper_update_rate(false), m_sniper_fire_mode(false), m_take_items_enabled(true), m_death_sound_enabled(true)
{
    m_sound_user_data_visitor = 0;
    m_movement_manager = 0;
    m_group_behaviour = true;
    m_boneHitProtection = NULL;
    m_power_fx_factor = flt_max;
    m_wounded = false;
#ifdef DEBUG
    m_debug_planner = 0;
    m_dbg_hud_draw = false;
#endif // DEBUG
    m_registered_in_combat_on_migration = false;
    m_binder_suspended_by_remote = false;
    m_trace_last_action = u32(-1);
    m_dialogs = stalker_talk::create(*this); // net1250 (G1b.18)
}

CAI_Stalker::~CAI_Stalker()
{
    stalker_talk::destroy(m_dialogs); // net1250 (G1b.18)
    xr_delete(m_pPhysics_support);
    xr_delete(m_animation_manager);
    xr_delete(m_brain);
    xr_delete(m_sight_manager);
    xr_delete(m_weapon_shot_effector);
    xr_delete(m_sound_user_data_visitor);
}

void CAI_Stalker::reinit()
{
    CObjectHandler::reinit(this);
    sight().reinit();
    CCustomMonster::reinit();
    animation().reinit();
    //	movement().reinit				();

    //загрузка спецевической звуковой схемы для сталкера согласно m_SpecificCharacter
    sound().sound_prefix(SpecificCharacter().sound_voice_prefix());

    // SDK: LoadSounds cold-loads this stalker's OGG headers (~75-107 ms) and is
    // the entire net_Spawn/reinit freeze. A going-online stalker is normally far
    // and inaudible, so defer it to shedule_Update once the actor is near; play()
    // no-ops on not-yet-loaded sounds (check_sound_legacy).
    m_sdk_snd_loaded = false;
    m_sdk_snd_warm.reset();

    m_pPhysics_support->in_Init();

    m_best_item_to_kill = 0;
    m_best_item_value = 0.f;
    m_best_ammo = 0;
    m_best_found_item_to_kill = 0;
    m_best_found_ammo = 0;
    m_item_actuality = false;
    m_sell_info_actuality = false;

    m_ce_close = xr_new<CCoverEvaluatorCloseToEnemy>(&movement().restrictions());
    m_ce_far = xr_new<CCoverEvaluatorFarFromEnemy>(&movement().restrictions());
    m_ce_best = xr_new<CCoverEvaluatorBest>(&movement().restrictions());
    m_ce_angle = xr_new<CCoverEvaluatorAngle>(&movement().restrictions());
    m_ce_safe = xr_new<CCoverEvaluatorSafe>(&movement().restrictions());
    m_ce_ambush = xr_new<CCoverEvaluatorAmbush>(&movement().restrictions());

    m_ce_close->set_inertia(3000);
    m_ce_far->set_inertia(3000);
    m_ce_best->set_inertia(1000);
    m_ce_angle->set_inertia(5000);
    m_ce_safe->set_inertia(1000);
    m_ce_ambush->set_inertia(3000);

    m_can_kill_enemy = false;
    m_can_kill_member = false;
    m_pick_distance = 0.f;
    m_pick_frame_id = 0;
    m_in_think = false;
    m_trace_control_state = 2;

    m_weapon_shot_random_seed = s32(Level().timeServer_Async());

    m_best_cover = 0;
    m_best_cover_actual = false;
    m_best_cover_value = flt_max;

    m_throw_actual = false;
    m_computed_object_position = Fvector().set(flt_max, flt_max, flt_max);
    m_computed_object_direction = Fvector().set(flt_max, flt_max, flt_max);

    m_throw_target_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_ignore_object = 0;

    m_throw_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_velocity = Fvector().set(flt_max, flt_max, flt_max);

    m_throw_collide_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_enabled = false;

    m_last_throw_time = 0;

    m_can_throw_grenades = true;
    m_throw_time_interval = 20000;

    brain().CStalkerPlanner::m_storage.set_property(StalkerDecisionSpace::eWorldPropertyCriticallyWounded, false);

    {
        m_critical_wound_weights.clear();
        //		LPCSTR							weights = pSettings->r_string(cNameSect(),"critical_wound_weights");
        LPCSTR weights = SpecificCharacter().critical_wound_weights();
        string16 temp;
        for (int i = 0, n = _GetItemCount(weights); i < n; ++i)
            m_critical_wound_weights.push_back((float)atof(_GetItem(weights, i, temp)));
    }

    m_update_rotation_on_frame = false;
}


void CAI_Stalker::LoadSounds(LPCSTR section)
{
    LPCSTR head_bone_name = pSettings->r_string(section, "bone_head");
    sound().add(pSettings->r_string(section, "sound_death"), 100, SOUND_TYPE_MONSTER_DYING, 0,
        u32(eStalkerSoundMaskDie), eStalkerSoundDie, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_anomaly_death"), 100, SOUND_TYPE_MONSTER_DYING, 0,
        u32(eStalkerSoundMaskDieInAnomaly), eStalkerSoundDieInAnomaly, head_bone_name, 0);
    sound().add(pSettings->r_string(section, "sound_hit"), 100, SOUND_TYPE_MONSTER_INJURING, 1,
        u32(eStalkerSoundMaskInjuring), eStalkerSoundInjuring, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_friendly_fire"), 100, SOUND_TYPE_MONSTER_INJURING, 1,
        u32(eStalkerSoundMaskInjuringByFriend), eStalkerSoundInjuringByFriend, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_panic_human"), 100, SOUND_TYPE_MONSTER_TALKING, 2,
        u32(eStalkerSoundMaskPanicHuman), eStalkerSoundPanicHuman, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_panic_monster"), 100, SOUND_TYPE_MONSTER_TALKING, 2,
        u32(eStalkerSoundMaskPanicMonster), eStalkerSoundPanicMonster, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_grenade_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 3,
        u32(eStalkerSoundMaskGrenadeAlarm), eStalkerSoundGrenadeAlarm, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_friendly_grenade_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 3,
        u32(eStalkerSoundMaskFriendlyGrenadeAlarm), eStalkerSoundFriendlyGrenadeAlarm, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_tolls"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskTolls), eStalkerSoundTolls, head_bone_name, xr_new<CStalkerSoundData>(this));
    if (pSettings->line_exist(section, "sound_wounded"))
    {
        sound().add(pSettings->r_string(section, "sound_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
            u32(eStalkerSoundMaskWounded), eStalkerSoundWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_tolls"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
            u32(eStalkerSoundMaskWounded), eStalkerSoundWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
    sound().add(pSettings->r_string(section, "sound_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAlarm), eStalkerSoundAlarm, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAttackNoAllies), eStalkerSoundAttackNoAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_allies_single_enemy"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAttackAlliesSingleEnemy), eStalkerSoundAttackAlliesSingleEnemy, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_allies_several_enemies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAttackAlliesSeveralEnemies), eStalkerSoundAttackAlliesSeveralEnemies, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_backup"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskBackup), eStalkerSoundBackup, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_detour"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskDetour), eStalkerSoundDetour, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_search1_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskSearch1NoAllies), eStalkerSoundSearch1NoAllies, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_search1_with_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskSearch1WithAllies), eStalkerSoundSearch1WithAllies, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    if (pSettings->line_exist(section, "sound_enemy_lost_no_allies"))
    {
        sound().add(pSettings->r_string(section, "sound_enemy_lost_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostNoAllies), eStalkerSoundEnemyLostNoAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_search1_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostNoAllies), eStalkerSoundEnemyLostNoAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    if (pSettings->line_exist(section, "sound_enemy_lost_with_allies"))
    {
        sound().add(pSettings->r_string(section, "sound_enemy_lost_with_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostWithAllies), eStalkerSoundEnemyLostWithAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_search1_with_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostWithAllies), eStalkerSoundEnemyLostWithAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    sound().add(pSettings->r_string(section, "sound_humming"), 100, SOUND_TYPE_MONSTER_TALKING, 6,
        u32(eStalkerSoundMaskHumming), eStalkerSoundHumming, head_bone_name, 0);
    sound().add(pSettings->r_string(section, "sound_need_backup"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskNeedBackup), eStalkerSoundNeedBackup, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_running_in_danger"), 100, SOUND_TYPE_MONSTER_TALKING, 6,
        u32(eStalkerSoundMaskMovingInDanger), eStalkerSoundRunningInDanger, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    //	sound().add						(pSettings->r_string(section,"sound_walking_in_danger"),			100,
    // SOUND_TYPE_MONSTER_TALKING,	6, u32(eStalkerSoundMaskMovingInDanger),			eStalkerSoundWalkingInDanger,
    // head_bone_name, new CStalkerSoundData(this));
    sound().add(pSettings->r_string(section, "sound_kill_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskKillWounded), eStalkerSoundKillWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_critically_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskEnemyCriticallyWounded), eStalkerSoundEnemyCriticallyWounded, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_killed_or_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskEnemyKilledOrWounded), eStalkerSoundEnemyKilledOrWounded, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    if (pSettings->line_exist(section, "sound_throw_grenade"))
    {
        sound().add(pSettings->r_string(section, "sound_throw_grenade"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskKillWounded), eStalkerSoundThrowGrenade, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_grenade_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskKillWounded), eStalkerSoundThrowGrenade, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
}

void CAI_Stalker::reload(LPCSTR section)
{
    brain().setup(this);

    CCustomMonster::reload(section);
    CStepManager::reload(section);
    CObjectHandler::reload(section);
    sight().reload(section);
    movement().reload(section);

    m_disp_walk_stand = pSettings->r_float(section, "disp_walk_stand");
    m_disp_walk_crouch = pSettings->r_float(section, "disp_walk_crouch");
    m_disp_run_stand = pSettings->r_float(section, "disp_run_stand");
    m_disp_run_crouch = pSettings->r_float(section, "disp_run_crouch");
    m_disp_stand_stand = pSettings->r_float(section, "disp_stand_stand");
    m_disp_stand_crouch = pSettings->r_float(section, "disp_stand_crouch");
    m_disp_stand_stand_zoom = pSettings->r_float(section, "disp_stand_stand_zoom");
    m_disp_stand_crouch_zoom = pSettings->r_float(section, "disp_stand_crouch_zoom");

    m_can_select_weapon = true;

    LPCSTR queue_sect = READ_IF_EXISTS(pSettings, r_string, cNameSect().c_str(), "fire_queue_section", nullptr);

    if (!queue_sect || xr_strcmp(queue_sect, "") != 0 || !pSettings->section_exist(queue_sect))
    {
        queue_sect = cNameSect().c_str();
    }

    const auto tryToRead = [&](pcstr lineToRead, u32 defaultValue) -> u32
    {
        const u32 value = pSettings->read_if_exists<u32>(queue_sect, lineToRead, u32(-1));
        if (value != u32(-1))
            return value;
        return defaultValue;
    };

    {
        m_pstl_min_queue_size_far = tryToRead("pstl_min_queue_size_far", 1);
        m_pstl_max_queue_size_far = tryToRead("pstl_max_queue_size_far", 1);
        m_pstl_min_queue_interval_far = tryToRead("pstl_min_queue_interval_far", 1000);
        m_pstl_max_queue_interval_far = tryToRead("pstl_max_queue_interval_far", 1250);

        m_pstl_min_queue_size_medium = tryToRead("pstl_min_queue_size_medium", 2);
        m_pstl_max_queue_size_medium = tryToRead("pstl_max_queue_size_medium", 4);
        m_pstl_min_queue_interval_medium = tryToRead("pstl_min_queue_interval_medium", 750);
        m_pstl_max_queue_interval_medium = tryToRead("pstl_max_queue_interval_medium", 1000);

        m_pstl_min_queue_size_close = tryToRead("pstl_min_queue_size_close", 3);
        m_pstl_max_queue_size_close = tryToRead("pstl_max_queue_size_close", 5);
        m_pstl_min_queue_interval_close = tryToRead("pstl_min_queue_interval_close", 500);
        m_pstl_max_queue_interval_close = tryToRead("pstl_max_queue_interval_close", 750);
    }
    {
        m_shtg_min_queue_size_far = tryToRead("shtg_min_queue_size_far", 1);
        m_shtg_max_queue_size_far = tryToRead("shtg_max_queue_size_far", 1);
        m_shtg_min_queue_interval_far = tryToRead("shtg_min_queue_interval_far", 1250);
        m_shtg_max_queue_interval_far = tryToRead("shtg_max_queue_interval_far", 1500);

        m_shtg_min_queue_size_medium = tryToRead("shtg_min_queue_size_medium", 1);
        m_shtg_max_queue_size_medium = tryToRead("shtg_max_queue_size_medium", 1);
        m_shtg_min_queue_interval_medium = tryToRead("shtg_min_queue_interval_medium", 750);
        m_shtg_max_queue_interval_medium = tryToRead("shtg_max_queue_interval_medium", 1250);

        m_shtg_min_queue_size_close = tryToRead("shtg_min_queue_size_close", 1);
        m_shtg_max_queue_size_close = tryToRead("shtg_max_queue_size_close", 1);
        m_shtg_min_queue_interval_close = tryToRead("shtg_min_queue_interval_close", 500);
        m_shtg_max_queue_interval_close = tryToRead("shtg_max_queue_interval_close", 1000);
    }
    {
        m_snp_min_queue_size_far = tryToRead("snp_min_queue_size_far", 1);
        m_snp_max_queue_size_far = tryToRead("snp_max_queue_size_far", 1);
        m_snp_min_queue_interval_far = tryToRead("snp_min_queue_interval_far", 3000);
        m_snp_max_queue_interval_far = tryToRead("snp_max_queue_interval_far", 4000);

        m_snp_min_queue_size_medium = tryToRead("snp_min_queue_size_medium", 1);
        m_snp_max_queue_size_medium = tryToRead("snp_max_queue_size_medium", 1);
        m_snp_min_queue_interval_medium = tryToRead("snp_min_queue_interval_medium", 3000);
        m_snp_max_queue_interval_medium = tryToRead("snp_max_queue_interval_medium", 4000);

        m_snp_min_queue_size_close = tryToRead("snp_min_queue_size_close", 1);
        m_snp_max_queue_size_close = tryToRead("snp_max_queue_size_close", 1);
        m_snp_min_queue_interval_close = tryToRead("snp_min_queue_interval_close", 3000);
        m_snp_max_queue_interval_close = tryToRead("snp_max_queue_interval_close", 4000);
    }
    {
        m_mchg_min_queue_size_far = tryToRead("mchg_min_queue_size_far", 1);
        m_mchg_max_queue_size_far = tryToRead("mchg_max_queue_size_far", 6);
        m_mchg_min_queue_interval_far = tryToRead("mchg_min_queue_interval_far", 500);
        m_mchg_max_queue_interval_far = tryToRead("mchg_max_queue_interval_far", 1000);

        m_mchg_min_queue_size_medium = tryToRead("mchg_min_queue_size_medium", 4);
        m_mchg_max_queue_size_medium = tryToRead("mchg_max_queue_size_medium", 6);
        m_mchg_min_queue_interval_medium = tryToRead("mchg_min_queue_interval_medium", 500);
        m_mchg_max_queue_interval_medium = tryToRead("mchg_max_queue_interval_medium", 750);

        m_mchg_min_queue_size_close = tryToRead("mchg_min_queue_size_close", 4);
        m_mchg_max_queue_size_close = tryToRead("mchg_max_queue_size_close", 10);
        m_mchg_min_queue_interval_close = tryToRead("mchg_min_queue_interval_close", 300);
        m_mchg_max_queue_interval_close = tryToRead("mchg_max_queue_interval_close", 500);
    }
    {
        const u32 min_queue_size_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_size_far", 1);
        const u32 max_queue_size_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_size_far", 6);
        const u32 min_queue_interval_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_interval_far", 500);
        const u32 max_queue_interval_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_interval_far", 1000);

        const u32 min_queue_size_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_size_medium", 4);
        const u32 max_queue_size_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_size_medium", 6);
        const u32 min_queue_interval_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_interval_medium", 500);
        const u32 max_queue_interval_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_interval_medium", 750);

        const u32 min_queue_size_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_size_close", 4);
        const u32 max_queue_size_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_size_close", 10);
        const u32 min_queue_interval_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_interval_close", 300);
        const u32 max_queue_interval_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_interval_close", 500);

        m_auto_min_queue_size_far = tryToRead("auto_min_queue_size_far", min_queue_size_far);
        m_auto_max_queue_size_far = tryToRead("auto_max_queue_size_far", max_queue_size_far);
        m_auto_min_queue_interval_far = tryToRead("auto_min_queue_interval_far", min_queue_interval_far);
        m_auto_max_queue_interval_far = tryToRead("auto_max_queue_interval_far", max_queue_interval_far);

        m_auto_min_queue_size_medium = tryToRead("auto_min_queue_size_medium", min_queue_size_medium);
        m_auto_max_queue_size_medium = tryToRead("auto_max_queue_size_medium", max_queue_size_medium);
        m_auto_min_queue_interval_medium = tryToRead("auto_min_queue_interval_medium", min_queue_interval_medium);
        m_auto_max_queue_interval_medium = tryToRead("auto_max_queue_interval_medium", max_queue_interval_medium);

        m_auto_min_queue_size_close = tryToRead("auto_min_queue_size_close", min_queue_size_close);
        m_auto_max_queue_size_close = tryToRead("auto_max_queue_size_close", max_queue_size_close);
        m_auto_min_queue_interval_close = tryToRead("auto_min_queue_interval_close", min_queue_interval_close);
        m_auto_max_queue_interval_close = tryToRead("auto_max_queue_interval_close", max_queue_interval_close);
    }

    {
        // m_pstl_queue_fire_dist_close = READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_close", 15.0f);
        m_pstl_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_med", 15.0f);
        m_pstl_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_far", 30.0f);
    }
    {
        // m_shtg_queue_fire_dist_close = READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_close", 15.0f);
        m_shtg_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_med", 15.0f);
        m_shtg_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_far", 30.0f);
    }
    {
        // m_snp_queue_fire_dist_close = READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_close", 15.0f);
        m_snp_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_med", 15.0f);
        m_snp_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_far", 30.0f);
    }
    {
        // m_mchg_queue_fire_dist_close = READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_close", 15.0f);
        m_mchg_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_med", 15.0f);
        m_mchg_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_far", 30.0f);
    }
    {
        // m_auto_queue_fire_dist_close = READ_IF_EXISTS(pSettings,r_float,queue_sect,"auto_queue_fire_dist_close", 15.0f);
        m_auto_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "auto_queue_fire_dist_med", 15.0f);
        m_auto_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "auto_queue_fire_dist_far", 30.0f);
    }

    m_power_fx_factor = pSettings->r_float(section, "power_fx_factor");
}

void CAI_Stalker::Die(IGameObject* who)
{
    movement().on_death();

    notify_on_wounded_or_killed(who);

    SelectAnimation(XFORM().k, movement().detail().direction(), movement().speed());

    if (m_death_sound_enabled)
    {
        sound().set_sound_mask((u32)eStalkerSoundMaskDie);
        if (is_special_killer(who))
            sound().play(eStalkerSoundDieInAnomaly);
        else
            sound().play(eStalkerSoundDie);
    }

    m_hammer_is_clutched = m_clutched_hammer_enabled &&
        !CObjectHandler::planner().m_storage.property(ObjectHandlerSpace::eWorldPropertyStrapped) &&
        !::Random.randI(0, 2);

    inherited::Die(who);

    //запретить использование слотов в инвенторе
    inventory().SetSlotsUseful(false);

    // Копия на puppet-клиенте не владеет объектом: GE_DESTROY патронов шлёт
    // только хозяин, иначе сервер получает чужой destroy
    // ("SV:ge_destroy: ammo_12x70_buck ... from client ... - ignored").
    if (Remote())
        return;

    if (inventory().GetActiveSlot() == NO_ACTIVE_SLOT)
        return;

    CInventoryItem* active_item = inventory().ActiveItem();
    if (!active_item)
        return;

    IWeapon* weapon = smart_cast<IWeapon*>(active_item);
    if (!weapon)
        return;

    {
        TIItemContainer::iterator I = inventory().m_all.begin();
        TIItemContainer::iterator E = inventory().m_all.end();
        for (; I != E; ++I)
        {
            if (std::find(weapon->ammo_types().begin(), weapon->ammo_types().end(), (*I)->object().cNameSect()) ==
                weapon->ammo_types().end())
                continue;

            NET_Packet packet;
            u_EventGen(packet, GE_DESTROY, (*I)->object().ID());
            u_EventSend(packet);
        }
    }
}

void CAI_Stalker::Load(LPCSTR section)
{
    CCustomMonster::Load(section);
    CObjectHandler::Load(section);
    sight().Load(section);

    // skeleton physics
    m_pPhysics_support->in_Load(section);

    m_can_select_items = !!pSettings->r_bool(section, "can_select_items");
}

bool CAI_Stalker::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeHumanStalker* tpHuman = smart_cast<CSE_ALifeHumanStalker*>(e);
    R_ASSERT(tpHuman);

    // static bool first_time			= true;
    // if ( first_time ) {
    //	tpHuman->o_Position.z		-= 3.f;
    //	first_time					= false;
    //}

    m_group_behaviour = !!tpHuman->m_flags.test(CSE_ALifeObject::flGroupBehaviour);

    if (!CObjectHandler::net_Spawn(DC) || !inherited::net_Spawn(DC))
        return (false);

    set_money(tpHuman->m_dwMoney, false);

    animation().reload();

    movement().m_head.current.yaw = movement().m_head.target.yaw = movement().m_body.current.yaw =
        movement().m_body.target.yaw = angle_normalize_signed(-tpHuman->o_torso.yaw);
    movement().m_body.current.pitch = movement().m_body.target.pitch = 0;

    if (ai().game_graph().valid_vertex_id(tpHuman->m_tGraphID))
        ai_location().game_vertex(tpHuman->m_tGraphID);

    if (ai().game_graph().valid_vertex_id(tpHuman->m_tNextGraphID) &&
        movement().restrictions().accessible(ai().game_graph().vertex(tpHuman->m_tNextGraphID)->level_point()))
        movement().set_game_dest_vertex(tpHuman->m_tNextGraphID);

    R_ASSERT2(ai().get_game_graph() && ai().get_level_graph() && ai().get_cross_table() &&
            (ai().level_graph().level_id() != u32(-1)),
        "There is no AI-Map, level graph, cross table, or graph is not compiled into the game graph!");

    setEnabled(TRUE);

    if (!Level().CurrentViewEntity())
        Level().SetEntity(this);

    if (!g_Alive())
        sound().set_sound_mask(u32(eStalkerSoundMaskDie));

    //загрузить иммунитеты из модельки сталкера
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(pKinematics);
    CInifile* ini = pKinematics->LL_UserData();
    if (ini)
    {
        if (ini->section_exist("immunities"))
        {
            LPCSTR imm_sect = ini->r_string("immunities", "immunities_sect");
            conditions().LoadImmunities(imm_sect, pSettings);
        }

        if (ini->line_exist("bone_protection", "bones_protection_sect"))
        {
            m_boneHitProtection = xr_new<SBoneProtections>();
            m_boneHitProtection->reload(ini->r_string("bone_protection", "bones_protection_sect"), pKinematics);
        }
    }

    //вычислить иммунета в зависимости от ранга
    static float novice_rank_immunity = pSettings->r_float("ranks_properties", "immunities_novice_k");
    static float expirienced_rank_immunity = pSettings->r_float("ranks_properties", "immunities_experienced_k");

    static float novice_rank_visibility = pSettings->r_float("ranks_properties", "visibility_novice_k");
    static float expirienced_rank_visibility = pSettings->r_float("ranks_properties", "visibility_experienced_k");

    static float novice_rank_dispersion = pSettings->r_float("ranks_properties", "dispersion_novice_k");
    static float expirienced_rank_dispersion = pSettings->r_float("ranks_properties", "dispersion_experienced_k");

    CHARACTER_RANK_VALUE rank = Rank();
    clamp(rank, 0, 100);
    float rank_k = float(rank) / 100.f;
    m_fRankImmunity = novice_rank_immunity + (expirienced_rank_immunity - novice_rank_immunity) * rank_k;
    m_fRankVisibility = novice_rank_visibility + (expirienced_rank_visibility - novice_rank_visibility) * rank_k;
    m_fRankDisperison =
        expirienced_rank_dispersion + (novice_rank_dispersion - expirienced_rank_dispersion) * (1 - rank_k);

    if (!fis_zero(SpecificCharacter().panic_threshold()))
        m_panic_threshold = SpecificCharacter().panic_threshold();

    sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));

#ifdef _DEBUG
    if (ai().get_alife())
        level_game::debug_map_location(ID(), cName().c_str()); // net1218
#endif // _DEBUG

    if (SpecificCharacter().terrain_sect().size())
    {
        movement().locations().Load(SpecificCharacter().terrain_sect().c_str());
    }

    sight().update();
    Exec_Look(.001f);

    {
        spawn_census::Part census_part("char_physics", "stalker", &spawn_census::Parts::char_physics_ns); // net229
        m_pPhysics_support->in_NetSpawn(e);
    }

    return (true);
}

void CAI_Stalker::net_Destroy()
{
    inherited::net_Destroy();
    CInventoryOwner::net_Destroy();
    m_pPhysics_support->in_NetDestroy();

    // XXX: task scheduler
    //TaskScheduler->RemoveTask({ this, &CAI_Stalker::update_object_handler });
    Device.remove_from_seq_parallel(fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler));

#ifdef DEBUG
    fastdelegate::FastDelegate0<> f = fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler);
    xr_vector<fastdelegate::FastDelegate0<>>::const_iterator I;
    I = std::find(Device.seqParallel.begin(), Device.seqParallel.end(), f);
    VERIFY(I == Device.seqParallel.end());
#endif

    xr_delete(m_ce_close);
    xr_delete(m_ce_far);
    xr_delete(m_ce_best);
    xr_delete(m_ce_angle);
    xr_delete(m_ce_safe);
    xr_delete(m_ce_ambush);
    xr_delete(m_boneHitProtection);
}

void CAI_Stalker::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
}

bool CAI_Stalker::net_SaveRelevant() { return (inherited::net_SaveRelevant() || (PPhysicsShell() != NULL)); }
// Перепись анимаций по визуалу, один раз на визуал и сторону: число наборов
// анимаций и MotionID нескольких известных имён. MotionID - индексы в
// наборах визуала; если SDK-хост и клиент грузят наборы в разном порядке,
// один и тот же MotionID значит разные анимации (НПС патрулирует сидя).
// Имён по MotionID в релизе нет (LL_MotionDefName_dbg только под DEBUG),
// поэтому сравниваем в обратную сторону - по именам.
void CAI_Stalker::report_animation_census(pcstr side, u32 legs, u32 torso)
{
    if (!mp::diag::enabled(mp::diag::Channel::anim)) // net194: -mp_diag anim
        return;
    static xr_set<shared_str> s_reported;
    if (!s_reported.insert(cNameVisual()).second)
        return;
    IKinematicsAnimated* skeleton = smart_cast<IKinematicsAnimated*>(Visual());
    if (!skeleton)
        return;
    static pcstr const s_probe[] = {"norm_idle_0", "norm_walk_fwd_0", "norm_1_idle_0", "cr_idle_0"};
    xr_string probes;
    for (pcstr name : s_probe)
    {
        const MotionID id = skeleton->ID_Cycle_Safe(name);
        string64 buffer;
        xr_sprintf(buffer, " %s=%u:%u", name, u32(id.slot), u32(id.idx));
        probes += buffer;
    }
    mp::diag::log(mp::diag::Channel::anim, "[%s]: visual=%s slots=%u legs=%u:%u torso=%u:%u%s", side, cNameVisual().c_str(),
        u32(skeleton->LL_MotionsSlotCount()), legs >> 16, legs & 0xffff, torso >> 16, torso & 0xffff,
        probes.c_str());
}

void CAI_Stalker::net_Export(NET_Packet& P)
{
    R_ASSERT(Local());

    // Свежий кадр позы на каждый экспорт, а не последний из simulate().
    // simulate() кладёт кадр раз в тик планировщика (100-250 мс), а сервер
    // рассылает обновления 30 раз в секунду: второй игрок получал один и тот
    // же кадр с одной меткой времени, net_Import его отбрасывал, и между
    // кадрами оставалось 100-250 мс при окне интерполяции NET_Latency = 50.
    // Итог - экстраполяция почти в каждом кадре (census: extrap=17363 против
    // interp=408) и движение рывками по тикам планировщика. Кадр с текущего
    // положения даёт 30 Гц и ровные метки; кадр из simulate() рядом с ним не
    // мешает - его метка старее.
    R_ASSERT(!NET.empty());
    if (!Level().net_MinimizeUpdates() && NET.back().dwTimeStamp < Level().timeServer())
    {
        ++s_export_total;
        if (NET.back().p_pos.similar(Position(), 0.001f))
            ++s_export_dup_pos;
        net_update fresh = NET.back();
        fresh.dwTimeStamp = Level().timeServer();
        fresh.o_model = movement().m_body.current.yaw;
        fresh.o_torso = movement().m_head.current;
        fresh.p_pos = Position();
        fresh.fHealth = GetfHealth();
        NET.push_back(fresh);
    }

    // export last known packet
    net_update& N = NET.back();
    //	P.w_float						(inventory().TotalWeight());
    //	P.w_u32							(m_dwMoney);

    P.w_float(GetfHealth());

    P.w_u32(N.dwTimeStamp);
    // net291: бит 0 - сбит с ног (лежит в рэгдолле), марионетка ложится и встаёт по нему
    P.w_u8(character_physics_support() && character_physics_support()->knocked() ? 1 : 0);
    P.w_vec3(N.p_pos);
    P.w_float /*w_angle8*/ (N.o_model);
    P.w_float /*w_angle8*/ (N.o_torso.yaw);
    P.w_float /*w_angle8*/ (N.o_torso.pitch);
    P.w_float /*w_angle8*/ (N.o_torso.roll);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));

    float f1 = 0;
    GameGraph::_GRAPH_ID l_game_vertex_id = ai_location().game_vertex_id();
    P.w(&l_game_vertex_id, sizeof(l_game_vertex_id));
    P.w(&l_game_vertex_id, sizeof(l_game_vertex_id));
    //	P.w						(&f1,						sizeof(f1));
    //	P.w						(&f1,						sizeof(f1));
    if (ai().game_graph().valid_vertex_id(l_game_vertex_id))
    {
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.w(&f1, sizeof(f1));
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.w(&f1, sizeof(f1));
    }
    else
    {
        P.w(&f1, sizeof(f1));
        P.w(&f1, sizeof(f1));
    }

    P.w_stringZ(stalker_talk::start_dialog(m_dialogs)); // net1250 (G1b.18)

    // Дискретное состояние движения - для марионетки на другом клиенте.
    P.w_u8(u8(movement().body_state()));
    P.w_u8(u8(movement().movement_type()));
    P.w_u8(u8(movement().mental_state()));

    // Анимации по пяти слотам менеджера - готовым выбором, а не состоянием:
    // у марионетки нет ни планировщика, ни очереди скриптовых анимаций, и по
    // трём байтам состояния она выбирала только ноги. MotionID один и тот же в
    // обоих процессах - это индексы в наборах анимаций визуала. Рядом -
    // активный слот инвентаря, чтобы показать предмет в руках.
    P.w_u32(animation().global().animation().val);
    P.w_u32(animation().head().animation().val);
    P.w_u32(animation().torso().animation().val);
    P.w_u32(animation().legs().animation().val);
    P.w_u32(animation().script().animation().val);
    report_animation_census("host", animation().legs().animation().val, animation().torso().animation().val);
    // Старший бит - оружие за спиной (strapped_mode ставит планировщик
    // предметов: сидящие у костра, идущие без опасности). Без него марионетка
    // рисовала бы всем ствол в руках при позе, где руки свободны.
    const u16 active_slot = inventory().GetActiveSlot();
    u8 active_slot_byte = 0xff;
    if (active_slot != NO_ACTIVE_SLOT)
    {
        active_slot_byte = u8(active_slot & 0x7f);
        if (const IWeapon* weapon = smart_cast<const IWeapon*>(inventory().ActiveItem()))
            if (weapon->strapped_mode())
                active_slot_byte |= 0x80;
    }
    P.w_u8(active_slot_byte);

    // Присоединённые предметы: гитара, гармошка, еда, бутылка. На хосте их
    // включает скрипт (enable_attachable_item -> CAttachableItem::enable), а
    // рисует владелец через CAttachmentOwner::renderable_Render. По сети
    // уходят идентификаторы включённых - до четырёх.
    const xr_vector<CAttachableItem*>& attached = attached_objects();
    const u8 attached_count = u8(std::min<size_t>(attached.size(), 4));
    P.w_u8(attached_count);
    for (u8 i = 0; i < attached_count; ++i)
        P.w_u16(attached[i]->item().object().ID());
}

void CAI_Stalker::net_Import(NET_Packet& P)
{
    R_ASSERT(Remote());
    ++s_puppet_imports;
    net_update N;

    u8 flags;

    // Формат - зеркало CSE_ALifeHumanStalker::UPDATE_Write (он же net_Export):
    // начинается со здоровья. Прежние два поля (float + деньги) в потоке
    // никогда не было - код не исполнялся, пока сталкер не бывал Remote().
    float health;
    P.r_float(health);
    SetfHealth(health);
    //	fEntityHealth = health;

    P.r_u32(N.dwTimeStamp);
    P.r_u8(flags);
    P.r_vec3(N.p_pos);
    P.r_float /*r_angle8*/ (N.o_model);
    P.r_float /*r_angle8*/ (N.o_torso.yaw);
    P.r_float /*r_angle8*/ (N.o_torso.pitch);
    P.r_float /*r_angle8*/ (N.o_torso.roll);
    id_Team = P.r_u8();
    id_Squad = P.r_u8();
    id_Group = P.r_u8();
    if (character_physics_support() && g_Alive()) // net291
        character_physics_support()->knock_remote((flags & 1) != 0);

    GameGraph::_GRAPH_ID graph_vertex_id = movement().game_dest_vertex_id();
    P.r(&graph_vertex_id, sizeof(GameGraph::_GRAPH_ID));
    graph_vertex_id = ai_location().game_vertex_id();
    P.r(&graph_vertex_id, sizeof(GameGraph::_GRAPH_ID));

    if (NET.empty() || (NET.back().dwTimeStamp < N.dwTimeStamp))
    {
        if (!NET.empty())
        {
            const float step = NET.back().p_pos.distance_to(N.p_pos);
            s_puppet_net_path += step;
            if (step < 0.001f)
                ++s_puppet_dup_pos;
            else if (step > 1.f)
                ++s_puppet_jump_pos;
            s_puppet_sample_dt += N.dwTimeStamp - NET.back().dwTimeStamp;
        }
        s_puppet_import_age += s64(s32(Level().timeServer() - N.dwTimeStamp));
        NET.push_back(N);
        NET_WasInterpolating = TRUE;
    }
    else
        ++s_puppet_stale;

    P.r_float();
    P.r_float();

    {
        shared_str start_dialog; // net1250 (G1b.18)
        P.r_stringZ(start_dialog);
        stalker_talk::set_start_dialog(m_dialogs, start_dialog);
    }

    // Марионетка: состояние движения и повороты - с хоста. Планировщик и
    // movement().update() здесь не работают, поэтому текущее = целевое.
    const MonsterSpace::EBodyState body_state = MonsterSpace::EBodyState(P.r_u8());
    const MonsterSpace::EMovementType movement_type = MonsterSpace::EMovementType(P.r_u8());
    const MonsterSpace::EMentalState mental_state = MonsterSpace::EMentalState(P.r_u8());
    movement().set_remote_state(body_state, movement_type, mental_state);
    movement().m_body.current.yaw = movement().m_body.target.yaw = N.o_model;
    movement().m_head.current = movement().m_head.target = N.o_torso;

    u32 animations[5];
    for (u32& animation_id : animations)
        P.r_u32(animation_id);
    animation().set_remote_animations(animations);
    report_animation_census("puppet", animations[3], animations[2]);
    P.r_u8(m_puppet_active_slot);

    // Предмет в руках. Рисует его владелец: CInventoryOwner::renderable_Render
    // зовёт renderable_Render у inventory().ActiveItem(), а тот рисует мировую
    // модель, пока состояние не eHidden. CInventory::Activate на клиенте -
    // пустышка (OnServer()), поэтому слот ставим напрямую, как
    // CActor::net_Import_Base. Состояние: события GE_WPN_STATE_CHANGE с хоста
    // приходят и сюда, но только с момента подключения - предмет, который
    // уже был в руках, поднимаем из eHidden сами.
    const bool strapped = m_puppet_active_slot != 0xff && (m_puppet_active_slot & 0x80) != 0;
    const u16 active_slot = m_puppet_active_slot == 0xff ? NO_ACTIVE_SLOT : u16(m_puppet_active_slot & 0x7f);
    if (inventory().GetActiveSlot() != active_slot)
    {
        if (PIItem previous = inventory().ActiveItem())
            if (CHudItem* hud_item = previous->cast_hud_item())
                hud_item->SetState(CHUDState::eHidden);
        inventory().SetActiveSlot(active_slot);
        if (PIItem current = inventory().ActiveItem())
            if (CHudItem* hud_item = current->cast_hud_item())
                if (hud_item->IsHidden())
                    hud_item->SetState(CHUDState::eIdle);
    }
    if (IWeapon* weapon = smart_cast<IWeapon*>(inventory().ActiveItem()))
        weapon->strapped_mode(strapped);

    // Присоединённые предметы: включаем те, что в списке хоста, выключаем
    // остальные. enable(true) присоединяет только из выключенного состояния,
    // а предмет мог остаться включённым, но не присоединённым (взят в
    // инвентарь до того, как владелец был готов) - тогда присоединяем прямо.
    u8 attached_count = P.r_u8();
    u16 attached_ids[4];
    if (attached_count > 4)
        attached_count = 4;
    for (u8 i = 0; i < attached_count; ++i)
        P.r_u16(attached_ids[i]);
    for (PIItem item : inventory().m_all)
    {
        CAttachableItem* attachable = item->cast_attachable_item();
        if (!attachable)
            continue;
        const u16 item_id = item->object().ID();
        bool wanted = false;
        for (u8 i = 0; i < attached_count; ++i)
            wanted |= attached_ids[i] == item_id;
        if (wanted)
        {
            if (attached(item))
                continue;
            if (attachable->enabled())
                attach(item);
            else
                attachable->enable(true);
        }
        else
        {
            if (attachable->enabled())
                attachable->enable(false);
            if (attached(item))
                detach(item);
        }
    }

    setVisible(TRUE);
    setEnabled(TRUE);
}

void CAI_Stalker::update_object_handler()
{
    frame_census::Scope census_scope("ai", "object_handler"); // net224
    if (!g_Alive())
        return;

    try
    {
        try
        {
            CObjectHandler::update();
        }
#if defined(DEBUG) && !defined(LUABIND_NO_EXCEPTIONS)
        catch (const luabind::cast_failed& message)
        {
            Msg("! Expression \"%s\" from luabind::object to %s", message.what(), message.info().name());
            throw;
        }
#endif
        catch (const std::exception& message)
        {
            Msg("! Expression \"%s\"", message.what());
            throw;
        }
        catch (...)
        {
            throw;
        }
    }
    catch (...)
    {
        CObjectHandler::set_goal(eObjectActionIdle);
        CObjectHandler::update();
    }
}

bool CAI_Stalker::mt_object_handler_update_allowed() const
{
    return m_client_updated &&
        (g_pGameLevel->WorldRendered() || g_pGamePersistent->IsMainMenuActive())
#ifdef DEBUG
        && !ShouldProcessOnRender()
#endif
    ;
}

void CAI_Stalker::create_anim_mov_ctrl(CBlend* b, Fmatrix* start_pose, bool local_animation)
{
    inherited::create_anim_mov_ctrl(b, start_pose, local_animation);
}

void CAI_Stalker::destroy_anim_mov_ctrl()
{
    inherited::destroy_anim_mov_ctrl();

    if (!g_Alive())
        return;

    if (getDestroy())
        return;

    movement().m_head.current.yaw = movement().m_body.current.yaw;
    movement().m_head.current.pitch = movement().m_body.current.pitch;
    movement().m_head.target.yaw = movement().m_body.current.yaw;
    movement().m_head.target.pitch = movement().m_body.current.pitch;

    movement().cleanup_after_animation_selector();
    movement().update(0);
}

void CAI_Stalker::UpdateCL()
{
    START_PROFILE("stalker")
    START_PROFILE("stalker/client_update")
    VERIFY2(PPhysicsShell() || getEnabled(), cName().c_str());

    // net291: сбитый с ног лежит в рэгдолле - ни предметов, ни взгляда, ни шагов
    const bool knocked = character_physics_support() && character_physics_support()->knocked();

    // Марионетка: планировщик предметов не работает - предмет в руках, его
    // состояние и strapped_mode приходят с хоста.
    if (g_Alive() && !Remote() && !knocked)
    {
        if (g_mt_config.test(mtObjectHandler) && CObjectHandler::planner().initialized())
        {
            // XXX: task scheduler
            //TaskScheduler->AddTask("CAI_Stalker::update_object_handler",
            //    { this, &CAI_Stalker::update_object_handler },
            //    { this, &CAI_Stalker::mt_object_handler_update_allowed });

#ifdef DEBUG
            fastdelegate::FastDelegate0<> f = fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler);
            xr_vector<fastdelegate::FastDelegate0<>>::const_iterator I;
            I = std::find(Device.seqParallel.begin(), Device.seqParallel.end(), f);
            VERIFY(I == Device.seqParallel.end());
#endif
            Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler));
        }
        else
        {
            START_PROFILE("stalker/client_update/object_handler")
            update_object_handler();
            STOP_PROFILE
        }

        if ((movement().speed(character_physics_support()->movement()) > EPS_L) &&
            (eMovementTypeStand != movement().movement_type()) && (eMentalStateDanger == movement().mental_state()))
        {
            if ((eBodyStateStand == movement().body_state()) && (eMovementTypeRun == movement().movement_type()))
            {
                sound().play(eStalkerSoundRunningInDanger);
            }
            else
            {
                //				sound().play	(eStalkerSoundWalkingInDanger);
            }
        }
    }

    START_PROFILE("stalker/client_update/inherited")
    inherited::UpdateCL();
    STOP_PROFILE

    START_PROFILE("stalker/client_update/physics")
    m_pPhysics_support->in_UpdateCL();
    STOP_PROFILE

    if (g_Alive() && !knocked)
    {
        START_PROFILE("stalker/client_update/sight_manager")
        VERIFY(!m_pPhysicsShell);
        try
        {
            sight().update();
        }
        catch (...)
        {
            sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));
            sight().update();
        }

        Exec_Look(client_update_fdelta());
        STOP_PROFILE

        START_PROFILE("stalker/client_update/step_manager")
        CStepManager::update(false);
        STOP_PROFILE

        START_PROFILE("stalker/client_update/weapon_shot_effector")
        if (weapon_shot_effector().IsActive())
            weapon_shot_effector().Update();
        STOP_PROFILE
    }
#ifdef DEBUG
    debug_text();
#endif
    STOP_PROFILE
    STOP_PROFILE
}

void CAI_Stalker::PHHit(SHit& H) { m_pPhysics_support->in_Hit(H, false); }
CPHDestroyable* CAI_Stalker::ph_destroyable() { return smart_cast<CPHDestroyable*>(character_physics_support()); }
#include "ai/memory/enemy_manager.h"

// Payload of the deferred voice warm: the collections to resolve and the flag
// the game thread polls. Lives on the heap so the task never dereferences the
// stalker, which may die while the task is in flight.
struct CAI_Stalker::SdkVoiceWarm
{
    xr_vector<CSoundPlayer::CSoundCollectionParams> work;
    std::atomic<bool> done{false};
};

void CAI_Stalker::shedule_Update(u32 DT)
{
    // SDK: deferred stalker sound load (see reinit). Load when the actor is
    // within audible/combat range, at most one stalker per frame globally so a
    // squad going online together spreads its cold loads across frames.
    if (!m_sdk_snd_loaded)
    {
        const float __d2 = Position().distance_to_sqr(Device.vCameraPosition);
        if (__d2 < 300.f * 300.f)
        {
            if (!m_sdk_snd_warm)
            {
                // Phase 1: hand the file work to a worker. Reading the ini and
                // creating the shared_str keys stays here on the game thread;
                // the task only walks the filesystem and decodes OGG headers
                // into the sound render's source cache, which takes its own
                // lock and builds each source on the stack (see
                // SoundRender_Core_SourceManager.cpp).
                const shared_str voice_prefix = SpecificCharacter().sound_voice_prefix();
                sound().sound_prefix(voice_prefix);

                // A character with no voice prefix has nothing to warm, and
                // handing the worker an empty shared_str killed it: c_str() is
                // nullptr when empty (xrstring.h), and enumerate() feeds that
                // straight into _GetItemCount and strconcat. The prefix built
                // from the ini was checked here; this one was not. Load the
                // ordinary way instead - that is what happened before the
                // warm-up existed.
                pcstr const voice = voice_prefix.c_str();
                if (!voice || !voice[0])
                {
                    LoadSounds(cNameSect().c_str());
                    m_sdk_snd_loaded = true;
                }
                else
                {

                CSoundPlayer::CSoundCollectionParams params;
                params.m_sound_player_prefix = voice_prefix;
                params.m_max_count = 100;
                params.m_type = SOUND_TYPE_MONSTER_TALKING; // not part of the source cache key

                auto warm = std::make_shared<SdkVoiceWarm>();
                const CInifile::Sect& section = pSettings->r_section(cNameSect());
                for (const auto& item : section.Data)
                {
                    if (strncmp(item.first.c_str(), "sound_", 6) != 0)
                        continue;
                    if (!item.second || !item.second[0])
                        continue;
                    params.m_sound_prefix = item.second;
                    warm->work.push_back(params);
                }

                m_sdk_snd_warm = warm;
                // Считаем задачу незавершённой уже здесь, на игровом потоке:
                // между AddTask и стартом задачи звук может быть снесён, и
                // счётчик, поднятый внутри задачи, этого промежутка не
                // закрывает. Опускается в самом конце задачи.
                sound_prefetch_begin();
                // Serialised on purpose: a squad going online at once would
                // otherwise post a task per stalker, and the file work of all
                // of them at the same time is felt on the game thread.
                stalker_voice_warmup::enqueue([warm]
                {
                    static Lock s_warm_lock;
                    ScopeLock scope(&s_warm_lock);

                    xr_vector<xr_string> names;
                    for (const auto& p : warm->work)
                    {
                        // CSoundManager::Destroy() nulls GEnv.Sound and then
                        // deletes the renderer, and this task holds nothing
                        // that keeps either alive - it only holds 'warm'. In
                        // the SDK the engine is stopped and restarted
                        // constantly, so a queued warm-up outliving the sound
                        // system is routine, and calling a virtual through the
                        // null pointer is an access violation on a worker with
                        // no context in the log.
                        //
                        // This closes the observed window, not the race: the
                        // pointer can still go null between the check and the
                        // call. The principled fix is to drain outstanding
                        // warm-ups before Destroy(); noted in doc/roadmap.md.
                        ISoundManager* const snd = GEnv.Sound;
                        if (!snd)
                            break;
                        // net157: уровень сносится - не трогаем FS (см.
                        // stalker_voice_warmup.h).
                        if (stalker_voice_warmup::cancel_requested())
                            break;

                        names.clear();
                        CSoundPlayer::CSoundCollection::enumerate(p, names);
                        for (const auto& n : names)
                            snd->prefetch(n.c_str());
                    }
                    warm->done.store(true, std::memory_order_release);
                    stalker_voice_warmup::finished();
                    sound_prefetch_end();
                });

                } // voice prefix present
            }
            else if (m_sdk_snd_warm->done.load(std::memory_order_acquire))
            {
                // Phase 2: build the collections. Every source is now cached,
                // so this is bookkeeping instead of file I/O.
                LoadSounds(cNameSect().c_str());
                m_sdk_snd_loaded = true;
                m_sdk_snd_warm.reset();
            }
        }
    }

    // Пока объект держат из SDK, его мозг молчит - он не выбирает врага, цель и
    // маршрут. Проверка стоит ТОЛЬКО в расписании и намеренно НЕ в UpdateCL:
    // кадровое обновление, кроме движения, обновляет ещё и пространственную
    // запись объекта, по которой рендер решает, попал ли он в кадр. Пропуская
    // UpdateCL целиком, я получил персонажа, исчезающего при повороте камеры -
    // запись оставалась в старом секторе.
    //
    // Но НЕ под скриптовым управлением. Там мозг и так молчит - расписание
    // зовёт ProcessScripts вместо Think, - а вместе с расписанием здесь
    // пропадало и всё остальное: очередь приказов (ProcessScripts) и
    // UpdateInventoryOwner, то есть CInventory::Update, который единственный
    // переключает активный слот. Лог показал: план планировщика стоит на
    // «show», предмет в слоте, next_slot выставлен, а active_slot не меняется
    // секундами - потому что Update не зовут. Так же «подойти» никогда не
    // завершалось, а «взять в руки» прятало старое и не доставало новое.
    if (level_game::sdk_held(ID()) && !GetScriptControl())
        return;
    START_PROFILE("stalker")
    START_PROFILE("stalker/schedule_update")
    VERIFY2(getEnabled() || PPhysicsShell(), cName().c_str());

    if (!CObjectHandler::planner().initialized())
    {
        START_PROFILE("stalker/client_update/object_handler")
        update_object_handler();
        STOP_PROFILE
    }
    //	if (Position().distance_to(Level().CurrentEntity()->Position()) <= 50.f)
    //		Msg				("[%6d][SH][%s]",Device.dwTimeGlobal,*cName());
    // Queue shrink
    VERIFY(_valid(Position()));
    u32 dwTimeCL = Level().timeServer() - net_interpolation_delay();
    // net767: как у CCustomMonster (net763) - у удалённого NET пуст до первого net_Import
    VERIFY(Remote() || !NET.empty());
    while ((NET.size() > 2) && (NET[1].dwTimeStamp < dwTimeCL))
        NET.pop_front();

    VERIFY(_valid(Position()));
    // *** general stuff
    float dt = float(DT) / 1000.f;

    // net116: марионетка не должна ни воспринимать, ни координировать группу.
    //
    // Флаг считался НИЖЕ этого блока, поэтому восприятие и групповой мозг
    // работали у всех, включая кукольных сталкеров: разделение касалось только
    // планирования (simulate). Клиент при этом ничего не решает - думать ему
    // нечем и незачем, - а работа делалась и выбрасывалась.
    //
    // На Call of Pripyat это перестало быть просто тратой: якоря (net114) дают
    // залп сразу сотен сталкеров и собак, и agent_manager().update() -
    // групповой мозг, ходящий по составу отряда и его врагам, - падает на
    // клиенте (ai_stalker.cpp:1376 в стеке). У хоста те же НПС, и он цел:
    // состав отряда у него согласован, а у куклы часть участников ещё не
    // приехала или уже уничтожается.
    const bool puppet = Remote() || (g_ai_stalker_remote != 0);

    if (g_Alive())
    {
        // Отложенные обратные вызовы анимации - это показ, а не решение.
        animation().play_delayed_callbacks();

        if (puppet)
            ++s_sense_skipped;
        else
            ++s_sense_calls;

        if (!puppet)
        {

#ifndef USE_SCHEDULER_IN_AGENT_MANAGER
            agent_manager().update();
#endif // USE_SCHEDULER_IN_AGENT_MANAGER

    //		bool			check = !!memory().enemy().selected();
#if 0 // def DEBUG
    		memory().visual().check_visibles();
#endif
            if (false && g_mt_config.test(mtAiVision))
                Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(this, &CCustomMonster::Exec_Visibility));
            else
            {
                START_PROFILE("stalker/schedule_update/vision")
                Exec_Visibility();
                STOP_PROFILE
            }

            START_PROFILE("stalker/schedule_update/memory")

            START_PROFILE("stalker/schedule_update/memory/process")
            process_enemies();
            STOP_PROFILE

            START_PROFILE("stalker/schedule_update/memory/update")
            memory().update(dt);
            STOP_PROFILE

            STOP_PROFILE
        }
    }

    // Марионетка: настоящий Remote() (мультиплеер) или все сталкеры по ключу
    // ai_stalker_remote. Ключ действует на биндер до inherited-вызова, потому
    // что именно там (CGameObject::shedule_Update) биндер и дёргается.
    // net116: флаг поднят выше, к блоку восприятия.

    // Приостановка обратимая и своя: если биндер приостановил кто-то другой
    // (SDK), его решение не трогаем и не снимаем.
    if (g_ai_stalker_remote != 0)
    {
        if (!m_binder_suspended_by_remote && !scriptBinder.suspended())
        {
            scriptBinder.suspend(true);
            m_binder_suspended_by_remote = true;
        }
    }
    else if (m_binder_suspended_by_remote)
    {
        scriptBinder.suspend(false);
        m_binder_suspended_by_remote = false;
    }
    if (m_binder_suspended_by_remote)
        ++s_binder_suspended_ticks;

    START_PROFILE("stalker/schedule_update/inherited")
    CEntityAlive::shedule_Update(DT);
    STOP_PROFILE

    if ((++s_ticks % 3000) == 0)
        report_side_census("watch");

    if (puppet)
    {
        playback_tick(DT);

        // Шов стороны симуляции. В одном процессе она тикает сразу за
        // клиентским тиком, тем же DT: часы общие до шага 9, где этот вызов
        // станет сокетом. Настоящий Remote() (мультиплеер) не считаем - за
        // него считает чужой сервер.
        if (g_ai_stalker_remote == 2 && !Remote())
            stalker_sim::tick(*this, DT);
    }
    else if (!character_physics_support()->knocked()) // net291: сбитый с ног не думает
    {
        simulate(DT);
    }
    VERIFY(_valid(Position()));

    START_PROFILE("stalker/schedule_update/inventory_owner")
    UpdateInventoryOwner(DT);
    STOP_PROFILE

    //#ifdef DEBUG
    //	if (psAI_Flags.test(aiALife)) {
    //		smart_cast<CSE_ALifeHumanStalker*>(ai().alife().objects().object(ID()))->check_inventory_consistency();
    //	}
    //#endif

    START_PROFILE("stalker/schedule_update/physics")
    VERIFY(_valid(Position()));
    m_pPhysics_support->in_shedule_Update(DT);
    VERIFY(_valid(Position()));
    STOP_PROFILE
    STOP_PROFILE
    STOP_PROFILE
}

float CAI_Stalker::Radius() const
{
    float R = inherited::Radius();
    IWeapon* W = smart_cast<IWeapon*>(inventory().ActiveItem());
    if (W)
        R += W->weapon_item().object().Radius();
    return R;
}

void CAI_Stalker::spawn_supplies()
{
    inherited::spawn_supplies();
    CObjectHandler::spawn_supplies();
}

// Сторона симуляции: всё, что решает, - схемы, планировщик, осязание,
// ключевой кадр в NET. Ровно бывшая ветка else в shedule_Update; здесь она
// вызывается либо оттуда же (ключ 0), либо через шов stalker_sim::tick
// (ключ 2). Единственное отличие от прежнего кода - биндер схем: при ключе он
// у клиента приостановлен, поэтому симуляция зовёт его сама и первым, как и
// было в цепочке inherited (там он стоял последним в CGameObject).
void CAI_Stalker::simulate(u32 DT)
{
    ++s_simulate_calls;

    if (m_binder_suspended_by_remote && !GEnv.isDedicatedServer)
        scriptBinder.update_from_simulation(DT);

    const float dt = float(DT) / 1000.f;
    const Fvector vNewPosition = Position();

    // here is monster AI call
    VERIFY(_valid(Position()));
    m_fTimeUpdateDelta = dt;

    Level().AIStats.Think.Begin();

    // Under script control the whole GOAP side is skipped - ProcessScripts()
    // runs instead of Think(), so no planner and no evaluator of this
    // stalker executes at all. Without this line a trace with no planner
    // activity in it is ambiguous between "the branch was never chosen" and
    // "the planner never ran", and those need different answers. Logged on
    // change only, so it costs a handful of lines per stalker per session.
    if (ai_trace::enabled())
    {
        const u8 control = GetScriptControl() ? 1 : 0;
        if (m_trace_control_state != control)
        {
            m_trace_control_state = control;
            ai_trace::note(this, "think_mode", "script_control=%u", u32(control));
        }
    }

    m_in_think = true;
    if (!Player() && OnServer())
    {
        // net189: схемы НПС (ТЧ: xr_logic.try_switch_to_another_section)
        // требуют db.actor, его ставит биндер актёра хоста (CActor::net_Spawn).
        // На бесголовом сервере порция спавна с НПС может прийти раньше
        // актёра - первый Think шёл при db.actor == nil (abort скрипта). В
        // одиночной игре актёр спавнится первым, здесь это не срабатывает.
    }
    else if (GetScriptControl())
        ProcessScripts();
    else
#ifdef DEBUG
        if (Device.dwFrame > (spawn_time() + g_AI_inactive_time))
#endif
    {
        ++s_think_calls;
        Think();
    }
    m_in_think = false;
    m_dwLastUpdateTime = Device.dwTimeGlobal;
    Level().AIStats.Think.End();
    VERIFY(_valid(Position()));

    // Трасса намерений: смена текущего действия верхнего планировщика. Это
    // то, по чему сравниваются прогоны "до/после" (ключ 0 против 2 на одном
    // сейве): не позиции и не время, а последовательность решений каждого
    // сталкера. Пишется только на смене, поэтому стоит копейки.
    if (ai_trace::enabled() && brain().initialized())
    {
        const u32 action = brain().current_action_id();
        if (action != m_trace_last_action)
        {
            m_trace_last_action = action;
            ai_trace::note(this, "intent", "action=%u", action);
        }
    }

    // Look and action streams
    if (conditions().health() > 0)
    {
        START_PROFILE("stalker/schedule_update/feel_touch")
        Fvector C;
        float R;
        Center(C);
        R = Radius();
        feel_touch_update(C, R);
        STOP_PROFILE
    }

    START_PROFILE("stalker/schedule_update/net_update")
    net_update uNext;
    uNext.dwTimeStamp = Level().timeServer();
    uNext.o_model = movement().m_body.current.yaw;
    uNext.o_torso = movement().m_head.current;
    uNext.p_pos = vNewPosition;
    uNext.fHealth = GetfHealth();
    NET.push_back(uNext);
    STOP_PROFILE
}

// Сторона проигрывания. Пока только учёт: интерполяция из NET и анимация из
// движения живут в CCustomMonster::UpdateCL и включаются настоящим Remote();
// в одном процессе объект общий, и позицию ему уже дала симуляция.
void CAI_Stalker::playback_tick(u32 /*DT*/)
{
    ++s_puppet_ticks;

    // Настоящая марионетка (Remote() - второй игрок): скорость для выбора
    // анимации ног считается по двум последним кадрам позы с хоста. Физический
    // контроллер у Remote() объект не ведёт, а без скорости standing() всегда
    // истинно и сталкер стоит, даже когда едет.
    if (!Remote())
        return;

    float speed = 0.f;
    if (NET.size() >= 2)
    {
        const net_update& A = NET[NET.size() - 2];
        const net_update& B = NET.back();
        const u32 dt = B.dwTimeStamp - A.dwTimeStamp;
        if (dt > 0 && B.dwTimeStamp > A.dwTimeStamp)
            speed = A.p_pos.distance_to(B.p_pos) * 1000.f / float(dt);
    }
    movement().set_remote_speed(speed);
    if (speed > 0.1f)
        ++s_puppet_moving_ticks;
}

namespace stalker_sim
{
void tick(CAI_Stalker& stalker, u32 DT) { stalker.simulate(DT); }
} // namespace stalker_sim

void CAI_Stalker::Think()
{
    START_PROFILE("stalker/schedule_update/think")
    u32 update_delta = Device.dwTimeGlobal - m_dwLastUpdateTime;

    START_PROFILE("stalker/schedule_update/think/brain")
    //	try {
    //		try {
    brain().update(update_delta);
//		}
#ifdef DEBUG
//		catch (const luabind::cast_failed &message) {
//			Msg						("! Expression \"%s\" from luabind::object to
//%s",message.what(),message.info().name());
// throw;
//		}
#endif
//		catch (const std::exception &message) {
//			Msg						("! Expression \"%s\"",message.what());
//			throw;
//		}
//		catch (...) {
//			Msg						("! unknown exception occured");
//			throw;
//		}
//	}
//	catch(...) {
#ifdef DEBUG
//		Msg						("! Last action being executed : %s",brain().current_action().m_action_name);
#endif
    //		brain().setup			(this);
    //		brain().update			(update_delta);
    //	}
    STOP_PROFILE

    START_PROFILE("stalker/schedule_update/think/movement")
    if (!g_Alive())
        return;

    //	try {
    movement().update(update_delta);
//	}
#if 0 // def DEBUG
	catch (const luabind::cast_failed& message) {
		Msg						("! Expression \"%s\" from luabind::object to %s",message.what(),message.info().name());
		movement().initialize	();
		movement().update		(update_delta);
		throw;
	}
	catch (const std::exception& message) {
		Msg						("! Expression \"%s\"",message.what());
		movement().initialize	();
		movement().update		(update_delta);
		throw;
	}
	catch (...) {
		Msg						("! unknown exception occured");
		movement().initialize	();
		movement().update		(update_delta);
		throw;
	}
#endif // DEBUG

    STOP_PROFILE
    STOP_PROFILE
}

void CAI_Stalker::SelectAnimation(const Fvector& view, const Fvector& move, float speed)
{
    if (!Device.Paused())
        animation().update();
}

const SRotation CAI_Stalker::Orientation() const { return (movement().m_head.current); }
const MonsterSpace::SBoneRotation& CAI_Stalker::head_orientation() const { return (movement().head_orientation()); }
// Audit of the remove_links protocol, measurement only.
//
// The engine already has a way to drop references to a dying object:
// net_Relcase fans out to sight, movement, the agent manager (corpses, enemies,
// explosives, locations, members, memory, brain) and physics. Step 5 is not
// about inventing handles - it is about finding where that protocol does not
// reach, and today's blockpost crash was one such place: nothing cleared
// stalker_movement_params::m_cover.
//
// So instead of reading the code and guessing, ask at the one moment when the
// answer is certain: right after the protocol has run for object O, does
// anything still point at O? Every line logged here is a hole, named.
//
// Off unless ai_trace is on, and it costs one walk of this stalker's own memory
// per destroyed object.
void CAI_Stalker::net_Relcase(IGameObject* O)
{
    inherited::net_Relcase(O);

    sight().remove_links(O);
    movement().remove_links(O);

    // Note for the audit: a dead stalker skips the agent manager entirely, so
    // its squad-side links to O are never dropped. Whether that matters is what
    // the 'alive=0' cases in the trace will show.
    const bool alive = !!g_Alive();

    if (alive)
    {
        // net122: менеджер отряда может отсутствовать, и это законно - его
        // заводит первый сталкер группы и сносит последний уходящий. Прежде
        // такой сталкер сюда просто не доходил; с якорями (net114) и отрядами
        // CoP (net117) их стало много, тройка team/squad/group у куклы
        // приезжает с хоста и меняется прямо на ходу, и поиск стал попадать в
        // группу без менеджера. agent_manager() защищён только VERIFY - в
        // релизе он пуст, и разыменование нуля дало вылет в CAgentManager::
        // remove_links, первая же строка (corpse()).
        if (has_agent_manager())
            agent_manager().remove_links(O);
        m_pPhysics_support->in_NetRelcase(O);
    }

    if (!ai_trace::enabled() || !O)
        return;

    static u32 s_leaks = 0;
    auto leak = [&](pcstr where)
    {
        ++s_leaks;
        if (s_leaks <= 200 || (s_leaks % 200) == 0)
            ai_trace::note(this, "relcase_leak", "where=%s;alive=%d;n=%u", where, alive ? 1 : 0, s_leaks);
    };

    // Denominator: without it "no leaks" cannot be told from "nobody died".
    static u32 s_calls = 0;
    ++s_calls;
    if (s_calls == 1 || (s_calls % 100) == 0)
        ai_trace::note(this, "relcase_check", "n=%u", s_calls);

    if (memory().enemy().selected() == O)
        leak("enemy.selected");

    if (movement().current_params().cover_fire_object() == O)
        leak("movement.cover_fire_object");

    // has_objects() перед каждым обходом: контейнеры памяти живут за
    // указателями, которые переставляются на общие контейнеры отряда, и до
    // этого момента нулевые. Первая версия этого аудита сама на этом и упала.
    if (memory().visual().has_objects())
        for (const auto& it : memory().visual().objects())
            if (it.m_object == O)
            {
                leak("memory.visual");
                break;
            }

    if (memory().sound().has_objects())
        for (const auto& it : memory().sound().objects())
            if (it.m_object == O)
            {
                leak("memory.sound");
                break;
            }

    if (memory().hit().has_objects())
        for (const auto& it : memory().hit().objects())
            if (it.m_object == O)
            {
                leak("memory.hit");
                break;
            }
}

CMovementManager* CAI_Stalker::create_movement_manager()
{
    return (m_movement_manager = xr_new<stalker_movement_manager_smart_cover>(this));
}

CSound_UserDataVisitor* CAI_Stalker::create_sound_visitor()
{
    return (m_sound_user_data_visitor = xr_new<CStalkerSoundDataVisitor>(this));
}

CMemoryManager* CAI_Stalker::create_memory_manager() { return (xr_new<CMemoryManager>(this, create_sound_visitor())); }
IFactoryObject* CAI_Stalker::_construct()
{
    m_pPhysics_support = xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etStalker, this);
    CCustomMonster::_construct();
    CObjectHandler::_construct();
    CStepManager::_construct();

    m_actor_relation_flags.zero();
    m_animation_manager = xr_new<CStalkerAnimationManager>(this);
    m_brain = xr_new<CStalkerPlanner>();
    m_sight_manager = xr_new<CSightManager>(this);
    m_weapon_shot_effector = xr_new<CWeaponShotEffector>();

    return (this);
}

bool CAI_Stalker::use_center_to_aim() const { return (!wounded() && (movement().body_state() != eBodyStateCrouch)); }
void CAI_Stalker::UpdateCamera()
{
    float new_range = eye_range, new_fov = eye_fov;
    Fvector temp = eye_matrix.k;
    if (g_Alive())
    {
        update_range_fov(
            new_range, new_fov, memory().visual().current_state().m_max_view_distance * eye_range, eye_fov);
        if (weapon_shot_effector().IsActive())
            temp = weapon_shot_effector_direction(temp);
    }

    g_pGameLevel->Cameras().Update(eye_matrix.c, temp, eye_matrix.j, new_fov, .75f, new_range, 0);
}

bool CAI_Stalker::can_attach(const CInventoryItem* inventory_item) const
{
    return (CObjectHandler::can_attach(inventory_item));
}

void CAI_Stalker::save(NET_Packet& packet)
{
    inherited::save(packet);
    CInventoryOwner::save(packet);
    brain().save(packet);
}

void CAI_Stalker::load(IReader& packet)
{
    inherited::load(packet);
    CInventoryOwner::load(packet);
    // net748: мозг - только у сервера. Его сохранение (client_data спавна) включает операторы и
    // оценщики, которые добавляют скрипты (биндер сталкера), а у клиента-марионетки биндеров нет:
    // планировщик короче, чтение уезжает и падает в IReader::r (переподключение к серверу, на котором
    // сталкеры уже сохранили client_data). Хвост пакета клиенту не нужен.
    if (Level().IsPuppetClient())
        return;
    brain().load(packet);
}

void CAI_Stalker::load_critical_wound_bones()
{
    fill_bones_body_parts("head", critical_wound_type_head);
    fill_bones_body_parts("torso", critical_wound_type_torso);
    fill_bones_body_parts("hand_left", critical_wound_type_hand_left);
    fill_bones_body_parts("hand_right", critical_wound_type_hand_right);
    fill_bones_body_parts("leg_left", critical_wound_type_leg_left);
    fill_bones_body_parts("leg_right", critical_wound_type_leg_right);
}

void CAI_Stalker::fill_bones_body_parts(LPCSTR bone_id, const ECriticalWoundType& wound_type)
{
    LPCSTR body_parts_section_id = pSettings->r_string(cNameSect(), "body_parts_section_id");
    VERIFY(body_parts_section_id);

    LPCSTR body_part_section_id = pSettings->r_string(body_parts_section_id, bone_id);
    VERIFY(body_part_section_id);

    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(kinematics);

    CInifile::Sect& body_part_section = pSettings->r_section(body_part_section_id);
    auto I = body_part_section.Data.cbegin();
    auto E = body_part_section.Data.cend();
    for (; I != E; ++I)
        m_bones_body_parts.emplace(kinematics->LL_BoneID((*I).first), u32(wound_type));
}

// net122: тот же поиск, но без разыменования нуля.
bool CAI_Stalker::has_agent_manager() const
{
    return Level().seniority_holder().team(g_Team()).squad(g_Squad()).group(g_Group()).has_agent_manager();
}

// net138: менеджеры памяти (звук, попадания, зрение) работают и на
// марионетке - их дёргает движок из SoundEvent_Dispatch/feel_touch, а не
// мозг сталкера, поэтому гейта по Remote() там нет и быть не должно. А
// тройка team/squad/group у куклы приезжает с хоста и меняется на ходу, и
// группа запросто оказывается без менеджера отряда (тот же случай, что
// net122). agent_manager() защищён только VERIFY - в Release он пуст, и
// agent_manager().member() даёт адрес около нуля. Вылет:
// CSoundMemoryManager::add() -> sound_memory_manager.cpp:277.
u64 CAI_Stalker::squad_mask() const
{
    // Без отряда - маска "все биты": так одиночка видит собственные записи
    // в памяти (CMemoryManager::update фильтрует их же маской), а не теряет
    // их, как было бы при нуле. Ноль в net135 означал другое - член не
    // зарегистрирован в существующем менеджере.
    if (!has_agent_manager())
        return u64(-1);

    return agent_manager().member().mask(this);
}

void CAI_Stalker::on_before_change_team()
{
    // net122: смена команды - ровно тот момент, когда тройка расходится, так
    // что здесь нулевой менеджер вероятнее всего.
    m_registered_in_combat_on_migration =
        has_agent_manager() && agent_manager().member().registered_in_combat(this);
}

void CAI_Stalker::on_after_change_team()
{
    if (!m_registered_in_combat_on_migration)
        return;

    // net122: в новой группе менеджера может не быть вовсе.
    if (has_agent_manager())
        agent_manager().member().register_in_combat(this);
}

float CAI_Stalker::shedule_Scale() const
{
    if (!sniper_update_rate())
        return (inherited::shedule_Scale());

    return (0.f);
}

void CAI_Stalker::aim_bone_id(shared_str const& bone_id)
{
    //	IKinematics				*kinematics = smart_cast<IKinematics*>(Visual());
    //	VERIFY2					(kinematics->LL_BoneID(bone_id) != BI_NONE, make_string("Cannot find bone %s",bone_id));
    m_aim_bone_id = bone_id;
}

shared_str const& CAI_Stalker::aim_bone_id() const { return (m_aim_bone_id); }
void aim_target(shared_str const& aim_bone_id, Fvector& result, const CGameObject* object)
{
    IKinematics* kinematics = smart_cast<IKinematics*>(object->Visual());
    VERIFY(kinematics);

    u16 bone_id = kinematics->LL_BoneID(aim_bone_id);
    VERIFY2(bone_id != BI_NONE, make_string("Cannot find bone %s", bone_id));

    Fmatrix const& bone_matrix = kinematics->LL_GetTransform(bone_id);
    Fmatrix final;
    final.mul_43(object->XFORM(), bone_matrix);
    result = final.c;
}

void CAI_Stalker::aim_target(Fvector& result, const CGameObject* object)
{
    VERIFY(m_aim_bone_id.size());

    ::aim_target(m_aim_bone_id, result, object);
}

bool CAI_Stalker::AlwaysTheCrow()
{
    VERIFY(character_physics_support());
    return (character_physics_support()->is_interactive_motion());
}

smart_cover::cover const* CAI_Stalker::get_current_smart_cover()
{
    if (movement().current_params().cover_id() != movement().target_params().cover_id())
        return 0;

    return movement().current_params().cover();
}

smart_cover::loophole const* CAI_Stalker::get_current_loophole()
{
    if (movement().current_params().cover_id() != movement().target_params().cover_id())
        return 0;

    if (movement().current_params().cover_loophole_id() != movement().target_params().cover_loophole_id())
        return 0;

    return movement().current_params().cover_loophole();
}

bool CAI_Stalker::can_fire_right_now()
{
    if (!ready_to_kill())
        return (false);

    VERIFY(best_weapon());
    IWeapon& best_weapon = *smart_cast<IWeapon*>(this->best_weapon()); // net1209
    return best_weapon.GetAmmoElapsed() > 0;
}

bool CAI_Stalker::unlimited_ammo() { return infinite_ammo() && CObjectHandler::planner().object().g_Alive(); }

void CAI_Stalker::ResetBoneProtections(pcstr imm_sect, pcstr bone_sect)
{
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    CInifile* ini = pKinematics->LL_UserData();
    if (ini)
    {
        if (imm_sect || ini->section_exist("immunities"))
        {
            imm_sect = imm_sect ? imm_sect : ini->r_string("immunities", "immunities_sect");
            conditions().LoadImmunities(imm_sect, pSettings);
        }

        if (bone_sect || ini->line_exist("bone_protection", "bones_protection_sect"))
        {
            bone_sect = ini->r_string("bone_protection", "bones_protection_sect");
            m_boneHitProtection->reload(bone_sect, pKinematics);
        }
    }
}

// net1249 (G1b.17): методы CAI_Stalker с телами в домене - через stalker_alife_hooks
bool CAI_Stalker::can_take(CInventoryItem const* item) { return (this->*stalker_alife_hooks.can_take)(item); }
void CAI_Stalker::on_after_take(const CGameObject* object) { (this->*stalker_alife_hooks.on_after_take)(object); }
bool CAI_Stalker::AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const { return (this->*stalker_alife_hooks.AllowItemToTrade)(item, place); }
XRGAMEPLAY_DATA stalker_alife_hooks_t stalker_alife_hooks{}; // net1249 (G1b.17): экземпляр (здесь - заголовку сталкера нужен pch_script)
XRGAMEPLAY_DATA stalker_talk::hooks_t stalker_talk::hooks{}; // net1250 (G1b.18): экземпляр таблицы

#ifdef DEBUG
// net1251 (G1b.19): отладка сталкера - тела в домене (ai_stalker_debug.cpp), вызов через таблицу
XRGAMEPLAY_DATA stalker_debug_hooks_t stalker_debug_hooks{};
void CAI_Stalker::OnHUDDraw(u32 context_id, CCustomHUD* hud, IRenderable* root) { (this->*stalker_debug_hooks.OnHUDDraw)(context_id, hud, root); }
void CAI_Stalker::OnRender() { (this->*stalker_debug_hooks.OnRender)(); }
void CAI_Stalker::debug_text() { (this->*stalker_debug_hooks.debug_text)(); }
void CAI_Stalker::dbg_draw_vision() { (this->*stalker_debug_hooks.dbg_draw_vision)(); }
void CAI_Stalker::dbg_draw_visibility_rays() { (this->*stalker_debug_hooks.dbg_draw_visibility_rays)(); }
void restore_actor() { stalker_debug_hooks.restore_actor(); }
void try_change_current_entity() { stalker_debug_hooks.try_change_current_entity(); }
#endif
