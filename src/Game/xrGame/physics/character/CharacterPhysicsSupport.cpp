#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

#include "CharacterPhysicsSupport.h"
#include "alife_space.h"
#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "PHMovementControl.h"
#include "ai/monsters/common/CustomMonster.h"

#include "Engine/xrEngine/api/render/KinematicsAnimated.h"

#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/PHItemShell.h" // net264: P_create_RagdollShell
#include "Engine/Physics/xrPhysics/IActivationShape.h"

#include "Engine/Physics/xrPhysics/PhysicsGeomOps.h" // net240: было Geometry.h (ODE)

#include "Engine/Physics/xrPhysics/IPHCapture.h"

#include "Engine/Physics/xrPhysics/IPHWorld.h"
#include "Engine/Physics/xrPhysics/console_vars.h" // net291: ph_knock_speed

#include "ik/IKLimbsController.h"
#include "objects/base/player.h" // net1211: игрок без CActor
#include "ai/stalker/ai_stalker.h"
#include "imotion_position.h"
#include "imotion_velocity.h"
#include "animation_movement_controller.h"
#include "xrServer_Object_Base.h"
#include "interactive_animation.h"
#include "ai/stalker/stalker_animation_manager.h"
#include "inventory/InventoryOwner.h"
#include "inventory/Inventory.h"
#include "inventory/weapon_api.h" // net295/net1209: оружие из рук сбитого с ног
#include "ai/monsters/basemonster/base_monster.h" // net298: мутант сбит с ног
#include "ActivatingCharCollisionDelay.h"
#include "ai/stalker/stalker_movement_manager_smart_cover.h"

// const float default_hinge_friction = 5.f;//gray_wolf comment
#ifdef DEBUG
#include "debug/PHDebug.h"
extern XRGAMEPLAY_DATA BOOL death_anim_debug;
#endif // DEBUG

#include "Engine/xrEngine/device.h"
#include "ai/ai_space.h" // net314: сетка ИИ после подъёма
#include "Game/xrAICore/Navigation/level_graph.h"

#define USE_SMART_HITS
#define USE_IK

// void  NodynamicsCollide( bool& do_colide, bool bo1, dContact& c, SGameMtl * /*material_1*/, SGameMtl * /*material_2*/
// )
//{
//	dBodyID body1=dGeomGetBody( c.geom.g1 );
//	dBodyID body2=dGeomGetBody( c.geom.g2 );
//	if( !body1 || !body2 || ( dGeomUserDataHasCallback( c.geom.g1,NodynamicsCollide )&& dGeomUserDataHasCallback(
// c.geom.g2, NodynamicsCollide ) ) )
//		return;
//	do_colide = false;
//}

IC bool is_imotion(interactive_motion* im) { return im && im->is_enabled(); }

CCharacterPhysicsSupport::~CCharacterPhysicsSupport()
{
    set_collision_hit_callback(0);
    if (m_flags.test(fl_skeleton_in_shell))
    {
        if (m_physics_skeleton)
            m_physics_skeleton->Deactivate();
        xr_delete(m_physics_skeleton); //! b_skeleton_in_shell
    }
    xr_delete(m_PhysicMovementControl);
    xr_delete(m_collision_activating_delay);
    VERIFY(!m_interactive_motion);
    xr_delete(m_collision_activating_delay);
    bone_fix_clear();
}

CCharacterPhysicsSupport::CCharacterPhysicsSupport(EType atype, CEntityAlive* aentity)
    : m_eType(atype), m_EntityAlife(*aentity), mXFORM(aentity->XFORM()), m_pPhysicsShell(aentity->PPhysicsShell()),
      m_PhysicMovementControl(xr_new<CPHMovementControl>(aentity)), m_ph_sound_player(aentity)
{
    m_flags.assign(0);
    m_flags.set(fl_death_anim_on, FALSE);
    m_flags.set(fl_skeleton_in_shell, FALSE);
    m_flags.set(fl_use_hit_anims, TRUE);
    m_pPhysicsShell = NULL;
    switch (atype)
    {
    case etActor:
        m_PhysicMovementControl->AllocateCharacterObject(CPHMovementControl::actor);
        m_PhysicMovementControl->SetRestrictionType(rtActor);
        break;
    case etStalker:
        m_PhysicMovementControl->AllocateCharacterObject(CPHMovementControl::ai);
        m_PhysicMovementControl->SetRestrictionType(rtStalker);
        m_PhysicMovementControl->SetActorMovable(false);
        break;
    case etBitting:
        m_PhysicMovementControl->AllocateCharacterObject(CPHMovementControl::ai);

        m_PhysicMovementControl->SetRestrictionType(rtMonsterMedium);
        // m_PhysicMovementControl->SetActorMovable(false);
    }
};

void CCharacterPhysicsSupport::SetRemoved()
{
    m_eState = esRemoved;
    if (m_flags.test(fl_skeleton_in_shell))
    {
        if (!m_pPhysicsShell)
            return;

        if (m_pPhysicsShell->isEnabled())
            m_EntityAlife.processing_deactivate();

        m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
    }
    else
    {
        if (m_physics_skeleton)
            m_physics_skeleton->Deactivate();
        xr_delete(m_physics_skeleton);
        m_EntityAlife.processing_deactivate();
    }
}

void CCharacterPhysicsSupport::in_Load(LPCSTR section)
{
    m_character_shell_control.Load(section);
    m_flags.set(fl_specific_bonce_demager, TRUE);
    if (pSettings->line_exist(section, "bonce_damage_factor"))
        m_BonceDamageFactor = pSettings->r_float(section, "bonce_damage_factor_for_objects");
    else
        m_BonceDamageFactor = pSettings->r_float("collision_damage", "bonce_damage_factor_for_objects");
    CPHDestroyable::Load(section);
}

void CCharacterPhysicsSupport::run_interactive(CBlend* B)
{
    VERIFY(!m_interactive_animation);
    m_interactive_animation = xr_new<interactive_animation>(&m_EntityAlife, B);
}

void CCharacterPhysicsSupport::update_interactive_anims()
{
    if (Type() != etStalker)
        return;
    VERIFY(m_EntityAlife.cast_stalker());
    CAI_Stalker* stalker = m_EntityAlife.cast_stalker();
    CBlend* b = stalker->animation().global().blend();
    if (b && !m_interactive_animation && stalker->animation().global().callback_on_collision())
        run_interactive(b);
    if (m_interactive_animation && !m_interactive_animation->update(m_EntityAlife.XFORM()))
        xr_delete(m_interactive_animation);
}

void CCharacterPhysicsSupport::in_NetSpawn(CSE_Abstract* e)
{
    m_sv_hit = SHit();
    CPHDestroyable::Init(); // this zerows colbacks !!;
    IRenderVisual* pVisual = m_EntityAlife.Visual();
    IKinematicsAnimated* ka = smart_cast<IKinematicsAnimated*>(pVisual);
    IKinematics* pK = smart_cast<IKinematics*>(pVisual);
    VERIFY(&e->spawn_ini());
    m_death_anims.setup(ka, e->s_name.c_str(), pSettings);
    if (!m_EntityAlife.g_Alive())
    {
        if (m_eType == etStalker)
        {
            // pK->LL_GetData( 0 ).shape.flags.set(SBoneShape::sfVisibilityIgnore,TRUE);
            // pK->LL_GetData( pK->LL_BoneID("bip01") ).shape.flags.set(SBoneShape::sfVisibilityIgnore,TRUE);
            ka->PlayCycle("waunded_1_idle_0");
        }
        else
            ka->PlayCycle("death_init");
    }
    else if (!m_EntityAlife.animation_movement_controlled())
        ka->PlayCycle("death_init"); ///непонятно зачем это вообще надо запускать
    ///этот хак нужен, потому что некоторым монстрам
    ///анимация после спона, может быть вообще не назначена
    pK->CalculateBones_Invalidate();
    pK->CalculateBones(TRUE);

    CPHSkeleton::Spawn(e);
    movement()->EnableCharacter();
    movement()->SetPosition(m_EntityAlife.Position());
    movement()->SetVelocity(0, 0, 0);
    if (m_eType != etActor)
    {
        m_flags.set(fl_specific_bonce_demager, TRUE);
        m_BonceDamageFactor = 1.f;
    }
    if (Type() == etStalker)
    {
        m_hit_animations.SetupHitMotions(*smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual()));
    }
    anim_mov_state.init();

    anim_mov_state.active = m_EntityAlife.animation_movement_controlled();
    CInifile* ini = m_EntityAlife.spawn_ini();
    if (ini && ini->section_exist("physics") && ini->line_exist("physics", "controller_can_be_moved_by_player"))
        m_PhysicMovementControl->SetActorMovable(!!ini->r_bool("physics", "controller_can_be_moved_by_player"));
}

bool CCharacterPhysicsSupport::CollisionCorrectObjPos()
{
    return CollisionCorrectObjPos(m_EntityAlife.Position(), true);
}

void CCharacterPhysicsSupport::CreateCharacterSafe()
{
    if (m_PhysicMovementControl->CharacterExist())
        return;
    CollisionCorrectObjPos(m_EntityAlife.Position(), true);
    CreateCharacter();
}

void CCharacterPhysicsSupport::CreateCharacter()
{
    m_PhysicMovementControl->CreateCharacter();
    m_PhysicMovementControl->SetPhysicsRefObject(&m_EntityAlife);
    m_PhysicMovementControl->SetPosition(m_EntityAlife.Position());
}

bool HACK_TERRIBLE_DONOT_COLLIDE_ON_SPAWN(CEntityAlive& ea)
{
    if (pSettings->line_exist(ea.cNameSect().c_str(), "hack_terrible_donot_collide_on_spawn") &&
        pSettings->r_bool(ea.cNameSect().c_str(), "hack_terrible_donot_collide_on_spawn"))
        return true;
    return false;
}

