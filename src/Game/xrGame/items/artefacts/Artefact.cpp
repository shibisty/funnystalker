#include "StdAfx.h"
#include "Artefact.h"
#include "artefact_component.h" // net1269
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/PHItemShell.h" // net272: P_build_ObjectShell
#include "objects/physics/PhysicsShellHolder.h"
#include "game/game_cl_base.h"

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"

#include "inventory/Inventory.h"
#include "level/Level.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "Engine/Physics/xrPhysics/IPHWorld.h"
#include "restriction_space.h"
#include "Engine/xrEngine/IGame_Persistent.h"

#include "artefact_activation.h"

#include "ai/ai_space.h"
#include "Game/xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "Game/xrAICore/Navigation/PatrolPath/patrol_path_storage.h"

#define FASTMODE_DISTANCE (50.f) // distance to camera from sphere, when zone switches to fast update sequence

#define CHOOSE_MAX(x, inst_x, y, inst_y, z, inst_z) \
    if (x > y)                                      \
        if (x > z)                                  \
        {                                           \
            inst_x;                                 \
        }                                           \
        else                                        \
        {                                           \
            inst_z;                                 \
        }                                           \
    else if (y > z)                                 \
    {                                               \
        inst_y;                                     \
    }                                               \
    else                                            \
    {                                               \
        inst_z;                                     \
    }

CArtefact::CArtefact()
{
    shedule.t_min = 20;
    shedule.t_max = 50;
}

CArtefact::~CArtefact() { destroy_af_kind(); } // net1322
void CArtefact::Load(LPCSTR section)
{
    inherited::Load(section);

    if (pSettings->line_exist(section, "impulse_min")) // net1294: ртутный шар и подобные - подрагивание на земле
    {
        m_jitter_period = pSettings->read_if_exists<u32>(section, "time_to_update", 1000);
        m_jitter_min = pSettings->r_float(section, "impulse_min");
        m_jitter_max = pSettings->read_if_exists<float>(section, "impulse_max", m_jitter_min);
    }

    m_jump_height = pSettings->read_if_exists<float>(section, "jump_height", 0.f); // net1319: было CGraviArtefact::Load
    load_af_kind(section); // net1322

    if (pSettings->line_exist(section, "particles"))
        m_sParticlesName = pSettings->r_string(section, "particles");

    m_bLightsEnabled = !!pSettings->r_bool(section, "lights_enabled");
    if (m_bLightsEnabled)
    {
        sscanf(pSettings->r_string(section, "trail_light_color"), "%f,%f,%f", &m_TrailLightColor.r,
            &m_TrailLightColor.g, &m_TrailLightColor.b);
        m_fTrailLightRange = pSettings->r_float(section, "trail_light_range");
    }

    m_art->restore.health = pSettings->r_float(section, "health_restore_speed");
    m_art->restore.radiation = pSettings->r_float(section, "radiation_restore_speed");
    m_art->restore.satiety = pSettings->r_float(section, "satiety_restore_speed");
    m_art->restore.power = pSettings->r_float(section, "power_restore_speed");
    m_art->restore.bleeding = pSettings->r_float(section, "bleeding_restore_speed");

    if (pSettings->section_exist(pSettings->r_string(section, "hit_absorbation_sect")))
    {
        // SOC vs CS/COP are inverted, convert to CS/COP format.
        const bool is_soc = GMLib.GetLibraryVersion() <= GAMEMTL_VERSION_SOC;
        m_ArtefactHitImmunities.LoadImmunities(pSettings->r_string(section, "hit_absorbation_sect"), pSettings, is_soc);
    }
    m_bCanSpawnZone = !!pSettings->line_exist("artefact_spawn_zones", section);
    m_af_rank = pSettings->read_if_exists<u8>(section, "af_rank", 0);
    m_art->additional_weight = pSettings->read_if_exists<float>(section, "additional_inventory_weight", 0.0f);
    apply_artefact_blueprint(); // net1269 (G4.3)
}

