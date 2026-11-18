#include "pch_script.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "Core/xrCore/frame_census.h" // net224
#include "mp/core/role.h" // net187
#include "player_profile.h" // net1276
#include "mp/server/talk.h" // net162, net190
#include "xrGame.h" // Fun Mod: без урона от падения
#include "Actor_Flags.h"
#include "ui/hud/HUDManager.h"

#ifdef DEBUG
#include "debug/PHDebug.h"
#endif // DEBUG

#include "alife_space.h"
#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "vehicles/car/Car.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "effects/CameraLook.h"
#include "effects/CameraFirstEye.h"
#include "effects/EffectorFall.h"
#include "effects/EffectorBobbing.h"
#include "effects/ActorEffector.h"
#include "effects/EffectorZoomInertion.h"
#include "items/weapons/WeaponMagazined.h" // net1210: раньше приходил через EffectorZoomInertion.h
#include "effects/SleepEffector.h"
#include "character_info.h"
#include "items/outfit/CustomOutfit.h"
#include "ActorCondition.h"
#include "ui/game/UIGameCustom.h"
#include "Engine/Physics/xrPhysics/matrix_utils.h"
#include "clsid_game.h"
#include "items/weapons/Grenade.h"
#include "items/devices/Torch.h"

// breakpoints
#include "Engine/xrEngine/xr_input.h"
//
#include "Actor.h"
#include "Engine/xrEngine/XR_IOConsole.h" // net253
#include "mp/diag/diag.h" // net194
#include "ActorAnimation.h"
#include "actor_anim_defs.h"
#include "items/hud/HudItem.h"
#include "ai_sounds.h"
#include "ai/ai_space.h"
#include "trade/trade.h"
#include "inventory/Inventory.h"

#include "level/Level.h"
#include "server/xrServer.h" // net131: GetClientsCount - есть ли рядом второй игрок
#include "level/GamePersistent.h"
#include "game/game_cl_base.h"
#include "game/game_cl_single.h"
#include "xrMessages.h"
#include "Core/xrCore/cdb/Intersect.hpp"

#include "alife/alife_registry_wrappers.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "items/artefacts/Artefact.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "ai/components/material_manager.h"
#include "Engine/Physics/xrPhysics/IColisiondamageInfo.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIArtefactPanel.h"
#include "gameplay/map/map_manager.h"
#include "gameplay/tasks/GametaskManager.h"
#include "actor_memory.h"
#include "script/game_object/script_game_object.h"
#include "objects/base/game_object_space.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "objects/InventoryBox.h"
#include "ai/movement/location_manager.h"
#include "items/hud/player_hud.h"
#include "ai/monsters/basemonster/base_monster.h"

#include "Engine/xrEngine/api/render/UIRender.h"

#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "ui/UIMotionIcon.h"
#include "ui/UIActorMenu.h"
#include "items/outfit/ActorHelmet.h"
#include "ui/UIDragDropReferenceList.h"
#include "Core/xrCore/xr_token.h"

#include "Engine/xrEngine/Rain.h"
#include "Engine/xrEngine/world/World.h" // net375: примятие травы

//Alundaio
#include "script/script_hit.h"
//-Alundaio

//const u32 patch_frames = 50;
//const float respawn_delay = 1.f;
//const float respawn_auto = 7.f;

constexpr float default_feedback_duration = 0.2f;

extern float cammera_into_collision_shift;
extern int g_first_person_death;

string32 ACTOR_DEFS::g_quick_use_slots[4] = {};
// skeleton

extern XRGAMEPLAY_DATA Flags32 psActorFlags; // net1246 (G1b.11): определение - objects/base/player.cpp (механизм)
float g_actor_body_shift = 0.1f; // net451
int g_actor_body_show = 55; // net462: % тела снизу (55 - ноги и таз, корпус над тазом скрыт)
float g_actor_body_upright = 1.f; // net462
int g_actor_body_cut = 1; // net464
int g_actor_tfp = 0; // net916
float g_actor_tfp_fwd = 0.12f, g_actor_tfp_side = 0.f, g_actor_tfp_up = 0.04f; // net916
float g_actor_tfp_smooth = 0.08f; // net916
int g_actor_tfp_show = 90; // net916

float psLookIntensityMin  = 15.f;
float psLookIntensityMax  = 60.f;
float psLookIntensityStep = 0.7f;

float psCursorIntensityMin  = 5.f;
float psCursorIntensityMax  = 15.f;
float psCursorIntensityStep = 0.5f;

int psActorSleepTime = 1;

CActor::CActor() : CEntityAlive(), current_ik_cam_shift(0)
{
    encyclopedia_registry = xr_new<CEncyclopediaRegistryWrapper>();
    game_news_registry = xr_new<CGameNewsRegistryWrapper>();

    // Cameras
    cameras[eacFirstEye] = xr_new<CCameraFirstEye>(this);
    cameras[eacFirstEye]->Load("actor_firsteye_cam");

    if (strstr(Core.Params, "-psp"))
        psActorFlags.set(AF_PSP, TRUE);
    else
        psActorFlags.set(AF_PSP, FALSE);

    if (psActorFlags.test(AF_PSP))
    {
        cameras[eacLookAt] = xr_new<CCameraLook2>(this);
        cameras[eacLookAt]->Load("actor_look_cam_psp");
    }
    else
    {
        cameras[eacLookAt] = xr_new<CCameraLook>(this);
        cameras[eacLookAt]->Load("actor_look_cam");
    }
    cameras[eacFreeLook] = xr_new<CCameraLook>(this);
    cameras[eacFreeLook]->Load("actor_free_cam");
    cameras[eacFixedLookAt] = xr_new<CCameraFixedLook>(this);
    cameras[eacFixedLookAt]->Load("actor_look_cam");

    cam_active = eacFirstEye;
    fPrevCamPos = 0.0f;
    vPrevCamDir.set(0.f, 0.f, 1.f);
    fCurAVelocity = 0.0f;
    // эффекторы
    pCamBobbing = 0;

    r_torso.yaw = 0;
    r_torso.pitch = 0;
    r_torso.roll = 0;
    r_torso_tgt_roll = 0;
    r_model_yaw = 0;
    r_model_yaw_delta = 0;
    r_model_yaw_dest = 0;

    b_DropActivated = 0;
    f_DropPower = 0.f;

    m_fRunFactor = 2.f;
    m_fCrouchFactor = 0.2f;
    m_fClimbFactor = 1.f;
    m_fCamHeightFactor = 0.87f;

    m_fFallTime = s_fFallTime;
    m_bAnimTorsoPlayed = false;

    m_pPhysicsShell = NULL;

    m_fFeelGrenadeRadius = 10.0f;
    m_fFeelGrenadeTime = 1.0f;

    m_holder = NULL;
    m_holderID = u16(-1);

#ifdef DEBUG
    Device.seqRender.Add(this, REG_PRIORITY_LOW);
#endif

    //разрешить использование пояса в inventory
    inventory().SetBeltUseful(true);

    m_pPersonWeLookingAt = NULL;
    m_pVehicleWeLookingAt = NULL;
    m_pObjectWeLookingAt = NULL;
    m_bPickupMode = false;

    pStatGraph = NULL;

    m_pActorEffector = NULL;

    SetZoomAimingMode(false);

    m_fSprintFactor = 4.f;

    // hFriendlyIndicator.create(FVF::F_LIT,RCache.Vertex.Buffer(),RCache.QuadIB);

    m_pUsableObject = NULL;

    m_anims = xr_new<SActorMotions>();
    //Alundaio: Needed for car
    m_vehicle_anims = xr_new<SActorVehicleAnims>();
    //-Alundaio
    m_entity_condition = NULL;
    m_iLastHitterID = u16(-1);
    m_iLastHittingWeaponID = u16(-1);
    m_statistic_manager = NULL;
    //-----------------------------------------------------------------------------------
    m_memory = GEnv.isDedicatedServer ? 0 : xr_new<CActorMemory>(this);
    m_bOutBorder = false;
    m_hit_probability = 1.f;
    m_feel_touch_characters = 0;
    //-----------------------------------------------------------------------------------
    m_dwILastUpdateTime = 0;

    m_location_manager = xr_new<CLocationManager>(this);
    m_block_sprint_counter = 0;

    m_disabled_hitmarks = false;
    m_inventory_disabled = false;

    // Alex ADD: for smooth crouch fix
    CurrentHeight = -1.f;
}

CActor::~CActor()
{
    xr_delete(m_location_manager);
    xr_delete(m_memory);

    xr_delete(encyclopedia_registry);
    xr_delete(game_news_registry);
#ifdef DEBUG
    Device.seqRender.Remove(this);
#endif
    // xr_delete(Weapons);
    for (auto& camera : cameras)
        xr_delete(camera);

    m_HeavyBreathSnd.destroy();
    m_BloodSnd.destroy();
    m_DangerSnd.destroy();

    xr_delete(m_pActorEffector);

    xr_delete(m_pPhysics_support);

    xr_delete(m_anims);
    //Alundaio: For car
    xr_delete(m_vehicle_anims);
    //-Alundaio
}

void CActor::reinit()
{
    character_physics_support()->movement()->CreateCharacter();
    character_physics_support()->movement()->SetPhysicsRefObject(this);
    CEntityAlive::reinit();
    CInventoryOwner::reinit();

    character_physics_support()->in_Init();
    material().reinit();

    m_pUsableObject = NULL;
    if (!GEnv.isDedicatedServer)
        memory().reinit();

    set_input_external_handler(0);
    m_time_lock_accel = 0;
}