void CCharacterPhysicsSupport::SpawnInitPhysics(CSE_Abstract* e)
{
    if (m_EntityAlife.g_Alive())
    {
#ifdef DEBUG
        if (ph_dbg_draw_mask1.test(ph_m1_DbgTrackObject) &&
            xr_stricmp(PH_DBG_ObjectTrackName(), m_EntityAlife.cName().c_str()) == 0)
        {
            Msg("CCharacterPhysicsSupport::SpawnInitPhysics obj %s before collision correction %f,%f,%f",
                PH_DBG_ObjectTrackName(), m_EntityAlife.Position().x, m_EntityAlife.Position().y,
                m_EntityAlife.Position().z);
        }
#endif
#ifdef USE_IK
        if (etStalker == m_eType || etActor == m_eType ||
            (m_EntityAlife.Visual()->dcast_PKinematics()->LL_UserData() &&
                m_EntityAlife.Visual()->dcast_PKinematics()->LL_UserData()->section_exist("ik")))
            CreateIKController();
#endif
        VERIFY(pSettings);

        SpawnCharacterCreate();

#ifdef DEBUG
        if (ph_dbg_draw_mask1.test(ph_m1_DbgTrackObject) &&
            xr_stricmp(PH_DBG_ObjectTrackName(), m_EntityAlife.cName().c_str()) == 0)
        {
            Msg("CCharacterPhysicsSupport::SpawnInitPhysics obj %s after collision correction %f,%f,%f",
                PH_DBG_ObjectTrackName(), m_EntityAlife.Position().x, m_EntityAlife.Position().y,
                m_EntityAlife.Position().z);
        }
#endif
    }
    else
    {
        ActivateShell(NULL);
    }

    CSE_PHSkeleton* po = smart_cast<CSE_PHSkeleton*>(e);
    VERIFY(po);

    PHNETSTATE_VECTOR& saved_bones = po->saved_bones.bones;
    if (po->_flags.test(CSE_PHSkeleton::flSavedData) && saved_bones.size() != m_EntityAlife.PHGetSyncItemsNumber())
    {
#ifdef DEBUG
        Msg("! saved bones %d , current bones %d, object :%s", saved_bones.size(), m_EntityAlife.PHGetSyncItemsNumber(),
            m_EntityAlife.cName().c_str());
#endif
        po->_flags.set(CSE_PHSkeleton::flSavedData, FALSE);
        saved_bones.clear();
    }
}
void CCharacterPhysicsSupport::SpawnCharacterCreate()
{
    if (HACK_TERRIBLE_DONOT_COLLIDE_ON_SPAWN(m_EntityAlife)) //||  m_EntityAlife.animation_movement_controlled( )
        return;
    CreateCharacterSafe();
    // if( m_eType != etStalker )
    //	CreateCharacterSafe();
    // VERIFY( movement() );

    // if( movement()->CharacterExist() )
    //	return;
    // else
    //{
    //	VERIFY( !m_collision_activating_delay );
    //	m_collision_activating_delay = new activating_character_delay(this);
    //}
}
void CCharacterPhysicsSupport::destroy_imotion() { destroy(m_interactive_motion); }
void CCharacterPhysicsSupport::in_NetDestroy()
{
    destroy(m_interactive_motion);
    m_PhysicMovementControl->DestroyCharacter();

    if (m_physics_skeleton)
    {
        m_physics_skeleton->Deactivate();
        xr_delete(m_physics_skeleton);
    }
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
    }

    m_flags.set(fl_skeleton_in_shell, FALSE);
    CPHSkeleton::RespawnInit();
    CPHDestroyable::RespawnInit();
    m_eState = esAlive;

    xr_delete(m_interactive_animation);
    destroy_animation_collision();
    DestroyIKController();
    xr_delete(m_collision_activating_delay);
}

void CCharacterPhysicsSupport::in_NetSave(NET_Packet& P) { CPHSkeleton::SaveNetState(P); }
void CCharacterPhysicsSupport::in_Init() {}
void CCharacterPhysicsSupport::UpdateCollisionActivatingDellay()
{
    VERIFY(m_collision_activating_delay);
    VERIFY(movement());
    m_collision_activating_delay->update();
    if (!m_collision_activating_delay->active())
        xr_delete(m_collision_activating_delay);
}

void CCharacterPhysicsSupport::in_shedule_Update(u32 DT)
{
    /// VERIFY( 0 );

    // CPHSkeleton::Update(DT);
    if (m_collision_activating_delay)
        UpdateCollisionActivatingDellay();

    CPHDestroyable::SheduleUpdate(DT);
    movement()->in_shedule_Update(DT);
#if 0
	if( anim_mov_state.active )
	{
		DBG_OpenCashedDraw( );
		DBG_DrawMatrix( mXFORM, 0.5f );
		DBG_ClosedCashedDraw( 5000 );
	}
#endif
}

#ifdef DEBUG
string64 sdbg_stalker_death_anim = "none";
XRGAMEPLAY_DATA pstr dbg_stalker_death_anim = sdbg_stalker_death_anim;
#endif
XRGAMEPLAY_DATA BOOL b_death_anim_velocity = TRUE;
const float cmp_angle = M_PI / 10.f;
const float cmp_ldisp = 0.1f;
IC bool cmp(const Fmatrix& f0, const Fmatrix& f1)
{
    Fmatrix if0;
    if0.invert(f0);
    Fmatrix cm;
    cm.mul_43(if0, f1);

    Fvector ax;
    float ang;
    Fquaternion q;
    q.set(cm);
    q.get_axis_angle(ax, ang);

    return ang < cmp_angle && cm.c.square_magnitude() < cmp_ldisp * cmp_ldisp;
}

bool is_similar(const Fmatrix& m0, const Fmatrix& m1, float param)
{
    Fmatrix tmp1;
    tmp1.invert(m0);
    Fmatrix tmp2;
    tmp2.mul(tmp1, m1);
    Fvector ax;
    float ang;
    Fquaternion q;
    q.set(tmp2);
    q.get_axis_angle(ax, ang);
    return _abs(ang) < M_PI / 2.f;
}

// static struct callback_tracks_disable: public IUpdateTracksCallback
//{
//	virtual	bool	operator () ( float dt, IKinematicsAnimated& k ){return false;}
//} tracks_disable_update;

void CCharacterPhysicsSupport::KillHit(SHit& H)
{
#ifdef DEBUG
    if (death_anim_debug)
        Msg("death anim: kill hit  ");
#endif
    VERIFY(m_EntityAlife.Visual());
    VERIFY(m_EntityAlife.Visual()->dcast_PKinematics());

    // IKinematicsAnimated * KA = m_EntityAlife.Visual( )->dcast_PKinematicsAnimated	();
    // VERIFY( KA );
    // KA->SetUpdateTracksCalback( &tracks_disable_update );

    m_character_shell_control.TestForWounded(m_EntityAlife.XFORM(), m_EntityAlife.Visual()->dcast_PKinematics());
    Fmatrix prev_pose;
    prev_pose.set(mXFORM);

    Fvector start;
    start.set(m_EntityAlife.Position());
    Fvector velocity;
    Fvector death_position;

    CreateShell(H.who, death_position, velocity);
    // ActivateShell( H.who );

    //	if(Type() == etStalker && xr_strcmp(dbg_stalker_death_anim, "none") != 0)
    float hit_angle = 0;
    MotionID m = m_death_anims.motion(m_EntityAlife, H, hit_angle);

    CAI_Stalker* const holder = m_EntityAlife.cast_stalker();
    if (holder && (holder->wounded() || holder->movement().current_params().cover()))
        m = MotionID();

    if (m.valid()) //&& cmp( prev_pose, mXFORM )
    {
        destroy(m_interactive_motion);
        if (false && b_death_anim_velocity)
            m_interactive_motion = xr_new<imotion_velocity>();
        else
            m_interactive_motion = xr_new<imotion_position>();
        m_interactive_motion->setup(m, m_pPhysicsShell, hit_angle);
    }
    else
        DestroyIKController();
    // KA->SetUpdateTracksCalback( 0 );

    if (is_imotion(m_interactive_motion))
        m_interactive_motion->play();

    m_character_shell_control.set_fatal_impulse(H);
    m_kill_time = Device.dwTimeGlobal; // net287

    if (!is_imotion(m_interactive_motion))
    {
#ifdef DEBUG
        if (death_anim_debug)
        {
            Msg("death anim: kill hit use free ragdoll ");
            Msg("death anim: fatal impulse: %f, ", H.impulse);
        }
#endif

        EndActivateFreeShell(H.who, start, death_position, velocity);
        m_pPhysicsShell->DrivePose(0.15f, 0.35f); // net294: умирает «по-живому», не тряпкой сразу
        m_flags.set(fl_block_hit, TRUE);
    }
}
const u32 hit_valide_time = 1000;
void CCharacterPhysicsSupport::in_Hit(SHit& H, bool is_killing)
{
    m_sv_hit = H;
    m_hit_valide_time = Device.dwTimeGlobal + hit_valide_time;
    if (esRemoved == m_eState)
        return;
    // net287: было - после смерти без анимации хиты не проходили 2 с. Теперь не проходят только
    // хиты того же выстрела, что убил (дробь, очередь в один кадр: < 50 мс) - иначе
    // смертельный импульс (x ph_skel_fatal_impulse_factor) сложится с ними; следующие - сразу
    if (m_flags.test(fl_block_hit))
    {
        VERIFY2(!m_EntityAlife.g_Alive(),
            make_string("entity [%s][%d] is dead", m_EntityAlife.Name(), m_EntityAlife.ID()).c_str());
        if (Device.dwTimeGlobal - m_kill_time >= 50)
            m_flags.set(fl_block_hit, FALSE);
        else
            return;
    }

    // is_killing = is_killing || ( m_eState==esAlive && !m_EntityAlife.g_Alive( ) );
    if (m_EntityAlife.g_Alive() && is_killing && H.type() == ALife::eHitTypeExplosion && H.damage() > 70.f)
        CPHDestroyable::Destroy();

    if ((!m_EntityAlife.g_Alive() || is_killing))
        m_character_shell_control.set_kill_hit(H);

    if (!m_pPhysicsShell && is_killing)
        KillHit(H);

    if (m_flags.test(fl_use_hit_anims) && Type() != etBitting && !m_knock.active &&
        !m_flags.test(fl_death_anim_on)) //&& Type() == etStalker
    {
        m_hit_animations.PlayHitMotion(H.direction(), H.bone_space_position(), H.bone(), m_EntityAlife);
    }

    if (!is_killing && m_EntityAlife.g_Alive() && !m_pPhysicsShell && H.phys_impulse() > 0.f)
        knock_measure("hit", H.type(), H.phys_impulse(), H.who); // net290
    // net291: сбит с ног - решает хост; марионетка копит удары до флага хоста (knock_remote)
    if ((m_eType == etStalker || m_eType == etBitting) && !is_killing && m_EntityAlife.g_Alive() && !m_pPhysicsShell &&
        H.phys_impulse() > 0.f && knock_accumulate(H) && !m_EntityAlife.Remote())
        knock_start(false);
    else if (m_knock.active && !is_killing) // net296: дробь того же выстрела - к выпаданию оружия
        knock_after_hit(H);
    if (!(m_pPhysicsShell && m_pPhysicsShell->isActive()))
    {
        if (!is_killing && m_EntityAlife.g_Alive())
            m_PhysicMovementControl->ApplyHit(H.direction(), H.phys_impulse(), H.type());
    }
    else
    {
#ifdef DEBUG
        if (is_killing && death_anim_debug && !is_imotion(m_interactive_motion))
        {
            Msg("death anim: applied fatal impulse dir: (%f,%f,%f), value: (%f) ", H.dir.x, H.dir.y, H.dir.z,
                H.impulse);
        }
#endif
        // net287: удар во время анимации смерти (не тот, что убил) - анимация сразу кончается,
        // и удар идёт в рэгдолл; раньше тела под анимацией его теряли
        if (!is_killing && is_imotion(m_interactive_motion) && Device.dwTimeGlobal - m_kill_time >= 50 &&
            m_interactive_motion->force_ragdoll())
        {
            static u32 s_logged = 0;
            if (s_logged < 16)
            {
                ++s_logged;
                DiagMsg("~ [ph] death anim -> ragdoll by hit: [%s] impulse %.1f, %u ms after death", m_EntityAlife.Name(),
                    H.phys_impulse(), Device.dwTimeGlobal - m_kill_time);
            }
        }
        m_pPhysicsShell->applyHit(H.bone_space_position(), H.direction(), H.phys_impulse(), H.bone(), H.type());
        if (!m_EntityAlife.g_Alive() || is_killing)
        {
            pcstr kind = H.type() == ALife::eHitTypeExplosion ? "blast" :
                H.type() == ALife::eHitTypeFireWound ? "bullet" : "other";
            if (is_killing)
                kind = is_imotion(m_interactive_motion) ? "kill (death anim)" : "kill";
            probe_hit(kind, H.phys_impulse());
        }
    }
}

