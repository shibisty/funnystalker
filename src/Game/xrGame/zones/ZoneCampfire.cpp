#include "StdAfx.h"
#include "ZoneCampfire.h"
#include "effects/ParticlesObject.h"
#include "level/GamePersistent.h"
#include "Engine/xrEngine/LightAnimLibrary.h"
#include "effects/event_particles.h" // net731
#include "Engine/xrEngine/world/World.h" // net731: дождь
/*
CZoneCampfire* g_zone = NULL;
void turn_zone()
{
    if(!g_zone) return;
    if(g_zone->is_on())
        g_zone->turn_off_script();
    else
        g_zone->turn_on_script();
}
*/
CZoneCampfire::CZoneCampfire()
{
    //.	g_zone = this;
    fx::campfire_add(this); // net731
}

CZoneCampfire::~CZoneCampfire()
{
    fx::campfire_remove(this); // net731
    CParticlesObject::Destroy(m_pDisabledParticles);
    CParticlesObject::Destroy(m_pEnablingParticles);
    m_disabled_sound.destroy();
}

void CZoneCampfire::Load(LPCSTR section) { inherited::Load(section); }
void CZoneCampfire::GoEnabledState()
{
    inherited::GoEnabledState();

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

void CZoneCampfire::GoDisabledState()
{
    inherited::GoDisabledState();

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

#define OVL_TIME 3000
void CZoneCampfire::turn_on_script()
{
    if (GEnv.Render->GenerationIsR2OrHigher())
    {
        m_turn_time = Device.dwTimeGlobal + OVL_TIME;
        m_turned_on = true;
        GoEnabledState();
    }
}

void CZoneCampfire::turn_off_script()
{
    if (GEnv.Render->GenerationIsR2OrHigher())
    {
        m_turn_time = Device.dwTimeGlobal + OVL_TIME;
        m_turned_on = false;
        GoDisabledState();
    }
}

bool CZoneCampfire::is_on() { return m_turned_on; }
void CZoneCampfire::shedule_Update(u32 dt)
{
    if (!IsEnabled() && m_turn_time)
    {
        UpdateWorkload(dt);
    }

    if (m_pIdleParticles)
    {
        Fvector vel;
        vel.mul(
            GamePersistent().Environment().wind_blast_direction, GamePersistent().Environment().wind_strength_factor);
        m_pIdleParticles->UpdateParent(XFORM(), vel);
    }
    inherited::shedule_Update(dt);
}

void CZoneCampfire::PlayIdleParticles(bool bIdleLight)
{
    if (m_turn_time == 0 || m_turn_time - Device.dwTimeGlobal < (OVL_TIME - 2000))
    {
        inherited::PlayIdleParticles(bIdleLight);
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
}

void CZoneCampfire::StopIdleParticles(bool bIdleLight)
{
    if (m_turn_time == 0 || m_turn_time - Device.dwTimeGlobal < (OVL_TIME - 500))
        inherited::StopIdleParticles(bIdleLight);
}

bool CZoneCampfire::AlwaysTheCrow()
{
    if (m_turn_time)
        return TRUE;
    else
        return inherited::AlwaysTheCrow();
}

void CZoneCampfire::UpdateWorkload(u32 dt)
{
    inherited::UpdateWorkload(dt);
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
        {
            StopIdleParticles(false);
        }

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
        {
            PlayIdleParticles(true);
        }
        else
        {
            StopIdleParticles(true);
        }
    }
}

// net731 (B1): огонь костра на GPU-частицах - два очага в круге 0,25 м, языки, дым дерева, искры; разгорается и гаснет
// за OVL_TIME; погасший в дождь - пар 10 с. Ветер, марево - в рендере
void CZoneCampfire::gpu_emit()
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