void CActor::reload(LPCSTR section)
{
    CEntityAlive::reload(section);
    CInventoryOwner::reload(section);
    material().reload(section);
    CStepManager::reload(section);
    if (!GEnv.isDedicatedServer)
        memory().reload(section);
    m_location_manager->reload(section);
}
void set_box(LPCSTR section, CPHMovementControl& mc, u32 box_num)
{
    Fbox bb;
    Fvector vBOX_center, vBOX_size;
    // m_PhysicMovementControl: BOX
    string64 buff, buff1;
    strconcat(sizeof(buff), buff, "ph_box", xr_itoa(box_num, buff1, 10), "_center");
    vBOX_center = pSettings->r_fvector3(section, buff);
    strconcat(sizeof(buff), buff, "ph_box", xr_itoa(box_num, buff1, 10), "_size");
    vBOX_size = pSettings->r_fvector3(section, buff);
    vBOX_size.y += cammera_into_collision_shift / 2.f;
    bb.set(vBOX_center, vBOX_center);
    bb.grow(vBOX_size);
    mc.SetBox(box_num, bb);
}
void CActor::Load(LPCSTR section)
{
    // Msg						("Loading actor: %s",section);
    inherited::Load(section);
    material().Load(section);
    CInventoryOwner::Load(section);
    m_location_manager->Load(section);

    if (GameID() == eGameIDSingle)
        OnDifficultyChanged();
    //////////////////////////////////////////////////////////////////////////
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;
        self->GetSpatialData().type &= ~STYPE_REACTTOSOUND;
    }
    //////////////////////////////////////////////////////////////////////////

    // m_PhysicMovementControl: General
    // m_PhysicMovementControl->SetParent		(this);

    /*
    Fbox	bb;Fvector	vBOX_center,vBOX_size;
    // m_PhysicMovementControl: BOX
    vBOX_center= pSettings->r_fvector3	(section,"ph_box2_center"	);
    vBOX_size	= pSettings->r_fvector3	(section,"ph_box2_size"		);
    bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
    character_physics_support()->movement()->SetBox		(2,bb);

    // m_PhysicMovementControl: BOX
    vBOX_center= pSettings->r_fvector3	(section,"ph_box1_center"	);
    vBOX_size	= pSettings->r_fvector3	(section,"ph_box1_size"		);
    bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
    character_physics_support()->movement()->SetBox		(1,bb);

    // m_PhysicMovementControl: BOX
    vBOX_center= pSettings->r_fvector3	(section,"ph_box0_center"	);
    vBOX_size	= pSettings->r_fvector3	(section,"ph_box0_size"		);
    bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
    character_physics_support()->movement()->SetBox		(0,bb);
    */

    //// m_PhysicMovementControl: Foots
    // Fvector	vFOOT_center= pSettings->r_fvector3	(section,"ph_foot_center"	);
    // Fvector	vFOOT_size	= pSettings->r_fvector3	(section,"ph_foot_size"		);
    // bb.set	(vFOOT_center,vFOOT_center); bb.grow(vFOOT_size);
    ////m_PhysicMovementControl->SetFoots	(vFOOT_center,vFOOT_size);

    // m_PhysicMovementControl: Crash speed and mass
    float cs_min = pSettings->r_float(section, "ph_crash_speed_min");
    float cs_max = pSettings->r_float(section, "ph_crash_speed_max");
    float mass = pSettings->r_float(section, "ph_mass");
    character_physics_support()->movement()->SetCrashSpeeds(cs_min, cs_max);
    character_physics_support()->movement()->SetMass(mass);
    if (pSettings->line_exist(section, "stalker_restrictor_radius"))
        character_physics_support()->movement()->SetActorRestrictorRadius(
            rtStalker, pSettings->r_float(section, "stalker_restrictor_radius"));
    if (pSettings->line_exist(section, "stalker_small_restrictor_radius"))
        character_physics_support()->movement()->SetActorRestrictorRadius(
            rtStalkerSmall, pSettings->r_float(section, "stalker_small_restrictor_radius"));
    if (pSettings->line_exist(section, "medium_monster_restrictor_radius"))
        character_physics_support()->movement()->SetActorRestrictorRadius(
            rtMonsterMedium, pSettings->r_float(section, "medium_monster_restrictor_radius"));
    character_physics_support()->movement()->Load(section);

    set_box(section, *character_physics_support()->movement(), 2);
    set_box(section, *character_physics_support()->movement(), 1);
    set_box(section, *character_physics_support()->movement(), 0);

    m_fWalkAccel = pSettings->r_float(section, "walk_accel");
    m_fJumpSpeed = pSettings->r_float(section, "jump_speed");
    m_fRunFactor = pSettings->r_float(section, "run_coef");
    m_fRunBackFactor = pSettings->r_float(section, "run_back_coef");
    m_fWalkBackFactor = pSettings->r_float(section, "walk_back_coef");
    m_fCrouchFactor = pSettings->r_float(section, "crouch_coef");
    m_fClimbFactor = pSettings->r_float(section, "climb_coef");
    m_fSprintFactor = pSettings->r_float(section, "sprint_koef");

    m_fWalk_StrafeFactor = READ_IF_EXISTS(pSettings, r_float, section, "walk_strafe_coef", 1.0f);
    m_fRun_StrafeFactor = READ_IF_EXISTS(pSettings, r_float, section, "run_strafe_coef", 1.0f);

    m_fCamHeightFactor = pSettings->r_float(section, "camera_height_factor");
    character_physics_support()->movement()->SetJumpUpVelocity(m_fJumpSpeed);
    float AirControlParam = pSettings->r_float(section, "air_control_param");
    character_physics_support()->movement()->SetAirControlParam(AirControlParam);

    m_fPickupInfoRadius = pSettings->r_float(section, "pickup_info_radius");

    m_fFeelGrenadeRadius = pSettings->read_if_exists<float>(section, "feel_grenade_radius", 10.0f);
    m_fFeelGrenadeTime = pSettings->read_if_exists<float>(section, "feel_grenade_time", 1.0f);
    m_fFeelGrenadeTime *= 1000.0f;

    character_physics_support()->in_Load(section);

    if (!GEnv.isDedicatedServer)
    {
        string256 buf;

        cpcstr hit_snd_sect = pSettings->r_string(section, "hit_sounds");
        for (int hit_type = 0; hit_type < (int)ALife::eHitTypeMax; ++hit_type)
        {

            cpcstr hit_name = ALife::g_cafHitType2String((ALife::EHitType)hit_type);
            cpcstr hit_snds = READ_IF_EXISTS(pSettings, r_string, hit_snd_sect, hit_name, "");
            const int cnt = _GetItemCount(hit_snds);
#ifndef MASTER_GOLD
            if (cnt == 0)
            {
                Msg("~ [%s] is missing sounds for type [%s]", hit_snd_sect, hit_name);
            }
#endif
            sndHit[hit_type].reserve(cnt);
            for (int i = 0; i < cnt; ++i)
            {
                sndHit[hit_type].emplace_back().create(_GetItem(hit_snds, i, buf), st_Effect, sg_SourceType);
            }
        }

        sndDie[0].create(strconcat(buf, cName().c_str(), "\\die0"), st_Effect, SOUND_TYPE_MONSTER_DYING);
        sndDie[1].create(strconcat(buf, cName().c_str(), "\\die1"), st_Effect, SOUND_TYPE_MONSTER_DYING);
        sndDie[2].create(strconcat(buf, cName().c_str(), "\\die2"), st_Effect, SOUND_TYPE_MONSTER_DYING);
        sndDie[3].create(strconcat(buf, cName().c_str(), "\\die3"), st_Effect, SOUND_TYPE_MONSTER_DYING);

        m_HeavyBreathSnd.create(
            pSettings->r_string(section, "heavy_breath_snd"), st_Effect, SOUND_TYPE_MONSTER_INJURING);
        m_BloodSnd.create(pSettings->r_string(section, "heavy_blood_snd"), st_Effect, SOUND_TYPE_MONSTER_INJURING);
        if (!pSettings->line_exist(section, "heavy_danger_snd"))
            m_DangerSnd = m_BloodSnd;
        else
        {
            m_DangerSnd.create(pSettings->r_string(section, "heavy_danger_snd"),
                st_Effect, SOUND_TYPE_MONSTER_INJURING);
        }
    }
    if (psActorFlags.test(AF_PSP))
        cam_Set(eacLookAt);
    else
        cam_Set(eacFirstEye);

    // sheduler
    shedule.t_min = shedule.t_max = 1;

    // настройки дисперсии стрельбы
    m_fDispBase = pSettings->r_float(section, "disp_base");
    m_fDispBase = deg2rad(m_fDispBase);

    m_fDispAim = pSettings->r_float(section, "disp_aim");
    m_fDispAim = deg2rad(m_fDispAim);

    m_fDispVelFactor = pSettings->r_float(section, "disp_vel_factor");
    m_fDispAccelFactor = pSettings->r_float(section, "disp_accel_factor");
    m_fDispCrouchFactor = pSettings->r_float(section, "disp_crouch_factor");
    m_fDispCrouchNoAccelFactor = pSettings->r_float(section, "disp_crouch_no_acc_factor");

    LPCSTR default_outfit = READ_IF_EXISTS(pSettings, r_string, section, "default_outfit", 0);
    SetDefaultVisualOutfit(default_outfit);

    invincibility_fire_shield_1st = READ_IF_EXISTS(pSettings, r_string, section, "Invincibility_Shield_1st", 0);
    invincibility_fire_shield_3rd = READ_IF_EXISTS(pSettings, r_string, section, "Invincibility_Shield_3rd", 0);
    //-----------------------------------------
    m_AutoPickUp_AABB =
        READ_IF_EXISTS(pSettings, r_fvector3, section, "AutoPickUp_AABB", Fvector().set(0.02f, 0.02f, 0.02f));
    m_AutoPickUp_AABB_Offset =
        READ_IF_EXISTS(pSettings, r_fvector3, section, "AutoPickUp_AABB_offs", Fvector().set(0, 0, 0));

    m_sCharacterUseAction = "character_use";
    m_sDeadCharacterUseAction = "dead_character_use";
    m_sDeadCharacterUseOrDragAction = "dead_character_use_or_drag";
    m_sDeadCharacterDontUseAction = "dead_character_dont_use";
    m_sCarCharacterUseAction = "car_character_use";
    m_sInventoryItemUseAction = "inventory_item_use";
    m_sInventoryBoxUseAction = "inventory_box_use";
    //---------------------------------------------------------------------
    m_sHeadShotParticle = READ_IF_EXISTS(pSettings, r_string, section, "HeadShotParticle", 0);
}

void CActor::PHHit(SHit& H) { m_pPhysics_support->in_Hit(H, false); }
struct playing_pred
{
    IC bool operator()(ref_sound& s) { return (NULL != s._feedback()); }
};

