#include "StdAfx.h"
// net1296 (G4.22): поведения зоны (CCustomZone::m_kind) - тела бывших CMosquitoBald и CRadioactiveZone без изменений
#include "CustomZone.h"
#include "objects/base/entity_alive.h" // net1306
#include "entities/clsid_game.h"
#include "effects/ParticlesObject.h"
#include "level/Level.h"
#include "xrMessages.h"
#include "actor/Actor.h"
#include "game_base_space.h"
#include "physics/Hit.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "Engine/xrEngine/xr_collide_form.h"
#include "Engine/Physics/xrPhysics/PHUpdateObject.h" // net1317
#include "level/GamePersistent.h" // net1327: костёр
#include "Engine/xrEngine/LightAnimLibrary.h"
#include "effects/event_particles.h"
#include "Engine/xrEngine/world/World.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h" // net1336
#include "xrServer_Objects_ALife_Monsters.h" // net1336: CSE_ALifeZoneVisual
#include "physics/character/PHMovementControl.h"
#include "physics/character/CharacterPhysicsSupport.h"

// net1317: шаг физики амёбы (у CAmebaZone - вторая база CPHUpdateObject)
class ameba_physics final : public CPHUpdateObject
{
public:
    explicit ameba_physics(CCustomZone& zone) : m_zone(zone) {}
    void PhDataUpdate(float) override {}
    void PhTune(float) override { m_zone.ameba_ph_tune(); }

private:
    CCustomZone& m_zone;
};

void CCustomZone::destroy_zone_kind()
{
    if (m_ameba_ph)
    {
        if (m_ameba_ph->IsActive())
            m_ameba_ph->Deactivate();
        xr_delete(m_ameba_ph);
    }
}

void CCustomZone::load_zone_kind(LPCSTR section)
{
    pcstr kind = nullptr;
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp) && pSettings->line_exist(bp, "zone.kind"))
            kind = pSettings->r_string(bp, "zone.kind");
    }
    if (!kind && pSettings->line_exist(section, "zone_kind"))
        kind = pSettings->r_string(section, "zone_kind");
    if (kind)
    {
        m_kind = !xr_strcmp(kind, "mosquito") ? zone_kind::mosquito :
            !xr_strcmp(kind, "radioactive")   ? zone_kind::radioactive :
            !xr_strcmp(kind, "hairs")         ? zone_kind::hairs :
            !xr_strcmp(kind, "ameba")         ? zone_kind::ameba :
            !xr_strcmp(kind, "gravi")         ? zone_kind::gravi :
                                                zone_kind::plain;
    }
    else switch (CLS_ID) // класс конфига - как регистрировала фабрика до net1296
    {
    case CLSID_Z_MBALD:
    case CLSID_Z_ACIDF:
    case CLSID_Z_DEAD:
    case CLSID_Z_CAMPFIRE:
    case CLSID_Z_TORRID: // CTorridZone был наследником CMosquitoBald
    case xray::make_clsid("ZS_TORRD"):
    case xray::make_clsid("ZS_MBALD"): m_kind = zone_kind::mosquito; break;
    case CLSID_Z_BFUZZ: // net1306: был CHairsZone
    case CLSID_Z_RUSTYH:
    case xray::make_clsid("ZS_BFUZZ"): m_kind = zone_kind::hairs; break;
    case CLSID_Z_AMEBA: // net1317: был CAmebaZone
    case xray::make_clsid("ZS_AMEBA"): m_kind = zone_kind::ameba; break;
    case CLSID_Z_MINCER: // net1335: был CMincer
    case CLSID_Z_GALANT:
    case xray::make_clsid("ZS_MINCE"):
    case xray::make_clsid("ZS_GALAN"): m_kind = zone_kind::gravi; break;
    case CLSID_Z_RADIO:
    case xray::make_clsid("ZS_RADIO"): m_kind = zone_kind::radioactive; break;
    default: m_kind = zone_kind::plain; break;
    }
    if (m_kind == zone_kind::hairs) // net1306
        m_min_speed_to_react = pSettings->r_float(section, "min_speed_to_react");
    if (m_kind == zone_kind::gravi) // net1335
        gravi_load(section);
    if (m_kind == zone_kind::ameba) // net1317
    {
        m_ameba_velocity_limit = pSettings->r_float(section, "max_velocity_in_zone");
        if (!m_ameba_ph)
            m_ameba_ph = xr_new<ameba_physics>(*this);
    }
}