// ============================================================================
// net290 (P3.6, §2.8 п. 3 «сбит с ног»): замер ударов по живым. Порог «сбит» - по скорости,
// которую удар дал бы всему персонажу (импульс / масса): пули 0.5-1.5 м/с, взрыв, лапа
// мутанта, брошенный предмет - сколько? Сводка раз в 30 с (первые 20) и сами удары от 1.5 м/с
// (первые 64). Считает тот, у кого хит (хост - по всем; клиент - по полученным событиям).
// ============================================================================

namespace
{
struct KnockCensus
{
    u32 hits{}, over[5]{}; // скорость >= 1, 2, 4, 6, 8 м/с
    float max_dv{};
    string128 max_what{};
    u32 last_report{};
    u32 reports{};
    xr_map<shared_str, u32> by_type; // тип удара / источник -> удары от 2 м/с
};
KnockCensus g_knock;
} // namespace

void CCharacterPhysicsSupport::knock_measure(pcstr source, ALife::EHitType type, float impulse, const IGameObject* who)
{
    const float mass = m_PhysicMovementControl ? std::max(m_PhysicMovementControl->GetMass(), 1.f) : 80.f;
    const float dv = impulse / mass;
    const pcstr kind = m_eType == etActor ? "actor" : m_eType == etStalker ? "stalker" : "monster";
    const pcstr type_name = ALife::g_cafHitType2String(type);
    const pcstr who_name = who ? who->cNameSect().c_str() : "?";
    ++g_knock.hits;
    static const float edges[5] = {1.f, 2.f, 4.f, 6.f, 8.f};
    for (int i = 0; i < 5; ++i)
        g_knock.over[i] += dv >= edges[i] ? 1 : 0;
    if (dv >= 2.f && g_knock.by_type.size() < 32)
    {
        string128 key;
        xr_sprintf(key, "%s/%s", type_name, who_name);
        ++g_knock.by_type[key];
    }
    if (dv > g_knock.max_dv)
    {
        g_knock.max_dv = dv;
        xr_sprintf(g_knock.max_what, "%s %s by %s -> %s", source, type_name, who_name, m_EntityAlife.cName().c_str());
    }
    static u32 s_logged = 0;
    if (dv >= 1.5f && s_logged < 64)
    {
        ++s_logged;
        DiagMsg("~ [ph] knock candidate: [%s] (%s, %.0f kg) %s %s by [%s], impulse %.0f -> %.2f m/s", m_EntityAlife.cName().c_str(),
            kind, mass, source, type_name, who_name, impulse, dv);
    }
    const u32 now = Device.dwTimeGlobal;
    if (!g_knock.last_report)
        g_knock.last_report = now;
    if (now - g_knock.last_report >= 30000 && g_knock.reports < 20)
    {
        ++g_knock.reports;
        string512 top{};
        for (const auto& [key, n] : g_knock.by_type)
        {
            string64 item;
            xr_sprintf(item, "%s%s x%u", top[0] ? ", " : "", key.c_str(), n);
            xr_strcat(top, item);
        }
        DiagMsg("~ [ph] knock 30s: hits with impulse %u; >=1 m/s %u, >=2 %u, >=4 %u, >=6 %u, >=8 %u; max %.2f m/s (%s); "
            ">=2 m/s by [%s]",
            g_knock.hits, g_knock.over[0], g_knock.over[1], g_knock.over[2], g_knock.over[3], g_knock.over[4],
            g_knock.max_dv, g_knock.max_what, top);
        const u32 reports = g_knock.reports;
        g_knock = KnockCensus{};
        g_knock.reports = reports;
        g_knock.last_report = now;
    }
}

// ============================================================================
// net291 (P3.6, §2.8 п. 3): сбит с ног. Живой сталкер уходит в рэгдолл (та же оболочка, что у
// трупа: CreateShell + EndActivateFreeShell), ИИ стоит (CAI_Stalker: без simulate, взгляда,
// шагов и планировщика предметов), объект и поза - по рэгдоллу. Встаёт, когда тело успокоилось
// (кости медленнее 0.5 м/с 0.6 с, не раньше 1.5 с, не позже 6 с): позиция - таз над землёй,
// курс - прежний, капсула заново; поза рэгдолла за 0.3 с смешивается с анимацией (колбэки
// костей). Порог - ph_knock_speed: импульс на массу персонажа (взрыв - с долей рэгдолла N^3/4,
// как его получает рэгдолл, ~6), удары за 50 мс складываются (дробь в упор). Решает хост;
// марионетка ложится по флагу из обновления сталкера и встаёт, когда хост его снял.
// ============================================================================

namespace
{
constexpr u32 knock_window_ms = 50;
constexpr float knock_blast_factor = 6.f; // 11 элементов рэгдолла сталкера: 11^(3/4)
constexpr u32 getup_blend_ms = 300;

bool ragdoll_fastest_bone(CPhysicsShell* sh, float& vmax)
{
    vmax = 0.f;
    if (!sh || !sh->isActive())
        return false;
    const u16 n = sh->get_ElementsNumber();
    for (u16 i = 0; i < n; ++i)
    {
        CPhysicsElement* e = sh->get_ElementByStoreOrder(i);
        if (!e)
            continue;
        Fvector p, v;
        e->GetGlobalPositionDynamic(&p);
        e->GetPointVel(v, p);
        vmax = std::max(vmax, v.magnitude());
    }
    return true;
}
} // namespace

bool CCharacterPhysicsSupport::knock_accumulate(const SHit& H)
{
    const u32 now = Device.dwTimeGlobal;
    if (now - m_knock.window_start > knock_window_ms && !m_knock.remote_flag)
    {
        m_knock.window_start = now;
        m_knock.window_dv = 0.f;
        m_knock.hits = 0;
    }
    const float mass = m_PhysicMovementControl ? std::max(m_PhysicMovementControl->GetMass(), 1.f) : 80.f;
    const float k = H.type() == ALife::eHitTypeExplosion ? knock_blast_factor : 1.f;
    m_knock.window_dv += H.phys_impulse() * k / mass;
    if (m_knock.hits < 8)
        m_knock.hit[m_knock.hits++] = H;
    return ph_console::ph_knock_speed > 0.f && m_knock.window_dv >= ph_console::ph_knock_speed;
}

bool CCharacterPhysicsSupport::knock_allowed(bool from_remote)
{
    CAI_Stalker* stalker = m_EntityAlife.cast_stalker();
    CBaseMonster* monster = m_EntityAlife.cast_base_monster(); // net298: мутанты тоже
    if ((!stalker && !monster) || !m_EntityAlife.g_Alive() || m_pPhysicsShell || m_eState != esAlive ||
        !m_EntityAlife.Visual())
        return false;
    // полтергейст летает невидимым - не падает
    if (monster && (!xr_strcmp(monster->get_monster_class_name(), "poltergeist") || monster->net_hidden())) // net1224
        return false;
    if (m_EntityAlife.animation_movement_controlled() || is_imotion(m_interactive_motion))
        return false;
    if (from_remote) // решил хост - его условия
        return true;
    if (!m_PhysicMovementControl || !m_PhysicMovementControl->CharacterExist())
        return false;
    // сюжетное управление, раненый на земле, смарт-кавер - своими анимациями
    if (monster)
        return !monster->GetScriptControl();
    if (stalker->GetScriptControl() || stalker->wounded() || stalker->movement().in_smart_cover())
        return false;
    return true;
}

void CCharacterPhysicsSupport::knock_start(bool from_remote)
{
    if (!knock_allowed(from_remote))
        return;
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    m_knock.anim_root = K->LL_GetBoneRoot();
    m_knock.xform0 = mXFORM;
    // IK: был - вернём после подъёма (упал снова, не досмешав подъём, - IK ещё не вернули)
    m_knock.had_ik = m_ik_controller != nullptr || (m_getup.active && m_knock.had_ik);
    DestroyIKController();
    {
        const u16 bones = K->LL_BoneCount();
        m_knock.callbacks.resize(bones);
        for (u16 i = 0; i < bones; ++i)
        {
            CBoneInstance& bi = K->LL_GetBoneInstance(i);
            m_knock.callbacks[i] = {bi.callback(), bi.callback_param(), bi.callback_overwrite(), bi.callback_type()};
        }
    }
    const Fvector start = m_EntityAlife.Position();
    Fvector velocity, death_position;
    m_knock.starting = true;
    CreateShell(nullptr, death_position, velocity);
    m_knock.starting = false;
    if (!m_pPhysicsShell)
        return;
    EndActivateFreeShell(nullptr, start, death_position, velocity);
    m_eState = esAlive; // CreateShell ставит «мёртв»
    // net292: уснувший рэгдолл снимает обработку объекта (ObjectProcessingDeactivate) - у трупа
    // так и надо, а живой сталкер без обработки не обновляется: knock_update не шёл, и он лежал
    // до следующего удара (прогон net291: встал через 35-43 с). Пока лежит - своя обработка
    m_knock.processing0 = m_EntityAlife.processing_counter();
    m_EntityAlife.processing_activate();
    m_knock.active = true;
    m_knock.start = Device.dwTimeGlobal;
    m_knock.calm_since = 0;
    m_pPhysicsShell->Enable();
    m_pPhysicsShell->DrivePose(0.35f, 0.6f); // net294: сбитый падает «по-живому»
    // удары этого окна (последний, если хост, придёт в рэгдолл сам - дальше по in_Hit)
    const u32 n = from_remote ? m_knock.hits : (m_knock.hits > 0 ? m_knock.hits - 1 : 0);
    float impulse = 0.f;
    for (u32 i = 0; i < n; ++i)
    {
        const SHit& h = m_knock.hit[i];
        m_pPhysicsShell->applyHit(h.bone_space_position(), h.direction(), h.phys_impulse(), h.bone(), h.type());
        impulse += h.phys_impulse();
    }
    if (!from_remote && m_knock.hits > 0)
        impulse += m_knock.hit[m_knock.hits - 1].phys_impulse();
    static u32 s_logged = 0;
    if (s_logged < 32)
    {
        ++s_logged;
        const SHit& last = m_knock.hit[m_knock.hits > 0 ? m_knock.hits - 1 : 0];
        DiagMsg("~ [ph] knock down: [%s] %s, %.2f m/s (%u hits, impulse %.0f, %s)", m_EntityAlife.cName().c_str(),
            from_remote ? "host flag" : "hit", m_knock.window_dv, m_knock.hits, impulse,
            m_knock.hits ? ALife::g_cafHitType2String(last.type()) : "-");
    }
    // net296: окно не обнуляется - дробь того же выстрела, что придёт следом (уже в рэгдолл, по
    // in_Hit), добирает скорость окна до ph_knock_drop (knock_after_hit)
    m_knock.dropped = false;
    knock_try_drop();
    probe_hit("knock", impulse);
}