void CActor::Hit(SHit* pHDS)
{
    bool b_initiated = pHDS->aim_bullet; // physics strike by poltergeist

    pHDS->aim_bullet = false;

    SHit& HDS = *pHDS;
    if (HDS.hit_type < ALife::eHitTypeBurn || HDS.hit_type >= ALife::eHitTypeMax)
    {
        string256 err;
        xr_sprintf(err, "Unknown/unregistered hit type [%d]", HDS.hit_type);
        R_ASSERT2(0, err);
    }
#ifdef DEBUG
    if (ph_dbg_draw_mask.test(phDbgCharacterControl))
    {
        DBG_OpenCashedDraw();
        Fvector to;
        to.add(Position(), Fvector().mul(HDS.dir, HDS.phys_impulse()));
        DBG_DrawLine(Position(), to, color_xrgb(124, 124, 0));
        DBG_ClosedCashedDraw(500);
    }
#endif // DEBUG

    float feedback_duration = default_feedback_duration;
    bool bPlaySound = true;
    if (!g_Alive())
        bPlaySound = false;

    if (!IsGameTypeSingle() && !GEnv.isDedicatedServer)
    {
        game_PlayerState* ps = Game().GetPlayerByGameID(ID());
        if (ps && ps->testFlag(GAME_PLAYER_FLAG_INVINCIBLE))
        {
            bPlaySound = false;
            if (Device.dwFrame != last_hit_frame && HDS.bone() != BI_NONE)
            {
                // вычислить позицию и направленность партикла
                Fmatrix pos;

                CParticlesPlayer::MakeXFORM(this, HDS.bone(), HDS.dir, HDS.p_in_bone_space, pos);

                // установить particles
                CParticlesObject* ps = NULL;

                if (eacFirstEye == cam_active && this == Level().CurrentEntity())
                    ps = CParticlesObject::Create(invincibility_fire_shield_1st, TRUE);
                else
                    ps = CParticlesObject::Create(invincibility_fire_shield_3rd, TRUE);

                ps->UpdateParent(pos, Fvector().set(0.f, 0.f, 0.f));
                GamePersistent().ps_needtoplay.push_back(ps);
            };
        };

        last_hit_frame = Device.dwFrame;
    };

    if (!GEnv.isDedicatedServer && !sndHit[HDS.hit_type].empty() && conditions().PlayHitSound(pHDS))
    {
        ref_sound& S = sndHit[HDS.hit_type][Random.randI(sndHit[HDS.hit_type].size())];
        bool b_snd_hit_playing = sndHit[HDS.hit_type].end() !=
            std::find_if(sndHit[HDS.hit_type].begin(), sndHit[HDS.hit_type].end(), playing_pred());

        if (ALife::eHitTypeExplosion == HDS.hit_type)
        {
            if (this == Level().CurrentControlEntity())
            {
                S.set_volume(10.0f);
                if (!m_sndShockEffector)
                {
                    m_sndShockEffector = xr_new<SndShockEffector>();
                    m_sndShockEffector->Start(this, float(S.get_length_sec() * 1000.0f), HDS.damage());
                }
            }
            else
                bPlaySound = false;
        }
        if (bPlaySound && !b_snd_hit_playing)
        {
            Fvector point = Position();
            point.y += CameraHeight();
            S.play_at_pos(this, point);
        }
        if (S.get_length_sec() > default_feedback_duration)
            feedback_duration = S.get_length_sec();
    }

    float high_freq_feedback = clampr(HDS.damage(), 0.f, 1.f);
    if (high_freq_feedback < 0.01f)
        high_freq_feedback *= 100.f;
    else
        high_freq_feedback *= 10.f;

    float low_freq_feedback;
    switch (HDS.hit_type)
    {
    case ALife::eHitTypeShock:
    case ALife::eHitTypeRadiation:
        low_freq_feedback = 0.f;
        break;

    case ALife::eHitTypeBurn:
    case ALife::eHitTypeLightBurn:
    case ALife::eHitTypeChemicalBurn:
    case ALife::eHitTypeTelepatic:
        if (HDS.damage() < 0.01f)
        {
            low_freq_feedback = 0.f;
            break;
        }
        [[fallthrough]];

    default:
    {
        low_freq_feedback = clampr(HDS.phys_impulse(), 0.f, 1.f);
        if (fis_zero(low_freq_feedback))
            low_freq_feedback = high_freq_feedback;
        else if (low_freq_feedback >= 10.f)
            low_freq_feedback /= 100.f;
        else if (low_freq_feedback >= 1.f)
            low_freq_feedback /= 10.f;
        else if (low_freq_feedback >= 0.1f)
            low_freq_feedback /= 5.f;
        break;
    }
    } // switch (HDS.hit_type)

    // Feedback with low freq for a little,
    // feedback with high freq rest of the time.
    if (!GEnv.isDedicatedServer && ALife::eHitTypeExplosion == HDS.hit_type)
    {
        m_controller_feedback =
        {
            /*.high_freq    =*/ high_freq_feedback,
            /*.duration     =*/ feedback_duration,
            /*.submit_time  =*/ Device.fTimeGlobal,
            /*.update_time  =*/ Device.fTimeGlobal + default_feedback_duration,
            /*.needs_update =*/ true
        };
    }

    if (!GEnv.isDedicatedServer && !m_sndShockEffector)
    {
        pInput->Feedback(CInput::FeedbackController, low_freq_feedback, high_freq_feedback, feedback_duration);
    }

    // slow actor, only when he gets hit
    m_hit_slowmo = conditions().HitSlowmo(pHDS);

    //---------------------------------------------------------------
    if ((Level().CurrentViewEntity() == this) && !GEnv.isDedicatedServer && (HDS.hit_type == ALife::eHitTypeFireWound))
    {
        IGameObject* pLastHitter = Level().Objects.net_Find(m_iLastHitterID);
        IGameObject* pLastHittingWeapon = Level().Objects.net_Find(m_iLastHittingWeaponID);
        HitSector(pLastHitter, pLastHittingWeapon);
    }

    if ((mstate_real & mcSprint) && Level().CurrentControlEntity() == this && conditions().DisableSprint(pHDS))
    {
        bool const is_special_burn_hit_2_self = (pHDS->who == this) && (pHDS->boneID == BI_NONE) &&
            ((pHDS->hit_type == ALife::eHitTypeBurn) || (pHDS->hit_type == ALife::eHitTypeLightBurn));
        if (!is_special_burn_hit_2_self)
        {
            mstate_wishful &= ~mcSprint;
        }
    }
    if (!GEnv.isDedicatedServer && !m_disabled_hitmarks)
    {
        bool b_fireWound = (pHDS->hit_type == ALife::eHitTypeFireWound || pHDS->hit_type == ALife::eHitTypeWound_2);
        b_initiated = b_initiated && (pHDS->hit_type == ALife::eHitTypeStrike);

        if (b_fireWound || b_initiated)
            HitMark(HDS.damage(), HDS.dir, HDS.who, HDS.bone(), HDS.p_in_bone_space, HDS.impulse, HDS.hit_type);
    }

    if (IsGameTypeSingle())
    {
        if (GodMode())
        {
            HDS.power = 0.0f;
            inherited::Hit(&HDS);
            return;
        }

        HDS.power = HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);
        HDS.add_wound = true;
        if (g_Alive())
        {
            CScriptHit tLuaHit;

            tLuaHit.m_fPower = HDS.power;
            tLuaHit.m_fImpulse = HDS.impulse;
            tLuaHit.m_tDirection = HDS.direction();
            tLuaHit.m_tHitType = HDS.hit_type;
            tLuaHit.m_tpDraftsman = smart_cast<const CGameObject*>(HDS.who)->lua_game_object();

            luabind::functor<bool> funct;
            if (GEnv.ScriptEngine->functor("_G.CActor__BeforeHitCallback", funct))
            {
                if (!funct(smart_cast<CGameObject*>(this->lua_game_object()), &tLuaHit, HDS.boneID))
                    return;
            }

            HDS.power = tLuaHit.m_fPower;
            HDS.impulse = tLuaHit.m_fImpulse;
            HDS.dir = tLuaHit.m_tDirection;
            HDS.hit_type = (ALife::EHitType)(tLuaHit.m_tHitType);
            //HDS.who = smart_cast<CObject*>(tLuaHit.m_tpDraftsman->object());
            //HDS.whoID = tLuaHit.m_tpDraftsman->ID();

            /* AVO: send script callback*/
            callback(GameObject::eHit)(
                this->lua_game_object(),
                HDS.damage(),
                HDS.direction(),
                smart_cast<const CGameObject*>(HDS.who)->lua_game_object(),
                HDS.boneID
            );
        }
        inherited::Hit(&HDS);
    }
    else
    {
        m_bWasBackStabbed = false;
        if (HDS.hit_type == ALife::eHitTypeWound_2 && Check_for_BackStab_Bone(HDS.bone()))
        {
            // convert impulse into local coordinate system
            Fmatrix mInvXForm;
            mInvXForm.invert(XFORM());
            Fvector vLocalDir;
            mInvXForm.transform_dir(vLocalDir, HDS.dir);
            vLocalDir.invert();

            Fvector a = {0, 0, 1};
            float res = a.dotproduct(vLocalDir);
            if (res < -0.707)
            {
                game_PlayerState* ps = Game().GetPlayerByGameID(ID());

                if (!ps || !ps->testFlag(GAME_PLAYER_FLAG_INVINCIBLE))
                    m_bWasBackStabbed = true;
            }
        };

        float hit_power = 0.0f;

        if (m_bWasBackStabbed)
            hit_power = (HDS.damage() == 0) ? 0 : 100000.0f;
        else
            hit_power = HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);

        HDS.power = hit_power;
        HDS.add_wound = true;
        inherited::Hit(&HDS);
    }
}

void CActor::HitMark(float P, Fvector dir, IGameObject* who_object, s16 element, Fvector position_in_bone_space,
    float impulse, ALife::EHitType hit_type_)
{
    // hit marker
    if (/*(hit_type==ALife::eHitTypeFireWound||hit_type==ALife::eHitTypeWound_2) && */
        g_Alive() && Local() && (Level().CurrentEntity() == this))
    {
        HUD().HitMarked(dir);

        CEffectorCam* ce = Cameras().GetCamEffector((ECamEffectorType)effFireHit);
        if (ce)
            return;

        int id = -1;
        Fvector cam_pos, cam_dir, cam_norm;
        cam_Active()->Get(cam_pos, cam_dir, cam_norm);
        cam_dir.normalize_safe();
        dir.normalize_safe();

        float ang_diff = angle_difference(cam_dir.getH(), dir.getH());
        Fvector cp;
        cp.crossproduct(cam_dir, dir);
        bool bUp = (cp.y > 0.0f);

        Fvector cross;
        cross.crossproduct(cam_dir, dir);
        VERIFY(ang_diff >= 0.0f && ang_diff <= PI);

        float _s1 = PI_DIV_8;
        float _s2 = _s1 + PI_DIV_4;
        float _s3 = _s2 + PI_DIV_4;
        float _s4 = _s3 + PI_DIV_4;

        if (ang_diff <= _s1)
        {
            id = 2;
        }
        else if (ang_diff > _s1 && ang_diff <= _s2)
        {
            id = (bUp) ? 5 : 7;
        }
        else if (ang_diff > _s2 && ang_diff <= _s3)
        {
            id = (bUp) ? 3 : 1;
        }
        else if (ang_diff > _s3 && ang_diff <= _s4)
        {
            id = (bUp) ? 4 : 6;
        }
        else if (ang_diff > _s4)
        {
            id = 0;
        }
        else
        {
            VERIFY(0);
        }

        string64 sect_name;
        xr_sprintf(sect_name, "effector_fire_hit_%d", id);
        AddEffector(this, effFireHit, sect_name, P * 0.001f);

    } // if hit_type
}

void CActor::HitSignal(float perc, Fvector& vLocalDir, IGameObject* who, s16 element)
{
    //AVO: get bone names from IDs
    //cpcstr bone_name = smart_cast<IKinematics*>(this->Visual())->LL_BoneName_dbg(element);
    //Msg("Bone [%d]->[%s]", element, bone_name);
    //-AVO

    if (g_Alive())
    {
        // check damage bone
        Fvector D;
        XFORM().transform_dir(D, vLocalDir);

        float yaw, pitch;
        D.getHP(yaw, pitch);
        IRenderVisual* pV = Visual();
        IKinematicsAnimated* tpKinematics = smart_cast<IKinematicsAnimated*>(pV);
        IKinematics* pK = smart_cast<IKinematics*>(pV);
        VERIFY(tpKinematics);
#pragma todo("Dima to Dima : forward-back bone impulse direction has been determined incorrectly!")
        MotionID motion_ID = m_anims->m_normal.m_damage[iFloor(pK->LL_GetBoneInstance(element).get_param(1) +
            (angle_difference(r_model_yaw + r_model_yaw_delta, yaw) <= PI_DIV_2 ? 0 : 1))];
        float power_factor = perc / 100.f;
        clamp(power_factor, 0.f, 1.f);
        VERIFY(motion_ID.valid());
        tpKinematics->PlayFX(motion_ID, power_factor);
    }
}
void start_tutorial(LPCSTR name);

// net131: точка старта уровня, её ведёт game_sv_single.cpp.
extern bool g_level_start_known;
extern Fvector g_level_start_position;
extern Fvector g_level_start_angle;