void CCustomZone::Affect(SZoneObjectInfo* O)
{
    if (m_kind == zone_kind::ameba) // net1317
    {
        ameba_affect(O);
        return;
    }
    if (m_kind == zone_kind::gravi) // net1335
    {
        gravi_affect(O);
        return;
    }
    if (m_kind == zone_kind::mosquito)
        mosquito_affect(O);
    else if (m_kind == zone_kind::radioactive)
        radioactive_affect(O);
    else if (m_kind == zone_kind::hairs)
        hairs_affect(O);
}

// бывший CMosquitoBald::Affect
void CCustomZone::mosquito_affect(SZoneObjectInfo* O)
{
    CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>(O->object);
    if (!pGameObject)
        return;

    if (O->zone_ignore)
        return;

    Fvector P;
    XFORM().transform_tiny(P, GetCForm()->getSphere().P);

    Fvector hit_dir;
    hit_dir.set(::Random.randF(-.5f, .5f), ::Random.randF(.0f, 1.f), ::Random.randF(-.5f, .5f));
    hit_dir.normalize();

    Fvector position_in_bone_space;

    VERIFY(!pGameObject->getDestroy());

    float dist = pGameObject->Position().distance_to(P) - pGameObject->Radius();
    float power = Power(dist > 0.f ? dist : 0.f, Radius());
    float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();

    if (power > 0.01f)
    {
        position_in_bone_space.set(0.f, 0.f, 0.f);
        CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, position_in_bone_space, impulse, m_zone_data->hit_type);
        PlayHitParticles(pGameObject);
    }
}

// бывший CMosquitoBald::UpdateSecondaryHit
void CCustomZone::UpdateSecondaryHit()
{
    if (m_kind != zone_kind::mosquito)
        return;

    if (m_dwAffectFrameNum == Device.dwFrame)
        return;

    m_dwAffectFrameNum = Device.dwFrame;
    if (Device.dwPrecacheFrame)
        return;

    for (auto it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
    {
        if (!(*it).object->getDestroy())
        {
            CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>((&(*it))->object);
            if (!pGameObject)
                return;

            if ((&(*it))->zone_ignore)
                return;
            Fvector P;
            XFORM().transform_tiny(P, GetCForm()->getSphere().P);

            Fvector hit_dir;
            hit_dir.set(::Random.randF(-.5f, .5f), ::Random.randF(.0f, 1.f), ::Random.randF(-.5f, .5f));
            hit_dir.normalize();

            Fvector position_in_bone_space;

            VERIFY(!pGameObject->getDestroy());

            float dist = pGameObject->Position().distance_to(P) - pGameObject->Radius();
            float power = m_fSecondaryHitPower * RelativePower(dist > 0.f ? dist : 0.f, Radius());
            if (power < 0.0f)
                return;

            float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();
            position_in_bone_space.set(0.f, 0.f, 0.f);
            CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, position_in_bone_space, impulse, m_zone_data->hit_type);
        }
    }
}