void CCharacterPhysicsSupport::knock_after_hit(const SHit& H)
{
    if (!m_knock.active || m_EntityAlife.Remote() || H.phys_impulse() <= 0.f ||
        Device.dwTimeGlobal - m_knock.window_start > knock_window_ms)
        return;
    knock_accumulate(H);
    knock_try_drop();
}

// net295: удар сильнее ph_knock_drop - оружие из рук. Как у бюрера (CBurer, выбивает у актёра):
// скорость вылета оружию, событие GE_OWNERSHIP_REJECT - решает хост, клиенты получают то же
// событие; предмет уходит в мир своей оболочкой с этой скоростью. net296: падение начинается на
// дробине, что перешла ph_knock_speed (окно ~2.4 м/с), до 4 м/с доходили только следующие -
// прогон net295: не выпало ни разу (у клиента в окне 3.7-8 м/с). Теперь проверка - и после
void CCharacterPhysicsSupport::knock_try_drop()
{
    if (!m_knock.dropped && !m_EntityAlife.Remote() && ph_console::ph_knock_drop > 0.f &&
        m_knock.window_dv >= ph_console::ph_knock_drop && m_knock.hits > 0)
    {
        CAI_Stalker* stalker = m_EntityAlife.cast_stalker();
        CInventoryItem* item = stalker ? stalker->inventory().ActiveItem() : nullptr;
        IWeapon* weapon = item ? smart_cast<IWeapon*>(item) : nullptr;
        if (weapon && item->object().H_Parent() == &m_EntityAlife)
        {
            Fvector dir = m_knock.hit[m_knock.hits - 1].direction();
            dir.y = std::max(dir.y, 0.f) + 0.4f;
            dir.normalize_safe();
            const float speed = std::clamp(m_knock.window_dv * 1.2f, 2.f, 8.f);
            weapon->SetActivationSpeedOverride(Fvector().mul(dir, speed));
            stalker->DropItemSendMessage(&item->object());
            m_knock.dropped = true;
            static u32 s_logged = 0;
            if (s_logged < 16)
            {
                ++s_logged;
                DiagMsg("~ [ph] knock drop: [%s] drops [%s] at %.1f m/s (hit %.2f m/s)", m_EntityAlife.cName().c_str(),
                    item->object().cName().c_str(), speed, m_knock.window_dv);
            }
        }
    }
}

void CCharacterPhysicsSupport::knock_remote(bool knocked)
{
    m_knock.remote_flag = knocked;
    if (knocked && !m_knock.active && m_EntityAlife.g_Alive() && !m_pPhysicsShell)
    {
        // удары, что пришли раньше флага (до 0.5 с), - в рэгдолл
        if (Device.dwTimeGlobal - m_knock.window_start > 500)
            m_knock.hits = 0;
        knock_start(true);
    }
}

void CCharacterPhysicsSupport::knock_update()
{
    const u32 now = Device.dwTimeGlobal;
    const u32 t = now - m_knock.start;
    if (m_EntityAlife.Remote())
    {
        if (!m_knock.remote_flag || t > 12000)
            knock_getup();
        return;
    }
    float vmax = 0.f;
    ragdoll_fastest_bone(m_pPhysicsShell, vmax);
    if (vmax < 0.5f)
    {
        if (!m_knock.calm_since)
            m_knock.calm_since = now;
    }
    else
        m_knock.calm_since = 0;
    if ((t > 1500 && m_knock.calm_since && now - m_knock.calm_since > 600) || t > 6000)
        knock_getup();
}

void CCharacterPhysicsSupport::knock_getup()
{
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    // таз -> земля под ним
    Fvector pelvis = mXFORM.c;
    if (CPhysicsElement* root = m_pPhysicsShell->get_ElementByStoreOrder(0))
        root->GetGlobalPositionDynamic(&pelvis);
    Fvector pos = pelvis;
    collide::rq_result rq;
    const Fvector from{pelvis.x, pelvis.y + 0.3f, pelvis.z};
    if (Level().ObjectSpace.RayPick(from, Fvector{0.f, -1.f, 0.f}, 3.f, collide::rqtStatic, rq, &m_EntityAlife))
        pos.y = from.y - rq.range;
    else
        pos.y = pelvis.y - 0.9f;
    // поза рэгдолла в мире - для смешивания
    const u16 bones = K->LL_BoneCount();
    xr_vector<Fmatrix> world(bones);
    for (u16 i = 0; i < bones; ++i)
        world[i].mul_43(mXFORM, K->LL_GetTransform(i));
    // оболочку - прочь (скелет для смерти создаст CreateShell заново)
    m_pPhysicsShell->Deactivate();
    xr_delete(m_pPhysicsShell);
    // net292: счётчик обработки - как до падения (своя и та, что держала не спящая оболочка)
    {
        u32 count = m_EntityAlife.processing_counter();
        const u32 target = std::max(m_knock.processing0, 1u);
        for (; count > target; --count)
            m_EntityAlife.processing_deactivate();
        for (; count < target; ++count)
            m_EntityAlife.processing_activate();
    }
    m_flags.set(fl_skeleton_in_shell, FALSE);
    for (u16 i = 0; i < bones; ++i)
        K->LL_GetBoneInstance(i).reset_callback();
    K->LL_SetBoneRoot(m_knock.anim_root);
    // объект - стоя, прежний курс
    Fmatrix x = m_knock.xform0;
    x.c = pos;
    mXFORM.set(x);
    m_knock.active = false;
    m_eState = esAlive;
    CreateCharacterSafe();
    m_PhysicMovementControl->SetVelocity(0.f, 0.f, 0.f);
    // смешивание: поза рэгдолла в пространстве модели - к анимации
    Fmatrix inv;
    inv.invert(mXFORM);
    m_getup.pose.resize(bones);
    m_getup.pure.resize(bones);
    m_getup.params.resize(bones);
    for (u16 i = 0; i < bones; ++i)
    {
        m_getup.pose[i].mul_43(inv, world[i]);
        m_getup.params[i].owner = this;
        m_getup.params[i].id = i;
        K->LL_GetBoneInstance(i).set_callback(bctCustom, &GetupBoneCallback, &m_getup.params[i], FALSE);
    }
    m_getup.active = true;
    m_getup.start = Device.dwTimeGlobal;
    K->CalculateBones_Invalidate();
    // net314: встал вне сетки ИИ - до неё шагами физики (move_along_path), не телепортом пути
    float dy = 0.f;
    bool inside = false;
    const bool mesh = ai_mesh_offset(pos, dy, inside);
    // net315: только по высоте - «рядом с вершиной» на той же высоте (край клетки сетки) - не уступ
    // (прогон net314: -0.02 и -0.08 м «beside» - ложные)
    m_offmesh.active = mesh && _abs(dy) > 0.5f;
    m_offmesh.start = Device.dwTimeGlobal;
    m_offmesh.dy0 = dy;
    m_offmesh.pos0 = pos;
    static u32 s_logged = 0;
    if (s_logged < 32)
    {
        ++s_logged;
        DiagMsg("~ [ph] knock up: [%s] after %.1f s, %.2f m from the fall (height %+.2f m), ground %s, ai mesh %s "
            "%+.2f m%s",
            m_EntityAlife.cName().c_str(), float(Device.dwTimeGlobal - m_knock.start) / 1000.f,
            pos.distance_to(m_knock.xform0.c), pos.y - m_knock.xform0.c.y,
            pos.y < pelvis.y - 0.85f ? "not found" : "found", mesh ? (inside ? "under" : "beside") : "none", dy,
            m_offmesh.active ? " - off the mesh, walks back by physics" : "");
    }
}

bool CCharacterPhysicsSupport::ai_mesh_offset(const Fvector& pos, float& dy, bool& inside) const
{
    dy = 0.f;
    inside = false;
    if (!ai().get_level_graph() || !m_EntityAlife.UsedAI_Locations())
        return false;
    const CLevelGraph& graph = ai().level_graph();
    const u32 current = m_EntityAlife.ai_location().level_vertex_id();
    if (!graph.valid_vertex_id(current))
        return false;
    const u32 v = graph.vertex(current, pos);
    if (!graph.valid_vertex_id(v))
        return false;
    inside = graph.inside(v, pos);
    dy = pos.y - graph.vertex_plane_y(v, pos.x, pos.z);
    return true;
}

bool CCharacterPhysicsSupport::knock_off_mesh_update()
{
    if (!m_offmesh.active)
        return false;
    float dy = 0.f;
    bool inside = false;
    const Fvector& pos = m_EntityAlife.Position();
    const bool mesh = ai_mesh_offset(pos, dy, inside);
    const float t = float(Device.dwTimeGlobal - m_offmesh.start) / 1000.f;
    const bool back = !mesh || (inside && _abs(dy) < 0.3f);
    if (!back && t < 6.f)
        return true;
    m_offmesh.active = false;
    static u32 s_logged = 0;
    if (s_logged < 32)
    {
        ++s_logged;
        DiagMsg("~ [ph] knock: [%s] %s after %.1f s: %.2f m walked, height %+.2f m (was %+.2f above the mesh)",
            m_EntityAlife.cName().c_str(), back ? "back on the ai mesh" : "still off the mesh - path takes over", t,
            pos.distance_to(m_offmesh.pos0), pos.y - m_offmesh.pos0.y, m_offmesh.dy0);
    }
    return false;
}

void CCharacterPhysicsSupport::knock_to_dead()
{
    m_EntityAlife.processing_deactivate(); // net292: своя обработка лёжа - дальше труп, как обычно
    m_knock.active = false;
    m_knock.remote_flag = false;
    m_eState = esDead;
    m_flags.set(fl_death_anim_on, FALSE);
    static u32 s_logged = 0;
    if (s_logged < 16)
    {
        ++s_logged;
        DiagMsg("~ [ph] knock: [%s] died on the ground - ragdoll stays as the corpse", m_EntityAlife.cName().c_str());
    }
}

void CCharacterPhysicsSupport::GetupBoneCallback(CBoneInstance* B)
{
    auto* p = static_cast<getup_bone*>(B->callback_param());
    if (p && p->owner)
        p->owner->getup_bone_blend(*B, p->id);
}

// Колбэк зовётся после анимации кости, от корня к листьям: mTransform = родитель (уже
// смешанный) x своя анимация. Чистая анимация кости = чистая родителя x своя анимация -
// её и смешиваем с позой рэгдолла
void CCharacterPhysicsSupport::getup_bone_blend(CBoneInstance& B, u16 id)
{
    if (!m_getup.active || id >= m_getup.pose.size())
        return;
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    const u16 parent = K->LL_GetData(id).GetParentID();
    Fmatrix pure = B.mTransform;
    if (parent != BI_NONE && parent < m_getup.pure.size() && id != K->LL_GetBoneRoot())
    {
        Fmatrix local;
        local.mul_43(Fmatrix().invert(K->LL_GetTransform(parent)), B.mTransform);
        pure.mul_43(m_getup.pure[parent], local);
    }
    m_getup.pure[id] = pure;
    const float t = std::min(float(Device.dwTimeGlobal - m_getup.start) / float(getup_blend_ms), 1.f);
    Fquaternion q0, q1, q;
    q0.set(m_getup.pose[id]);
    q1.set(pure);
    q.slerp(q0, q1, t);
    Fvector c;
    c.lerp(m_getup.pose[id].c, pure.c, t);
    B.mTransform.rotation(q);
    B.mTransform.c = c;
}