// net131: смерть хоста в одиночной игре безальтернативна - экран game_over и
// загрузка сейва. А загрузка на listen-сервере перезапускает уровень у ОБОИХ:
// xrServer::OnMessage отвечает на M_LOAD_GAME широковещалкой (xrServer.cpp:597),
// и клиент уходит в MakeReconnect (Level_network_messages.cpp:354).
//
// Воскресить уже умершего актёра движок не умеет (у CEntityAlive нет обратной
// операции к Die), а хостовый актёр - это ещё и актёр A-Life: пересоздать его,
// как второго игрока в net128, нельзя, на нём держатся сейвы, сюжет и
// graph().actor(). Поэтому не воскрешаем, а НЕ ДАЁМ УМЕРЕТЬ: поднимаем
// состояние и переносим на точку старта.
//
// Перехват стоит в CEntity::KillEntity - это единственная воронка смерти: туда
// ведут и CEntityAlive::shedule_Update (здоровье дошло до нуля), и CEntity::Hit
// (удар убил сразу). Здоровье поднимаем прямо здесь, иначе следующий же тик
// shedule_Update снова увидит !g_Alive() и позовёт KillEntity.
bool CActor::try_coop_respawn()
{
    if (!IsGameTypeSingle() || !OnServer())
        return false;
    if (Level().CurrentControlEntity() != this)
        return false; // актёр второго игрока - у него свой респавн (net128)
    if (!Level().Server || Level().Server->GetClientsCount() < 2)
        return false; // обычная одиночная игра: смерть остаётся смертью
    if (!g_level_start_known)
        return false;

    CActorCondition& c = conditions();
    c.ClearWounds();
    c.SetHealth(c.GetMaxHealth());
    c.SetPower(1.f);
    c.ChangeRadiation(-c.GetRadiation());
    c.ChangePsyHealth(1.f - c.GetPsyHealth());

    MoveActor(g_level_start_position, g_level_start_angle);

    Msg("* single/listen: host would have died - respawned at level start [%f,%f,%f]", g_level_start_position.x,
        g_level_start_position.y, g_level_start_position.z);
    return true;
}

void CActor::Die(IGameObject* who)
{
#ifdef DEBUG
    Msg("--- Actor [%s] dies !", this->Name());
#endif // #ifdef DEBUG

    // net127: отметка о смерти актёра в обоих логах - чтобы сопоставить её по
    // времени с тем, кто и почему следом рвёт уровень (см. net127 в net_Stop
    // и MakeReconnect).
    DiagMsg("~ net127 actor die: id=%u local=%d server=%d puppet=%d control=%d killer=[%s]", u32(ID()), Local() ? 1 : 0,
        OnServer() ? 1 : 0, Level().IsPuppetClient() ? 1 : 0,
        (Level().CurrentControlEntity() == this) ? 1 : 0, who ? who->cName().c_str() : "none");

    inherited::Die(who);

    if (OnServer())
    {
        u16 I = inventory().FirstSlot();
        u16 E = inventory().LastSlot();

        for (; I <= E; ++I)
        {
            PIItem item_in_slot = inventory().ItemFromSlot(I);
            if (I == inventory().GetActiveSlot())
            {
                if (item_in_slot)
                {
                    if (IsGameTypeSingle())
                    {
                        CGrenade* grenade = smart_cast<CGrenade*>(item_in_slot);
                        if (grenade)
                            grenade->DropGrenade();
                        else
                            item_in_slot->SetDropManual(TRUE);
                    }
                    else
                    {
                        // This logic we do on a server site
                        /*
                        if ((*I).m_pIItem->object().CLS_ID != CLSID_OBJECT_W_KNIFE)
                        {
                            (*I).m_pIItem->SetDropManual(TRUE);
                        }*/
                    }
                };
                continue;
            }
            else
            {
                CCustomOutfit* pOutfit = smart_cast<CCustomOutfit*>(item_in_slot);
                if (pOutfit)
                    continue;
            };
            if (item_in_slot)
                inventory().Ruck(item_in_slot);
        };

        ///!!! чистка пояса
        TIItemContainer& l_blist = inventory().m_belt;
        while (!l_blist.empty())
            inventory().Ruck(l_blist.front());

        if (!IsGameTypeSingle())
        {
            // if we are on server and actor has PDA - destroy PDA
            for (auto& l_it : inventory().m_ruck)
            {
                if (GameID() == eGameIDArtefactHunt)
                {
                    auto pArtefact = smart_cast<CArtefact*>(l_it);
                    if (pArtefact)
                    {
                        l_it->SetDropManual(true);
                        continue;
                    }
                }
            }
        }
    }

    if (!GEnv.isDedicatedServer)
    {
        sndDie[Random.randI(SND_DIE_COUNT)].play_at_pos(this, Position());

        m_HeavyBreathSnd.stop();
        m_BloodSnd.stop();
        m_DangerSnd.stop();
    }

    if (IsGameTypeSingle())
    {
        pcstr camera = READ_IF_EXISTS(pSettingsOpenXRay, r_string, "gameplay", "actor_death_camera", "freelook");

        if (xr_strcmp("firsteye", camera) == 0 || g_first_person_death)
            cam_Set(eacFirstEye);
        else if (xr_strcmp("freelook", camera) == 0)
            cam_Set(eacFreeLook);
        else if (xr_strcmp("fixedlook", camera) == 0)
            cam_Set(eacFixedLookAt);

        // net129: вот здесь одиночная игра и объявляется законченной -
        // start_tutorial("game_over") запускает CUISequencer с экраном смерти,
        // который блокирует управление и заканчивается меню только с загрузкой
        // сейва. Условие выше спрашивает про РЕЖИМ ИГРЫ, а не про то, чья это
        // смерть, - знакомое семейство ошибок (IsGameTypeSingle() истинен и у
        // хоста, и у клиента-марионетки). Последствий два:
        //
        //   * CActor::Die для актёра ВТОРОГО игрока выполняется и на хосте
        //     (зонд net127 показал там local=1 server=1) - хост получал экран
        //     "game over" из-за чужой смерти;
        //   * клиент получал его же и после респавна (net128) оставался в нём
        //     навсегда: новый актёр жив, а экран ждёт загрузки сейва.
        //
        // Правильный вопрос: кончается ли игра ИМЕННО НА ЭТОЙ МАШИНЕ, то есть
        // умер ли актёр, которым здесь играют, и не второй ли это игрок
        // (второго мы возрождаем сами - game_sv_Single::respawn_client).
        // net1420: и только при живой симуляции - без неё хоста возрождает сервер, как любого игрока.
        const bool game_over_here =
            (Level().CurrentControlEntity() == this) && !Level().IsPuppetClient() && ai().get_alife();
        if (game_over_here)
        {
            CurrentGameUI()->HideShownDialogs();
            start_tutorial("game_over");
        }
    }
    else
    {
        cam_Set(eacFixedLookAt);
    }

    mstate_wishful &= ~mcAnyMove;
    mstate_real &= ~mcAnyMove;

    xr_delete(m_sndShockEffector);
}

void CActor::SwitchOutBorder(bool new_border_state)
{
    if (new_border_state)
    {
        callback(GameObject::eExitLevelBorder)(lua_game_object());
    }
    else
    {
        //.		Msg("enter level border");
        callback(GameObject::eEnterLevelBorder)(lua_game_object());
    }
    m_bOutBorder = new_border_state;
}

void CActor::g_Physics(Fvector& _accel, float jump, float dt)
{
    // Correct accel
    Fvector accel;
    accel.set(_accel);
    m_hit_slowmo -= dt;
    if (m_hit_slowmo < 0)
        m_hit_slowmo = 0.f;

    accel.mul(1.f - m_hit_slowmo);

    if (g_Alive())
    {
        if (mstate_real & mcClimb && !cameras[eacFirstEye]->bClampYaw)
            accel.set(0.f, 0.f, 0.f);
        character_physics_support()->movement()->Calculate(accel, cameras[cam_active]->vDirection, 0, jump, dt, false);
        bool new_border_state = character_physics_support()->movement()->isOutBorder();
        if (m_bOutBorder != new_border_state && Level().CurrentControlEntity() == this)
        {
            SwitchOutBorder(new_border_state);
        }
#ifndef MASTER_GOLD
        if (!psActorFlags.test(AF_NO_CLIP))
#endif
        {
            character_physics_support()->movement()->GetPosition(Position());
        }
        character_physics_support()->movement()->bSleep = false;
    }

    if (Local() && g_Alive())
    {
        if (character_physics_support()->movement()->gcontact_Was)
            Cameras().AddCamEffector(xr_new<CEffectorFall>(character_physics_support()->movement()->gcontact_Power));

        // Fun Mod: падение не калечит. Гасим не только урон, но и сам факт
        // попадания - иначе сработает CActor::Hit со своим звуком и эффектом,
        // и «не больно» выглядело бы как «больно, но здоровье не убыло».
        // Значение обнуляем здесь же, иначе оно придёт следующим кадром.
        if (xrGameFunMode())
        {
            character_physics_support()->movement()->gcontact_HealthLost = 0.f;
            if (ICollisionDamageInfo* di = character_physics_support()->movement()->CollisionDamageInfo())
                di->GetAndResetInitiated();
        }

        if (!fis_zero(character_physics_support()->movement()->gcontact_HealthLost))
        {
            VERIFY(character_physics_support());
            VERIFY(character_physics_support()->movement());
            ICollisionDamageInfo* di = character_physics_support()->movement()->CollisionDamageInfo();
            VERIFY(di);
            bool b_hit_initiated = di->GetAndResetInitiated();
            Fvector hdir;
            di->HitDir(hdir);
            SetHitInfo(this, NULL, 0, Fvector().set(0, 0, 0), hdir);
            //				Hit
            //(m_PhysicMovementControl->gcontact_HealthLost,hdir,di->DamageInitiator(),m_PhysicMovementControl->ContactBone(),di->HitPos(),0.f,ALife::eHitTypeStrike);//s16(6
            //+ 2*::Random.randI(0,2))
            if (Level().CurrentControlEntity() == this)
            {
                SHit HDS = SHit(character_physics_support()->movement()->gcontact_HealthLost,
                    //.								0.0f,
                    hdir, di->DamageInitiator(), character_physics_support()->movement()->ContactBone(), di->HitPos(),
                    0.f, di->HitType(), 0.0f, b_hit_initiated);
                //				Hit(&HDS);

                NET_Packet l_P;
                HDS.GenHeader(GE_HIT, ID());
                HDS.whoID = di->DamageInitiator()->ID();
                HDS.weaponID = di->DamageInitiator()->ID();
                HDS.Write_Packet(l_P);

                u_EventSend(l_P);
            }
        }
    }
}
extern ENGINE_API float g_fov;

float CActor::currentFOV()
{
    if (!psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        return g_fov;

    CWeapon* pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());

    // net700: без текстуры прицела - поле зрения по доле подъёма оружия (и при выходе из прицела)
    if (eacFirstEye == cam_active && pWeapon && !pWeapon->ZoomTexture())
        return pWeapon->AimFov(g_fov);
    if (eacFirstEye == cam_active && pWeapon && pWeapon->IsZoomed() &&
        (!pWeapon->ZoomTexture() || (!pWeapon->IsRotatingToZoom() && pWeapon->ZoomTexture())))
    {
        return pWeapon->GetZoomFactor() * (0.75f);
    }
    else
    {
        return g_fov;
    }
}

// net221 (S6): защита слуха актёра - костюм и шлем (1 - (1 - a)(1 - b)).
static float actor_hearing_protection(CActor& actor)
{
    float open = 1.f;
    if (const CCustomOutfit* outfit = actor.GetOutfit())
        open *= 1.f - std::clamp(outfit->m_out->hearing_protection, 0.f, 1.f);
    if (const CHelmet* helmet = smart_cast<CHelmet*>(actor.inventory().ItemFromSlot(HELMET_SLOT)))
        open *= 1.f - std::clamp(helmet->m_hlm->hearing_protection, 0.f, 1.f);
    return 1.f - open;
}

