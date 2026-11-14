#include "StdAfx.h"
#include "Engine/xrEngine/XR_IOConsole.h"
#include "CustomZone.h"
#include "entities/clsid_game.h" // net1295
#include "zone_component.h" // net1239
#include "physics/character/CharacterPhysicsSupport.h"
#include "physics/character/PHMovementControl.h"
#include "objects/base/bp_check.h" // net1302
#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "actor/Actor.h"
#include "effects/ParticlesObject.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "Engine/xrEngine/LightAnimLibrary.h"
#include "level/Level.h"
#include "game/game_cl_base.h"
#include "Engine/xrEngine/IGame_Persistent.h"
#include "Engine/xrEngine/xr_collide_form.h"
#include "items/artefacts/Artefact.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "effects/zone_effector.h"
#include "objects/physics/BreakableObject.h"
#include "level/GamePersistent.h"
#include "Engine/xrEngine/ObjectAnimator.h" // net1316

//////////////////////////////////////////////////////////////////////////
#define PREFETCHED_ARTEFACTS_NUM 1	//количество предварительно проспавненых артефактов
#define WIND_RADIUS (4 * Radius()) //расстояние до актера, когда появляется ветер
#define FASTMODE_DISTANCE (50.f) // distance to camera from sphere, when zone switches to fast update sequence

CCustomZone::CCustomZone(void)
{
    m_zone_flags.zero();

    m_zone_data->max_power = 100.f;
    m_zone_data->attenuation = 1.f;
    m_zone_data->effective_radius = 1.0f;
    m_zone_flags.set(eZoneIsActive, FALSE);
    m_zone_data->hit_type = ALife::eHitTypeWound;
    m_pIdleParticles = NULL;
    m_pLight = NULL;
    m_pIdleLight = NULL;
    m_pIdleLAnim = NULL;

    m_StateTime.resize(eZoneStateMax);
    for (int i = 0; i < eZoneStateMax; i++)
        m_StateTime[i] = 0;

    m_dwAffectFrameNum = 0;
    m_fArtefactSpawnProbability = 0.f;
    m_fThrowOutPower = 0.f;
    m_fArtefactSpawnHeight = 0.f;
    m_fBlowoutWindPowerMax = m_fStoreWindPower = 0.f;
    m_fDistanceToCurEntity = flt_max;
    m_ef_weapon_type = u32(-1);
    m_owner_id = u32(-1);

    m_actor_effector = NULL;
    m_zone_flags.set(eIdleObjectParticlesDontStop, FALSE);
    m_zone_flags.set(eBlowoutWindActive, FALSE);
    m_zone_flags.set(eFastMode, TRUE);

    m_eZoneState = eZoneStateIdle;
}

CCustomZone::~CCustomZone(void)
{
    xr_delete(m_motion); // net1316
    destroy_zone_kind(); // net1317
    campfire_destroy(); // net1327
    gravi_destroy(); // net1335
    visual_destroy(); // net1336
    m_idle_sound.destroy();
    m_accum_sound.destroy();
    m_awaking_sound.destroy();
    m_blowout_sound.destroy();
    m_hit_sound.destroy();
    m_entrance_sound.destroy();
    m_ArtefactBornSound.destroy();

    xr_delete(m_actor_effector);
}