bool CArtefact::net_Spawn(CSE_Abstract* DC)
{
    if (pSettings->read_if_exists<bool>(cNameSect(), "can_be_controlled", false))
        m_detectorObj = xr_new<SArtefactDetectorsSupport>(this);

    bool result = inherited::net_Spawn(DC);
    SwitchAfParticles(true);

    StartLights();
    m_CarringBoneID = u16(-1);
    IKinematicsAnimated* K = smart_cast<IKinematicsAnimated*>(Visual());
    if (K && K->ID_Cycle_Safe("idle"))
        K->PlayCycle("idle");

    o_fastmode = FALSE; // start initially with fast-mode enabled
    o_render_frame = 0;
    SetState(eHidden);
    if (result)
        af_kind_spawn(); // net1322

    return result;
}

void CArtefact::net_Destroy()
{
    inherited::net_Destroy();

    StopLights();
    if (m_pTrailLight)
        m_pTrailLight.destroy();

    CPHUpdateObject::Deactivate();
    xr_delete(m_activationObj);
    xr_delete(m_detectorObj);
    af_kind_destroy(); // net1323
}

void CArtefact::OnH_A_Chield()
{
    inherited::OnH_A_Chield();

    StopLights();
    if (IsGameTypeSingle())
    {
        SwitchAfParticles(false);
    }
    else
    {
        IKinematics* K = smart_cast<IKinematics*>(H_Parent()->Visual());
        if (K)
            m_CarringBoneID = K->LL_BoneID("bip01_head");
        else
            m_CarringBoneID = u16(-1);
    }
    if (m_detectorObj)
    {
        m_detectorObj->m_currPatrolPath = NULL;
        m_detectorObj->m_currPatrolVertex = NULL;
    }
}

void CArtefact::OnH_B_Independent(bool just_before_destroy)
{
    VERIFY(!physics_world()->Processing());
    inherited::OnH_B_Independent(just_before_destroy);

    StartLights();
    SwitchAfParticles(true);
    // net1325: выброшенный артефакт виден ещё 5 с (дальше - как в ЗП: прячется, показывает детектор). Раньше отсчёт
    // шёл от последнего показа детектором - давно истёкший, и артефакт с рангом пропадал в момент выброса
    if (m_detectorObj)
        m_detectorObj->m_switchVisTime = Device.dwTimeGlobal;
}

void CArtefact::SwitchAfParticles(bool bOn)
{
    if (m_sParticlesName.size() == 0)
        return;

    if (bOn)
    {
        Fvector dir;
        dir.set(0, 1, 0);
        CParticlesPlayer::StartParticles(m_sParticlesName, dir, ID(), -1, false);
    }
    else
    {
        CParticlesPlayer::StopParticles(m_sParticlesName, BI_NONE, true);
    }
}

// called only in "fast-mode"
void CArtefact::UpdateCL()
{
    inherited::UpdateCL();

    if (o_fastmode || m_activationObj)
        UpdateWorkload(Device.dwTimeDelta);
}

void CArtefact::Interpolate()
{
    if (OnServer())
        return;

    net_updateInvData* p = NetSync();
    while (p->NET_IItem.size() > 1) // in real no interpolation, just get latest state
    {
        p->NET_IItem.pop_front();
    }
    inherited::Interpolate();

    if (p->NET_IItem.size())
    {
        p->NET_IItem.clear(); // same as p->NET_IItem.pop_front();
    }
}

void CArtefact::UpdateWorkload(u32 dt)
{
    VERIFY(!physics_world()->Processing());
    // particles - velocity
    Fvector vel = {0, 0, 0};
    if (H_Parent())
    {
        CPhysicsShellHolder* pPhysicsShellHolder = smart_cast<CPhysicsShellHolder*>(H_Parent());
        if (pPhysicsShellHolder)
            pPhysicsShellHolder->PHGetLinearVell(vel);
    }
    CParticlesPlayer::SetParentVel(vel);

    //
    UpdateLights();
    if (m_activationObj && m_activationObj->IsInProgress())
    {
        CPHUpdateObject::Activate();
        m_activationObj->UpdateActivation();
        return;
    }

    // custom-logic
    if (!CAttachableItem::enabled())
        UpdateCLChild();
}