void CActor::UpdateCL()
{
    player_profile::tick(*this); // net1276 (GS1): отложенная сверка профиля после загрузки
    if (GEnv.Sound && Level().CurrentViewEntity() == this) // net221
        GEnv.Sound->set_hearing_protection(actor_hearing_protection(*this));
    if (const std::optional<mp::ServerAuthority> server = mp::as_server()) // net187
        mp::server::talk::update(*server, *this); // net162: разговор удалённого игрока прерван на сервере
    if (g_Alive() && !m_holder) // net375: трава под ногами приминается (картинка, xrEngine/world)
        world::instance().add_bender(ID(), Position(), 0.55f);
    if (g_Alive() && Level().CurrentViewEntity() == this)
    {
        if (CurrentGameUI() && !CurrentGameUI()->TopInputReceiver() && !m_holder)
        {
            const bool allowed = psActorFlags.test(AF_MULTI_ITEM_PICKUP);

            for (u8 i = 0; i < bindtypes_count && allowed; ++i)
            {
                const int dik = GetActionDik(kUSE, i);
                if (dik && pInput->iGetAsyncKeyState(dik))
                    m_bPickupMode = true;
            }
        }
        else
        {
            m_bPickupMode = false;
        }
    }

    // net361: разбивка UpdateCL по частям (-frame_diag, семья actor_cl) - на null-рендере
    // UpdateCL актёра сервера стоил 75 мс на кадр, а где - не видно
    {
        frame_census::Scope census_part("actor_cl", "inventory");
        UpdateInventoryOwner(Device.dwTimeDelta);
    }

    if (m_feel_touch_characters > 0)
    {
        for (auto& it : feel_touch)
        {
            auto sh = smart_cast<CPhysicsShellHolder*>(it);
            if (sh)
            {
                auto shcps = sh->character_physics_support();
                if (shcps)
                    shcps->movement()->UpdateObjectBox(shcps->movement()->PHCharacter());
            }
        }
    }
    if (m_holder)
        m_holder->UpdateEx(currentFOV());

    m_snd_noise -= 0.3f * Device.fTimeDelta;

    {
        frame_census::Scope census_part("actor_cl", "inherited");
        inherited::UpdateCL();
    }
    {
        frame_census::Scope census_part("actor_cl", "physics");
        m_pPhysics_support->in_UpdateCL();
    }
    {
        frame_census::Scope census_part("actor_cl", "pickup");
        if (g_Alive())
            PickupModeUpdate();
        PickupModeUpdate_COD();
    }

    SetZoomAimingMode(false);
    CWeapon* pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());

    {
        frame_census::Scope census_part("actor_cl", "camera");
        cam_Update(float(Device.dwTimeDelta) / 1000.0f, currentFOV());
    }

    // net79: кэш матриц кадра в рендере (Device.OnCameraUpdated -> SetCacheXform)
    // обновляется только тем актёром, который камеру и применил (cam_Update ->
    // Cameras().ApplyDevice() при CurrentEntity() == this). На клиенте актёр
    // хоста - тоже CActor, его UpdateCL идёт раньше локального (меньший id),
    // и вызов отсюда с ещё прошлокадровым Device.mView запирал однократный
    // за кадр OnCameraUpdated: G-буфер рисовался старой камерой, а emissive /
    // forward / HUD - новой (RHost().View()). Отсюда мерцание экранов, стёкол,
    // воды и дрожь оружия только у второго игрока.
    if (Level().CurrentEntity() == this)
        Device.OnCameraUpdated();

    // net50: "дрожь худа рук и оружия вниз" у второго игрока (канал -mp_diag
    // camera). Раз в секунду: сколько кадров актёр смещался вниз/вверх по Y,
    // сколько раз знак dy менялся (дрожь = много смен знака при стоянии на
    // месте), максимальные амплитуды и то же для камеры. Обычная ходьба по
    // ровному даёт down~0, flips~0; проседание с возвратом - down+up с flips
    // каждый кадр.
    if (Level().CurrentControlEntity() == this && mp::diag::enabled(mp::diag::Channel::camera))
    {
        static float s_prev_y = 0.f, s_prev_cam_y = 0.f;
        static u32 s_time = 0, s_frames = 0, s_down = 0, s_up = 0, s_flips = 0;
        static float s_max_down = 0.f, s_max_up = 0.f, s_cam_max = 0.f;
        static int s_last_sign = 0;
        const float y = Position().y;
        const float cam_y = Device.vCameraPosition.y;
        if (s_frames)
        {
            const float dy = y - s_prev_y;
            const float dcam = cam_y - s_prev_cam_y;
            const int sign = dy < -0.001f ? -1 : (dy > 0.001f ? 1 : 0);
            if (sign < 0)
            {
                ++s_down;
                s_max_down = std::max(s_max_down, -dy);
            }
            if (sign > 0)
            {
                ++s_up;
                s_max_up = std::max(s_max_up, dy);
            }
            if (sign && s_last_sign && sign != s_last_sign)
                ++s_flips;
            if (sign)
                s_last_sign = sign;
            s_cam_max = std::max(s_cam_max, _abs(dcam));
        }
        ++s_frames;
        s_prev_y = y;
        s_prev_cam_y = cam_y;
        if (Device.dwTimeGlobal - s_time >= 1000)
        {
            mp::diag::log(mp::diag::Channel::camera,
                "frames=%u down=%u up=%u flips=%u max_down=%.3f max_up=%.3f cam_dy_max=%.3f y=%.3f mstate=%08x env=%d",
                s_frames, s_down, s_up, s_flips, s_max_down, s_max_up, s_cam_max, y, mstate_real,
                int(character_physics_support()->movement()->Environment()));
            s_time = Device.dwTimeGlobal;
            s_frames = 0;
            s_down = s_up = s_flips = 0;
            s_max_down = s_max_up = s_cam_max = 0.f;
            s_last_sign = 0;
        }
    }

    if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
    {
        psHUD_Flags.set(HUD_CROSSHAIR_RT2, true);
        psHUD_Flags.set(HUD_DRAW_RT, true);
    }
    if (pWeapon)
    {
        if (pWeapon->IsZoomed())
        {
            float full_fire_disp = pWeapon->GetFireDispersion(true);

            CEffectorZoomInertion* S = smart_cast<CEffectorZoomInertion*>(Cameras().GetCamEffector(eCEZoom));
            if (S)
                S->SetParams(full_fire_disp);

            SetZoomAimingMode(true);
        }

        if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
        {
            float fire_disp_full = pWeapon->GetFireDispersion(true, true);
            m_fdisp_controller.SetDispertion(fire_disp_full);

            fire_disp_full = m_fdisp_controller.GetCurrentDispertion();

            HUD().SetCrosshairDisp(fire_disp_full, 0.02f);
            HUD().ShowCrosshair(pWeapon->use_crosshair());
#ifdef DEBUG
            HUD().SetFirstBulletCrosshairDisp(pWeapon->GetFirstBulletDisp());
#endif

            BOOL B = !((mstate_real & mcLookout) && !IsGameTypeSingle());

            psHUD_Flags.set(HUD_WEAPON_RT, B);

            B = B && pWeapon->show_crosshair();

            psHUD_Flags.set(HUD_CROSSHAIR_RT2, B);

            psHUD_Flags.set(HUD_DRAW_RT, pWeapon->show_indicators());
        }
    }
    else
    {
        if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
        {
            HUD().SetCrosshairDisp(0.f);
            HUD().ShowCrosshair(false);
        }
    }

    UpdateDefferedMessages();

    if (g_Alive())
    {
        frame_census::Scope census_part("actor_cl", "steps");
        CStepManager::update(this == Level().CurrentViewEntity());
    }

    spatial.type |= STYPE_REACTTOSOUND;

    if (m_sndShockEffector)
    {
        if (this == Level().CurrentViewEntity())
        {
            m_sndShockEffector->Update();

            if (!m_sndShockEffector->InWork() || !g_Alive())
                xr_delete(m_sndShockEffector);
        }
        else
            xr_delete(m_sndShockEffector);
    }
    // Feedback with low freq for a little,
    // feedback with high freq rest of the time.
    if (m_controller_feedback.needs_update)
    {
        if (Device.fTimeGlobal >= m_controller_feedback.update_time)
        {
            const float remaining_duration = m_controller_feedback.duration - (Device.fTimeGlobal - m_controller_feedback.submit_time);

            if (remaining_duration <= EPS_L)
                m_controller_feedback = {};
            else
            {
                const float frequency_part = m_controller_feedback.high_freq / m_controller_feedback.duration;
                const float frequency = m_controller_feedback.high_freq - frequency_part;

                pInput->Feedback(CInput::FeedbackController, 0.f, frequency, remaining_duration);
                m_controller_feedback =
                {
                    /*.high_freq    =*/ frequency,
                    /*.duration     =*/ remaining_duration,
                    /*.submit_time  =*/ Device.fTimeGlobal,
                    /*.update_time  =*/ Device.fTimeGlobal + default_feedback_duration,
                    /*.needs_update =*/ true
                };
            }
        }

    }

    Fmatrix trans;
    if (cam_Active() == cam_FirstEye())
    {
        Cameras().hud_camera_Matrix(trans);
    }
    else
        Cameras().camera_Matrix(trans);

    if (IsFocused())
    {
        frame_census::Scope census_part("actor_cl", "player_hud");
        g_player_hud->update(trans);
    }

    if (psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = false;
}

float NET_Jump = 0;
void CActor::set_state_box(u32 mstate)
{
    if (mstate & mcCrouch)
    {
        if (isActorAccelerated(mstate_real, IsZoomAimingMode()))
            character_physics_support()->movement()->ActivateBox(1, true);
        else
            character_physics_support()->movement()->ActivateBox(2, true);
    }
    else
        character_physics_support()->movement()->ActivateBox(0, true);
}
bool dev_spawn_vehicle(CActor& actor, pcstr section, float dist, float side, const Fvector& look); // console_commands.cpp