void CCustomZone::Load(LPCSTR section)
{
    inherited::Load(section);

    load_zone_kind(section); // net1296
    campfire_load(); // net1327
    m_no_gravity = pSettings->read_if_exists<bool>(section, "no_gravity",
        CLS_ID == CLSID_Z_NOGRAVITY || CLS_ID == xray::make_clsid("ZS_NGRAV")); // net1295
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp))
            m_no_gravity = pSettings->read_if_exists<bool>(bp, "zone.no_gravity", m_no_gravity);
    }

    m_iDisableHitTime = pSettings->r_s32(section, "disable_time");
    m_iDisableHitTimeSmall = pSettings->r_s32(section, "disable_time_small");
    m_iDisableIdleTime = pSettings->r_s32(section, "disable_idle_time");
    m_fHitImpulseScale = pSettings->r_float(section, "hit_impulse_scale");
    m_zone_data->effective_radius = pSettings->r_float(section, "effective_radius");
    m_zone_data->hit_type = ALife::g_tfString2HitType(pSettings->r_string(section, "hit_type"));

    m_zone_flags.set(eIgnoreNonAlive, pSettings->r_bool(section, "ignore_nonalive"));
    m_zone_flags.set(eIgnoreSmall, pSettings->r_bool(section, "ignore_small"));
    m_zone_flags.set(eIgnoreArtefact, pSettings->r_bool(section, "ignore_artefacts"));
    m_zone_flags.set(eVisibleByDetector, pSettings->read_if_exists<bool>(section, "visible_by_detector", false));

    //загрузить времена для зоны
    m_StateTime[eZoneStateIdle] = -1;
    m_StateTime[eZoneStateAwaking] = pSettings->r_s32(section, "awaking_time");
    m_StateTime[eZoneStateBlowout] = pSettings->r_s32(section, "blowout_time");
    m_StateTime[eZoneStateAccumulate] = pSettings->r_s32(section, "accamulate_time");
    apply_zone_blueprint(); // net1239; net1272: после времён состояний - их тоже переопределяет блюпринт

    //////////////////////////////////////////////////////////////////////////
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= (STYPE_COLLIDEABLE | STYPE_SHAPE);
    //////////////////////////////////////////////////////////////////////////

    LPCSTR sound_str = NULL;

    if (pSettings->line_exist(section, "idle_sound"))
    {
        sound_str = pSettings->r_string(section, "idle_sound");
        m_idle_sound.create(sound_str, st_Effect, sg_SourceType);
    }

    if (pSettings->line_exist(section, "accum_sound"))
    {
        sound_str = pSettings->r_string(section, "accum_sound");
        m_accum_sound.create(sound_str, st_Effect, sg_SourceType);
    }
    if (pSettings->line_exist(section, "awake_sound"))
    {
        sound_str = pSettings->r_string(section, "awake_sound");
        m_awaking_sound.create(sound_str, st_Effect, sg_SourceType);
    }

    if (pSettings->line_exist(section, "blowout_sound"))
    {
        sound_str = pSettings->r_string(section, "blowout_sound");
        m_blowout_sound.create(sound_str, st_Effect, sg_SourceType);
    }

    if (pSettings->line_exist(section, "hit_sound"))
    {
        sound_str = pSettings->r_string(section, "hit_sound");
        m_hit_sound.create(sound_str, st_Effect, sg_SourceType);
    }

    if (pSettings->line_exist(section, "entrance_sound"))
    {
        sound_str = pSettings->r_string(section, "entrance_sound");
        m_entrance_sound.create(sound_str, st_Effect, sg_SourceType);
    }

    if (pSettings->line_exist(section, "idle_particles"))
        m_sIdleParticles = pSettings->r_string(section, "idle_particles");
    if (pSettings->line_exist(section, "blowout_particles"))
        m_sBlowoutParticles = pSettings->r_string(section, "blowout_particles");

    m_bBlowoutOnce = FALSE;
    if (pSettings->line_exist(section, "blowout_once"))
        m_bBlowoutOnce = pSettings->r_bool(section, "blowout_once");

    if (pSettings->line_exist(section, "accum_particles"))
        m_sAccumParticles = pSettings->r_string(section, "accum_particles");

    if (pSettings->line_exist(section, "awake_particles"))
        m_sAwakingParticles = pSettings->r_string(section, "awake_particles");

    if (pSettings->line_exist(section, "entrance_small_particles"))
        m_sEntranceParticlesSmall = pSettings->r_string(section, "entrance_small_particles");
    if (pSettings->line_exist(section, "entrance_big_particles"))
        m_sEntranceParticlesBig = pSettings->r_string(section, "entrance_big_particles");

    if (pSettings->line_exist(section, "hit_small_particles"))
        m_sHitParticlesSmall = pSettings->r_string(section, "hit_small_particles");
    if (pSettings->line_exist(section, "hit_big_particles"))
        m_sHitParticlesBig = pSettings->r_string(section, "hit_big_particles");

    if (pSettings->line_exist(section, "idle_small_particles"))
        m_sIdleObjectParticlesBig = pSettings->r_string(section, "idle_big_particles");

    if (pSettings->line_exist(section, "idle_big_particles"))
        m_sIdleObjectParticlesSmall = pSettings->r_string(section, "idle_small_particles");

    if (pSettings->line_exist(section, "idle_particles_dont_stop"))
        m_zone_flags.set(eIdleObjectParticlesDontStop, pSettings->r_bool(section, "idle_particles_dont_stop"));

    if (pSettings->line_exist(section, "postprocess"))
    {
        m_actor_effector = xr_new<CZoneEffector>();
        m_actor_effector->Load(pSettings->r_string(section, "postprocess"));
    };

    if (pSettings->line_exist(section, "bolt_entrance_particles"))
    {
        m_sBoltEntranceParticles = pSettings->r_string(section, "bolt_entrance_particles");
        m_zone_flags.set(eBoltEntranceParticles, (m_sBoltEntranceParticles.size() != 0));
    }

    if (pSettings->line_exist(section, "blowout_particles_time"))
    {
        m_dwBlowoutParticlesTime = pSettings->r_u32(section, "blowout_particles_time");
        if (s32(m_dwBlowoutParticlesTime) > m_StateTime[eZoneStateBlowout])
        {
            m_dwBlowoutParticlesTime = m_StateTime[eZoneStateBlowout];
#ifndef MASTER_GOLD
            Msg("! ERROR: invalid 'blowout_particles_time' in '%s'", section);
#endif // #ifndef MASTER_GOLD
        }
    }
    else
        m_dwBlowoutParticlesTime = 0;

    if (pSettings->line_exist(section, "blowout_light_time"))
    {
        m_dwBlowoutLightTime = pSettings->r_u32(section, "blowout_light_time");
        if (s32(m_dwBlowoutLightTime) > m_StateTime[eZoneStateBlowout])
        {
            m_dwBlowoutLightTime = m_StateTime[eZoneStateBlowout];
#ifndef MASTER_GOLD
            Msg("! ERROR: invalid 'blowout_light_time' in '%s'", section);
#endif // #ifndef MASTER_GOLD
        }
    }
    else
        m_dwBlowoutLightTime = 0;

    if (pSettings->line_exist(section, "blowout_sound_time"))
    {
        m_dwBlowoutSoundTime = pSettings->r_u32(section, "blowout_sound_time");
        if (s32(m_dwBlowoutSoundTime) > m_StateTime[eZoneStateBlowout])
        {
            m_dwBlowoutSoundTime = m_StateTime[eZoneStateBlowout];
#ifndef MASTER_GOLD
            Msg("! ERROR: invalid 'blowout_sound_time' in '%s'", section);
#endif // #ifndef MASTER_GOLD
        }
    }
    else
        m_dwBlowoutSoundTime = 0;

    if (pSettings->line_exist(section, "blowout_explosion_time"))
    {
        m_dwBlowoutExplosionTime = pSettings->r_u32(section, "blowout_explosion_time");
        if (s32(m_dwBlowoutExplosionTime) > m_StateTime[eZoneStateBlowout])
        {
            m_dwBlowoutExplosionTime = m_StateTime[eZoneStateBlowout];
#ifndef MASTER_GOLD
            Msg("! ERROR: invalid 'blowout_explosion_time' in '%s'", section);
#endif // #ifndef MASTER_GOLD
        }
    }
    else
        m_dwBlowoutExplosionTime = 0;

    m_zone_flags.set(eBlowoutWind, pSettings->r_bool(section, "blowout_wind"));
    if (m_zone_flags.test(eBlowoutWind))
    {
        m_dwBlowoutWindTimeStart = pSettings->r_u32(section, "blowout_wind_time_start");
        m_dwBlowoutWindTimePeak = pSettings->r_u32(section, "blowout_wind_time_peak");
        m_dwBlowoutWindTimeEnd = pSettings->r_u32(section, "blowout_wind_time_end");
        R_ASSERT(m_dwBlowoutWindTimeStart < m_dwBlowoutWindTimePeak);
        R_ASSERT(m_dwBlowoutWindTimePeak < m_dwBlowoutWindTimeEnd);

        if ((s32)m_dwBlowoutWindTimeEnd < m_StateTime[eZoneStateBlowout])
        {
            m_dwBlowoutWindTimeEnd = u32(m_StateTime[eZoneStateBlowout] - 1);
#ifndef MASTER_GOLD
            Msg("! ERROR: invalid 'blowout_wind_time_end' in '%s'", section);
#endif // #ifndef MASTER_GOLD
        }

        m_fBlowoutWindPowerMax = pSettings->r_float(section, "blowout_wind_power");
    }

    //загрузить параметры световой вспышки от взрыва
    m_zone_flags.set(eBlowoutLight, pSettings->r_bool(section, "blowout_light"));
    if (m_zone_flags.test(eBlowoutLight))
    {
        sscanf(
            pSettings->r_string(section, "light_color"), "%f,%f,%f", &m_LightColor.r, &m_LightColor.g, &m_LightColor.b);
        m_fLightRange = pSettings->r_float(section, "light_range");
        m_fLightTime = pSettings->r_float(section, "light_time");
        m_fLightTimeLeft = 0;

        m_fLightHeight = pSettings->r_float(section, "light_height");
    }

    //загрузить параметры idle подсветки
    m_zone_flags.set(eIdleLight, pSettings->r_bool(section, "idle_light"));
    if (m_zone_flags.test(eIdleLight))
    {
        m_fIdleLightRange = pSettings->r_float(section, "idle_light_range");
        m_fIdleLightRangeDelta = pSettings->read_if_exists<float>(section, "idle_light_range_delta", 0.25f);
        LPCSTR light_anim = pSettings->r_string(section, "idle_light_anim");
        m_pIdleLAnim = LALib.FindItem(light_anim);
        m_fIdleLightHeight = pSettings->r_float(section, "idle_light_height");
        m_zone_flags.set(eIdleLightVolumetric, pSettings->read_if_exists<bool>(section, "idle_light_volumetric", false));
        m_zone_flags.set(eIdleLightShadow, pSettings->read_if_exists<bool>(section, "idle_light_shadow", true));
        m_zone_flags.set(eIdleLightR1, pSettings->read_if_exists<bool>(section, "idle_light_r1", true));
    }

    //загрузить параметры для разбрасывания артефактов
    m_zone_flags.set(eSpawnBlowoutArtefacts, pSettings->read_if_exists<bool>(section, "spawn_blowout_artefacts", false));
    if (m_zone_flags.test(eSpawnBlowoutArtefacts))
    {
        m_fArtefactSpawnProbability = pSettings->r_float(section, "artefact_spawn_probability");
        if (pSettings->line_exist(section, "artefact_spawn_particles"))
            m_sArtefactSpawnParticles = pSettings->r_string(section, "artefact_spawn_particles");
        else
            m_sArtefactSpawnParticles = nullptr;

        if (pSettings->line_exist(section, "artefact_born_sound"))
        {
            sound_str = pSettings->r_string(section, "artefact_born_sound");
            m_ArtefactBornSound.create(sound_str, st_Effect, sg_SourceType);
        }

        m_fThrowOutPower = pSettings->r_float(section, "throw_out_power");
        m_fArtefactSpawnHeight = pSettings->r_float(section, "artefact_spawn_height");

        cpcstr l_caParameters = pSettings->r_string(section, "artefacts");
        u32 m_wItemCount = (u32)_GetItemCount(l_caParameters);
        R_ASSERT2(!(m_wItemCount & 1), "Invalid number of parameters in string 'artefacts' in the 'system.ltx'!");
        m_wItemCount /= 1;

        m_ArtefactSpawn.clear();
        string512 l_caBuffer;

        float total_probability = 0.f;

        m_ArtefactSpawn.resize(m_wItemCount);
        for (u32 i = 0; i < m_wItemCount; ++i)
        {
            ARTEFACT_SPAWN& artefact_spawn = m_ArtefactSpawn[i];
            artefact_spawn.section = _GetItem(l_caParameters, i << 1, l_caBuffer);
            artefact_spawn.probability = (float)atof(_GetItem(l_caParameters, (i << 1) | 1, l_caBuffer));
            total_probability += artefact_spawn.probability;
        }

        R_ASSERT3(!fis_zero(total_probability), "The probability of artefact spawn is zero!", cName().c_str());
        //нормализировать вероятности
        for (auto& i : m_ArtefactSpawn)
        {
            i.probability = i.probability / total_probability;
        }
    }

    bool use = !!READ_IF_EXISTS(pSettings, r_bool, section, "use_secondary_hit", false);
    m_zone_flags.set(eUseSecondaryHit, use);
    if (use)
        m_fSecondaryHitPower = pSettings->r_float(section, "secondary_hit_power");

    m_ef_anomaly_type = pSettings->r_u32(section, "ef_anomaly_type");
    m_ef_weapon_type = pSettings->r_u32(section, "ef_weapon_type");

    m_zone_flags.set(eAffectPickDOF, pSettings->read_if_exists<bool>(section, "pick_dof_effector", false));
}

