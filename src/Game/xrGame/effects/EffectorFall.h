#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Engine/xrEngine/Effector.h"

// приседание после падения
class XRGAMEPLAY_API CEffectorFall : public CEffectorCam
{
    float fPower;
    float fPhase;

public:
    CEffectorFall(float power, float life_time = 1);
    virtual bool ProcessCam(SCamEffectorInfo& info);
};

class XRGAMEPLAY_API CEffectorDOF : public CEffectorCam
{
    float m_fPhase;

public:
    CEffectorDOF(const Fvector4& dof);
    virtual bool ProcessCam(SCamEffectorInfo& info);
};
