////////////////////////////////////////////////////////////////////////////
//	Module 		: squad_hierarchy_holder.cpp
//	Created 	: 12.11.2001
//  Modified 	: 03.09.2004
//	Author		: Dmitriy Iassenev, Oles Shishkovtsov, Aleksandr Maksimchuk
//	Description : Squad hierarchy holder
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "squad_hierarchy_holder.h"
#include "group_hierarchy_holder.h"
#include "Core/xrCore/common/object_broker.h"
#include "seniority_hierarchy_space.h"
#include "ai/memory/memory_space.h"

CSquadHierarchyHolder::~CSquadHierarchyHolder() { delete_data(m_groups); }
CGroupHierarchyHolder& CSquadHierarchyHolder::group(u32 group_id) const
{
    // net123: см. seniority_hierarchy_holder.cpp - номер приходит по сети.
    VERIFY3(group_id < max_group_count, "Group id is invalid : ", SeniorityHierarchy::to_string(group_id).c_str());
    if (group_id >= max_group_count)
    {
        static u32 s_report = 0;
        if (Device.dwTimeGlobal - s_report > 1000)
        {
            s_report = Device.dwTimeGlobal;
            Msg("! seniority: group id %u is out of range (max %u), quarantined", group_id, u32(max_group_count));
        }
        group_id = max_group_count - 1;
    }
    if (!m_groups[group_id])
        m_groups[group_id] = xr_new<CGroupHierarchyHolder>(const_cast<CSquadHierarchyHolder*>(this));
    return (*m_groups[group_id]);
}

#ifdef SQUAD_HIERARCHY_HOLDER_USE_LEADER
void CSquadHierarchyHolder::update_leader()
{
    m_leader = 0;
    for (const auto& group : m_groups)
    {
        if (group && group->leader())
        {
            leader(group->leader());
            break;
        }
    }
}
#endif // SQUAD_HIERARCHY_HOLDER_USE_LEADER
