#pragma once

#include "Engine/xrEngine/api/engine/alife_space.h"
class CEntityAlive;
class CPostprocessAnimatorLerp;

class CZoneEffector
{
    float r_min_perc;
    float r_max_perc;
    float m_factor;
    CPostprocessAnimatorLerp* m_pp_effector;
    shared_str m_pp_fname;

public:
    CZoneEffector();
    ~CZoneEffector();

    CEntityAlive* m_pActor; // net1185: игрок как живая сущность, камеры - через PlayerIf()

    void Load(LPCSTR section);
    void Update(float dist, float radius, ALife::EHitType hit_type);
    void Stop();
    float GetFactor();

private:
    void Activate();
};