void CArtefact::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    af_kind_shedule(); // net1323: bast - кто рядом

    //////////////////////////////////////////////////////////////////////////
    // check "fast-mode" border
    if (H_Parent())
        o_switch_2_slow();
    else
    {
        Fvector center;
        Center(center);
        BOOL rendering = (Device.dwFrame == o_render_frame);
        float cam_distance = Device.vCameraPosition.distance_to(center) - Radius();
        if (rendering || (cam_distance < FASTMODE_DISTANCE))
            o_switch_2_fast();
        else
            o_switch_2_slow();
    }
    if (!o_fastmode)
        UpdateWorkload(dt);

    if (!H_Parent() && m_detectorObj)
    {
        m_detectorObj->UpdateOnFrame();
    }
}

void CArtefact::create_physic_shell()
{
    // net1332: оболочка собирается в начале координат. P_build_Shell ставит её на XFORM объекта и активирует, потом
    // Deactivate, а setup_physic_shell активирует ещё раз на XFORM - оболочка Jolt (CJoltShell) складывала обе:
    // артефакт уровня (не выброшенный) появлялся на удвоенных координатах спавна (лог net1330: сервер 393.79 -4.66
    // 434.76 -> клиент 787.34 -9.25 869.50) и падал из-под земли - детектор в аномалиях ничего не находил
    const Fmatrix saved = XFORM();
    XFORM().identity();
    m_pPhysicsShell = P_build_ObjectShell(this, false, nullptr, nullptr); // net272: Jolt при ph_objects_jolt
    m_pPhysicsShell->Deactivate();
    XFORM().set(saved);
}

void CArtefact::StartLights()
{
    VERIFY(!physics_world()->Processing());
    if (!m_bLightsEnabled)
        return;

    VERIFY(m_pTrailLight == NULL);
    m_pTrailLight = GEnv.Render->light_create();
    bool const b_light_shadow = pSettings->read_if_exists<bool>(cNameSect(), "idle_light_shadow", false);

    m_pTrailLight->set_shadow(b_light_shadow);

    m_pTrailLight->set_color(m_TrailLightColor);
    m_pTrailLight->set_range(m_fTrailLightRange);
    m_pTrailLight->set_position(Position());
    m_pTrailLight->set_active(true);
}

void CArtefact::StopLights()
{
    VERIFY(!physics_world()->Processing());
    if (!m_bLightsEnabled || !m_pTrailLight)
        return;

    m_pTrailLight->set_active(false);
    m_pTrailLight.destroy();
}

void CArtefact::UpdateLights()
{
    VERIFY(!physics_world()->Processing());
    if (!m_bLightsEnabled || !m_pTrailLight || !m_pTrailLight->get_active())
        return;
    m_pTrailLight->set_position(Position());
}

void CArtefact::ActivateArtefact()
{
    VERIFY(m_bCanSpawnZone);
    VERIFY(H_Parent());
    CreateArtefactActivation();
    if (!m_activationObj)
        return;
    m_activationObj->Start();
}

void CArtefact::PhDataUpdate(float step)
{
    if (m_activationObj && m_activationObj->IsInProgress())
        m_activationObj->PhDataUpdate(step);
}

bool CArtefact::CanTake() const
{
    if (!inherited::CanTake())
        return false;

    if (m_activationObj && m_activationObj->IsInProgress())
        return false;

    return true;
}

void CArtefact::Hide() { SwitchState(eHiding); }
void CArtefact::Show() { SwitchState(eShowing); }
void CArtefact::MoveTo(Fvector const& position)
{
    if (!PPhysicsShell())
        return;

    Fmatrix M = XFORM();
    M.translate(position);
    ForceTransform(M);
    // m_bInInterpolation = false;
}

