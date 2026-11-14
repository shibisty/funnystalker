#pragma once
////////////////////////////////////////////////////////////////////////
// Effector controlling class
////////////////////////////////////////////////////////////////////////
#include "effects/pp_effector_custom.h"

class CPPEffectorPsyDogAura : public CPPEffectorCustom
{
    typedef CPPEffectorCustom inherited;

    enum
    {
        eStateFadeIn,
        eStateFadeOut,
        eStatePermanent
    } m_effector_state;

    u32 m_time_state_started;
    u32 m_time_to_fade;

public:
    CPPEffectorPsyDogAura(const SPPInfo& ppi, u32 time_to_fade);
    virtual bool update();
    void switch_off();
};

class CGenericMonster;
class CActor;

class CPsyDogAura : public CPPEffectorCustomController<CPPEffectorPsyDogAura>
{
    CGenericMonster* m_object;
    CActor* m_actor;

    u32 m_time_actor_saw_phantom;
    u32 m_time_phantom_saw_actor;

public:
    CPsyDogAura(CGenericMonster* dog) : m_object(dog) {}
    void reinit();
    void on_death();
    void update_schedule();
};