bool CCustomZone::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return (FALSE);

    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeCustomZone* Z = smart_cast<CSE_ALifeCustomZone*>(e);
    VERIFY(Z);

    m_zone_data->max_power = pSettings->read_if_exists<float>(cNameSect(), "max_start_power", Z->m_maxPower);
    m_zone_data->attenuation = pSettings->r_float(cNameSect(), "attenuation");
    apply_zone_blueprint(); // net1239: сила/затухание читаются здесь - блюпринт поверх
    m_owner_id = Z->m_owner_id;
    if (m_owner_id != u32(-1))
        m_ttl = Device.dwTimeGlobal + 40000; // 40 sec
    else
        m_ttl = u32(-1);

    if (!IsGameTypeSingle())
        m_zone_flags.set(eSpawnBlowoutArtefacts, false);

    m_TimeToDisable = Z->m_disabled_time * 1000;
    m_TimeToEnable = Z->m_enabled_time * 1000;
    m_TimeShift = Z->m_start_time_shift * 1000;
    m_StartTime = Device.dwTimeGlobal;
    m_zone_flags.set(eUseOnOffTime, (m_TimeToDisable != 0) && (m_TimeToEnable != 0));

    //добавить источники света
    const bool br1 = GEnv.Render->GenerationIsR1();
    const bool render_ver_allowed = !br1 || (br1 && m_zone_flags.test(eIdleLightR1));

    if (m_zone_flags.test(eIdleLight) && render_ver_allowed)
    {
        m_pIdleLight = GEnv.Render->light_create();
        m_pIdleLight->set_shadow(m_zone_flags.test(eIdleLightShadow));

        if (m_zone_flags.test(eIdleLightVolumetric))
        {
            // m_pIdleLight->set_type				(IRender_Light::SPOT);
            m_pIdleLight->set_volumetric(true);
        }
    }
    else
        m_pIdleLight = NULL;

    if (m_zone_flags.test(eBlowoutLight))
    {
        m_pLight = GEnv.Render->light_create();
        m_pLight->set_shadow(true);
    }
    else
        m_pLight = NULL;

    setEnabled(TRUE);

    PlayIdleParticles();

    m_iPreviousStateTime = m_iStateTime = 0;

    m_dwLastTimeMoved = Device.dwTimeGlobal;
    m_vPrevPos.set(Position());

    if (spawn_ini() && spawn_ini()->line_exist("fast_mode", "always_fast"))
    {
        m_zone_flags.set(eAlwaysFastmode, spawn_ini()->r_bool("fast_mode", "always_fast"));
    }
    if (m_gravi) // net1335
        gravi_spawn();
    visual_spawn(e); // net1336: зона с моделью (серверный CSE_ALifeZoneVisual)
    // net1316 (G4.30): путь движения из серверного объекта (бывший CTorridZone::net_Spawn)
    if (CSE_ALifeTorridZone* torrid = smart_cast<CSE_ALifeTorridZone*>(e))
    {
        if (!m_motion)
            m_motion = xr_new<CObjectAnimator>();
        m_motion->Load(torrid->get_motion());
        m_motion->Play(true);
    }
    return (TRUE);
}

void CCustomZone::net_Destroy()
{
    if (m_gravi) // net1335
        gravi_net_destroy(true);
    StopIdleParticles();

    inherited::net_Destroy();

    StopWind();

    m_pLight.destroy();
    m_pIdleLight.destroy();

    CParticlesObject::Destroy(m_pIdleParticles);

    if (m_actor_effector)
        m_actor_effector->Stop();

    auto i = m_ObjectInfoMap.begin();
    auto e = m_ObjectInfoMap.end();
    for (; e != i; ++i)
        exit_Zone(*i);
    m_ObjectInfoMap.clear();
    if (m_gravi) // net1335
        gravi_net_destroy(false);
}

void CCustomZone::net_Import(NET_Packet& P) { inherited::net_Import(P); }
void CCustomZone::net_Export(NET_Packet& P) { inherited::net_Export(P); }
bool CCustomZone::IdleState()
{
    UpdateOnOffState();
    if (m_gravi) // net1335: в покое неживое покачивается телекинезом
        gravi_idle();

    return false;
}

bool CCustomZone::AwakingState()
{
    if (m_iStateTime >= m_StateTime[eZoneStateAwaking])
    {
        SwitchZoneState(eZoneStateBlowout);
        return true;
    }
    return false;
}

bool CCustomZone::BlowoutState()
{
    bool result = false;
    if (m_iStateTime >= m_StateTime[eZoneStateBlowout])
    {
        SwitchZoneState(eZoneStateAccumulate);
        if (m_bBlowoutOnce)
        {
            ZoneDisable();
        }

        result = true;
    }
    // net1296: бывшие CMosquitoBald::BlowoutState и CRadioactiveZone::BlowoutState
    if (m_kind == zone_kind::mosquito)
    {
        if (!result)
        {
            m_bLastBlowoutUpdate = false;
            UpdateBlowout();
        }
        else if (!m_bLastBlowoutUpdate)
        {
            m_bLastBlowoutUpdate = true;
            UpdateBlowout();
        }
    }
    else if ((m_kind == zone_kind::radioactive || m_kind == zone_kind::hairs) && !result) // net1306: и CHairsZone
        UpdateBlowout();
    else if (m_kind == zone_kind::ameba) // net1317: бывший CAmebaZone::BlowoutState - бьёт всех внутри каждый такт
    {
        if (!result)
            UpdateBlowout();
        for (SZoneObjectInfo& it : m_ObjectInfoMap)
            Affect(&it);
    }
    if (m_gravi) // net1335: бывшие CBaseGraviZone::BlowoutState и CMincer::BlowoutState
        gravi_blowout();
    return result;
}
bool CCustomZone::AccumulateState()
{
    if (m_iStateTime >= m_StateTime[eZoneStateAccumulate])
    {
        if (m_zone_flags.test(eZoneIsActive))
            SwitchZoneState(eZoneStateBlowout);
        else
            SwitchZoneState(eZoneStateIdle);

        return true;
    }
    return false;
}
void CCustomZone::UpdateWorkload(u32 dt)
{
    update_workload_states(dt);
    if (m_motion) // net1316: бывший CTorridZone::UpdateWorkload
    {
        m_motion->Update(float(dt) / 1000.f);
        XFORM().set(m_motion->XFORM());
        OnMove();
    }
    if (m_campfire) // net1327: бывший CZoneCampfire::UpdateWorkload
        campfire_workload();
}

void CCustomZone::update_workload_states(u32 dt)
{
    check_expectations(); // net1302
    if (m_kind == zone_kind::radioactive) // net1296: бывший CRadioactiveZone::UpdateWorkload (мультиплеер)
        radioactive_update_mp(dt);
    if (m_no_gravity) // net1295: зона невесомости - без цикла состояний (как CNoGravityZone)
    {
        for (SZoneObjectInfo& io : m_ObjectInfoMap)
            switch_gravity(io, false);
        return;
    }
    m_iPreviousStateTime = m_iStateTime;
    m_iStateTime += (int)dt;

    if (!IsEnabled())
    {
        if (m_actor_effector)
            m_actor_effector->Stop();
        return;
    };

    UpdateIdleLight();

    switch (m_eZoneState)
    {
    case eZoneStateIdle: IdleState(); break;
    case eZoneStateAwaking: AwakingState(); break;
    case eZoneStateBlowout: BlowoutState(); break;
    case eZoneStateAccumulate: AccumulateState(); break;
    case eZoneStateDisabled: break;
    default: NODEFAULT;
    }

    if (Level().CurrentEntity())
    {
        Fvector P = Device.vCameraPosition;
        P.y -= 0.9f;
        float radius = 1.0f;
        CalcDistanceTo(P, m_fDistanceToCurEntity, radius);

        if (m_actor_effector)
        {
            m_actor_effector->Update(m_fDistanceToCurEntity, radius, m_zone_data->hit_type);
        }
    }

    if (m_pLight && m_pLight->get_active())
        UpdateBlowoutLight();

    if (m_zone_flags.test(eUseSecondaryHit) && m_eZoneState != eZoneStateIdle && m_eZoneState != eZoneStateDisabled)
    {
        UpdateSecondaryHit();
    }
}

// called only in "fast-mode"
void CCustomZone::UpdateCL()
{
    inherited::UpdateCL();
    if (m_zone_flags.test(eFastMode))
        UpdateWorkload(Device.dwTimeDelta);
    if (m_gravi) // net1335: поле для GPU-частиц
        gravi_update_cl();
}