void CCharacterPhysicsSupport::getup_update()
{
    if (Device.dwTimeGlobal - m_getup.start < getup_blend_ms + 50)
        return;
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    for (u16 i = 0; i < K->LL_BoneCount(); ++i)
        K->LL_GetBoneInstance(i).reset_callback();
    m_getup.active = false;
    // net298: колбэки костей - как были до падения (у сталкера - позвоночник, у мутантов свои)
    for (u16 i = 0; i < K->LL_BoneCount() && i < m_knock.callbacks.size(); ++i)
    {
        const knock_state::saved_callback& c = m_knock.callbacks[i];
        if (c.cb)
            K->LL_GetBoneInstance(i).set_callback(c.type, c.cb, c.param, c.overwrite);
    }
    if (m_knock.had_ik && !m_ik_controller)
        CreateIKController();
    K->CalculateBones_Invalidate();
}

// ============================================================================
// net287: замер отклика рэгдолла на удар - через общий интерфейс оболочки, одинаково для ODE и
// Jolt (сравнение: тот же выстрел с -ph_ode). Удары в пределах 50 мс - один замер (дробь).
// ============================================================================

static bool ragdoll_state(CPhysicsShell* sh, Fvector& com, Fvector& vcom, float& mass, float& vmax)
{
    com.set(0.f, 0.f, 0.f);
    vcom.set(0.f, 0.f, 0.f);
    mass = 0.f;
    vmax = 0.f;
    if (!sh || !sh->isActive())
        return false;
    const u16 n = sh->get_ElementsNumber();
    for (u16 i = 0; i < n; ++i)
    {
        CPhysicsElement* e = sh->get_ElementByStoreOrder(i);
        if (!e)
            continue;
        const float m = e->getMass();
        Fvector p, v;
        e->GetGlobalPositionDynamic(&p);
        e->GetPointVel(v, p);
        com.mad(p, m);
        vcom.mad(v, m);
        mass += m;
        vmax = std::max(vmax, v.magnitude());
    }
    if (mass <= 0.f)
        return false;
    com.mul(1.f / mass);
    vcom.mul(1.f / mass);
    return true;
}

static constexpr u32 probe_times[5] = {100, 250, 500, 1000, 2000};

void CCharacterPhysicsSupport::probe_hit(pcstr kind, float impulse)
{
    ragdoll_probe& p = m_probe;
    if (p.on && Device.dwTimeGlobal - p.start < 50)
    {
        ++p.hits;
        p.impulse += impulse;
        return;
    }
    if (p.on)
        probe_report(); // прерван следующим ударом
    Fvector vcom;
    float vmax;
    if (!ragdoll_state(m_pPhysicsShell, p.com0, vcom, p.mass, vmax))
        return;
    p.on = true;
    p.start = Device.dwTimeGlobal;
    p.hits = 1;
    p.impulse = impulse;
    p.y_max = p.com0.y;
    p.next = 0;
    xr_strcpy(p.kind, kind);
    for (int i = 0; i < 5; ++i)
        p.v_com[i] = p.v_max[i] = -1.f;
}

void CCharacterPhysicsSupport::probe_update()
{
    ragdoll_probe& p = m_probe;
    if (!p.on)
        return;
    Fvector com, vcom;
    float mass, vmax;
    if (!ragdoll_state(m_pPhysicsShell, com, vcom, mass, vmax))
    {
        p.on = false;
        return;
    }
    p.y_max = std::max(p.y_max, com.y);
    const u32 t = Device.dwTimeGlobal - p.start;
    while (p.next < 5 && t >= probe_times[p.next])
    {
        p.v_com[p.next] = vcom.magnitude();
        p.v_max[p.next] = vmax;
        p.dy[p.next] = com.y - p.com0.y;
        ++p.next;
    }
    if (p.next >= 5)
    {
        Fvector com_end = com;
        static u32 s_logged = 0;
        if (s_logged < 48)
        {
            ++s_logged;
            DiagMsg("~ [ph] ragdoll response [%s] (%s): %s x%u, impulse %.0f, mass %.0f kg (expected v %.2f m/s); "
                "v com %.2f/%.2f/%.2f/%.2f/%.2f, fastest bone %.1f/%.1f/%.1f/%.1f/%.1f m/s at 0.1/0.25/0.5/1/2 s; "
                "height %+.2f/%+.2f/%+.2f/%+.2f/%+.2f m; moved %.2f m, rose %.2f m",
                m_EntityAlife.Name(), strstr(Core.Params, "-ph_ode") ? "ode" : "jolt", p.kind, p.hits, p.impulse,
                p.mass, p.mass > 0.f ? p.impulse / p.mass : 0.f, p.v_com[0], p.v_com[1], p.v_com[2], p.v_com[3],
                p.v_com[4], p.v_max[0], p.v_max[1], p.v_max[2], p.v_max[3], p.v_max[4], p.dy[0], p.dy[1], p.dy[2], p.dy[3], p.dy[4],
                com_end.distance_to(p.com0),
                p.y_max - p.com0.y);
        }
        p.on = false;
    }
}

void CCharacterPhysicsSupport::probe_report()
{
    ragdoll_probe& p = m_probe;
    static u32 s_logged = 0;
    if (s_logged < 16)
    {
        ++s_logged;
        DiagMsg("~ [ph] ragdoll response [%s] (%s): %s x%u, impulse %.0f - cut by next hit after %u ms (v com at 0.1 s %.2f)",
            m_EntityAlife.Name(), strstr(Core.Params, "-ph_ode") ? "ode" : "jolt", p.kind, p.hits, p.impulse,
            Device.dwTimeGlobal - p.start, p.v_com[0]);
    }
    p.on = false;
}

IC void CCharacterPhysicsSupport::UpdateDeathAnims()
{
    VERIFY(m_pPhysicsShell->isFullActive());

    if (!m_flags.test(fl_death_anim_on) &&
        !is_imotion(
            m_interactive_motion)) //! m_flags.test(fl_use_death_motion)//!b_death_anim_on&&m_pPhysicsShell->isFullActive()
    {
        DestroyIKController();
        smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual())->PlayCycle("death_init");
        m_flags.set(fl_death_anim_on, TRUE);
    }
}
#ifdef DEBUG
void DBG_PhysBones(IGameObject& O);
void DBG_DrawBones(IGameObject& O);
void DBG_DrawBind(IGameObject& O);
XRGAMEPLAY_DATA BOOL dbg_draw_character_bones = false;
XRGAMEPLAY_DATA BOOL dbg_draw_character_physics = false;
XRGAMEPLAY_DATA BOOL dbg_draw_character_binds = false;
XRGAMEPLAY_DATA BOOL dbg_draw_character_physics_pones = false;

void dbg_draw_geoms(xr_vector<CODEGeom*>& m_weapon_geoms)
{
    xr_vector<CODEGeom *>::iterator ii = m_weapon_geoms.begin(), ee = m_weapon_geoms.end();
    for (; ii != ee; ++ii)
    {
        CODEGeom* g = (*ii);

        PHGeomDbgDraw(g, 0.01f, color_xrgb(0, 255, 100), Flags32());
    }
}
#endif