// бывший CRadioactiveZone::Affect
void CCustomZone::radioactive_affect(SZoneObjectInfo* O)
{
    float one = 0.1f;
    float tg = Device.fTimeGlobal;

    if (!O->object || O->f_time_affected + one > Device.fTimeGlobal)
        return;

    clamp(O->f_time_affected, tg - (one * 3), tg);

    Fvector pos;
    XFORM().transform_tiny(pos, GetCForm()->getSphere().P);

    Fvector dir = {0, 0, 0};
    float power = Power(O->object->Position().distance_to(pos), nearest_shape_radius(O));

    float impulse = 0.0f;
    if (power < EPS)
    {
        O->f_time_affected = tg;
        return;
    }

    float send_power = power * one;

    while (O->f_time_affected + one < tg)
    {
        CreateHit(O->object->ID(), ID(), dir, send_power, BI_NONE, Fvector().set(0.0f, 0.0f, 0.0f), impulse,
            m_zone_data->hit_type);
#ifdef DEBUG
//		if(bDebug)
/*		Msg			(	"Zone[%s]-hit->[%s] Power=%3.3f Frame=%d Time=%3.3f",
                        cName().c_str(),
                        O->object->cName().c_str(),
                        send_power,
                        Device.dwFrame,
                        tg);*/
///		Msg( "Zone hit ___   damage = %.4f    Frame=%d ", send_power, Device.dwFrame );
#endif
        O->f_time_affected += one;
    } // while
}

// бывший CRadioactiveZone::feel_touch_contact
bool CCustomZone::radioactive_feel_touch_contact(IGameObject* O)
{
    CActor* A = smart_cast<CActor*>(O);
    if (A)
    {
        if (!((CCF_Shape*)GetCForm())->Contact(O))
            return false;
        return A->feel_touch_on_contact(this);
    }
    else
        return false;
}

// бывший CRadioactiveZone::UpdateWorkload (без вызова базового - его зовёт CCustomZone::UpdateWorkload)
void CCustomZone::radioactive_update_mp(u32 dt)
{
    if (IsEnabled() && GameID() != eGameIDSingle)
    {
        Fvector pos;
        XFORM().transform_tiny(pos, GetCForm()->getSphere().P);
        for (auto it = m_ObjectInfoMap.begin(); m_ObjectInfoMap.end() != it; ++it)
        {
            if (!(*it).object->getDestroy() && smart_cast<CActor*>((*it).object))
            {
                //=====================================
                NET_Packet l_P;
                l_P.write_start();
                l_P.read_start();

                float dist = (*it).object->Position().distance_to(pos);
                float power = Power(dist, nearest_shape_radius(&(*it))) * dt / 1000;

                SHit HS;
                HS.GenHeader(GE_HIT, (*it).object->ID());
                HS.whoID = ID();
                HS.weaponID = ID();
                HS.dir = Fvector().set(0, 0, 0);
                HS.power = power;
                HS.boneID = BI_NONE;
                HS.p_in_bone_space = Fvector().set(0, 0, 0);
                HS.impulse = 0.0f;
                HS.hit_type = m_zone_data->hit_type;

                HS.Write_Packet_Cont(l_P);

                (*it).object->OnEvent(l_P, HS.PACKET_TYPE);
                //=====================================
            };
        }
    }
}

float CCustomZone::nearest_shape_radius(SZoneObjectInfo* O)
{
    CCF_Shape* Sh = (CCF_Shape*)GetCForm();

    if (Sh->Shapes().size() == 1)
    {
        return Radius();
    }
    else
    {
        xr_vector<CCF_Shape::shape_def>& Shapes = Sh->Shapes();
        CCF_Shape::shape_def& s = Shapes[0];
        return s.data.sphere.R;
    }
}

// net1306: бывший CHairsZone::Affect
void CCustomZone::hairs_affect(SZoneObjectInfo* O)
{
    CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>(O->object);
    if (!pGameObject)
        return;

    if (O->zone_ignore)
        return;

    Fvector P;
    XFORM().transform_tiny(P, GetCForm()->getSphere().P);

    Fvector hit_dir;
    hit_dir.set(::Random.randF(-.5f, .5f), ::Random.randF(.0f, 1.f), ::Random.randF(-.5f, .5f));
    hit_dir.normalize();

    Fvector position_in_bone_space;

    P.y = pGameObject->Position().y;

    float power = Power(pGameObject->Position().distance_to(P), Radius());
    float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();

    if (power > 0.01f)
    {
        position_in_bone_space.set(0.f, 0.f, 0.f);

        CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, position_in_bone_space, impulse, m_zone_data->hit_type);

        PlayHitParticles(pGameObject);
    }
}