void CActor::shedule_Update(u32 DT)
{
    setSVU(OnServer());

    // net253/254: -spawn_vehicle <секция>[,<секция>...] - транспорт перед первым живым актёром,
    // один раз, на сервере (в одиночной игре сервер - этот же процесс); машины - в ряд через 6 м
    if (static bool s_vehicle_done = false; !s_vehicle_done && OnServer() && g_Alive() && ai().get_alife())
    {
        s_vehicle_done = true;
        if (pcstr key = strstr(Core.Params, "-spawn_vehicle "))
        {
            string512 list{};
            sscanf(key + xr_strlen("-spawn_vehicle "), "%511s", list);
            float side = 0.f;
            for (pcstr p = list; *p;)
            {
                string256 section{};
                size_t n = 0;
                while (p[n] && p[n] != ',' && n + 1 < sizeof(section))
                    ++n;
                strncpy(section, p, n);
                section[n] = 0;
                if (section[0])
                    dev_spawn_vehicle(*this, section, 8.f, side, XFORM().k);
                side += 6.f;
                p += n;
                if (*p == ',')
                    ++p;
            }
        }
    }
    //.	UpdateInventoryOwner			(DT);

    if (IsFocused())
    {
        BOOL bHudView = HUDview();
        if (bHudView)
        {
            CInventoryItem* pInvItem = inventory().ActiveItem();
            if (pInvItem)
            {
                CHudItem* pHudItem = smart_cast<CHudItem*>(pInvItem);
                if (pHudItem)
                {
                    if (pHudItem->IsHidden())
                    {
                        g_player_hud->detach_item(pHudItem);
                    }
                    else
                    {
                        g_player_hud->attach_item(pHudItem);
                    }
                }
            }
            else
            {
                g_player_hud->detach_item_idx(0);
                // Msg("---No active item in inventory(), item 0 detached.");
            }
        }
        else
        {
            g_player_hud->detach_all_items();
            // Msg("---No hud view found, all items detached.");
        }
    }

    if (m_holder || !getEnabled() || !Ready())
    {
        m_sDefaultObjAction = nullptr;
        inherited::shedule_Update(DT);
        return;
    }

    clamp(DT, 0u, 100u);
    float dt = float(DT) / 1000.f;
    // net225: части shedule_Update актёра - управление/интерполяция, унаследованное
    // (там же Lua-биндер), хвост (эффекторы, звуки, подбор, аномалии...)
    const u64 census_control = frame_census::enabled() ? frame_census::now_ns() : 0;

    // Check controls, create accel, prelimitary setup "mstate_real"

    //----------- for E3 -----------------------------
    //	if (Local() && (OnClient() || Level().CurrentEntity()==this))
    if (Level().CurrentControlEntity() == this)
    //------------------------------------------------
    {
        g_cl_CheckControls(mstate_wishful, NET_SavedAccel, NET_Jump, dt);
        {
            /*
            if (mstate_real & mcJump)
            {
                NET_Packet	P;
                u_EventGen(P, GE_ACTOR_JUMPING, ID());
                P.w_sdir(NET_SavedAccel);
                P.w_float(NET_Jump);
                u_EventSend(P);
            }
            */
        }
        g_cl_Orientate(mstate_real, dt);
        g_Orientate(mstate_real, dt);

        g_Physics(NET_SavedAccel, NET_Jump, dt);

        g_cl_ValidateMState(dt, mstate_wishful);
        g_SetAnimation(mstate_real);

        // Check for game-contacts
        Fvector C;
        float R;
        // m_PhysicMovementControl->GetBoundingSphere	(C,R);

        Center(C);
        R = Radius();
        feel_touch_update(C, R);
        Feel_Grenade_Update(m_fFeelGrenadeRadius);

        // Dropping
        if (b_DropActivated)
        {
            f_DropPower += dt * 0.1f;
            clamp(f_DropPower, 0.f, 1.f);
        }
        else
        {
            f_DropPower = 0.f;
        }
        {
            mstate_wishful &= ~mcAccel;
            mstate_wishful &= ~mcLStrafe;
            mstate_wishful &= ~mcRStrafe;
            mstate_wishful &= ~mcLLookout;
            mstate_wishful &= ~mcRLookout;
            mstate_wishful &= ~mcFwd;
            mstate_wishful &= ~mcBack;
            extern bool g_bAutoClearCrouch;
            if (g_bAutoClearCrouch)
                mstate_wishful &= ~mcCrouch;
        }
    }
    else
    {
        make_Interpolation();

        if (NET.size())
        {
            //			NET_SavedAccel = NET_Last.p_accel;
            //			mstate_real = mstate_wishful = NET_Last.mstate;

            g_sv_Orientate(mstate_real, dt);
            g_Orientate(mstate_real, dt);
            g_Physics(NET_SavedAccel, NET_Jump, dt);
            if (!m_bInInterpolation)
                g_cl_ValidateMState(dt, mstate_wishful);
            g_SetAnimation(mstate_real);

            set_state_box(NET_Last.mstate);
        }
        mstate_old = mstate_real;
    }
    if (this == Level().CurrentViewEntity())
    {
        UpdateMotionIcon(mstate_real);
    };
    NET_Jump = 0;

    if (census_control)
        frame_census::add_time("actor", "control", frame_census::now_ns() - census_control);
    {
        frame_census::Scope census_scope("actor", "inherited"); // net225
        inherited::shedule_Update(DT);
    }
    frame_census::Scope census_tail("actor", "tail"); // net225: до конца функции

    //эффектор включаемый при ходьбе
    if (!pCamBobbing)
    {
        pCamBobbing = xr_new<CEffectorBobbing>();
        Cameras().AddCamEffector(pCamBobbing);
    }
    pCamBobbing->SetState(mstate_real, conditions().IsLimping(), IsZoomAimingMode());

    //звук тяжелого дыхания при уталости и хромании
    if (this == Level().CurrentControlEntity() && !GEnv.isDedicatedServer)
    {
        if (conditions().IsLimping() && g_Alive() && !psActorFlags.test(AF_GODMODE_RT))
        {
            if (!m_HeavyBreathSnd._feedback())
            {
                m_HeavyBreathSnd.play_at_pos(this, Fvector().set(0, ACTOR_HEIGHT, 0), sm_Looped | sm_2D);
            }
            else
            {
                m_HeavyBreathSnd.set_position(Fvector().set(0, ACTOR_HEIGHT, 0));
            }
        }
        else if (m_HeavyBreathSnd._feedback())
        {
            m_HeavyBreathSnd.stop();
        }

        // -------------------------------
        float bs = conditions().BleedingSpeed();
        if (bs > 0.6f)
        {
            Fvector snd_pos;
            snd_pos.set(0, ACTOR_HEIGHT, 0);
            if (!m_BloodSnd._feedback())
                m_BloodSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
            else
                m_BloodSnd.set_position(snd_pos);

            float v = bs + 0.25f;

            m_BloodSnd.set_volume(v);
        }
        else
        {
            if (m_BloodSnd._feedback())
                m_BloodSnd.stop();
        }

        if (!g_Alive() && m_BloodSnd._feedback())
            m_BloodSnd.stop();
        // -------------------------------
        bs = conditions().GetZoneDanger();
        if (bs > 0.1f)
        {
            Fvector snd_pos;
            snd_pos.set(0, ACTOR_HEIGHT, 0);
            if (!m_DangerSnd._feedback())
                m_DangerSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
            else
                m_DangerSnd.set_position(snd_pos);

            float v = bs + 0.25f;
            //			Msg( "bs            = %.2f", bs );

            m_DangerSnd.set_volume(v);
        }
        else
        {
            if (m_DangerSnd._feedback())
                m_DangerSnd.stop();
        }

        if (!g_Alive() && m_DangerSnd._feedback())
            m_DangerSnd.stop();
    }

    // net916: вид из головы своей модели - модель рисуется как от третьего лица (с оружием в руках), худа нет
    m_tfp_active = g_actor_tfp && HUDview() && g_Alive() && !m_holder && !character_physics_support()->IsRemoved();
    if (!m_tfp_active)
        m_tfp_init = false;
    //если в режиме HUD, то сама модель актера не рисуется
    if (!character_physics_support()->IsRemoved())
        setVisible(!HUDview() || m_tfp_active);
    // net451: от первого лица модель рисует CHUDManager::Render_Body (основной проход) - голова и руки скрыты
    renderable.first_person_body = psActorFlags.test(AF_FIRST_PERSON_BODY) && HUDview() && g_Alive() && !m_holder &&
            !character_physics_support()->IsRemoved() ?
        u8(1 + std::clamp(g_actor_body_show, 0, 100)) : // net462: 1 + % видимого (CKinematics::body_hide)
        u8(0);
    if (renderable.first_person_body == 1) // net462: 0 % - тела не видно совсем (тень - как раньше)
        renderable.first_person_body = 0;
    // net916: скрыта только голова (срез по высоте позы привязки), руки и оружие видны. net917: уровень body_hide -
    // доля, СКРЫТАЯ сверху (а не видимая снизу): show 90 давал срез на 10 % высоты - видны были только ступни
    if (m_tfp_active)
        renderable.first_person_body = u8(1 + std::clamp(100 - g_actor_tfp_show, 0, 99));
    if (renderable.first_person_body && g_actor_body_cut) // net464: режим среза - старший бит
        renderable.first_person_body |= 0x80;

    //что актер видит перед собой
    collide::rq_result& RQ = HUD().GetCurrentRayQuery();

    if (!input_external_handler_installed() && RQ.O && RQ.O->getVisible() && RQ.range < 2.0f)
    {
        m_pObjectWeLookingAt = smart_cast<CGameObject*>(RQ.O);

        CGameObject* game_object = smart_cast<CGameObject*>(RQ.O);
        m_pUsableObject = game_object;
        m_pInvBoxWeLookingAt = smart_cast<CInventoryBox*>(game_object);
        m_pPersonWeLookingAt = game_object->cast_inventory_owner();
        m_pVehicleWeLookingAt = smart_cast<CHolderCustom*>(game_object);
        CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(game_object);

        if (GameID() == eGameIDSingle)
        {
            if (m_pUsableObject && m_pUsableObject->tip_text())
            {
                m_sDefaultObjAction = StringTable().translate(m_pUsableObject->tip_text());
            }
            else
            {
                if (m_pPersonWeLookingAt && pEntityAlive->g_Alive() && m_pPersonWeLookingAt->IsTalkEnabled())
                {
                    m_sDefaultObjAction = m_sCharacterUseAction;
                }
                else if (pEntityAlive && !pEntityAlive->g_Alive())
                {
                    if (m_pPersonWeLookingAt && m_pPersonWeLookingAt->deadbody_closed_status())
                    {
                        m_sDefaultObjAction = m_sDeadCharacterDontUseAction;
                    }
                    else
                    {
                        bool b_allow_drag = !!pSettings->line_exist("ph_capture_visuals", pEntityAlive->cNameVisual());
                        if (b_allow_drag)
                        {
                            m_sDefaultObjAction = m_sDeadCharacterUseOrDragAction;
                        }
                        else if (pEntityAlive->cast_inventory_owner())
                        {
                            m_sDefaultObjAction = m_sDeadCharacterUseAction;
                        }
                    } // m_pPersonWeLookingAt
                }
                else if (m_pVehicleWeLookingAt)
                {
                    m_sDefaultObjAction = m_pVehicleWeLookingAt->m_sUseAction ? m_pVehicleWeLookingAt->m_sUseAction : m_sCarCharacterUseAction;
                }
                else if (m_pObjectWeLookingAt && m_pObjectWeLookingAt->cast_inventory_item() &&
                    m_pObjectWeLookingAt->cast_inventory_item()->CanTake())
                {
                    m_sDefaultObjAction = m_sInventoryItemUseAction;
                }
                else
                {
                    m_sDefaultObjAction = nullptr;
                }
            }
        }
    }
    else
    {
        m_pPersonWeLookingAt = nullptr;
        m_sDefaultObjAction = nullptr;
        m_pUsableObject = nullptr;
        m_pObjectWeLookingAt = nullptr;
        m_pVehicleWeLookingAt = nullptr;
        m_pInvBoxWeLookingAt = nullptr;
    }

    //	UpdateSleep									();

    //для свойст артефактов, находящихся на поясе
    UpdateArtefactsOnBeltAndOutfit();
    m_pPhysics_support->in_shedule_Update(DT);
    Check_for_AutoPickUp();
};
#include "debug/debug_renderer.h"
void CActor::renderable_Render(u32 context_id, IRenderable* root)
{
    VERIFY(_valid(XFORM()));
    // Игроки проходят друг сквозь друга, и камера может оказаться внутри
    // чужой модели: чужого актёра ближе 0.65 м от камеры (до оси его
    // капсулы) не рисуем, как принято в сетевых играх. Тень остаётся.
    if (this != Level().CurrentViewEntity())
    {
        const Fvector& camera = Device.vCameraPosition;
        Fvector axis_point = Position();
        const float feet = axis_point.y;
        axis_point.y = camera.y;
        clamp(axis_point.y, feet, feet + 1.8f);
        if (axis_point.distance_to(camera) < 0.65f)
            return;
    }
    // net464: тело от первого лица сдвинуто назад (RenderFirstPersonBody) - тень своей модели там же, где тело
    Fmatrix fp;
    if (renderable.first_person_body && FirstPersonBodyXForm(fp))
    {
        MakeMeCrow();
        GEnv.Render->add_Visual(context_id, root, Visual(), fp);
        Visual()->getVisData().hom_frame = Device.dwFrame;
        // net555: оружие в руках и вложения - с тем же сдвигом, что тело (их тень - у тени рук, а не впереди)
        const Fvector shift = Fvector().sub(fp.c, XFORM().c);
        CGameObject::render_shift() = &shift; // net1257
        CInventoryOwner::renderable_Render(context_id, root);
        CGameObject::render_shift() = nullptr;
        return;
    }
    inherited::renderable_Render(context_id, root);
    CInventoryOwner::renderable_Render(context_id, root);
}