void CCharacterPhysicsSupport::in_UpdateCL()
{
    if (m_eState == esRemoved)
    {
        return;
    }
#ifdef DEBUG
    if (dbg_draw_character_bones)
        dbg_draw_geoms(m_weapon_geoms);

    if (dbg_draw_character_bones)
        DBG_DrawBones(m_EntityAlife);

    if (dbg_draw_character_binds)
        DBG_DrawBind(m_EntityAlife);

    if (dbg_draw_character_physics_pones)
        DBG_PhysBones(m_EntityAlife);

    if (dbg_draw_character_physics && m_pPhysicsShell)
        m_pPhysicsShell->dbg_draw_geometry(0.2f, color_argb(100, 255, 0, 0));
#endif
    update_animation_collision();
    m_character_shell_control.CalculateTimeDelta();
    // net950: оболочка уже снята с мира (тела Jolt удалены) - позу из неё не брать. Выход через xrSdk: в remove_objects
    // мёртвый сталкер получил GE_OWNERSHIP_REJECT после разрушения оболочки - BodyLockInterface::LockRead на удалённом теле
    if (m_pPhysicsShell && !m_pPhysicsShell->isFullActive())
        return;
    if (m_pPhysicsShell && m_knock.active) // net291: сбит с ног - поза и объект по рэгдоллу
    {
        m_pPhysicsShell->SetRagDoll();
        m_pPhysicsShell->InterpolateGlobalTransform(&mXFORM);
        probe_update();
        knock_update(); // может встать - оболочки после него нет
    }
    else if (m_pPhysicsShell)
    {
        VERIFY(m_pPhysicsShell->isFullActive());
        m_pPhysicsShell->SetRagDoll(); //Теперь шела относиться к классу объектов cbClassRagDoll

        if (!is_imotion(m_interactive_motion)) //! m_flags.test(fl_use_death_motion)
            m_pPhysicsShell->InterpolateGlobalTransform(&mXFORM);
        else
            m_interactive_motion->update();
        probe_update(); // net287

        UpdateDeathAnims();

        // net98: «скукоживание» трупа - кости рагдолла сходятся в одну точку.
        // Видели дважды: при перетаскивании трупа через SDK и теперь сами
        // собой. Общее у обоих случаев - оболочка скелета, поэтому меряем её
        // саму: габарит облака элементов. У лежащего человека он около метра с
        // лишним по длинной стороне; всё, что схлопнулось ниже 0.4 м, - это
        // сложившийся скелет, а не поза. Считаем раз в 500 мс и только для
        // мёртвых, чтобы не платить за живых.
        {
            static u32 s_collapse_last = 0;
            const u16 elements = m_pPhysicsShell->get_ElementsNumber();
            if (!m_EntityAlife.g_Alive() && elements > 1 && Device.dwTimeGlobal - s_collapse_last > 500)
            {
                Fvector lo{ flt_max, flt_max, flt_max };
                Fvector hi{ -flt_max, -flt_max, -flt_max };
                u16 counted = 0;
                for (u16 i = 0; i < elements; ++i)
                {
                    CPhysicsElement* element = m_pPhysicsShell->get_ElementByStoreOrder(i);
                    if (!element)
                        continue;
                    Fvector pos;
                    element->GetGlobalPositionDynamic(&pos);
                    if (!_valid(pos))
                        continue;
                    lo.x = _min(lo.x, pos.x); lo.y = _min(lo.y, pos.y); lo.z = _min(lo.z, pos.z);
                    hi.x = _max(hi.x, pos.x); hi.y = _max(hi.y, pos.y); hi.z = _max(hi.z, pos.z);
                    ++counted;
                }
                if (counted > 1)
                {
                    const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
                    if (_max(dx, _max(dy, dz)) < 0.4f)
                    {
                        s_collapse_last = Device.dwTimeGlobal;
                        Msg("! ph collapse: %s [%u] elements=%u/%u size=%.2fx%.2fx%.2f at %.1f,%.1f,%.1f",
                            m_EntityAlife.cName().c_str(), u32(m_EntityAlife.ID()), u32(counted), u32(elements), dx,
                            dy, dz, (lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f);
                    }
                }
            }
        }

        m_character_shell_control.UpdateFrictionAndJointResistanse(m_pPhysicsShell);
    }
    // else if ( !m_EntityAlife.g_Alive( ))
    //{
    // ActivateShell( NULL );
    // m_PhysicMovementControl->DestroyCharacter( );
    //}
    else if (m_getup.active) // net291: смешивание позы рэгдолла с анимацией после подъёма
        getup_update();
    else if (ik_controller())
    {
        update_interactive_anims();
        ik_controller()->Update();
    }

#ifdef DEBUG
    if (Type() == etStalker && ph_dbg_draw_mask1.test(phDbgHitAnims))
    {
        Fmatrix m;
        m_hit_animations.GetBaseMatrix(m, m_EntityAlife);
        DBG_DrawMatrix(m, 1.5f);
        /*
                IKinematicsAnimated	*K = smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual());
                u16 hb = K->LL_BoneID("bip01_head");
                u16 pb = K->LL_GetBoneRoot();
                u16 nb = K->LL_BoneID("bip01_neck");
                u16 eb = K->LL_BoneID("eye_right");
                Fmatrix &mh  = K->LL_GetTransform(hb);
                Fmatrix &mp  = K->LL_GetTransform(pb);
                Fmatrix &me	 = K->LL_GetTransform(eb);
                Fmatrix &mn	 = K->LL_GetTransform(nb);
                float d = DET(mh);
                if(Fvector().sub(mh.c,mp.c).magnitude() < 0.3f||d<0.7 )//|| Fvector().sub(me.c,mn.c) < 0.5
                {

                    K->CalculateBones_Invalidate();
                    K->CalculateBones();
                    ;
                }
        */
    }
#endif
}

void CCharacterPhysicsSupport::CreateSkeleton(CPhysicsShell*& pShell)
{
    R_ASSERT2(!pShell, "pShell already initialized!!");
    if (!m_EntityAlife.Visual())
        return;
#ifdef DEBUG
    CTimer t;
    t.Start();
#endif
    IKinematics* k = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    pShell = P_create_RagdollShell(k); // net264: Jolt при ph_ragdoll_jolt

    phys_shell_verify_object_model(m_EntityAlife);
    pShell->preBuild_FromKinematics(k);

    pShell->mXFORM.set(mXFORM);

    pShell->SmoothElementsInertia(0.3f);
    pShell->set_PhysicsRefObject(&m_EntityAlife);
    SAllDDOParams disable_params;
    disable_params.Load(smart_cast<IKinematics*>(m_EntityAlife.Visual())->LL_UserData());
    pShell->set_DisableParams(disable_params);

    pShell->Build();

#ifdef DEBUG
    Msg("shell for %s[%d] created in %f ms", m_EntityAlife.cName().c_str(), m_EntityAlife.ID(), t.GetElapsed_sec() * 1000.f);
#endif
}

bool CCharacterPhysicsSupport::DoCharacterShellCollide()
{
    if (m_eType == etStalker)
    {
        CAI_Stalker* OBJ = smart_cast<CAI_Stalker*>(&m_EntityAlife);
        VERIFY(OBJ);
        return !OBJ->wounded();
    }
    return true;
}

bool CCharacterPhysicsSupport::CollisionCorrectObjPos(const Fvector& start_from, bool character_create /*=false*/)
{
    // Fvector shift;shift.sub( start_from, m_EntityAlife.Position() );
    Fvector shift;
    shift.set(0, 0, 0);
    Fbox box;
    if (character_create)
        box.set(movement()->Box());
    else
    {
        if (m_pPhysicsShell)
        {
            VERIFY(m_pPhysicsShell->isFullActive());
            Fvector sz, c;
            get_box(m_pPhysicsShell, mXFORM, sz, c);
            box.setb(Fvector().sub(c, m_EntityAlife.Position()), Fvector(sz).mul(0.5f));
            m_pPhysicsShell->DisableCollision();
        }
        else
            box.set(m_EntityAlife.BoundingBox());
    }

    Fvector vbox;
    Fvector activation_pos;
    box.get_CD(activation_pos, vbox);
    shift.add(activation_pos);
    vbox.mul(2.f);
    activation_pos.add(shift, m_EntityAlife.Position());
    bool not_collide_characters = !DoCharacterShellCollide() && !character_create;
    bool set_rotation = !character_create;

    Fvector activation_res = Fvector().set(0, 0, 0);
    ////////////////

    bool ret = ActivateShapeCharacterPhysicsSupport(
        activation_res, vbox, activation_pos, mXFORM, not_collide_characters, set_rotation, &m_EntityAlife);
    //////////////////

    m_EntityAlife.Position().sub(activation_res, shift);

    if (m_pPhysicsShell)
        m_pPhysicsShell->EnableCollision();
    return ret;
}

void CCharacterPhysicsSupport::set_movement_position(const Fvector& pos)
{
    VERIFY(movement());

    CollisionCorrectObjPos(pos, true);

    movement()->SetPosition(m_EntityAlife.Position());
}
void CCharacterPhysicsSupport::ForceTransform(const Fmatrix& m)
{
    if (!m_EntityAlife.g_Alive())
        return;
    VERIFY(_valid(m));
    m_EntityAlife.XFORM().set(m);
    if (movement()->CharacterExist())
        movement()->EnableCharacter();
    set_movement_position(m.c);
    movement()->SetVelocity(0, 0, 0);
}
/*
void reset_root_bone_start_pose( CPhysicsShell& shell )
{
    VERIFY( &shell );
    CPhysicsElement * physics_root_element = shell.get_ElementByStoreOrder( 0 );
    VERIFY( physics_root_element );

    IKinematics * K = shell.PKinematics();
    VERIFY( K );

    u16	animation_root_bone_id = K->LL_GetBoneRoot();

    CODEGeom	*physics_root_bone_geom = physics_root_element->geometry( 0 );
    VERIFY( physics_root_bone_geom );

    u16 physics_root_bone_id = physics_root_bone_geom->bone_id();
    VERIFY( physics_root_bone_id != BI_NONE );

    if( animation_root_bone_id == physics_root_bone_id )
        return ;

    //u16 anim_bones_number = K->LL_BoneCount();

    //buffer_vector<u32>	anim_bones_bind_positions( xr_alloca(anim_bones_number*sizeof(u32)),
    //												anim_bones_number
    //											);
#pragma todo("LL_GetBindTransform shoud use buffer_vector")

    xr_vector<Fmatrix> anim_bones_bind_positions;
    K->LL_GetBindTransform( anim_bones_bind_positions );


    const Fmatrix physics_root_to_anim_root_bind_transformation
        = Fmatrix().mul_43( Fmatrix().invert( anim_bones_bind_positions[ physics_root_bone_id ] ),
                                              anim_bones_bind_positions[ animation_root_bone_id ] );

    const Fmatrix &physics_root_bone_anim_transform = K->LL_GetTransform( physics_root_bone_id );

    const Fmatrix physics_root_bone_corrected_pos = Fmatrix().mul_43( physics_root_bone_anim_transform ,
                                                                      physics_root_to_anim_root_bind_transformation
                                                                      );

    physics_root_element->SetTransform( Fmatrix().mul_43( shell.mXFORM, physics_root_bone_corrected_pos ) );

    //physics_root_element->TransformPosition( Fmatrix().mul_43( Fmatrix().invert( K->LL_GetTransform(
animation_root_bone_id ) ), physics_root_bone_corrected_pos ) );
}
*/
static const u32 physics_shell_animated_destroy_delay = 3000;
void CCharacterPhysicsSupport::destroy_animation_collision()
{
    xr_delete(m_physics_shell_animated);
    m_physics_shell_animated_time_destroy = u32(-1);
}
void CCharacterPhysicsSupport::create_animation_collision()
{
    m_physics_shell_animated_time_destroy = Device.dwTimeGlobal + physics_shell_animated_destroy_delay;
    if (m_physics_shell_animated)
        return;
    m_physics_shell_animated = xr_new<physics_shell_animated>(&m_EntityAlife, true);
}

void CCharacterPhysicsSupport::update_animation_collision()
{
    if (animation_collision())
    {
        animation_collision()->update(mXFORM);
        // animation_collision( )->shell()->set_LinearVel( movement()->GetVelocity() );
        if (Device.dwTimeGlobal > m_physics_shell_animated_time_destroy)
            destroy_animation_collision();
    }
}
#ifdef DEBUG
XRGAMEPLAY_DATA BOOL dbg_draw_ragdoll_spawn = FALSE;
#endif
void CCharacterPhysicsSupport::ActivateShell(IGameObject* who)
{
    R_ASSERT(_valid(m_EntityAlife.Position()));
    Fvector start;
    start.set(m_EntityAlife.Position());
    Fvector velocity;
    Fvector death_position;
    CreateShell(who, death_position, velocity);
    EndActivateFreeShell(who, start, death_position, velocity);
    VERIFY(m_pPhysicsShell);
    m_pPhysicsShell->Enable();
    m_pPhysicsShell->set_LinearVel(Fvector().set(0, -1, 0));
}
// void	CCharacterPhysicsSupport::	on_active_weapon_shell_activate()
//{
//	if( !m_weapon_geoms.empty() )
//		RemoveActiveWeaponCollision		();
//}
bool CCharacterPhysicsSupport::has_shell_collision_place(const CPhysicsShellHolder* obj) const
{
    return m_active_item_obj && obj == m_active_item_obj;
}
void CCharacterPhysicsSupport::on_child_shell_activate(CPhysicsShellHolder* obj)
{
    if (!has_shell_collision_place(obj))
        return;

    VERIFY(obj->PPhysicsShell());
#if 0
//	DBG_OpenCashedDraw();
	//m_pPhysicsShell->dbg_draw_geometry( 0.2f, color_xrgb( 255, 100, 0 ) );
	m_pPhysicsShell->dbg_draw_velocity( 0.01f, color_xrgb( 100, 255, 0 ) );
	m_pPhysicsShell->dbg_draw_force( 0.1f, color_xrgb( 100, 0, 255 ) );
	DBG_ClosedCashedDraw( 50000 );
#endif
    // DBG_OpenCashedDraw();
    // obj->PPhysicsShell()->dbg_draw_geometry( 0.2f, color_xrgb( 255, 100, 0 ) );

    RemoveActiveWeaponCollision();

    // DBG_ClosedCashedDraw( 50000 );
}

void CCharacterPhysicsSupport::RemoveActiveWeaponCollision()
{
    VERIFY(m_pPhysicsShell);
    if (m_weapon_geoms.empty()) // net275: оружие трупа Jolt - своя оболочка у кисти
    {
        if (m_weapon_attach_bone && m_active_item_obj && m_active_item_obj->PPhysicsShell())
            P_detach_item_jolt(m_weapon_attach_bone, m_active_item_obj->PPhysicsShell()->get_ElementByStoreOrder(0));
        m_weapon_attach_bone = 0;
        m_active_item_obj = 0;
        bone_fix_clear();
        return;
    }
    VERIFY(m_weapon_attach_bone);
    VERIFY(!m_weapon_geoms.empty());
    xr_vector<CODEGeom *>::iterator ii = m_weapon_geoms.begin(), ee = m_weapon_geoms.end();
    Fmatrix m0;
    PHGeomGetXform(*ii, m0);
    CPhysicsElement* root = m_active_item_obj->PPhysicsShell()->get_ElementByStoreOrder(0);
    CODEGeom* rg = root->geometry(0);
    Fmatrix me;
    root->GetGlobalTransformDynamic(&me);
    // net245: у оболочки предмета на Jolt нет CODEGeom - первая форма считается в начале
    // элемента (оружие встанет в руку со сдвигом на смещение формы от корневой кости)
    Fmatrix m1;
    if (rg)
        PHGeomGetXform(rg, m1);
    else
        m1.set(me);

    Fmatrix m1_to_e = Fmatrix().mul_43(Fmatrix().invert(m1), me);

    Fmatrix m0e = Fmatrix().mul_43(m0, m1_to_e);
    root->SetTransform(m0e, mh_unspecified);

    for (; ii != ee; ++ii)
    {
        CODEGeom* g = (*ii);

        // g->dbg_draw( 0.01f, color_xrgb( 0, 0, 255 ), Flags32() );

        m_weapon_attach_bone->remove_geom(g);
        PHGeomDestroy(g);
    }

    // m_active_item_obj->PPhysicsShell()->dbg_draw_geometry( 0.2f, color_xrgb( 255, 0, 100 ) );

    Fvector a_vel, l_vel;
    const Fvector& mc = root->mass_Center();
    // dBodyGetPointVel( m_weapon_attach_bone->get_body(),mc.x, mc.y, mc.z, cast_fp(l_vel) );
    m_weapon_attach_bone->GetPointVel(l_vel, mc);
    m_weapon_attach_bone->get_AngularVel(a_vel);

    root->set_AngularVel(a_vel);
    root->set_LinearVel(l_vel);

    m_weapon_geoms.clear();
    m_weapon_attach_bone = 0;
    m_active_item_obj = 0;

    bone_fix_clear();
}
void CCharacterPhysicsSupport::bone_fix_clear()
{
    xr_vector<anim_bone_fix *>::iterator i = m_weapon_bone_fixes.begin(), e = m_weapon_bone_fixes.end();
    for (; i != e; ++i)
    {
        (*i)->deinit();
        xr_delete(*i);
    }
    m_weapon_bone_fixes.clear();
}

void CCharacterPhysicsSupport::bone_chain_disable(u16 bone, u16 r_bone, IKinematics& K)
{
    VERIFY(&K);
    u16 bid = bone;
    // K.LL_GetBoneInstance( bid ).set_callback( bctCustom, 0, 0, TRUE );

    while (bid != r_bone && bid != K.LL_GetBoneRoot())
    {
        CBoneData& bd = K.LL_GetData(bid);
        if (K.LL_GetBoneInstance(bid).callback() != anim_bone_fix::callback)
        {
            m_weapon_bone_fixes.push_back(xr_new<anim_bone_fix>());
            m_weapon_bone_fixes.back()->fix(bid, K);
        }
        bid = bd.GetParentID();

        // K.LL_GetBoneInstance( bid ).set_callback( bctCustom, 0, 0, TRUE );
    }
}

void CCharacterPhysicsSupport::AddActiveWeaponCollision()
{
    if (m_knock.starting) // net291: сбитый живой - оружие в руке без формы (при подъёме нечего снимать)
        return;
    if (m_eType != etStalker)
        return;
    VERIFY(!m_weapon_attach_bone);
    VERIFY(!m_active_item_obj);
    VERIFY(m_weapon_geoms.empty());
    VERIFY(m_weapon_bone_fixes.empty());

    CInventoryOwner* inv_owner = smart_cast<CInventoryOwner*>(&m_EntityAlife);
    VERIFY(inv_owner);
    PIItem active_weapon_item = inv_owner->inventory().ActiveItem();
    if (!active_weapon_item)
        return;
    int bl = -1, br = -1, br2 = -1;
    m_EntityAlife.g_WeaponBones(bl, br, br2);
    if (br == -1)
        return;

    active_weapon_item->UpdateXForm();

    // net275: труп на Jolt (острова ODE нет) - оружие своей оболочкой Jolt суставом к кисти
    // (у ODE формы оружия переносятся в элемент кисти ниже)
    if (!m_pPhysicsShell->PIsland())
    {
        CPhysicsElement* hand = m_pPhysicsShell->get_PhysicsParrentElement((u16)br);
        // net288: масса оружия - из конфига (ph_mass), не из модели (там у АК 30 кг)
        const shared_str& sect = active_weapon_item->object().cNameSect();
        const float item_mass = pSettings->line_exist(sect, "ph_mass") ? pSettings->r_float(sect, "ph_mass") : -1.f;
        if (!hand || !P_attach_item_jolt(hand, &active_weapon_item->object(), &m_EntityAlife, item_mass))
            return;
        bone_chain_disable((u16)br, hand->m_SelfID, *m_pPhysicsShell->PKinematics());
        if (bl != br && bl != -1)
        {
            CPhysicsElement* p = m_pPhysicsShell->get_PhysicsParrentElement((u16)bl);
            if (p)
                bone_chain_disable((u16)bl, p->m_SelfID, *m_pPhysicsShell->PKinematics());
        }
        if (br2 != bl && br2 != br && br2 != -1)
            bone_chain_disable((u16)br2, hand->m_SelfID, *m_pPhysicsShell->PKinematics());
        m_weapon_attach_bone = hand;
        m_active_item_obj = &(active_weapon_item->object());
        return;
    }

    CPhysicsShell* weapon_shell = P_build_Shell(&active_weapon_item->object(), true, (BONE_P_MAP*)(0), true);

    VERIFY(m_pPhysicsShell);
    CPhysicsElement* weapon_attach_bone = m_pPhysicsShell->get_PhysicsParrentElement((u16)br);

    bone_chain_disable((u16)br, weapon_attach_bone->m_SelfID, *m_pPhysicsShell->PKinematics());
    if (bl != br && bl != -1)
    {
        CPhysicsElement* p = m_pPhysicsShell->get_PhysicsParrentElement((u16)bl);
        VERIFY(p);
        bone_chain_disable((u16)bl, p->m_SelfID, *m_pPhysicsShell->PKinematics());
    }
    if (br2 != bl && br2 != br && br2 != -1)
    {
        [[maybe_unused]] auto p = m_pPhysicsShell->get_PhysicsParrentElement((u16)br2);
        VERIFY(p);
        bone_chain_disable((u16)br2, weapon_attach_bone->m_SelfID, *m_pPhysicsShell->PKinematics());
    }

    CPhysicsElement* weapon_element = weapon_shell->get_ElementByStoreOrder(0);

    u16 geom_num = weapon_element->numberOfGeoms();
    for (u16 i = 0; i < geom_num; ++i)
        m_weapon_geoms.push_back(weapon_element->geometry(i));
    xr_vector<CODEGeom *>::iterator ii = m_weapon_geoms.begin(), ee = m_weapon_geoms.end();

    // DBG_OpenCashedDraw();

    for (; ii != ee; ++ii)
    {
        CODEGeom* g = (*ii);
        // g->dbg_draw( 0.01f, color_xrgb( 255, 0, 0 ), Flags32() );
        weapon_element->remove_geom(g);
        PHGeomSetBoneId(g, weapon_attach_bone->m_SelfID);
        weapon_attach_bone->add_geom(g);
        // g->dbg_draw( 0.01f, color_xrgb( 0, 255, 0 ), Flags32() );
    }
    m_weapon_attach_bone = weapon_attach_bone;
    m_active_item_obj = &(active_weapon_item->object());

    destroy_physics_shell(weapon_shell);

    // m_pPhysicsShell->dbg_draw_geometry( 1, color_xrgb( 0, 0, 255 ) );
    // DBG_ClosedCashedDraw( 50000 );
}

void CCharacterPhysicsSupport::CreateShell(IGameObject* who, Fvector& dp, Fvector& velocity)
{
    m_getup.active = false; // net291: колбэки смешивания подъёма снимет цикл ниже
    xr_delete(m_collision_activating_delay);
    xr_delete(m_interactive_animation);
    destroy_animation_collision();
    // DestroyIKController( );
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    // animation movement controller issues
    bool anim_mov_ctrl = m_EntityAlife.animation_movement_controlled();
    CBoneInstance& BR = K->LL_GetBoneInstance(K->LL_GetBoneRoot());
    Fmatrix start_xform;
    start_xform.identity();
    //CBlend* anim_mov_blend = 0;
    if (anim_mov_ctrl)
    {
        m_EntityAlife.animation_movement()->ObjStartXform(start_xform);
        //anim_mov_blend = m_EntityAlife.animation_movement()->ControlBlend();

        m_EntityAlife.destroy_anim_mov_ctrl();
        BR.set_callback_overwrite(TRUE);
    }
    //
    u16 anim_root = K->LL_GetBoneRoot();
    u16 physics_root = anim_root;

    if (m_eType != etBitting)
    {
        physics_root = K->LL_BoneID("bip01_pelvis");
        K->LL_SetBoneRoot(physics_root);
    }
    //
    if (!m_physics_skeleton)
        CreateSkeleton(m_physics_skeleton);

    if (m_eType == etActor)
    {
        IPlayer* A = AsPlayer(&m_EntityAlife); // net1211
        R_ASSERT2(A, "not an actor has actor type");
        if (A->player_holder())
            return;
        if (m_eState == esRemoved)
            return;
    }

    //////////////////////this needs to evaluate object box//////////////////////////////////////////////////////
    if (m_eType != etBitting)
        K->LL_SetBoneRoot(anim_root);

    for (u16 I = K->LL_BoneCount() - 1; I != u16(-1); --I)
        K->LL_GetBoneInstance(I).reset_callback();
    //
    if (anim_mov_ctrl) // we do not whant to move by long animation in root
        BR.set_callback_overwrite(TRUE);
    //
    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);
    if (m_eType != etBitting)
        K->LL_SetBoneRoot(physics_root);
    ////////////////////////////////////////////////////////////////////////////

    if (m_pPhysicsShell)
        return;

    m_PhysicMovementControl->GetCharacterVelocity(velocity);

    if (!m_PhysicMovementControl->CharacterExist())
        dp.set(m_EntityAlife.Position());
    else
        m_PhysicMovementControl->GetDeathPosition(dp);
    m_PhysicMovementControl->DestroyCharacter();

    // shell create
    R_ASSERT2(m_physics_skeleton, "No skeleton created!!");
    m_pPhysicsShell = m_physics_skeleton;
    m_physics_skeleton = NULL;
    m_pPhysicsShell->set_Kinematics(K);
    m_pPhysicsShell->RunSimulation();
    m_pPhysicsShell->mXFORM.set(mXFORM);
    m_pPhysicsShell->SetCallbacks();
    //

    if (anim_mov_ctrl) // we do not whant to move by long animation in root
        BR.set_callback_overwrite(TRUE);

    if (!DoCharacterShellCollide())
        m_pPhysicsShell->DisableCharacterCollision();

    if (m_eType != etBitting)
        K->LL_SetBoneRoot(anim_root);

    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);

    if (m_eType != etBitting)
        K->LL_SetBoneRoot(physics_root);
    // reset_root_bone_start_pose( *m_pPhysicsShell );

    m_flags.set(fl_death_anim_on, FALSE);
    m_eState = esDead;
    m_flags.set(fl_skeleton_in_shell, TRUE);

    if (IsGameTypeSingle())
    {
        m_pPhysicsShell->SetPrefereExactIntegration(); // use exact integration for ragdolls in single
#ifndef DEAD_BODY_COLLISION
        m_pPhysicsShell->SetRemoveCharacterCollLADisable();
#endif
    }
    else
        m_pPhysicsShell->SetIgnoreDynamic();
    m_pPhysicsShell->SetIgnoreSmall();
    AddActiveWeaponCollision();
}
void CCharacterPhysicsSupport::EndActivateFreeShell(
    IGameObject* who, const Fvector& inital_entity_position, const Fvector& dp, const Fvector& velocity)
{
    VERIFY(m_pPhysicsShell);
    VERIFY(m_eState == esDead);
#ifdef DEBUG
    if (dbg_draw_ragdoll_spawn)
    {
        DBG_OpenCashedDraw();
        m_pPhysicsShell->dbg_draw_geometry(0.2f, color_xrgb(255, 100, 0));
        DBG_ClosedCashedDraw(50000);
    }
#endif

    CollisionCorrectObjPos(dp);
    m_pPhysicsShell->SetGlTransformDynamic(mXFORM);

#ifdef DEBUG
    if (dbg_draw_ragdoll_spawn)
    {
        DBG_OpenCashedDraw();
        m_pPhysicsShell->dbg_draw_geometry(0.2f, color_xrgb(255, 0, 100));
        DBG_ClosedCashedDraw(50000);
    }
#endif
    // fly back after correction
    FlyTo(Fvector().sub(inital_entity_position, m_EntityAlife.Position()));

#ifdef DEBUG
    if (dbg_draw_ragdoll_spawn)
    {
        DBG_OpenCashedDraw();
        m_pPhysicsShell->dbg_draw_geometry(0.2f, color_xrgb(100, 255, 100));
        DBG_ClosedCashedDraw(50000);
    }
#endif
    Fvector v = velocity;
    m_character_shell_control.apply_start_velocity_factor(who, v);

#ifdef DEBUG
    if (death_anim_debug)
    {
        Msg("death anim: ragdoll velocity picked from char controller =(%f,%f,%f), velocity applied to ragdoll "
            "=(%f,%f,%f) "
            " ",
            velocity.x, velocity.y, velocity.z, v.x, v.y, v.z);
    }
#endif

    m_pPhysicsShell->set_LinearVel(v);
    // actualize
    m_pPhysicsShell->GetGlobalTransformDynamic(&mXFORM);
    m_pPhysicsShell->mXFORM.set(mXFORM);

    // if( false &&  anim_mov_ctrl && anim_mov_blend && anim_mov_blend->blend != CBlend::eFREE_SLOT &&
    // anim_mov_blend->timeCurrent + Device.fTimeDelta*anim_mov_blend->speed <
    // anim_mov_blend->timeTotal-SAMPLE_SPF-EPS)//.
    //{
    //	const Fmatrix sv_xform = mXFORM;
    //	mXFORM.set( start_xform );
    //	//anim_mov_blend->blendPower = 1;
    //	anim_mov_blend->timeCurrent  += Device.fTimeDelta * anim_mov_blend->speed;
    //	m_pPhysicsShell->AnimToVelocityState( Device.fTimeDelta, 2 * default_l_limit, 10.f * default_w_limit );
    //	mXFORM.set( sv_xform );
    //}
    IKinematics* K = smart_cast<IKinematics*>(m_EntityAlife.Visual());
    // u16 root =K->LL_GetBoneRoot();
    // if( root!=0 )
    //{
    //	K->LL_GetTransform( 0 ).set( Fidentity );
    //
    //	K->LL_SetBoneVisible( 0, FALSE, FALSE );
    //}

    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);
}

