#include "StdAfx.h"
// net1335 (G4.39): вид зоны gravi (CCustomZone::m_kind) - бывший CMincer («трамплин», «воронка», «мясорубка»; классы
// конфига Z_MINCER, Z_GALANT, ZS_MINCE, ZS_GALAN). Тянет объекты к центру, в момент выброса бьёт; неживое поднимает
// вихрь (CTeleWhirlwind) и рвёт; в покое неживое покачивается. Тела - из Mincer.cpp (net1334) без изменений поведения,
// состояние - gravi_state
#include "CustomZone.h"
#include "alife_space.h"
#include "physics/Hit.h"
#include "xrMessages.h"
#include "level/Level.h"
#include "actor/Actor.h"
#include "objects/base/entity_alive.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "objects/physics/PHDestroyable.h"
#include "objects/physics/PHDestroyableNotificate.h"
#include "ai/monsters/telekinesis.h"
#include "ai/monsters/common/TeleWhirlwind.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "physics/character/PHMovementControl.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "Engine/xrEngine/xr_collide_form.h"

struct gravi_state
{
    CTeleWhirlwind tele;
    shared_str torn_particles;
    ref_sound tearing_sound;
    float actor_blowout_radius_percent{0.5f};
    float throw_in_impulse{}; // сила импульса втягивания в зону (для веса 100 кг)
    float throw_in_impulse_alive{}; // для живых существ
    float throw_in_atten{}; // коэфф. затягивания
    float blowout_radius_percent{}; // радиус действия выброса (в процентах от всего)
    float tele_height{};
    u32 time_to_tele{};
    u32 tele_pause{};
    u32 tele_time{};
    shared_str tele_particles_big;
    shared_str tele_particles_small;
};

void CCustomZone::gravi_load(LPCSTR section)
{
    if (!m_gravi)
        m_gravi = xr_new<gravi_state>();
    gravi_state& G = *m_gravi;
    G.throw_in_impulse = pSettings->r_float(section, "throw_in_impulse");
    G.throw_in_impulse_alive = pSettings->r_float(section, "throw_in_impulse_alive");
    G.throw_in_atten = pSettings->r_float(section, "throw_in_atten");
    G.blowout_radius_percent = pSettings->r_float(section, "blowout_radius_percent");
    G.tele_height = pSettings->r_float(section, "tele_height");
    G.time_to_tele = pSettings->r_u32(section, "time_to_tele");
    G.tele_pause = pSettings->r_u32(section, "tele_pause");
    G.tele_particles_big =
        pSettings->line_exist(section, "tele_particles_big") ? pSettings->r_string(section, "tele_particles_big") : nullptr;
    G.tele_particles_small = pSettings->line_exist(section, "tele_particles_small") ?
        pSettings->r_string(section, "tele_particles_small") :
        nullptr;
    G.tele.set_destroing_particles(shared_str(pSettings->r_string(section, "tearing_particles")));
    G.tele.set_throw_power(pSettings->r_float(section, "throw_out_impulse"));
    G.torn_particles = pSettings->r_string(section, "torn_particles");
    G.tearing_sound.create(pSettings->r_string(section, "body_tearing_sound"), st_Effect, sg_SourceType);
    G.actor_blowout_radius_percent = pSettings->r_float(section, "actor_blowout_radius_percent");
    // net1338 (G4.41): блюпринт `zone.<ключ>` поверх секции - тяга, радиусы удара, высота вихря
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp))
        {
            const auto over = [&](pcstr key, float& v) { v = pSettings->read_if_exists<float>(bp, key, v); };
            over("zone.throw_in_impulse", G.throw_in_impulse);
            over("zone.throw_in_impulse_alive", G.throw_in_impulse_alive);
            over("zone.blowout_radius_percent", G.blowout_radius_percent);
            over("zone.actor_blowout_radius_percent", G.actor_blowout_radius_percent);
            over("zone.tele_height", G.tele_height);
            if (pSettings->line_exist(bp, "zone.throw_out_impulse"))
                G.tele.set_throw_power(pSettings->r_float(bp, "zone.throw_out_impulse"));
        }
    }
}

void CCustomZone::gravi_fields(xr_vector<gameplay::component_field>& out) const
{
    if (!m_gravi)
        return;
    const auto add = [&](pcstr name, float v)
    {
        string32 s;
        xr_sprintf(s, "%.3f", v);
        out.push_back({shared_str(name), shared_str(s), false});
    };
    add("throw_in_impulse", m_gravi->throw_in_impulse);
    add("throw_in_impulse_alive", m_gravi->throw_in_impulse_alive);
    add("blowout_radius_percent", m_gravi->blowout_radius_percent);
    add("actor_blowout_radius_percent", m_gravi->actor_blowout_radius_percent);
    add("tele_height", m_gravi->tele_height);
}