// net1317 (G4.31): бывший CAmebaZone::Affect
void CCustomZone::ameba_affect(SZoneObjectInfo* O)
{
    CPhysicsShellHolder* pGameObject = smart_cast<CPhysicsShellHolder*>(O->object);
    if (!pGameObject || O->zone_ignore)
        return;
    Fvector hit_dir;
    hit_dir.set(::Random.randF(-.5f, .5f), ::Random.randF(.0f, 1.f), ::Random.randF(-.5f, .5f));
    hit_dir.normalize();
    const float power = Power(ameba_distance_to_center(O->object), m_zone_data->effective_radius);
    const float impulse = m_fHitImpulseScale * power * pGameObject->GetMass();
    if (power > 0.01f)
    {
        Fvector position_in_bone_space;
        position_in_bone_space.set(0.f, 0.f, 0.f);
        CreateHit(pGameObject->ID(), ID(), hit_dir, power, 0, position_in_bone_space, impulse, m_zone_data->hit_type);
        PlayHitParticles(pGameObject);
    }
}

// бывший CAmebaZone::PhTune - живые в радиусе ограничены по скорости
void CCustomZone::ameba_ph_tune()
{
    for (SZoneObjectInfo& it : m_ObjectInfoMap)
    {
        CEntityAlive* EA = smart_cast<CEntityAlive*>(it.object);
        if (!EA)
            continue;
        CPHMovementControl* mc = EA->character_physics_support()->movement();
        if (mc && ameba_distance_to_center(EA) < effective_radius(m_zone_data->effective_radius))
            mc->SetVelocityLimit(m_ameba_velocity_limit);
    }
}

// бывший CAmebaZone::SwitchZoneState: шаг физики - только в выбросе
void CCustomZone::ameba_switch_state(EZoneState new_state)
{
    if (!m_ameba_ph)
        return;
    if (new_state == eZoneStateBlowout && m_eZoneState != eZoneStateBlowout)
        m_ameba_ph->Activate();
    if (new_state != eZoneStateBlowout && m_eZoneState == eZoneStateBlowout)
        m_ameba_ph->Deactivate();
}

// бывший CAmebaZone::distance_to_center - расстояние по горизонтали (там было x дважды вместо x и z - исправлено)
float CCustomZone::ameba_distance_to_center(CGameObject* O)
{
    Fvector P;
    XFORM().transform_tiny(P, GetCForm()->getSphere().P);
    const Fvector& OP = O->Position();
    return _sqrt((P.x - OP.x) * (P.x - OP.x) + (P.z - OP.z) * (P.z - OP.z));
}

// net1327 (G4.36): костёр - тела бывшего CZoneCampfire (OVL_TIME - разгорание/угасание)
namespace
{
constexpr u32 OVL_TIME = 3000;
}

void CCustomZone::campfire_load()
{
    const bool by_class = CLS_ID == CLSID_Z_CAMPFIRE;
    const bool was = m_campfire;
    m_campfire = pSettings->read_if_exists<bool>(cNameSect(), "campfire", by_class);
    if (pSettings->line_exist(cNameSect(), "blueprint")) // net1338: `zone.campfire` блюпринта поверх секции
    {
        const shared_str bp = pSettings->r_string(cNameSect(), "blueprint");
        if (pSettings->section_exist(bp))
            m_campfire = pSettings->read_if_exists<bool>(bp, "zone.campfire", m_campfire);
    }
    if (m_campfire && !was)
        fx::campfire_add(this); // net731: GPU-частицы огня
}

void CCustomZone::campfire_destroy()
{
    if (!m_campfire)
        return;
    fx::campfire_remove(this);
    CParticlesObject::Destroy(m_pDisabledParticles);
    CParticlesObject::Destroy(m_pEnablingParticles);
    m_disabled_sound.destroy();
}