void CCharacterPhysicsSupport::in_ChangeVisual()
{
    IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual());
    if (m_ik_controller)
    {
        DestroyIKController();
        if (KA)
            CreateIKController();
    }
    xr_delete(m_interactive_animation);
    destroy_animation_collision();
    destroy(m_interactive_motion);

    if (KA)
    {
        m_death_anims.setup(KA, m_EntityAlife.cNameSect().c_str(), pSettings);
        if (Type() != etBitting)
            m_hit_animations.SetupHitMotions(*KA);
    }

    if (!m_physics_skeleton && !m_pPhysicsShell)
        return;

    if (m_pPhysicsShell)
    {
        VERIFY(m_eType != etStalker);
        if (m_physics_skeleton)
        {
            m_EntityAlife.processing_deactivate();
            m_physics_skeleton->Deactivate();
            xr_delete(m_physics_skeleton);
        }
        if (m_EntityAlife.Visual())
            CreateSkeleton(m_physics_skeleton);
        if (m_pPhysicsShell)
            m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
        if (m_EntityAlife.Visual())
            ActivateShell(NULL);
    }
}

bool CCharacterPhysicsSupport::CanRemoveObject()
{
    if (m_eType == etActor)
    {
        return false;
    }
    else
    {
        return !m_EntityAlife.IsPlaying();
    }
}