// called as usual
void CCustomZone::shedule_Update(u32 dt)
{
    if (m_campfire) // net1327: бывший CZoneCampfire::shedule_Update (до базового)
        campfire_shedule(dt);
    m_zone_flags.set(eZoneIsActive, FALSE);

    if (IsEnabled())
    {
        const Fsphere& s = GetCForm()->getSphere();
        Fvector P;
        XFORM().transform_tiny(P, s.P);

        // update
        feel_touch_update(P, s.R);

        //пройтись по всем объектам в зоне
        //и проверить их состояние
        for (auto it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
        {
            CGameObject* pObject = (*it).object;
            if (!pObject)
                continue;
            CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(pObject);
            SZoneObjectInfo& info = (*it);

            info.dw_time_in_zone += dt;

            if ((!info.small_object && m_iDisableHitTime != -1 && (int)info.dw_time_in_zone > m_iDisableHitTime) ||
                (info.small_object && m_iDisableHitTimeSmall != -1 &&
                    (int)info.dw_time_in_zone > m_iDisableHitTimeSmall))
            {
                if (!pEntityAlive || !pEntityAlive->g_Alive())
                    info.zone_ignore = true;
            }
            if (m_iDisableIdleTime != -1 && (int)info.dw_time_in_zone > m_iDisableIdleTime)
            {
                if (!pEntityAlive || !pEntityAlive->g_Alive())
                    StopObjectIdleParticles(pObject);
            }

            //если есть хотя бы один не дисабленый объект, то
            //зона считается активной
            if (info.zone_ignore == false)
                m_zone_flags.set(eZoneIsActive, TRUE);
        }

        if (eZoneStateIdle == m_eZoneState)
            CheckForAwaking();

        inherited::shedule_Update(dt);

        // check "fast-mode" border
        float cam_distance = Device.vCameraPosition.distance_to(P) - s.R;

        if (cam_distance > FASTMODE_DISTANCE && !m_zone_flags.test(eAlwaysFastmode))
            o_switch_2_slow();
        else
            o_switch_2_fast();

        if (!m_zone_flags.test(eFastMode))
            UpdateWorkload(dt);
    };

    UpdateOnOffState();

    if (!IsGameTypeSingle() && Local())
    {
        if (Device.dwTimeGlobal > m_ttl)
            DestroyObject();
    }
    if (m_gravi) // net1335
        gravi_shedule();
    if (m_motion) // net1316: звуки за движущейся зоной (бывший CTorridZone::shedule_Update)
    {
        for (ref_sound* snd : {&m_idle_sound, &m_blowout_sound, &m_hit_sound, &m_entrance_sound})
            if (snd->_feedback())
                snd->set_position(XFORM().c);
    }
}

void CCustomZone::CheckForAwaking()
{
    if (m_kind == zone_kind::hairs) // net1306: бывший CHairsZone::CheckForAwaking - будит только движение быстрее порога
    {
        for (SZoneObjectInfo& io : m_ObjectInfoMap)
        {
            CEntityAlive* pEnt = io.object ? smart_cast<CEntityAlive*>(io.object) : nullptr;
            if (pEnt && pEnt->character_physics_support()->movement()->GetVelocityActual() > m_min_speed_to_react)
            {
                SwitchZoneState(eZoneStateAwaking);
                return;
            }
        }
        return;
    }
    if (m_zone_flags.test(eZoneIsActive) && eZoneStateIdle == m_eZoneState)
        SwitchZoneState(eZoneStateAwaking);
}

void CCustomZone::feel_touch_new(IGameObject* O)
{
    //	if(smart_cast<CActor*>(O) && O == Level().CurrentEntity())
    //					m_pLocalActor	= smart_cast<CActor*>(O);

    CGameObject* pGameObject = smart_cast<CGameObject*>(O);
    CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(pGameObject);
    CArtefact* pArtefact = smart_cast<CArtefact*>(pGameObject);

    SZoneObjectInfo object_info;
    object_info.object = pGameObject;

    if (pEntityAlive && pEntityAlive->g_Alive())
        object_info.nonalive_object = false;
    else
        object_info.nonalive_object = true;

    if (pGameObject->Radius() < SMALL_OBJECT_RADIUS)
        object_info.small_object = true;
    else
        object_info.small_object = false;

    if ((object_info.small_object && m_zone_flags.test(eIgnoreSmall)) ||
        (object_info.nonalive_object && m_zone_flags.test(eIgnoreNonAlive)) ||
        (pArtefact && m_zone_flags.test(eIgnoreArtefact)))
        object_info.zone_ignore = true;
    else
        object_info.zone_ignore = false;
    enter_Zone(object_info);
    m_ObjectInfoMap.push_back(object_info);

    gameplay::component_event ev{gameplay::component_event::zone_enter}; // net1239 (G2.18)
    ev.other = O;
    component_event(ev);

    if (IsEnabled())
    {
        PlayEntranceParticles(pGameObject);
        PlayObjectIdleParticles(pGameObject);
    }
    // net1296: бывший CRadioactiveZone::feel_touch_new - в мультиплеере актёру сразу нулевой хит (показ радиации)
    if (m_kind == zone_kind::radioactive && GameID() != eGameIDSingle && smart_cast<CActor*>(O))
        CreateHit(O->ID(), ID(), Fvector().set(0, 0, 0), 0.0f, BI_NONE, Fvector().set(0, 0, 0), 0.0f,
            m_zone_data->hit_type);
    if (m_gravi) // net1335: вошёл во время выброса - сразу в вихрь
        gravi_touch_new(O);
};

void CCustomZone::feel_touch_delete(IGameObject* O)
{
    CGameObject* pGameObject = smart_cast<CGameObject*>(O);
    if (!pGameObject->getDestroy())
    {
        StopObjectIdleParticles(pGameObject);
    }

    auto it = std::find(m_ObjectInfoMap.begin(), m_ObjectInfoMap.end(), pGameObject);
    if (it != m_ObjectInfoMap.end())
    {
        exit_Zone(*it);
        m_ObjectInfoMap.erase(it);
    }

    gameplay::component_event ev{gameplay::component_event::zone_exit}; // net1239 (G2.18): уходящий объект - без Lua
    ev.other = pGameObject->getDestroy() ? nullptr : O;
    component_event(ev);
}

bool CCustomZone::feel_touch_contact(IGameObject* O)
{
    if (m_kind == zone_kind::radioactive) // net1296: бывший CRadioactiveZone - только актёр
        return radioactive_feel_touch_contact(O);
    if (m_gravi && !smart_cast<CPhysicsShellHolder*>(O)) // net1335: бывший CMincer::feel_touch_contact
        return FALSE;
    if (smart_cast<CCustomZone*>(O))
        return FALSE;
    if (smart_cast<CBreakableObject*>(O))
        return FALSE;
    if (0 == smart_cast<IKinematics*>(O->Visual()))
        return FALSE;

    if (O->ID() == ID())
        return (FALSE);

    CGameObject* object = smart_cast<CGameObject*>(O);
    if (!object || !object->IsVisibleForZones())
        return (FALSE);

    if (!((CCF_Shape*)GetCForm())->Contact(O))
        return (FALSE);

    return (object->feel_touch_on_contact(this));
}

float CCustomZone::RelativePower(float dist, float nearest_shape_radius)
{
    float radius = effective_radius(nearest_shape_radius);
    float power = (radius < dist) ? 0 : (1.f - m_zone_data->attenuation * (dist / radius) * (dist / radius));
    return (power < 0.0f) ? 0.0f : power;
}

float CCustomZone::effective_radius(float nearest_shape_radius)
{
    return /*Radius()*/ nearest_shape_radius * m_zone_data->effective_radius;
}

float CCustomZone::Power(float dist, float nearest_shape_radius)
{
    return m_zone_data->max_power * RelativePower(dist, nearest_shape_radius);
}

void CCustomZone::PlayIdleParticles(bool bIdleLight)
{
    // net1327: костёр - во время разгорания (первые 2 с из 3) не начинает
    if (m_campfire && !(m_turn_time == 0 || m_turn_time - Device.dwTimeGlobal < (3000 - 2000)))
        return;
    m_idle_sound.play_at_pos(0, Position(), true);

    if (m_sIdleParticles.c_str())
    {
        if (!m_pIdleParticles)
        {
            m_pIdleParticles = CParticlesObject::Create(m_sIdleParticles.c_str(), FALSE);
            m_pIdleParticles->UpdateParent(XFORM(), zero_vel);

            m_pIdleParticles->UpdateParent(XFORM(), zero_vel);
            m_pIdleParticles->Play(false);
        }
    }
    if (bIdleLight)
        StartIdleLight();
    if (m_campfire) // net1327
        campfire_after_play_idle();
}

void CCustomZone::StopIdleParticles(bool bIdleLight)
{
    if (m_campfire && !(m_turn_time == 0 || m_turn_time - Device.dwTimeGlobal < (3000 - 500))) // net1327: костёр гаснет
        return;
    m_idle_sound.stop();

    if (m_pIdleParticles)
    {
        m_pIdleParticles->Stop(FALSE);
        CParticlesObject::Destroy(m_pIdleParticles);
    }

    if (bIdleLight)
        StopIdleLight();
}

void CCustomZone::StartIdleLight()
{
    if (m_pIdleLight)
    {
        m_pIdleLight->set_range(m_fIdleLightRange);
        Fvector pos = Position();
        pos.y += m_fIdleLightHeight;
        m_pIdleLight->set_position(pos);
        m_pIdleLight->set_active(true);
    }
}
void CCustomZone::StopIdleLight()
{
    if (m_pIdleLight)
        m_pIdleLight->set_active(false);
}

void CCustomZone::UpdateIdleLight()
{
    if (!m_pIdleLight || !m_pIdleLight->get_active())
        return;

    VERIFY(m_pIdleLAnim);

    int frame = 0;
    u32 clr = m_pIdleLAnim->CalculateBGR(Device.fTimeGlobal, frame); // возвращает в формате BGR
    Fcolor fclr;
    fclr.set((float)color_get_B(clr) / 255.f, (float)color_get_G(clr) / 255.f, (float)color_get_R(clr) / 255.f, 1.f);

    float range = m_fIdleLightRange + m_fIdleLightRangeDelta * ::Random.randF(-1.f, 1.f);
    m_pIdleLight->set_range(range);
    m_pIdleLight->set_color(fclr);

    Fvector pos = Position();
    pos.y += m_fIdleLightHeight;
    m_pIdleLight->set_position(pos);
}

void CCustomZone::PlayBlowoutParticles()
{
    if (!m_sBlowoutParticles)
        return;

    CParticlesObject* pParticles;
    pParticles = CParticlesObject::Create(m_sBlowoutParticles.c_str(), TRUE);
    pParticles->UpdateParent(XFORM(), zero_vel);
    pParticles->Play(false);
}

void CCustomZone::PlayHitParticles(CGameObject* pObject)
{
    m_hit_sound.play_at_pos(0, pObject->Position());

    shared_str particle_str = NULL;

    if (pObject->Radius() < SMALL_OBJECT_RADIUS)
    {
        if (!m_sHitParticlesSmall)
            return;
        particle_str = m_sHitParticlesSmall;
    }
    else
    {
        if (!m_sHitParticlesBig)
            return;
        particle_str = m_sHitParticlesBig;
    }

    if (particle_str.size())
    {
        CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
        if (PP)
        {
            u16 play_bone = PP->GetRandomBone();
            if (play_bone != BI_NONE)
                PP->StartParticles(particle_str, play_bone, Fvector().set(0, 1, 0), ID());
        }
    }
}
#include "items/weapons/Bolt.h"
void CCustomZone::PlayEntranceParticles(CGameObject* pObject)
{
    m_entrance_sound.play_at_pos(0, pObject->Position());

    LPCSTR particle_str = NULL;

    if (pObject->Radius() < SMALL_OBJECT_RADIUS)
    {
        if (!m_sEntranceParticlesSmall)
            return;

        particle_str = m_sEntranceParticlesSmall.c_str();
    }
    else
    {
        if (!m_sEntranceParticlesBig)
            return;

        particle_str = m_sEntranceParticlesBig.c_str();
    }

    Fvector vel;
    CPhysicsShellHolder* shell_holder = smart_cast<CPhysicsShellHolder*>(pObject);
    if (shell_holder)
        shell_holder->PHGetLinearVell(vel);
    else
        vel.set(0, 0, 0);

    //выбрать случайную косточку на объекте
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
    if (PP)
    {
        u16 play_bone = PP->GetRandomBone();

        if (play_bone != BI_NONE)
        {
            CParticlesObject* pParticles = CParticlesObject::Create(particle_str, TRUE);
            Fmatrix xform;
            Fvector dir;
            if (fis_zero(vel.magnitude()))
                dir.set(0, 1, 0);
            else
            {
                dir.set(vel);
                dir.normalize();
            }

            PP->MakeXFORM(pObject, play_bone, dir, Fvector().set(0, 0, 0), xform);
            pParticles->UpdateParent(xform, vel);
            pParticles->Play(false);
        }
    }
    if (m_zone_flags.test(eBoltEntranceParticles) && smart_cast<CBolt*>(pObject))
        PlayBoltEntranceParticles();
}

void CCustomZone::PlayBoltEntranceParticles()
{
    CCF_Shape* Sh = (CCF_Shape*)GetCForm();
    const Fmatrix& XF = XFORM();
    Fmatrix PXF;
    xr_vector<CCF_Shape::shape_def>& Shapes = Sh->Shapes();
    Fvector sP0, sP1, vel;

    CParticlesObject* pParticles = NULL;

    xr_vector<CCF_Shape::shape_def>::iterator it = Shapes.begin();
    xr_vector<CCF_Shape::shape_def>::iterator it_e = Shapes.end();

    for (; it != it_e; ++it)
    {
        CCF_Shape::shape_def& s = *it;
        switch (s.type)
        {
        case 0: // sphere
        {
            sP0 = s.data.sphere.P;
            XF.transform_tiny(sP0);

            float ki = 10.0f * s.data.sphere.R;
            float c = 2.0f * s.data.sphere.R;

            float quant_h = (PI_MUL_2 / float(ki)) * c;
            float quant_p = (PI_DIV_2 / float(ki));

            for (float i = 0; i < ki; ++i)
            {
                vel.setHP(::Random.randF(quant_h / 2.0f, quant_h) * i, ::Random.randF(quant_p / 2.0f, quant_p) * i);

                vel.mul(s.data.sphere.R);

                sP1.add(sP0, vel);

                PXF.identity();
                PXF.k.normalize(vel);
                Fvector::generate_orthonormal_basis(PXF.k, PXF.j, PXF.i);

                PXF.c = sP1;

                pParticles = CParticlesObject::Create(m_sBoltEntranceParticles.c_str(), TRUE);
                pParticles->UpdateParent(PXF, vel);
                pParticles->Play(false);
            }
        }
        break;
        case 1: // box
            break;
        }
    }
}

void CCustomZone::PlayBulletParticles(Fvector& pos)
{
    m_entrance_sound.play_at_pos(0, pos);

    if (!m_sEntranceParticlesSmall)
        return;

    CParticlesObject* pParticles;
    pParticles = CParticlesObject::Create(m_sEntranceParticlesSmall.c_str(), TRUE);

    Fmatrix M;
    M = XFORM();
    M.c.set(pos);

    pParticles->UpdateParent(M, zero_vel);
    pParticles->Play(false);
}

void CCustomZone::PlayObjectIdleParticles(CGameObject* pObject)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
    if (!PP)
        return;

    shared_str particle_str = NULL;

    //разные партиклы для объектов разного размера
    if (pObject->Radius() < SMALL_OBJECT_RADIUS)
    {
        if (!m_sIdleObjectParticlesSmall)
            return;
        particle_str = m_sIdleObjectParticlesSmall;
    }
    else
    {
        if (!m_sIdleObjectParticlesBig)
            return;
        particle_str = m_sIdleObjectParticlesBig;
    }

    //запустить партиклы на объекте
    //. new
    PP->StopParticles(particle_str, BI_NONE, true);

    PP->StartParticles(particle_str, Fvector().set(0, 1, 0), ID());
    if (!IsEnabled())
        PP->StopParticles(particle_str, BI_NONE, true);
}