void CCustomZone::campfire_go_enabled()
{
    if (m_pDisabledParticles)
    {
        m_pDisabledParticles->Stop(FALSE);
        CParticlesObject::Destroy(m_pDisabledParticles);
    }
    m_disabled_sound.stop();
    m_disabled_sound.destroy();
    LPCSTR str = pSettings->r_string(cNameSect(), "enabling_particles");
    m_pEnablingParticles = CParticlesObject::Create(str, FALSE);
    m_pEnablingParticles->UpdateParent(XFORM(), zero_vel);
    m_pEnablingParticles->Play(false);
}

void CCustomZone::campfire_go_disabled()
{
    R_ASSERT(NULL == m_pDisabledParticles);
    LPCSTR str = pSettings->r_string(cNameSect(), "disabled_particles");
    m_pDisabledParticles = CParticlesObject::Create(str, FALSE);
    m_pDisabledParticles->UpdateParent(XFORM(), zero_vel);
    m_pDisabledParticles->Play(false);
    str = pSettings->r_string(cNameSect(), "disabled_sound");
    m_disabled_sound.create(str, st_Effect, sg_SourceType);
    m_disabled_sound.play_at_pos(0, Position(), true);
    if (world::instance().state().rain > 0.2f) // net731 (B2): погас в дождь - шипит паром
        m_steam_until = Device.dwTimeGlobal + 10000;
}

void CCustomZone::turn_on_script()
{
    if (GEnv.Render->GenerationIsR2OrHigher())
    {
        m_turn_time = Device.dwTimeGlobal + OVL_TIME;
        m_turned_on = true;
        GoEnabledState();
    }
}

void CCustomZone::turn_off_script()
{
    if (GEnv.Render->GenerationIsR2OrHigher())
    {
        m_turn_time = Device.dwTimeGlobal + OVL_TIME;
        m_turned_on = false;
        GoDisabledState();
    }
}

void CCustomZone::campfire_shedule(u32 dt)
{
    if (!IsEnabled() && m_turn_time)
        UpdateWorkload(dt);
    if (m_pIdleParticles)
    {
        Fvector vel;
        vel.mul(GamePersistent().Environment().wind_blast_direction, GamePersistent().Environment().wind_strength_factor);
        m_pIdleParticles->UpdateParent(XFORM(), vel);
    }
}

void CCustomZone::campfire_after_play_idle()
{
    if (m_pIdleParticles && fx::gpu_fire()) // net731 (B1): в DG огонь - GPU-частицы, старые не нужны (свет - остаётся)
    {
        m_pIdleParticles->Stop(FALSE);
        CParticlesObject::Destroy(m_pIdleParticles);
    }
    if (m_pEnablingParticles)
    {
        m_pEnablingParticles->Stop(FALSE);
        CParticlesObject::Destroy(m_pEnablingParticles);
    }
}

void CCustomZone::campfire_workload()
{
    if (m_turn_time > Device.dwTimeGlobal)
    {
        float k = float(m_turn_time - Device.dwTimeGlobal) / float(OVL_TIME);
        if (m_turned_on)
        {
            k = 1.0f - k;
            PlayIdleParticles(true);
            StartIdleLight();
        }
        else
            StopIdleParticles(false);

        if (m_pIdleLight && m_pIdleLight->get_active())
        {
            VERIFY(m_pIdleLAnim);
            int frame = 0;
            u32 clr = m_pIdleLAnim->CalculateBGR(Device.fTimeGlobal, frame);
            Fcolor fclr;
            fclr.set(((float)color_get_B(clr) / 255.f) * k, ((float)color_get_G(clr) / 255.f) * k,
                ((float)color_get_R(clr) / 255.f) * k, 1.f);
            float range = m_fIdleLightRange + 0.25f * ::Random.randF(-1.f, 1.f);
            range *= k;
            m_pIdleLight->set_range(range);
            m_pIdleLight->set_color(fclr);
        }
    }
    else if (m_turn_time)
    {
        m_turn_time = 0;
        if (m_turned_on)
            PlayIdleParticles(true);
        else
            StopIdleParticles(true);
    }
}

