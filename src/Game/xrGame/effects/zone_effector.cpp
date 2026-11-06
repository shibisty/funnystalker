#include "StdAfx.h"
#include "inventory/InventoryOwner.h" // net1185
#include "objects/base/player.h" // net1185
#include "zone_effector.h"
#include "level/Level.h"
#include "Engine/xrEngine/xr_object.h"
#include "Engine/xrEngine/CameraManager.h"
#include "ActorEffector.h"
#include "PostprocessAnimator.h"
#include "inventory/InventoryOwner.h" // net1224: защита костюма - у владельца

CZoneEffector::CZoneEffector()
{
    m_pp_effector = NULL;
    m_pActor = NULL;
    m_factor = 0.1f;
}

CZoneEffector::~CZoneEffector() { Stop(); }
void CZoneEffector::Load(LPCSTR section)
{
    if (pSettings->line_exist(section, "pp_eff_name"))
        m_pp_fname = pSettings->r_string(section, "pp_eff_name");
    else if (pSettings->line_exist(section, "ppe_file"))
        m_pp_fname = pSettings->r_string(section, "ppe_file");
    else
        VERIFY2(pSettings->line_exist(section, "pp_eff_name"), section);

    r_min_perc = pSettings->r_float(section, "radius_min");
    r_max_perc = pSettings->r_float(section, "radius_max");
    VERIFY(r_min_perc <= r_max_perc);
}

#pragma warning(push)
#pragma warning(disable : 4826) // XXX: Do something with that cheap ID generation, remove warning
void CZoneEffector::Activate()
{
    m_pActor = IsPlayer(Level().CurrentEntity()) ? Player() : nullptr;
    if (!m_pActor || !PlayerIf())
        return;
    m_pp_effector = xr_new<CPostprocessAnimatorLerp>();
    m_pp_effector->SetType(EEffectorPPType(u32(u64(this) & u32(-1))));
    m_pp_effector->SetCyclic(true);
    m_pp_effector->SetFactorFunc(GET_KOEFF_FUNC(this, &CZoneEffector::GetFactor));
    m_pp_effector->Load(m_pp_fname.c_str());
    PlayerIf()->player_cameras().AddPPEffector(m_pp_effector);
}

void CZoneEffector::Stop()
{
    if (!m_pp_effector)
        return;

    PlayerIf()->player_cameras().RemovePPEffector(EEffectorPPType(u32(u64(this) & u32(-1))));
    m_pp_effector = NULL;
    m_pActor = NULL;
};
#pragma warning(pop)

void CZoneEffector::Update(float dist, float r, ALife::EHitType hit_type)
{
    float min_r = r * r_min_perc;
    float max_r = r * r_max_perc;

    bool camera_on_actor = IsPlayer(Level().CurrentEntity());

    if (m_pp_effector)
    {
        if ((dist > max_r) || !camera_on_actor || (m_pActor && !m_pActor->g_Alive()))
            Stop();
    }
    else
    {
        if ((dist < max_r) && camera_on_actor)
            Activate();
    }

    float protection = 0.f;
    if (m_pActor)
    {
        protection = smart_cast<CInventoryOwner*>(m_pActor)->outfit_hit_protection(hit_type); // net1224
    }
    if (m_pp_effector)
    {
        m_factor = ((max_r - dist) / (max_r - min_r)) - protection;
        clamp(m_factor, 0.01f, 1.0f);
    }
}

float CZoneEffector::GetFactor() { return m_factor; }