void CCustomZone::StopObjectIdleParticles(CGameObject* pObject)
{
    if (m_zone_flags.test(eIdleObjectParticlesDontStop) && !pObject->cast_actor())
        return;

    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
    if (!PP)
        return;

    auto it = std::find(m_ObjectInfoMap.begin(), m_ObjectInfoMap.end(), pObject);
    if (m_ObjectInfoMap.end() == it)
        return;

    shared_str particle_str = NULL;
    //разные партиклы для объектов разного размера
    if (pObject->Radius() < SMALL_OBJECT_RADIUS)
    {
        if (!m_sIdleObjectParticlesSmall)
            return;
        particle_str = m_sIdleObjectParticlesSmall;
    }
    else
    {
        if (!m_sIdleObjectParticlesBig)
            return;
        particle_str = m_sIdleObjectParticlesBig;
    }

    PP->StopParticles(particle_str, BI_NONE, true);
}

void CCustomZone::Hit(SHit* pHDS)
{
    Fmatrix M;
    M.identity();
    M.translate_over(pHDS->p_in_bone_space);
    M.mulA_43(XFORM());
    PlayBulletParticles(M.c);
}

void CCustomZone::StartBlowoutLight()
{
    if (!m_pLight || m_fLightTime <= 0.f)
        return;

    m_fLightTimeLeft = (float)Device.dwTimeGlobal + m_fLightTime * 1000.0f;

    m_pLight->set_color(m_LightColor.r, m_LightColor.g, m_LightColor.b);
    m_pLight->set_range(m_fLightRange);

    Fvector pos = Position();
    pos.y += m_fLightHeight;
    m_pLight->set_position(pos);
    m_pLight->set_active(true);
}

void CCustomZone::StopBlowoutLight()
{
    m_fLightTimeLeft = 0.f;
    m_pLight->set_active(false);
}