void CCustomZone::gravi_destroy() { xr_delete(m_gravi); }

void CCustomZone::Center(Fvector& C) const
{
    if (m_gravi)
        C.set(Position());
    else
        inherited::Center(C);
}

void CCustomZone::gravi_spawn()
{
    Fvector C;
    Center(C);
    C.y += m_gravi->tele_height;
    m_gravi->tele.SetCenter(C);
    m_gravi->tele.SetOwnerObject(this);
}

void CCustomZone::gravi_net_destroy(bool before)
{
    if (before)
        m_gravi->tele.deactivate();
    else
        m_gravi->tele.clear_impacts();
}

void CCustomZone::gravi_relcase(IGameObject* O) { m_gravi->tele.remove_links(O); }
void CCustomZone::gravi_shedule() { m_gravi->tele.schedule_update(); }

void CCustomZone::gravi_state_switch(EZoneState new_state)
{
    gravi_state& G = *m_gravi;
    if (m_eZoneState != eZoneStateBlowout && new_state == eZoneStateBlowout)
    {
        for (SZoneObjectInfo& io : m_ObjectInfoMap)
        {
            CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder*>(io.object);
            if (GO)
                G.tele.activate(GO, G.throw_in_impulse, G.tele_height, 100000);
        }
    }
    if (m_eZoneState == eZoneStateBlowout && new_state != eZoneStateBlowout)
        G.tele.clear_deactivate();
}

void CCustomZone::gravi_touch_new(IGameObject* O)
{
    gravi_state& G = *m_gravi;
    if (m_eZoneState == eZoneStateBlowout && (m_dwBlowoutExplosionTime > (u32)m_iStateTime))
    {
        CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder*>(O);
        G.tele.activate(GO, G.throw_in_impulse, G.tele_height, 100000);
    }
}

void CCustomZone::gravi_blowout()
{
    UpdateBlowout();
    AffectObjects();
    if (m_dwBlowoutExplosionTime < (u32)m_iPreviousStateTime || m_dwBlowoutExplosionTime >= (u32)m_iStateTime)
        return;
    m_gravi->tele.deactivate();
}

void CCustomZone::gravi_idle()
{
    gravi_state& G = *m_gravi;
    G.tele_time += Device.dwTimeDelta;
    if (G.tele_time > G.time_to_tele)
    {
        for (SZoneObjectInfo& io : m_ObjectInfoMap)
        {
            CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder*>(io.object);
            if (GO && GO->PPhysicsShell() && G.tele.is_active_object(GO))
            {
                G.tele.deactivate(GO);
                gravi_tele_particles(GO, false);
            }
        }
    }
    if (G.tele_time > G.time_to_tele + G.tele_pause)
    {
        G.tele_time = 0;
        for (SZoneObjectInfo& io : m_ObjectInfoMap)
        {
            CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder*>(io.object);
            if (GO && GO->PPhysicsShell() && !G.tele.is_active_object(GO))
            {
                G.tele.activate(GO, 0.1f, G.tele_height, G.time_to_tele);
                gravi_tele_particles(GO, true);
            }
        }
    }
}

// затягивание к центру вихря, в момент выброса - удар
void CCustomZone::gravi_affect(SZoneObjectInfo* O)
{
    CPhysicsShellHolder* GO = smart_cast<CPhysicsShellHolder*>(O->object);
    if (!GO)
        return;

    Fvector zone_center;
    zone_center.set(m_gravi->tele.Center());
    zone_center.y = Position().y;
    Fvector go_center;
    GO->Center(go_center);
    Fvector throw_in_dir;
    throw_in_dir.sub(zone_center, go_center);

    float dist = throw_in_dir.magnitude();
    float dist_to_radius = dist / Radius();

    if (!fis_zero(dist))
        throw_in_dir.mul(1.f / dist);
    else
        throw_in_dir.set(0.f, 1.f, 0.f);

    bool CanApplyPhisImpulse = GO->Local() == TRUE;

    if (dist_to_radius > gravi_blowout_radius(GO) && CanApplyPhisImpulse)
    {
        gravi_pull(GO, throw_in_dir, dist);
    }
    else
    {
        //если время выброса еще не пришло
        if (m_dwBlowoutExplosionTime < (u32)m_iPreviousStateTime || m_dwBlowoutExplosionTime >= (u32)m_iStateTime)
        {
            gravi_pull(GO, throw_in_dir, gravi_blowout_radius(GO) * Radius());
            return;
        }
        O->affected = true; // net1337 (bp_expect): удар был - хит ожидается
        gravi_throw(GO, throw_in_dir, dist);
    }
}

