////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_explosive.cpp
//	Created 	: 08.06.2005
//  Modified 	: 08.06.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger explosive class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "danger_explosive.h"
#include "objects/base/GameObject.h"

bool CDangerExplosive::operator==(const u16& object_id) const
{
    if (!m_grenade)
        return (false);

    const CGameObject* game_object = dynamic_cast<const CGameObject*>(m_grenade); // net1210
    VERIFY(game_object);
    return (game_object->ID() == object_id);
}