void CCustomZone::UpdateBlowoutLight()
{
    if (m_fLightTimeLeft > (float)Device.dwTimeGlobal)
    {
        float time_k = m_fLightTimeLeft - (float)Device.dwTimeGlobal;

        //		m_fLightTimeLeft -= Device.fTimeDelta;
        clamp(time_k, 0.0f, m_fLightTime * 1000.0f);

        float scale = time_k / (m_fLightTime * 1000.0f);
        scale = powf(scale + EPS_L, 0.15f);
        float r = m_fLightRange * scale;
        VERIFY(_valid(r));
        m_pLight->set_color(m_LightColor.r * scale, m_LightColor.g * scale, m_LightColor.b * scale);
        m_pLight->set_range(r);

        Fvector pos = Position();
        pos.y += m_fLightHeight;
        m_pLight->set_position(pos);
    }
    else
        StopBlowoutLight();
}

void CCustomZone::AffectObjects()
{
    if (m_dwAffectFrameNum == Device.dwFrame)
        return;

    m_dwAffectFrameNum = Device.dwFrame;

    if (Device.dwPrecacheFrame)
        return;

    for (auto it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
    {
        if (!(*it).object->getDestroy())
        {
            if (m_kind != zone_kind::gravi) // net1337: gravi бьёт только в момент удара (gravi_affect), до него - тянет
                (*it).affected = true; // net1305 (bp_expect)
            Affect(&(*it));
        }
    }
}

void CCustomZone::UpdateBlowout()
{
    if (m_dwBlowoutParticlesTime >= (u32)m_iPreviousStateTime && m_dwBlowoutParticlesTime < (u32)m_iStateTime)
        PlayBlowoutParticles();

    if (m_dwBlowoutLightTime >= (u32)m_iPreviousStateTime && m_dwBlowoutLightTime < (u32)m_iStateTime)
        StartBlowoutLight();

    if (m_dwBlowoutSoundTime >= (u32)m_iPreviousStateTime && m_dwBlowoutSoundTime < (u32)m_iStateTime)
        m_blowout_sound.play_at_pos(0, Position());

    if (m_zone_flags.test(eBlowoutWind) && m_dwBlowoutWindTimeStart >= (u32)m_iPreviousStateTime &&
        m_dwBlowoutWindTimeStart < (u32)m_iStateTime)
        StartWind();

    UpdateWind();

    if (m_dwBlowoutExplosionTime >= (u32)m_iPreviousStateTime && m_dwBlowoutExplosionTime < (u32)m_iStateTime)
    {
        AffectObjects();
        BornArtefact();
    }
    if (m_visual_anims) // net1336: бывший CVisualZone::UpdateBlowout
        visual_update_blowout();
}

void CCustomZone::OnMove()
{
    if (m_dwLastTimeMoved == 0)
    {
        m_dwLastTimeMoved = Device.dwTimeGlobal;
        m_vPrevPos.set(Position());
    }
    else
    {
        float time_delta = float(Device.dwTimeGlobal - m_dwLastTimeMoved) / 1000.f;
        m_dwLastTimeMoved = Device.dwTimeGlobal;

        Fvector vel;

        if (fis_zero(time_delta))
            vel = zero_vel;
        else
        {
            vel.sub(Position(), m_vPrevPos);
            vel.div(time_delta);
        }

        if (m_pIdleParticles)
            m_pIdleParticles->UpdateParent(XFORM(), vel);

        if (m_pLight && m_pLight->get_active())
            m_pLight->set_position(Position());

        if (m_pIdleLight && m_pIdleLight->get_active())
            m_pIdleLight->set_position(Position());
    }
}

void CCustomZone::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_ZONE_STATE_CHANGE:
    {
        u8 S;
        P.r_u8(S);
        OnStateSwitch(EZoneState(S));
        break;
    }
    case GE_OWNERSHIP_TAKE:
    {
        u16 id;
        P.r_u16(id);
        CArtefact* artefact = smart_cast<CArtefact*>(Level().Objects.net_Find(id));
        VERIFY(artefact);
        if (!artefact)
        {
#ifndef MASTER_GOLD
            if (CGameObject* GO = smart_cast<CGameObject*>(Level().Objects.net_Find(id)))
            {
                Msg("! %s failed! zone_name[%s] object_name[%s]", __FUNCTION__,
                    cName().c_str(), GO->cName().c_str());
            }
#endif
            break;
        }

        artefact->H_SetParent(this);
        artefact->setVisible(false);
        artefact->setEnabled(false);

        m_SpawnedArtefacts.emplace_back(artefact);
        break;
    }
    case GE_OWNERSHIP_REJECT:
    {
        u16 id;
        P.r_u16(id);
        CArtefact* artefact = smart_cast<CArtefact*>(Level().Objects.net_Find(id));
        if (artefact)
        {
            const bool just_before_destroy = !P.r_eof() && P.r_u8();
            artefact->H_SetParent(nullptr, just_before_destroy);
            if (!just_before_destroy)
                ThrowOutArtefact(artefact);
        }
        break;
    }
    } // switch (type)
    inherited::OnEvent(P, type);
};

void CCustomZone::OnStateSwitch(EZoneState new_state)
{
    if (m_gravi) // net1335: бывший CMincer::OnStateSwitch - вихрь на время выброса
        gravi_state_switch(new_state);
    if (new_state == eZoneStateDisabled)
        Disable();
    else
        Enable();

    if (new_state == eZoneStateAccumulate)
        PlayAccumParticles();

    if (new_state == eZoneStateAwaking)
        PlayAwakingParticles();

    const bool blowout = new_state == eZoneStateBlowout && m_eZoneState != eZoneStateBlowout; // net1239
    m_eZoneState = new_state;
    if (blowout)
    {
        gameplay::component_event ev{gameplay::component_event::zone_blowout};
        component_event(ev);
    }
    m_iPreviousStateTime = m_iStateTime = 0;
};

void CCustomZone::SwitchZoneState(EZoneState new_state)
{
    if (m_visual_anims) // net1336: бывший CVisualZone::SwitchZoneState
        visual_switch_state(new_state);
    if (m_kind == zone_kind::ameba) // net1317
        ameba_switch_state(new_state);
    if (OnServer())
    {
        // !!! Just single entry for given state !!!
        NET_Packet P;
        u_EventGen(P, GE_ZONE_STATE_CHANGE, ID());
        P.w_u8(u8(new_state));
        u_EventSend(P);
    };

    m_iPreviousStateTime = m_iStateTime = 0;
}