// живых тянет (и не-актёра бьёт); неживое не тянет - его несёт вихрь
void CCustomZone::gravi_pull(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(GO);
    if (!EA || !EA->g_Alive())
        return;
    float power = Power(dist, Radius());
    if (!smart_cast<CActor*>(EA))
    {
        Fvector pos_in_bone_space;
        pos_in_bone_space.set(0, 0, 0);
        CreateHit(EA->ID(), ID(), throw_in_dir, power, 0, pos_in_bone_space, 0.0f, m_zone_data->hit_type);
    }
    float rel_power = RelativePower(dist, Radius());
    float throw_power = m_gravi->throw_in_impulse_alive * rel_power * rel_power * rel_power * rel_power * rel_power;

    Fvector vel;
    vel.set(throw_in_dir);
    vel.mul(throw_power);
    EA->character_physics_support()->movement()->AddPull(vel); // net1337: у актёра на Jolt AddControlVel не действовал
}

void CCustomZone::gravi_throw(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist)
{
    float power = Power(dist, Radius());
    float impulse = m_fHitImpulseScale * power * GO->GetMass();
    if (power > 0.01f)
    {
        Fvector position_in_bone_space;
        position_in_bone_space.set(0.f, 0.f, 0.f);
        CreateHit(GO->ID(), ID(), throw_in_dir, power, 0, position_in_bone_space, impulse, m_zone_data->hit_type);
        PlayHitParticles(GO);
    }
}

float CCustomZone::gravi_blowout_radius(CPhysicsShellHolder* GO)
{
    return !smart_cast<CActor*>(GO) ? m_gravi->blowout_radius_percent : m_gravi->actor_blowout_radius_percent;
}

// вихрь разорвал тело (CPHDestroyableNotificate зовёт по ID зоны)
void CCustomZone::NotificateDestroy(CPHDestroyableNotificate* dn)
{
    if (!m_gravi)
        return;
    gravi_state& G = *m_gravi;
    Fvector dir;
    float power = 0.0f; // can change
    float impulse;

    CPhysicsShellHolder* obj = dn->PPhysicsShellHolder();
    G.tele.draw_out_impact(dir, impulse);
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(obj);
    if (PP && G.torn_particles.c_str())
        PP->StartParticles(G.torn_particles, Fvector().set(0, 1, 0), ID());
    G.tearing_sound.play_at_pos(0, G.tele.Center());

    Fvector position_in_bone_space, throw_in_dir;
    position_in_bone_space.set(0.0f, 0.0f, 0.0f);
    throw_in_dir.set(1.0f, 0.0f, 1.0f);
    CreateHit(obj->ID(), ID(), throw_in_dir, power, 0, position_in_bone_space, impulse, ALife::eHitTypeExplosion);
}

// разные партиклы телекинеза для объектов разного размера
void CCustomZone::gravi_tele_particles(CGameObject* pObject, bool play)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pObject);
    if (!PP)
        return;
    const shared_str& s =
        pObject->Radius() < SMALL_OBJECT_RADIUS ? m_gravi->tele_particles_small : m_gravi->tele_particles_big;
    if (!s.size())
        return;
    if (play)
        PP->StartParticles(s, Fvector().set(0, 1, 0), ID());
    else
        PP->StopParticles(s, BI_NONE, true);
}

// net727 (A2): воронка для GPU-частиц (пыль, дым, обломки тянет и крутит); в выбросе - сильнее
void CCustomZone::gravi_update_cl()
{
    if (!GEnv.Render || GEnv.isDedicatedServer || !IsEnabled())
        return;
    const Fsphere& s = GetCForm()->getSphere();
    Fvector P;
    XFORM().transform_tiny(P, s.P);
    if (P.distance_to_sqr(Device.vCameraPosition) > 80.f * 80.f)
        return;
    const bool blow = m_eZoneState == eZoneStateBlowout || m_eZoneState == eZoneStateAccumulate;
    GEnv.Render->force_field(P, s.R * 1.5f, Fvector().set(0.f, 0.f, 0.f), blow ? 25.f : 4.f, 2, 0.f);
}