void CCharacterPhysicsSupport::PHGetLinearVell(Fvector& velocity)
{
    if (m_pPhysicsShell && m_pPhysicsShell->isActive())
    {
        m_pPhysicsShell->get_LinearVel(velocity);
    }
    else
        movement()->GetCharacterVelocity(velocity);
}

void CCharacterPhysicsSupport::CreateIKController()
{
    VERIFY(!m_ik_controller);
    m_ik_controller = xr_new<CIKLimbsController>();
    m_ik_controller->Create(&m_EntityAlife);
}
void CCharacterPhysicsSupport::DestroyIKController()
{
    if (!m_ik_controller)
        return;
    m_ik_controller->Destroy(&m_EntityAlife);
    xr_delete(m_ik_controller);
}

void CCharacterPhysicsSupport::in_NetRelcase(IGameObject* O)
{
    m_PhysicMovementControl->NetRelcase(O);

    if (m_sv_hit.is_valide() && m_sv_hit.initiator() == O)
        m_sv_hit = SHit();
}

void CCharacterPhysicsSupport::set_collision_hit_callback(ICollisionHitCallback* cc)
{
    xr_delete(m_collision_hit_callback);
    m_collision_hit_callback = cc;
}
ICollisionHitCallback* CCharacterPhysicsSupport::get_collision_hit_callback() { return m_collision_hit_callback; }
void CCharacterPhysicsSupport::FlyTo(const Fvector& disp)
{
    R_ASSERT(m_pPhysicsShell);
    float ammount = disp.magnitude();
    if (fis_zero(ammount, EPS_L))
        return;
    // net265: труп на Jolt - мир Jolt не замораживается, 10 шагов сдвинули бы всё в нём, а
    // StaticEnvironmentCB собирает контакт ODE (вылет прогона net264). Остаётся место после
    // CollisionCorrectObjPos - вне стен; Jolt сам выталкивает из пересечений.
    if (!m_pPhysicsShell->PIsland())
        return;
    physics_world()->Freeze();
    bool g = m_pPhysicsShell->get_ApplyByGravity();
    m_pPhysicsShell->set_ApplyByGravity(false);
    m_pPhysicsShell->add_ObjectContactCallback(StaticEnvironmentCB);
    void* cd = m_pPhysicsShell->get_CallbackData();
    m_pPhysicsShell->set_CallbackData(m_pPhysicsShell->PIsland());
    m_pPhysicsShell->UnFreeze();
    Fvector vel;
    vel.set(disp);
    const u16 steps_num = 10;
    const float fsteps_num = steps_num;
    vel.mul(1.f / fsteps_num / fixed_step);

    for (u16 i = 0; steps_num > i; ++i)
    {
        m_pPhysicsShell->set_LinearVel(vel);
#if 0
	DBG_OpenCashedDraw();
	//m_pPhysicsShell->dbg_draw_geometry( 0.2f, color_xrgb( 255, 100, 0 ) );
	m_pPhysicsShell->dbg_draw_velocity( 0.01f, color_xrgb( 0, 255, 0 ) );
	m_pPhysicsShell->dbg_draw_force( 0.1f, color_xrgb( 0, 0, 255 ) );
//	DBG_ClosedCashedDraw( 50000 );
#endif
        physics_world()->Step();
#if 0
//	DBG_OpenCashedDraw();
	//m_pPhysicsShell->dbg_draw_geometry( 0.2f, color_xrgb( 255, 100, 0 ) );
	m_pPhysicsShell->dbg_draw_velocity( 0.01f, color_xrgb( 100, 255, 0 ) );
	m_pPhysicsShell->dbg_draw_force( 0.1f, color_xrgb( 100, 0, 255 ) );
	DBG_ClosedCashedDraw( 50000 );
#endif
    }
    // u16 step_num=disp.magnitude()/fixed_step;
    m_pPhysicsShell->set_ApplyByGravity(g);
    m_pPhysicsShell->set_CallbackData(cd);
    m_pPhysicsShell->remove_ObjectContactCallback(StaticEnvironmentCB);
    physics_world()->UnFreeze();
}

void CCharacterPhysicsSupport::on_create_anim_mov_ctrl()
{
    VERIFY(!anim_mov_state.active);
    // anim_mov_state.character_exist = m_PhysicMovementControl->CharacterExist();
    // if(anim_mov_state.character_exist)
    // m_PhysicMovementControl->DestroyCharacter();
    m_PhysicMovementControl->SetNonInteractive(true);
    anim_mov_state.active = true;
}

void CCharacterPhysicsSupport::on_destroy_anim_mov_ctrl()
{
    VERIFY(anim_mov_state.active);
    // if( anim_mov_state.character_exist )
    // CreateCharacter();
    m_PhysicMovementControl->SetNonInteractive(false);
    anim_mov_state.active = false;
}

bool CCharacterPhysicsSupport::is_interactive_motion() { return is_imotion(m_interactive_motion); }
bool CCharacterPhysicsSupport::can_drop_active_weapon()
{
    return !is_interactive_motion() && m_flags.test(fl_death_anim_on);
};

void CCharacterPhysicsSupport::in_Die()
{
    // net291: умер, лёжа в рэгдолле, - рэгдолл и есть труп (CreateShell снял бы колбэки костей)
    if (m_knock.active)
    {
        knock_to_dead();
        if (m_hit_valide_time >= Device.dwTimeGlobal && m_sv_hit.is_valide())
            in_Hit(m_sv_hit, true);
        return;
    }
    if (m_hit_valide_time < Device.dwTimeGlobal || !m_sv_hit.is_valide())
    {
        ActivateShell(NULL);
        m_PhysicMovementControl->DestroyCharacter();
        return;
    }
    in_Hit(m_sv_hit, true);
}

u16 CCharacterPhysicsSupport::PHGetSyncItemsNumber()
{
    if (movement()->CharacterExist())
        return 1;
    else
        return m_EntityAlife.CPhysicsShellHolder::PHGetSyncItemsNumber();
}
CPHSynchronize* CCharacterPhysicsSupport::PHGetSyncItem(u16 item)
{
    if (movement()->CharacterExist())
        return movement()->GetSyncItem();
    else
        return m_EntityAlife.CPhysicsShellHolder::PHGetSyncItem(item);
}