bool CCustomZone::Enable()
{
    if (IsEnabled())
        return false;

    o_switch_2_fast();

    for (auto it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
    {
        CGameObject* pObject = (*it).object;
        if (!pObject)
            continue;
        PlayEntranceParticles(pObject);
        PlayObjectIdleParticles(pObject);
    }
    PlayIdleParticles();
    if (m_motion) // net1316
    {
        m_motion->Stop();
        m_motion->Play(true);
    }
    return true;
};

bool CCustomZone::Disable()
{
    if (!IsEnabled())
        return false;
    o_switch_2_slow();

    for (auto it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
    {
        CGameObject* pObject = (*it).object;
        if (!pObject)
            continue;

        StopObjectIdleParticles(pObject);
    }
    StopIdleParticles();
    if (m_actor_effector)
        m_actor_effector->Stop();

    return false;
};

void CCustomZone::ZoneEnable() { SwitchZoneState(eZoneStateIdle); };
void CCustomZone::ZoneDisable() { SwitchZoneState(eZoneStateDisabled); };

void CCustomZone::BornArtefact()
{
    // net103: рождение артефакта - решение о состоянии мира, а не картинка.
    // У клиента-марионетки IsGameTypeSingle() истинно, поэтому выброс считался
    // и здесь: свой бросок кубика, свой PrefetchArtefacts, а тот уходит в
    // Level().spawn_item, который с клиента шлёт серверу запрос на спавн. Итог -
    // артефакт мог родиться дважды. Считает сервер.
    if (!OnServer())
        return;

    if (!m_zone_flags.test(eSpawnBlowoutArtefacts) || m_SpawnedArtefacts.empty())
        return;

    if (::Random.randF(0.f, 1.f) > m_fArtefactSpawnProbability)
        return;

    PrefetchArtefacts();
    CArtefact* pArtefact = m_SpawnedArtefacts.back();
    VERIFY(pArtefact);
    m_SpawnedArtefacts.pop_back();

    if (Local())
    {
        if (pArtefact->H_Parent() && pArtefact->H_Parent()->ID() == this->ID()) //. todo: need to remove on actual message parsing
        {
            NET_Packet P;
            u_EventGen(P, GE_OWNERSHIP_REJECT, ID());
            P.w_u16(pArtefact->ID());
            u_EventSend(P);
        }
    }
}

void CCustomZone::ThrowOutArtefact(CArtefact* pArtefact)
{
    pArtefact->XFORM().c.set(Position());
    pArtefact->XFORM().c.y += m_fArtefactSpawnHeight;

    if (m_sArtefactSpawnParticles.c_str())
    {
        CParticlesObject* pParticles = CParticlesObject::Create(m_sArtefactSpawnParticles.c_str(), TRUE);
        pParticles->UpdateParent(pArtefact->XFORM(), zero_vel);
        pParticles->Play(false);
    }

    m_ArtefactBornSound.play_at_pos(nullptr, pArtefact->Position());

    Fvector dir;
    dir.random_dir();
    pArtefact->m_pPhysicsShell->applyImpulse(dir, m_fThrowOutPower);
}

void CCustomZone::PrefetchArtefacts() const
{
    if (!m_zone_flags.test(eSpawnBlowoutArtefacts) || m_ArtefactSpawn.empty())
        return;

    for (size_t i = m_SpawnedArtefacts.size(); i < PREFETCHED_ARTEFACTS_NUM; ++i)
        SpawnArtefact();
}

void CCustomZone::SpawnArtefact() const
{
    //вычислить согласно распределению вероятностей
    //какой артефакт из списка ставить
    const float rnd = ::Random.randF(.0f, 1.f - EPS_L);
    float prob_threshold = 0.f;

    std::size_t i = 0;
    for (; i < m_ArtefactSpawn.size(); i++)
    {
        prob_threshold += m_ArtefactSpawn[i].probability;
        if (rnd < prob_threshold)
            break;
    }
    R_ASSERT(i < m_ArtefactSpawn.size());

    Fvector pos;
    Center(pos);
    Level().spawn_item(m_ArtefactSpawn[i].section.c_str(), pos,
        GEnv.isDedicatedServer ? u32(-1) : ai_location().level_vertex_id(), ID());
}

void CCustomZone::StartWind()
{
    if (m_fDistanceToCurEntity > WIND_RADIUS)
        return;

    m_zone_flags.set(eBlowoutWindActive, TRUE);

    m_fStoreWindPower = g_pGamePersistent->Environment().wind_strength_factor;
    clamp(g_pGamePersistent->Environment().wind_strength_factor, 0.f, 1.f);
}

void CCustomZone::StopWind()
{
    if (!m_zone_flags.test(eBlowoutWindActive))
        return;
    m_zone_flags.set(eBlowoutWindActive, FALSE);
    g_pGamePersistent->Environment().wind_strength_factor = m_fStoreWindPower;
}

void CCustomZone::UpdateWind()
{
    if (!m_zone_flags.test(eBlowoutWindActive))
        return;

    if (m_fDistanceToCurEntity > WIND_RADIUS || m_dwBlowoutWindTimeEnd < (u32)m_iStateTime)
    {
        StopWind();
        return;
    }

    if (m_dwBlowoutWindTimePeak > (u32)m_iStateTime)
    {
        g_pGamePersistent->Environment().wind_strength_factor = m_fBlowoutWindPowerMax +
            (m_fStoreWindPower - m_fBlowoutWindPowerMax) * float(m_dwBlowoutWindTimePeak - (u32)m_iStateTime) /
                float(m_dwBlowoutWindTimePeak - m_dwBlowoutWindTimeStart);
        clamp(g_pGamePersistent->Environment().wind_strength_factor, 0.f, 1.f);
    }
    else
    {
        g_pGamePersistent->Environment().wind_strength_factor = m_fBlowoutWindPowerMax +
            (m_fStoreWindPower - m_fBlowoutWindPowerMax) * float((u32)m_iStateTime - m_dwBlowoutWindTimePeak) /
                float(m_dwBlowoutWindTimeEnd - m_dwBlowoutWindTimePeak);
        clamp(g_pGamePersistent->Environment().wind_strength_factor, 0.f, 1.f);
    }
}

u32 CCustomZone::ef_anomaly_type() const { return (m_ef_anomaly_type); }
u32 CCustomZone::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

void CCustomZone::CreateHit(u16 id_to, u16 id_from, const Fvector& hit_dir, float hit_power, s16 bone_id,
    const Fvector& pos_in_bone, float hit_impulse, ALife::EHitType hit_type)
{
    if (OnServer())
    {
        if (m_owner_id != u32(-1))
            id_from = (u16)m_owner_id;

        for (SZoneObjectInfo& io : m_ObjectInfoMap) // net1302 (bp_expect)
            if (io.object && io.object->ID() == id_to)
                io.got_hit = true;

        NET_Packet l_P;
        Fvector hdir = hit_dir;
        SHit Hit = SHit(hit_power, hdir, this, bone_id, pos_in_bone, hit_impulse, hit_type, 0.0f, false);
        Hit.GenHeader(GE_HIT, id_to);
        Hit.whoID = id_from;
        Hit.weaponID = this->ID();
        Hit.Write_Packet(l_P);
        u_EventSend(l_P);
    };
}

void CCustomZone::net_Relcase(IGameObject* O)
{
    CGameObject* GO = smart_cast<CGameObject*>(O);
    auto it = std::find(m_ObjectInfoMap.begin(), m_ObjectInfoMap.end(), GO);
    if (it != m_ObjectInfoMap.end())
    {
        exit_Zone(*it);
        m_ObjectInfoMap.erase(it);
    }
    if (GO->ID() == m_owner_id)
        m_owner_id = u32(-1);

    if (m_actor_effector && m_actor_effector->m_pActor && m_actor_effector->m_pActor->ID() == GO->ID())
        m_actor_effector->Stop();

    inherited::net_Relcase(O);
    if (m_gravi) // net1335
        gravi_relcase(O);
}

void CCustomZone::enter_Zone(SZoneObjectInfo& io)
{
    if (m_no_gravity) // net1295
        switch_gravity(io, false);
    if (m_zone_flags.test(eAffectPickDOF) && Level().CurrentEntity())
    {
        if (io.object->ID() == Level().CurrentEntity()->ID())
            GamePersistent().SetPickableEffectorDOF(true);
    }
}

void CCustomZone::exit_Zone(SZoneObjectInfo& io)
{
    if (m_no_gravity) // net1295
        switch_gravity(io, true);
    StopObjectIdleParticles(io.object);

    if (m_zone_flags.test(eAffectPickDOF) && Level().CurrentEntity())
    {
        if (io.object->ID() == Level().CurrentEntity()->ID())
            GamePersistent().SetPickableEffectorDOF(false);
    }
}

void CCustomZone::PlayAccumParticles()
{
    if (m_sAccumParticles.size())
    {
        CParticlesObject* pParticles;
        pParticles = CParticlesObject::Create(m_sAccumParticles.c_str(), TRUE);
        pParticles->UpdateParent(XFORM(), zero_vel);
        pParticles->Play(false);
    }

    if (m_accum_sound._handle())
        m_accum_sound.play_at_pos(0, Position());
}

void CCustomZone::PlayAwakingParticles()
{
    if (m_sAwakingParticles.size())
    {
        CParticlesObject* pParticles;
        pParticles = CParticlesObject::Create(m_sAwakingParticles.c_str(), TRUE);
        pParticles->UpdateParent(XFORM(), zero_vel);
        pParticles->Play(false);
    }

    if (m_awaking_sound._handle())
        m_awaking_sound.play_at_pos(0, Position());
}

void CCustomZone::UpdateOnOffState()
{
    if (!m_zone_flags.test(eUseOnOffTime))
        return;

    bool dest_state;
    u32 t = (Device.dwTimeGlobal - m_StartTime + m_TimeShift) % (m_TimeToEnable + m_TimeToDisable);
    if (t < m_TimeToEnable)
    {
        dest_state = true;
    }
    else if (t >= (m_TimeToEnable + m_TimeToDisable))
    {
        dest_state = true;
    }
    else
    {
        dest_state = false;
        VERIFY(t < (m_TimeToEnable + m_TimeToDisable));
    }

    if ((eZoneStateDisabled == m_eZoneState) && dest_state)
    {
        GoEnabledState();
    }
    else if ((eZoneStateIdle == m_eZoneState) && !dest_state)
    {
        GoDisabledState();
    }
}

void CCustomZone::GoDisabledState()
{
    // switch to disable
    NET_Packet P;
    u_EventGen(P, GE_ZONE_STATE_CHANGE, ID());
    P.w_u8(u8(eZoneStateDisabled));
    u_EventSend(P);

    auto it = m_ObjectInfoMap.begin();
    auto it_e = m_ObjectInfoMap.end();

    for (; it != it_e; ++it)
        exit_Zone(*it);

    m_ObjectInfoMap.clear();
    feel_touch.clear();
    if (m_campfire) // net1327
        campfire_go_disabled();
}

void CCustomZone::GoEnabledState()
{
    // switch to idle
    NET_Packet P;
    u_EventGen(P, GE_ZONE_STATE_CHANGE, ID());
    P.w_u8(u8(eZoneStateIdle));
    u_EventSend(P);
    if (m_campfire) // net1327
        campfire_go_enabled();
}

bool CCustomZone::feel_touch_on_contact(IGameObject* O)
{
    if ((spatial.type | STYPE_VISIBLEFORAI) != spatial.type)
        return (false);

    return (inherited::feel_touch_on_contact(O));
}

bool CCustomZone::AlwaysTheCrow()
{
    if (m_motion) // net1316: движущаяся зона обновляется всегда (как CTorridZone)
        return true;
    if (m_campfire && m_turn_time) // net1327: костёр разгорается/гаснет
        return true;
    bool b_idle = ZoneState() == eZoneStateIdle || ZoneState() == eZoneStateDisabled;
    if (!b_idle || (m_zone_flags.test(eAlwaysFastmode) && IsEnabled()))
        return TRUE;
    else
        return inherited::AlwaysTheCrow();
}

void CCustomZone::CalcDistanceTo(const Fvector& P, float& dist, float& radius)
{
    R_ASSERT(GetCForm()->Type() == cftShape);
    CCF_Shape* Sh = (CCF_Shape*)GetCForm();

    dist = P.distance_to(Position());
    float sr = GetCForm()->getSphere().R;
    // quick test
    if (Sh->Shapes().size() == 1)
    {
        radius = sr;
        return;
    }
    /*
        //2nd quick test
        Fvector				SC;
        float				dist2;
        XF.transform_tiny	(SC,CFORM()->getSphere().P);
        dist2				= P.distance_to(SC);
        if(dist2>sr)
        {
            radius		= sr;
            return;
        }
    */
    // full test
    const Fmatrix& XF = XFORM();
    xr_vector<CCF_Shape::shape_def>& Shapes = Sh->Shapes();
    CCF_Shape::shape_def* nearest_s = NULL;
    float nearest = flt_max;

    Fvector sP;

    xr_vector<CCF_Shape::shape_def>::iterator it = Shapes.begin();
    xr_vector<CCF_Shape::shape_def>::iterator it_e = Shapes.end();
    for (; it != it_e; ++it)
    {
        CCF_Shape::shape_def& s = *it;
        float d = 0.0f;
        switch (s.type)
        {
        case 0: // sphere
            sP = s.data.sphere.P;
            break;
        case 1: // box
            sP = s.data.box.c;
            break;
        }

        XF.transform_tiny(sP);
        d = P.distance_to(sP);
        if (d < nearest)
        {
            nearest = d;
            nearest_s = &s;
        }
    }
    R_ASSERT(nearest_s);

    dist = nearest;

    if (nearest_s->type == 0)
        radius = nearest_s->data.sphere.R;
    else
    {
        float r1 = nearest_s->data.box.i.magnitude();
        float r2 = nearest_s->data.box.j.magnitude();
        float r3 = nearest_s->data.box.k.magnitude();
        radius = _max(r1, r2);
        radius = _max(radius, r3);
    }
}

// Lain: added Start/Stop idle light calls
void CCustomZone::o_switch_2_fast()
{
    if (m_zone_flags.test(eFastMode))
        return;
    m_zone_flags.set(eFastMode, TRUE);
    StartIdleLight();
    processing_activate();
}

void CCustomZone::o_switch_2_slow()
{
    if (!m_zone_flags.test(eFastMode))
        return;
    m_zone_flags.set(eFastMode, FALSE);
    if (!light_in_slow_mode())
    {
        StopIdleLight();
    }
    processing_deactivate();
}

void CCustomZone::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    output_packet.w_u8(static_cast<u8>(m_eZoneState));
}

void CCustomZone::load(IReader& input_packet)
{
    inherited::load(input_packet);

    CCustomZone::EZoneState temp = static_cast<CCustomZone::EZoneState>(input_packet.r_u8());

    if (temp == eZoneStateDisabled)
        m_eZoneState = eZoneStateDisabled;
    else
        m_eZoneState = eZoneStateIdle;
}

// net1239 (G2.17): компонент zone - зона сама добавляет его к объекту; данные переносятся в компонент
void CCustomZone::add_own_components(gameplay::component_list& list)
{
    inherited::add_own_components(list);
    auto* c = xr_new<gameplay::zone_component>(*this);
    c->data() = *m_zone_data;
    m_zone_data = &c->data();
    list.add(c);
}

void CCustomZone::apply_zone_blueprint()
{
    const gameplay::component_list* list = components();
    if (!list || !list->blueprint().size())
        return;
    const shared_str& bp = list->blueprint();
    gameplay::zone_data& d = *m_zone_data;
    d.max_power = pSettings->read_if_exists<float>(bp, "zone.max_power", d.max_power);
    d.attenuation = pSettings->read_if_exists<float>(bp, "zone.attenuation", d.attenuation);
    d.effective_radius = pSettings->read_if_exists<float>(bp, "zone.effective_radius", d.effective_radius);
    if (pcstr ht = pSettings->read_if_exists<pcstr>(bp, "zone.hit_type", nullptr))
        d.hit_type = ALife::g_tfString2HitType(ht);
    // net1272 (G4.9): ритм и отдача (данные пока в классе): времена пробуждения/выброса/накопления (мс), пауза после
    // удара (мс), доля удара в физический импульс; что зона игнорирует
    m_StateTime[eZoneStateAwaking] = pSettings->read_if_exists<int>(bp, "zone.awaking_time", m_StateTime[eZoneStateAwaking]);
    m_StateTime[eZoneStateBlowout] = pSettings->read_if_exists<int>(bp, "zone.blowout_time", m_StateTime[eZoneStateBlowout]);
    m_StateTime[eZoneStateAccumulate] =
        pSettings->read_if_exists<int>(bp, "zone.accumulate_time", m_StateTime[eZoneStateAccumulate]);
    m_iDisableHitTime = pSettings->read_if_exists<int>(bp, "zone.disable_time", m_iDisableHitTime);
    m_fHitImpulseScale = pSettings->read_if_exists<float>(bp, "zone.hit_impulse_scale", m_fHitImpulseScale);
    if (pSettings->line_exist(bp, "zone.ignore_nonalive"))
        m_zone_flags.set(eIgnoreNonAlive, pSettings->r_bool(bp, "zone.ignore_nonalive"));
    if (pSettings->line_exist(bp, "zone.ignore_artefacts"))
        m_zone_flags.set(eIgnoreArtefact, pSettings->r_bool(bp, "zone.ignore_artefacts"));
    Msg("net1272 zone [%s] blueprint [%s]: power %.2f awaking %d blowout %d accumulate %d impulse %.2f", cNameSect().c_str(),
        bp.c_str(), d.max_power, m_StateTime[eZoneStateAwaking], m_StateTime[eZoneStateBlowout],
        m_StateTime[eZoneStateAccumulate], m_fHitImpulseScale);
}

// net1302/1303/1305 (bp_expect): аномалия бьёт в выбросе. Итог по окончании выброса, через который прошёл живой
// объект: удар зоны (AffectObjects) прошёл при нём, сила по расстоянию заметна (>= 0.02), а ни одного CreateHit по нему
// нет - ожидаемое следствие не наступило. net1303 судил и тех, кто вошёл после удара выброса, и тех, кто у края слабой
// зоны (сила меньше порога удара 0.01 - законно без удара) - ложные срабатывания. Невесомость не бьёт - пропуск
void CCustomZone::check_expectations()
{
    if (gameplay::bp_check::g_mode <= 0 || m_no_gravity || !IsEnabled() || m_zone_data->max_power <= 0.f)
        return;
    const bool blowout = m_eZoneState == eZoneStateBlowout;
    Fvector center;
    XFORM().transform_tiny(center, GetCForm()->getSphere().P);
    for (SZoneObjectInfo& io : m_ObjectInfoMap)
    {
        if (io.zone_ignore || io.nonalive_object || !io.object || io.object->getDestroy())
            continue;
        CEntityAlive* alive = smart_cast<CEntityAlive*>(io.object);
        if (!alive || !alive->g_Alive())
            continue;
        if (blowout)
        {
            io.saw_blowout = true;
            continue;
        }
        if (!io.saw_blowout) // выброс ещё не прошёл через объект
            continue;
        io.saw_blowout = false; // цикл закончен - итог
        const float dist = std::max(0.f, io.object->Position().distance_to(center) - io.object->Radius());
        const float power = Power(dist, Radius());
        if (io.affected && !io.got_hit && power >= 0.02f && !io.expect_reported)
        {
            io.expect_reported = true;
            string256 what;
            xr_sprintf(what, "alive '%s' was affected in a blowout at power %.3f, but got no hit (kind %d, max_power %.2f)",
                io.object->cName().c_str(), power, int(m_kind), m_zone_data->max_power);
            gameplay::bp_check::expect_failed(*this, what);
        }
        io.got_hit = false; // следующий цикл - заново
        io.affected = false;
    }
}