// net464: матрица тела от первого лица - модель, сдвинутая назад на g_actor_body_shift по направлению взгляда
// (раньше - по направлению модели: она догоняет взгляд с задержкой, и тело «плавало» вокруг камеры)
bool CActor::FirstPersonBodyXForm(Fmatrix& m) const
{
    m = XFORM();
    Fvector back;
    back.setHP(r_torso.yaw, 0.f); // = k модели при r_model_yaw == r_torso.yaw (rotateY(-yaw))
    if (!_valid(back))
        return false;
    m.c.mad(back, m_tfp_active ? 0.f : -g_actor_body_shift); // net916: из головы - без сдвига
    return true;
}

// net451: тело от первого лица - только своя модель (оружие в руках - худ), сдвинутая назад по направлению модели:
// камера оказывается перед грудью, при взгляде вниз видны ноги и корпус; голова и руки скрыты в рендере
// (RenderData::first_person_body, CSkeletonX), тень - полная, как раньше
void CActor::RenderFirstPersonBody(u32 context_id)
{
    if (!renderable.first_person_body || !Visual() || m_tfp_active) // net916: из головы - обычный путь модели
        return;
    Fmatrix m;
    if (!FirstPersonBodyXForm(m)) // net464
        return;
    GEnv.Render->add_Visual(context_id, this, Visual(), m);
}

bool CActor::renderable_ShadowGenerate()
{
    if (m_holder)
        return FALSE;

    return inherited::renderable_ShadowGenerate();
}

void CActor::g_PerformDrop()
{
    b_DropActivated = FALSE;

    PIItem pItem = inventory().ActiveItem();
    if (0 == pItem)
        return;

    if (pItem->IsQuestItem())
        return;

    u16 s = inventory().GetActiveSlot();
    if (inventory().SlotIsPersistent(s))
        return;

    pItem->SetDropManual(TRUE);
}

bool CActor::use_default_throw_force()
{
    if (!g_Alive())
        return false;

    return true;
}

float CActor::missile_throw_force() { return 0.f; }

// HUD
void CActor::OnHUDDraw(u32 context_id, CCustomHUD* hud, IRenderable* root)
{
    R_ASSERT(IsFocused());
    if (!((mstate_real & mcLookout) && !IsGameTypeSingle()))
        g_player_hud->render_hud(context_id, root);
}

void CActor::RenderIndicator(Fvector dpos, float r1, float r2, const ui_shader& IndShader)
{
    if (!g_Alive())
        return;

    GEnv.UIRender->StartPrimitive(4, IUIRender::ptTriStrip, IUIRender::pttLIT);

    CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(u16(m_head));
    Fmatrix M;
    smart_cast<IKinematics*>(Visual())->CalculateBones();
    M.mul(XFORM(), BI.mTransform);

    Fvector pos = M.c;
    pos.add(dpos);
    const Fvector& T = Device.vCameraTop;
    const Fvector& R = Device.vCameraRight;
    Fvector Vr, Vt;
    Vr.x = R.x * r1;
    Vr.y = R.y * r1;
    Vr.z = R.z * r1;
    Vt.x = T.x * r2;
    Vt.y = T.y * r2;
    Vt.z = T.z * r2;

    Fvector a, b, c, d;
    a.sub(Vt, Vr);
    b.add(Vt, Vr);
    c.invert(a);
    d.invert(b);

    GEnv.UIRender->PushPoint(d.x + pos.x, d.y + pos.y, d.z + pos.z, 0xffffffff, 0.f, 1.f);
    GEnv.UIRender->PushPoint(a.x + pos.x, a.y + pos.y, a.z + pos.z, 0xffffffff, 0.f, 0.f);
    GEnv.UIRender->PushPoint(c.x + pos.x, c.y + pos.y, c.z + pos.z, 0xffffffff, 1.f, 1.f);
    GEnv.UIRender->PushPoint(b.x + pos.x, b.y + pos.y, b.z + pos.z, 0xffffffff, 1.f, 0.f);
    // pv->set         (d.x+pos.x,d.y+pos.y,d.z+pos.z, 0xffffffff, 0.f,1.f);        pv++;
    // pv->set         (a.x+pos.x,a.y+pos.y,a.z+pos.z, 0xffffffff, 0.f,0.f);        pv++;
    // pv->set         (c.x+pos.x,c.y+pos.y,c.z+pos.z, 0xffffffff, 1.f,1.f);        pv++;
    // pv->set         (b.x+pos.x,b.y+pos.y,b.z+pos.z, 0xffffffff, 1.f,0.f);        pv++;
    // render
    // dwCount 				= u32(pv-pv_start);
    // RCache.Vertex.Unlock	(dwCount,hFriendlyIndicator->vb_stride);

    GEnv.UIRender->CacheSetXformWorld(Fidentity);
    // RCache.set_xform_world		(Fidentity);
    GEnv.UIRender->SetShader(*IndShader);
    // RCache.set_Shader			(IndShader);
    // RCache.set_Geometry			(hFriendlyIndicator);
    // RCache.Render	   			(D3DPT_TRIANGLESTRIP,dwOffset,0, dwCount, 0, 2);
    GEnv.UIRender->FlushPrimitive();
};

static float mid_size = 0.097f;
//static float fontsize = 15.0f;
static float upsize = 0.33f;

void CActor::RenderText(LPCSTR Text, Fvector dpos, float* pdup, u32 color)
{
    if (!g_Alive())
        return;

    CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(u16(m_head));
    Fmatrix M;
    smart_cast<IKinematics*>(Visual())->CalculateBones();
    M.mul(XFORM(), BI.mTransform);
    //------------------------------------------------
    Fvector v0, v1;
    v0.set(M.c);
    v1.set(M.c);
    Fvector T = Device.vCameraTop;
    v1.add(T);

    Fvector v0r, v1r;
    Device.mFullTransform.transform(v0r, v0);
    Device.mFullTransform.transform(v1r, v1);
    float size = v1r.distance_to(v0r);
    CGameFont* pFont = UI().Font().pFontArial14;
    if (!pFont)
        return;
    //	float OldFontSize = pFont->GetHeight	();
    float delta_up = 0.0f;
    if (size < mid_size)
        delta_up = upsize;
    else
        delta_up = upsize * (mid_size / size);
    dpos.y += delta_up;
    if (size > mid_size)
        size = mid_size;
    //	float NewFontSize = size/mid_size * fontsize;
    //------------------------------------------------
    M.c.y += dpos.y;

    Fvector4 v_res;
    Device.mFullTransform.transform(v_res, M.c);

    if (v_res.z < 0 || v_res.w < 0)
        return;
    if (v_res.x < -1.f || v_res.x > 1.f || v_res.y < -1.f || v_res.y > 1.f)
        return;

    float x = (1.f + v_res.x) / 2.f * (Device.dwWidth);
    float y = (1.f - v_res.y) / 2.f * (Device.dwHeight);

    pFont->SetAligment(CGameFont::alCenter);
    pFont->SetColor(color);
    //	pFont->SetHeight	(NewFontSize);
    pFont->Out(x, y, Text);
    //-------------------------------------------------
    //	pFont->SetHeight(OldFontSize);
    *pdup = delta_up;
};

void CActor::SetPhPosition(const Fmatrix& transform)
{
    if (!m_pPhysicsShell)
    {
        character_physics_support()->movement()->SetPosition(transform.c);
    }
    // else m_phSkeleton->S
}

void CActor::ForceTransform(const Fmatrix& m)
{
    // if( !g_Alive() )
    //			return;
    // VERIFY(_valid(m));
    // XFORM().set( m );
    // if( character_physics_support()->movement()->CharacterExist() )
    //		character_physics_support()->movement()->EnableCharacter();
    // character_physics_support()->set_movement_position( m.c );
    // character_physics_support()->movement()->SetVelocity( 0, 0, 0 );

    character_physics_support()->ForceTransform(m);
    const float block_damage_time_seconds = 2.f;
    if (!IsGameTypeSingle())
        character_physics_support()->movement()->BlockDamageSet(u64(block_damage_time_seconds / fixed_step));
}

void CActor::ForceTransformAndDirection(const Fmatrix& m)
{
    Fvector xyz;
    m.getHPB(xyz);

    ForceTransform(m);
    cam_Active()->Set(-xyz.x, -xyz.y, -xyz.z);
}

//ENGINE_API extern float psHUD_FOV;
float CActor::Radius() const
{
    float R = inherited::Radius();
    CWeapon* W = smart_cast<CWeapon*>(inventory().ActiveItem());
    if (W)
        R += W->Radius();
    //if (HUDview()) R *= 1.f/psHUD_FOV;
    return R;
}

bool CActor::use_bolts() const
{
    if (!IsGameTypeSingle())
        return false;
    return CInventoryOwner::use_bolts();
};

int g_iCorpseRemove = 1;

bool CActor::NeedToDestroyObject() const
{
    if (IsGameTypeSingle())
    {
        return false;
    }
    else
    {
        if (g_Alive())
            return false;
        if (g_iCorpseRemove == -1)
            return false;
        if (g_iCorpseRemove == 0 && m_bAllowDeathRemove)
            return true;
        if (TimePassedAfterDeath() > m_dwBodyRemoveTime && m_bAllowDeathRemove)
            return true;
        else
            return false;
    }
}

ALife::_TIME_ID CActor::TimePassedAfterDeath() const
{
    if (!g_Alive())
        return Level().timeServer() - GetLevelDeathTime();
    else
        return 0;
}

void CActor::OnItemTake(CInventoryItem* inventory_item)
{
    CInventoryOwner::OnItemTake(inventory_item);
    if (OnClient())
        return;
}

void CActor::OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy)
{
    CInventoryOwner::OnItemDrop(inventory_item, just_before_destroy);

    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(inventory_item);
    if (outfit && inventory_item->m_ItemCurrPlace.type == eItemPlaceSlot)
    {
        outfit->ApplySkinModel(this, false, false);
    }

    CWeapon* weapon = smart_cast<CWeapon*>(inventory_item);
    if (weapon && inventory_item->m_ItemCurrPlace.type == eItemPlaceSlot)
    {
        weapon->OnZoomOut();
        if (weapon->GetRememberActorNVisnStatus())
            weapon->EnableActorNVisnAfterZoom();
    }

    if (!just_before_destroy && inventory_item->BaseSlot() == GRENADE_SLOT &&
        NULL == inventory().ItemFromSlot(GRENADE_SLOT))
    {
        PIItem grenade = inventory().SameSlot(GRENADE_SLOT, inventory_item, true);

        if (grenade)
            inventory().Slot(GRENADE_SLOT, grenade, true, true);
    }

    CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
    if (artefact && artefact->m_ItemCurrPlace.type == eItemPlaceBelt)
        MoveArtefactBelt(artefact, false);
}

