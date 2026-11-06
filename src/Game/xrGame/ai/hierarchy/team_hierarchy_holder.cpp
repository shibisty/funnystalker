////////////////////////////////////////////////////////////////////////////
//	Module 		: team_hierarchy_holder.cpp
//	Created 	: 12.11.2001
//  Modified 	: 03.09.2004
//	Author		: Dmitriy Iassenev, Oles Shishkovtsov, Aleksandr Maksimchuk
//	Description : Team hierarchy holder
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "team_hierarchy_holder.h"
#include "squad_hierarchy_holder.h"
#include "Core/xrCore/common/object_broker.h"
#include "seniority_hierarchy_space.h"

CTeamHierarchyHolder::~CTeamHierarchyHolder() { delete_data(m_squads); }
CSquadHierarchyHolder& CTeamHierarchyHolder::squad(u32 squad_id) const
{
    // net123: см. seniority_hierarchy_holder.cpp - номер приходит по сети.
    VERIFY3(squad_id < max_squad_count, "Squad id is invalid : ", SeniorityHierarchy::to_string(squad_id).c_str());
    if (squad_id >= max_squad_count)
    {
        static u32 s_report = 0;
        if (Device.dwTimeGlobal - s_report > 1000)
        {
            s_report = Device.dwTimeGlobal;
            Msg("! seniority: squad id %u is out of range (max %u), quarantined", squad_id, u32(max_squad_count));
        }
        squad_id = max_squad_count - 1;
    }
    if (!m_squads[squad_id])
        m_squads[squad_id] = xr_new<CSquadHierarchyHolder>(const_cast<CTeamHierarchyHolder*>(this));
    return (*m_squads[squad_id]);
}