#include "inventory/InventoryOwner.h"
#include "objects/base/entity_alive.h"
void CArtefact::UpdateXForm()
{
    if (Device.dwFrame != dwXF_Frame)
    {
        dwXF_Frame = Device.dwFrame;

        if (0 == H_Parent())
            return;

        // Get access to entity and its visual
        CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());
        if (!E)
            return;

        IKinematics* V = smart_cast<IKinematics*>(E->Visual());
        VERIFY(V);
        if (CAttachableItem::enabled())
            return;

        // Get matrices
        int boneL = -1, boneR = -1, boneR2 = -1;
        E->g_WeaponBones(boneL, boneR, boneR2);
        if (boneR == -1)
            return;

        boneL = boneR2;

        V->CalculateBones();
        Fmatrix& mL = V->LL_GetTransform(u16(boneL));
        Fmatrix& mR = V->LL_GetTransform(u16(boneR));

        // Calculate
        Fmatrix mRes;
        Fvector R, D, N;
        D.sub(mL.c, mR.c);
        D.normalize_safe();
        R.crossproduct(mR.j, D);
        R.normalize_safe();
        N.crossproduct(D, R);
        N.normalize_safe();
        mRes.set(R, N, D, mR.c);
        mRes.mulA_43(E->XFORM());
        //		UpdatePosition		(mRes);
        XFORM().mul(mRes, offset());
    }
}
#include "Engine/xrEngine/xr_level_controller.h"
bool CArtefact::Action(u16 cmd, u32 flags)
{
    switch (cmd)
    {
    case kWPN_FIRE:
    {
        if (flags & CMD_START && m_bCanSpawnZone)
        {
            SwitchState(eActivating);
            return true;
        }
        if (flags & CMD_STOP && m_bCanSpawnZone && GetState() == eActivating)
        {
            SwitchState(eIdle);
            return true;
        }
    }
    break;
    }
    return inherited::Action(cmd, flags);
}

void CArtefact::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    switch (S)
    {
    case eShowing: { PlayHUDMotion("anm_show", "anim_show", FALSE, this, S);
    }
    break;
    case eHiding:
    {
        if (oldState != eHiding)
            PlayHUDMotion("anm_hide", "anim_hide", true, this, S);
    }
    break;
    case eActivating: { PlayHUDMotion("anm_activate", "anim_activate", true, this, S);
    }
    break;
    case eIdle: { PlayAnimIdle();
    }
    break;
    };
}

void CArtefact::PlayAnimIdle() { PlayHUDMotion("anm_idle", "anim_idle", true, NULL, eIdle); }
void CArtefact::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eHiding: { SwitchState(eHidden);
    }
    break;
    case eShowing: { SwitchState(eIdle);
    }
    break;
    case eActivating:
    {
        if (Local())
        {
            SwitchState(eHiding);
            NET_Packet P;
            u_EventGen(P, GEG_PLAYER_ACTIVATEARTEFACT, H_Parent()->ID());
            P.w_u16(ID());
            u_EventSend(P);
        }
    }
    break;
    };
}

void CArtefact::FollowByPath(LPCSTR path_name, int start_idx, Fvector magic_force)
{
    if (m_detectorObj)
        m_detectorObj->FollowByPath(path_name, start_idx, magic_force);
}

bool CArtefact::CanBeInvisible() { return (m_detectorObj != NULL); }
void CArtefact::SwitchVisibility(bool b)
{
    if (m_detectorObj)
        m_detectorObj->SetVisible(b);
}

void CArtefact::StopActivation()
{
    // VERIFY2(m_activationObj, "activation object not initialized");
    if (!m_activationObj)
        return;
    m_activationObj->Stop();
}

void CArtefact::ForceTransform(const Fmatrix& m)
{
    VERIFY(PPhysicsShell());
    XFORM().set(m);
    PPhysicsShell()->SetGlTransformDynamic(m); // XFORM().set(m);
}

void CArtefact::CreateArtefactActivation()
{
    if (m_activationObj)
    {
        return;
    }
    m_activationObj = xr_new<SArtefactActivation>(this, H_Parent()->ID());
}

SArtefactDetectorsSupport::SArtefactDetectorsSupport(CArtefact* A) : m_parent(A)
{
}

