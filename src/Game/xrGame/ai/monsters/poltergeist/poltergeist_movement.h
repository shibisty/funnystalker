#pragma once

#include "ai/monsters/control_path_builder.h"

class CGenericMonster;
class CCustomMonster;

class CPoltergeisMovementManager : public CControlPathBuilder
{
    typedef CControlPathBuilder inherited;

    CGenericMonster* m_monster;

public:
    CPoltergeisMovementManager(CGenericMonster* monster) : inherited((CCustomMonster*)monster), m_monster(monster) {}
    virtual ~CPoltergeisMovementManager() {}
    virtual void move_along_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta);

    Fvector CalculateRealPosition();
};
