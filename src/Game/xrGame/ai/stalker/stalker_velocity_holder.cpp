////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_velocity_holder.cpp
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Stalker velocity holder inline functions
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "stalker_velocity_holder.h"
#include "Core/xrCore/common/object_broker.h"
#include "stalker_velocity_collection.h"

XRGAMEPLAY_DATA CStalkerVelocityHolder* g_stalker_velocity_holder = 0;

CStalkerVelocityHolder::~CStalkerVelocityHolder() { delete_data(m_collections); }
const CStalkerVelocityHolder::COLLECTION& CStalkerVelocityHolder::collection(const shared_str& section)
{
    COLLECTIONS::const_iterator I = m_collections.find(section);
    if (I != m_collections.end())
        return (*(*I).second);

    COLLECTION* collection = xr_new<COLLECTION>(section);
    m_collections.emplace(section, collection);
    return (*collection);
}