SArtefactDetectorsSupport::~SArtefactDetectorsSupport() { m_sound.destroy(); }
void SArtefactDetectorsSupport::SetVisible(bool b)
{
    m_switchVisTime = Device.dwTimeGlobal;
    if (b == !!m_parent->getVisible())
        return;

    if (b)
        m_parent->StartLights();
    else
        m_parent->StopLights();

    if (b)
    {
        LPCSTR curr =
            pSettings->r_string(m_parent->cNameSect().c_str(), (b) ? "det_show_particles" : "det_hide_particles");

        IKinematics* K = smart_cast<IKinematics*>(m_parent->Visual());
        R_ASSERT2(K, m_parent->cNameSect().c_str());
        LPCSTR bone = pSettings->r_string(m_parent->cNameSect().c_str(), "particles_bone");
        u16 bone_id = K->LL_BoneID(bone);
        R_ASSERT2(bone_id != BI_NONE, bone);

        m_parent->CParticlesPlayer::StartParticles(curr, bone_id, Fvector().set(0, 1, 0), m_parent->ID());

        curr = pSettings->r_string(m_parent->cNameSect().c_str(), (b) ? "det_show_snd" : "det_hide_snd");
        m_sound.create(curr, st_Effect, sg_SourceType);
        m_sound.play_at_pos(0, m_parent->Position(), 0);
    }

    m_parent->setVisible(b);
    m_parent->SwitchAfParticles(b);
}

void SArtefactDetectorsSupport::Blink()
{
    LPCSTR curr = pSettings->r_string(m_parent->cNameSect().c_str(), "det_show_particles");

    IKinematics* K = smart_cast<IKinematics*>(m_parent->Visual());
    R_ASSERT2(K, m_parent->cNameSect().c_str());
    LPCSTR bone = pSettings->r_string(m_parent->cNameSect().c_str(), "particles_bone");
    u16 bone_id = K->LL_BoneID(bone);
    R_ASSERT2(bone_id != BI_NONE, bone);

    m_parent->CParticlesPlayer::StartParticles(curr, bone_id, Fvector().set(0, 1, 0), m_parent->ID(), 1000, true);
}

void SArtefactDetectorsSupport::UpdateOnFrame()
{
    if (m_currPatrolPath && !m_parent->getVisible())
    {
        if (m_parent->Position().distance_to(m_destPoint) < 2.0f)
        {
            CPatrolPath::const_iterator b, e;
            m_currPatrolPath->begin(m_currPatrolVertex, b, e);
            if (b != e)
            {
                std::advance(b, ::Random.randI(s32(e - b)));
                m_currPatrolVertex = m_currPatrolPath->vertex((*b).vertex_id());
                m_destPoint = m_currPatrolVertex->data().position();
            }
        }
        float cos_et = _cos(deg2rad(45.f));
        Fvector dir;
        dir.sub(m_destPoint, m_parent->Position()).normalize_safe();

        Fvector v;
        m_parent->PHGetLinearVell(v);
        float cosa = v.dotproduct(dir);
        if (v.square_magnitude() < (0.7f * 0.7f) || (cosa < cos_et))
        {
            Fvector power = dir;
            power.y += 1.0f;
            power.mul(m_path_moving_force);
            m_parent->m_pPhysicsShell->applyGravityAccel(power);
        }
    }

    if (m_parent->getVisible() && m_parent->GetAfRank() != 0 && m_switchVisTime + 5000 < Device.dwTimeGlobal)
        SetVisible(false);

    u32 dwDt = 2 * 3600 * 1000 / 10; // 2 hour of game time
    if (!m_parent->getVisible() && m_switchVisTime + dwDt < Device.dwTimeGlobal)
    {
        m_switchVisTime = Device.dwTimeGlobal;
        if (m_parent->Position().distance_to(Device.vCameraPosition) > 40.0f)
            Blink();
    }
}

void SArtefactDetectorsSupport::FollowByPath(LPCSTR path_name, int start_idx, Fvector force)
{
    m_currPatrolPath = ai().patrol_paths().path(path_name, true);
    if (m_currPatrolPath)
    {
        m_currPatrolVertex = m_currPatrolPath->vertex(start_idx);
        m_destPoint = m_currPatrolVertex->data().position();
        m_path_moving_force = force;
    }
}

void CArtefact::OnActiveItem()
{
    SwitchState(eShowing);
    inherited::OnActiveItem();
    SetState(eIdle);
    SetNextState(eIdle);
}

void CArtefact::OnHiddenItem()
{
    if (IsGameTypeSingle())
        SwitchState(eHiding);
    else
        SwitchState(eHidden);

    inherited::OnHiddenItem();
    SetState(eHidden);
    SetNextState(eHidden);
}

