#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Engine/xrEngine/api/engine/alife_space.h"
class CEntityAlive;
class CPostprocessAnimatorLerp;

class XRGAMEPLAY_API CZoneEffector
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