// net731 (B1): огонь костра на GPU-частицах - два очага в круге 0,25 м, языки, дым дерева, искры; разгорается и гаснет
// за OVL_TIME; погасший в дождь - пар 10 с
void CCustomZone::gpu_emit()
{
    if (getDestroy())
        return;
    const Fvector& P = Position();
    if (P.distance_to_sqr(Device.vCameraPosition) > 120.f * 120.f)
        return;
    float k = 0.f;
    if (m_turned_on)
        k = m_turn_time > Device.dwTimeGlobal ? 1.f - float(m_turn_time - Device.dwTimeGlobal) / float(OVL_TIME) : 1.f;
    else if (m_turn_time > Device.dwTimeGlobal)
        k = float(m_turn_time - Device.dwTimeGlobal) / float(OVL_TIME);
    Fvector up;
    up.set(0.f, 1.f, 0.f);
    if (k > 0.f)
        for (int i = 0; i < 2; ++i)
        {
            const float a = ::Random.randF(0.f, PI_MUL_2), r = ::Random.randF(0.f, 0.25f);
            Fvector p = P;
            p.x += _cos(a) * r;
            p.z += _sin(a) * r;
            p.y += 0.1f;
            fx::gpu_stream("flame", p, up, 20.f * k);
            fx::gpu_stream("flame_small", p, up, 12.f * k);
            fx::gpu_stream("ember", p, up, 2.5f * k);
            p.y += 0.7f;
            fx::gpu_stream("smoke_wood", p, up, 3.f * k);
        }
    if (m_steam_until > Device.dwTimeGlobal)
    {
        Fvector p = P;
        p.y += 0.2f;
        fx::gpu_stream("steam", p, up, 12.f * float(m_steam_until - Device.dwTimeGlobal) / 10000.f);
    }
}

// net1336 (G4.40): зона с моделью - тела бывшего CVisualZone
struct zone_visual_anims
{
    MotionID idle;
    MotionID attack;
    u32 attack_start{};
    u32 attack_end{};
};

void CCustomZone::visual_spawn(CSE_Abstract* e)
{
    CSE_ALifeZoneVisual* Z = smart_cast<CSE_ALifeZoneVisual*>(e);
    if (!Z)
        return;
    if (!m_visual_anims)
        m_visual_anims = xr_new<zone_visual_anims>();
    zone_visual_anims& A = *m_visual_anims;
    A.attack_start = pSettings->r_u32(cNameSect(), "attack_animation_start");
    A.attack_end = pSettings->r_u32(cNameSect(), "attack_animation_end");
    VERIFY2(A.attack_start < A.attack_end, "attack_animation_start must be less then attack_animation_end");
    IKinematicsAnimated* SA = smart_cast<IKinematicsAnimated*>(Visual());
    R_ASSERT2(SA, make_string("object[%s]: visual zone without animated model[%s]", cName().c_str(), cNameVisual().c_str()));
    A.attack = SA->ID_Cycle_Safe(Z->attack_animation);
    R_ASSERT2(A.attack.valid(), make_string("object[%s]: cannot find attack animation[%s] in model[%s]", cName().c_str(),
                                    Z->attack_animation.c_str(), cNameVisual().c_str()));
    A.idle = SA->ID_Cycle_Safe(Z->startup_animation);
    R_ASSERT2(A.idle.valid(), make_string("object[%s]: cannot find startup animation[%s] in model[%s]", cName().c_str(),
                                  Z->startup_animation.c_str(), cNameVisual().c_str()));
    SA->PlayCycle(A.idle);
    setVisible(TRUE);
}

void CCustomZone::visual_destroy() { xr_delete(m_visual_anims); }

void CCustomZone::visual_switch_state(EZoneState new_state)
{
    if (m_eZoneState == eZoneStateBlowout && new_state != eZoneStateBlowout)
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_visual_anims->idle);
}

void CCustomZone::visual_update_blowout()
{
    const zone_visual_anims& A = *m_visual_anims;
    if (A.attack_start >= (u32)m_iPreviousStateTime && A.attack_start < (u32)m_iStateTime)
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(A.attack);
    if (A.attack_end >= (u32)m_iPreviousStateTime && A.attack_end < (u32)m_iStateTime)
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(A.idle);
}
