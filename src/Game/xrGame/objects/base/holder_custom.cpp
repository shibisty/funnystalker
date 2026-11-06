#include "StdAfx.h"
#include "objects/base/entity_alive.h" // net1185
#include "objects/base/player.h" // net1185
#include "holder_custom.h"

bool CHolderCustom::attach_Actor(CGameObject* actor)
{
    m_owner = actor;
    m_ownerActor = IsPlayer(actor) ? smart_cast<CEntityAlive*>(actor) : nullptr;

    return true;
}

void CHolderCustom::detach_Actor()
{
    m_owner = NULL;
    m_ownerActor = NULL;
}