// net1269 (G4.3): компонент `artefact` - фасад (данные в классе), блюпринт `artefact.*`
void CArtefact::add_own_components(gameplay::component_list& list)
{
    inherited::add_own_components(list);
    auto* c = xr_new<gameplay::artefact_component>(*this);
    c->data() = *m_art; // net1274 (G4.11): данные - в компоненте
    m_art = &c->data();
    list.add(c);
}

void CArtefact::apply_artefact_blueprint()
{
    const gameplay::component_list* list = components();
    if (!list || !list->blueprint().size())
        return;
    const shared_str& bp = list->blueprint();
    m_art->restore.health = pSettings->read_if_exists<float>(bp, "artefact.health_restore_speed", m_art->restore.health);
    m_art->restore.radiation =
        pSettings->read_if_exists<float>(bp, "artefact.radiation_restore_speed", m_art->restore.radiation);
    m_art->restore.satiety = pSettings->read_if_exists<float>(bp, "artefact.satiety_restore_speed", m_art->restore.satiety);
    m_art->restore.power = pSettings->read_if_exists<float>(bp, "artefact.power_restore_speed", m_art->restore.power);
    m_art->restore.bleeding =
        pSettings->read_if_exists<float>(bp, "artefact.bleeding_restore_speed", m_art->restore.bleeding);
    m_art->additional_weight = pSettings->read_if_exists<float>(bp, "artefact.additional_weight", m_art->additional_weight);
    m_af_rank = pSettings->read_if_exists<u8>(bp, "artefact.rank", m_af_rank);
    m_ArtefactHitImmunities.OverrideImmunities(bp.c_str(), "artefact.", pSettings);
    Msg("net1269 artefact [%s] blueprint [%s]: health %.5f radiation %.5f weight %.2f", cNameSect().c_str(), bp.c_str(),
        m_art->restore.health, m_art->restore.radiation, m_art->additional_weight);
}

// net1294 (G4.20): см. Artefact.h - бывшие CElectricBall (за владельцем) и CMercuryBall (подрагивание)
void CArtefact::UpdateCLChild()
{
    af_kind_update_cl(); // net1322-1323
    // net1319: бывший CGraviArtefact::UpdateCLChild - на земле подпрыгивает, если ниже jump_height есть опора
    if (m_jump_height > 0.f && !H_Parent() && getVisible() && m_pPhysicsShell)
    {
        Fvector dir;
        dir.set(0, -1.f, 0);
        collide::rq_result RQ;
        if (Level().ObjectSpace.RayPick(Position(), dir, m_jump_height, collide::rqtBoth, RQ, this))
        {
            dir.y = 1.f;
            m_pPhysicsShell->applyImpulse(dir, 30.f * Device.fTimeDelta * m_pPhysicsShell->getMass());
        }
    }
    if (m_jitter_period && !H_Parent() && getVisible() && m_pPhysicsShell)
    {
        if (Device.TimerAsync() - m_jitter_last > m_jitter_period)
        {
            m_jitter_last = Device.TimerAsync();
            if (::Random.randF(0.f, 1.0f) > 0.6f)
            {
                Fvector dir;
                dir.set(::Random.randF(-0.5f, 0.5f), 0.0f, ::Random.randF(-0.5f, 0.5f));
                m_pPhysicsShell->applyImpulse(
                    dir, ::Random.randF(m_jitter_min, m_jitter_max) * Device.fTimeDelta * m_pPhysicsShell->getMass());
            }
        }
    }
    else if (H_Parent())
    {
        XFORM().set(H_Parent()->XFORM());
        // net1319: «охота за артефактами» (мультиплеер) - артефакт на кости носителя (было CGraviArtefact)
        if (GameID() == eGameIDArtefactHunt && m_CarringBoneID != u16(-1))
        {
            if (IKinematics* K = smart_cast<IKinematics*>(H_Parent()->Visual()))
            {
                K->CalculateBones();
                Fmatrix Ruck_MTX = K->LL_GetTransform(m_CarringBoneID);
                Fvector x;
                x.set(-0.1f, 0.f, -0.3f);
                Ruck_MTX.translate_add(x);
                Ruck_MTX.mulA_43(XFORM());
                XFORM().set(Ruck_MTX);
            }
        }
    }
}