void CActor::OnItemDropUpdate()
{
    CInventoryOwner::OnItemDropUpdate();

    for (auto& it : inventory().m_all)
        if (it->IsInvalid() && !attached(it))
            attach(it);
}

void CActor::OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    CInventoryOwner::OnItemRuck(inventory_item, previous_place);

    CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
    if (artefact && previous_place.type == eItemPlaceBelt)
        MoveArtefactBelt(artefact, false);
}

void CActor::OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    CInventoryOwner::OnItemBelt(inventory_item, previous_place);

    CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
    if (artefact)
        MoveArtefactBelt(artefact, true);
}

void CActor::MoveArtefactBelt(const CArtefact* artefact, bool on_belt)
{
    VERIFY(artefact);

    if (on_belt)
    {
        VERIFY(m_ArtefactsOnBelt.end() == std::find(m_ArtefactsOnBelt.begin(), m_ArtefactsOnBelt.end(), artefact));
        m_ArtefactsOnBelt.push_back(artefact);
    }
    else
    {
        auto it = std::remove(m_ArtefactsOnBelt.begin(), m_ArtefactsOnBelt.end(), artefact);
        VERIFY(it != m_ArtefactsOnBelt.end());
        m_ArtefactsOnBelt.erase(it);
    }
    if (Level().CurrentViewEntity() && Level().CurrentViewEntity() == this && CurrentGameUI()->UIMainIngameWnd->UIArtefactPanel)
        CurrentGameUI()->UIMainIngameWnd->UIArtefactPanel->InitIcons(m_ArtefactsOnBelt);
}

#define ARTEFACTS_UPDATE_TIME 0.100f

void CActor::UpdateArtefactsOnBeltAndOutfit()
{
    static float update_time = 0;

    float f_update_time = 0;

    if (update_time < ARTEFACTS_UPDATE_TIME)
    {
        update_time += conditions().fdelta_time();
        return;
    }
    else
    {
        f_update_time = update_time;
        update_time = 0.0f;
    }

    for (auto& it : inventory().m_belt)
    {
        const auto artefact = smart_cast<CArtefact*>(it);
        if (artefact)
        {
            const float art_cond = artefact->GetCondition();
            conditions().ChangeBleeding((artefact->m_art->restore.bleeding * art_cond) * f_update_time);
            conditions().ChangeHealth((artefact->m_art->restore.health * art_cond) * f_update_time);
            conditions().ChangePower((artefact->m_art->restore.power * art_cond) * f_update_time);
            conditions().ChangeSatiety((artefact->m_art->restore.satiety * art_cond) * f_update_time);
            if (artefact->m_art->restore.radiation * art_cond > 0.0f)
            {
                float val = (artefact->m_art->restore.radiation * art_cond) - conditions().GetBoostRadiationImmunity();
                clamp(val, 0.0f, val);
                conditions().ChangeRadiation(val * f_update_time);
            }
            else
                conditions().ChangeRadiation((artefact->m_art->restore.radiation * art_cond) * f_update_time);
        }
    }

    CCustomOutfit* outfit = GetOutfit();
    if (outfit)
    {
        conditions().ChangeBleeding(outfit->m_out->restore.bleeding * f_update_time);
        conditions().ChangeHealth(outfit->m_out->restore.health * f_update_time);
        conditions().ChangePower(outfit->m_out->restore.power * f_update_time);
        conditions().ChangeSatiety(outfit->m_out->restore.satiety * f_update_time);
        conditions().ChangeRadiation(outfit->m_out->restore.radiation * f_update_time);
    }
    else
    {
        CHelmet* pHelmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (!pHelmet)
        {
            CTorch* pTorch = smart_cast<CTorch*>(inventory().ItemFromSlot(TORCH_SLOT));
            if (pTorch && pTorch->GetNightVisionStatus())
            {
                pTorch->SwitchNightVision(false);
            }
        }
    }
}

float CActor::HitArtefactsOnBelt(float hit_power, ALife::EHitType hit_type)
{
    for (auto& it : inventory().m_belt)
    {
        const auto artefact = smart_cast<CArtefact*>(it);
        if (artefact)
            hit_power -= artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type);
    }
    clamp(hit_power, 0.0f, flt_max);

    return hit_power;
}

float CActor::GetProtection_ArtefactsOnBelt(ALife::EHitType hit_type) const
{
    float sum = 0.0f;
    for (const auto& it : inventory().m_belt)
    {
        const auto artefact = smart_cast<CArtefact*>(it);
        if (artefact)
            sum += artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type) * artefact->GetCondition();
    }
    return sum;
}

void CActor::SetZoomRndSeed(s32 Seed)
{
    if (0 != Seed)
        m_ZoomRndSeed = Seed;
    else
        m_ZoomRndSeed = s32(Level().timeServer_Async());
};

void CActor::SetShotRndSeed(s32 Seed)
{
    if (0 != Seed)
        m_ShotRndSeed = Seed;
    else
        m_ShotRndSeed = s32(Level().timeServer_Async());
};

Fvector CActor::GetMissileOffset() const
{
    return m_vMissileOffset;
}

void CActor::SetMissileOffset(const Fvector& vNewOffset)
{
    m_vMissileOffset.set(vNewOffset);
}

void CActor::spawn_supplies()
{
    inherited::spawn_supplies();
    CInventoryOwner::spawn_supplies();
}

void CActor::AnimTorsoPlayCallBack(CBlend* B)
{
    CActor* actor = (CActor*)B->CallbackParam;
    actor->m_bAnimTorsoPlayed = FALSE;
}

void CActor::UpdateMotionIcon(u32 mstate_rl)
{
    CUIMotionIcon* motion_icon = CurrentGameUI()->UIMainIngameWnd->MotionIcon();
    if (mstate_rl & mcClimb)
    {
        motion_icon->ShowState(CUIMotionIcon::stClimb);
    }
    else
    {
        if (mstate_rl & mcCrouch)
        {
            if (!isActorAccelerated(mstate_rl, IsZoomAimingMode()))
                motion_icon->ShowState(CUIMotionIcon::stCreep);
            else
                motion_icon->ShowState(CUIMotionIcon::stCrouch);
        }
        else if (mstate_rl & mcSprint)
            motion_icon->ShowState(CUIMotionIcon::stSprint);
        else if (mstate_rl & mcAnyMove && isActorAccelerated(mstate_rl, IsZoomAimingMode()))
            motion_icon->ShowState(CUIMotionIcon::stRun);
        else
            motion_icon->ShowState(CUIMotionIcon::stNormal);
    }
}

CPHDestroyable* CActor::ph_destroyable() { return smart_cast<CPHDestroyable*>(character_physics_support()); }
CEntityConditionSimple* CActor::create_entity_condition(CEntityConditionSimple* ec)
{
    if (!ec)
        m_entity_condition = xr_new<CActorCondition>(this);
    else
        m_entity_condition = smart_cast<CActorCondition*>(ec);

    return (inherited::create_entity_condition(m_entity_condition));
}

IFactoryObject* CActor::_construct()
{
    m_pPhysics_support = xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etActor, this);
    CEntityAlive::_construct();
    CInventoryOwner::_construct();
    CStepManager::_construct();

    return (this);
}

bool CActor::use_center_to_aim() const { return (!!(mstate_real & mcCrouch)); }
bool CActor::can_attach(const CInventoryItem* inventory_item) const
{
    const CAttachableItem* item = smart_cast<const CAttachableItem*>(inventory_item); // XXX: CInventoryItem cannot be casted to CAttachableItem
    if (!item || /*!item->enabled() ||*/ !item->can_be_attached())
        return (false);

    //можно ли присоединять объекты такого типа
    if (m_attach_item_sections.end() ==
        std::find(m_attach_item_sections.begin(), m_attach_item_sections.end(), inventory_item->object().cNameSect()))
        return false;

    //если уже есть присоединённый объект такого типа
    if (attached(inventory_item->object().cNameSect()))
        return false;

    return true;
}

void CActor::OnDifficultyChanged()
{
    // immunities
    VERIFY(g_SingleGameDifficulty >= egdNovice && g_SingleGameDifficulty <= egdMaster);
    pcstr diff_name = get_token_name(difficulty_type_token, g_SingleGameDifficulty);
    string128 tmp;
    strconcat(sizeof(tmp), tmp, "actor_immunities_", diff_name);
    conditions().LoadImmunities(tmp, pSettings);
    // hit probability
    strconcat(sizeof(tmp), tmp, "hit_probability_", diff_name);
    m_hit_probability = pSettings->r_float(cNameSect().c_str(), tmp);
    // two hits death parameters
    strconcat(sizeof(tmp), tmp, "actor_thd_", diff_name);
    conditions().LoadTwoHitsDeathParams(tmp);
}

CVisualMemoryManager* CActor::visual_memory() const { return &memory().visual(); }
float CActor::GetMass()
{
    return g_Alive() ? character_physics_support()->movement()->GetMass() :
                       m_pPhysicsShell ? m_pPhysicsShell->getMass() : 0;
}

bool CActor::is_on_ground()
{
    return character_physics_support()->movement()->Environment() != CPHMovementControl::peInAir;
}

bool CActor::is_ai_obstacle() const
{
    return false; // true);
}

float CActor::GetRestoreSpeed(ALife::EConditionRestoreType const& type)
{
    float res = 0.0f;
    switch (type)
    {
    case ALife::eHealthRestoreSpeed:
    {
        res = conditions().change_v().m_fV_HealthRestore;
        res += conditions().V_SatietyHealth() * (conditions().GetSatiety() > 0.0f ? 1.0f : -1.0f);

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_art->restore.health * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        if (outfit)
            res += outfit->m_out->restore.health;

        break;
    }
    case ALife::eRadiationRestoreSpeed:
    {
        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_art->restore.radiation * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        if (outfit)
            res += outfit->m_out->restore.radiation;

        break;
    }
    case ALife::eSatietyRestoreSpeed:
    {
        res = conditions().V_Satiety();

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_art->restore.satiety * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        if (outfit)
            res += outfit->m_out->restore.satiety;

        break;
    }
    case ALife::ePowerRestoreSpeed:
    {
        res = conditions().GetSatietyPower();

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_art->restore.power * artefact->GetCondition();
        }
        auto outfit = GetOutfit();
        if (outfit)
        {
            res += outfit->m_out->restore.power;
            VERIFY(outfit->m_out->power_loss != 0.0f);
            res /= outfit->m_out->power_loss;
        }
        else
            res /= 0.5f;

        break;
    }
    case ALife::eBleedingRestoreSpeed:
    {
        res = conditions().change_v().m_fV_WoundIncarnation;

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_art->restore.bleeding * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        if (outfit)
            res += outfit->m_out->restore.bleeding;

        break;
    }
    } // switch

    return res;
}

void CActor::On_SetEntity()
{
    auto pOutfit = GetOutfit();
    if (!pOutfit)
        g_player_hud->load_default();
    else
        pOutfit->ApplySkinModel(this, true, true);
}

bool CActor::unlimited_ammo() { return !!psActorFlags.test(AF_UNLIMITEDAMMO); }

// net1182: IPlayer - CActorCameraManager : CCameraManager, механизмам достаточно базы
CCameraManager& CActor::player_cameras() { return Cameras(); }

// net1185: CHolderCustom хранит водителя как CEntityAlive; классовый доступ - здесь, в домене
#include "objects/base/holder_custom.h"
CActor* CHolderCustom::OwnerActor() { return smart_cast<CActor*>(OwnerEntity()); }
