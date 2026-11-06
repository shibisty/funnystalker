////////////////////////////////////////////////////////////////////////////
//	Module 		: seniority_hierarchy_holder.cpp
//	Created 	: 12.11.2001
//  Modified 	: 03.09.2004
//	Author		: Dmitriy Iassenev, Oles Shishkovtsov, Aleksandr Maksimchuk
//	Description : Seniority hierarchy holder
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "seniority_hierarchy_holder.h"
#include "team_hierarchy_holder.h"
#include "Core/xrCore/common/object_broker.h"

CSeniorityHierarchyHolder::~CSeniorityHierarchyHolder() { delete_data(m_teams); }
CTeamHierarchyHolder& CSeniorityHierarchyHolder::team(u32 team_id)
{
    // net123: идентификаторы команды/отряда/группы приходят ПО СЕТИ - в
    // CAI_Stalker::net_Import они читаются как P.r_u8() и присваиваются напрямую,
    // без всякой проверки. VERIFY3 ниже в релизе пуст, поэтому значение вне
    // диапазона индексировало массив фиксированного размера за его концом.
    // Это вход во всё семейство отрядных вылетов, и он не проверялся вовсе.
    //
    // Вернуть ссылку обязаны, поэтому непригодный номер отправляем в последний
    // слот - карантин, где он никому не мешает, - и говорим об этом вслух.
    VERIFY3(team_id < max_team_count, "Team id is invalid : ", SeniorityHierarchy::to_string(team_id).c_str());
    if (team_id >= max_team_count)
    {
        static u32 s_report = 0;
        if (Device.dwTimeGlobal - s_report > 1000)
        {
            s_report = Device.dwTimeGlobal;
            Msg("! seniority: team id %u is out of range (max %u), quarantined", team_id, u32(max_team_count));
        }
        team_id = max_team_count - 1;
    }
    if (!m_teams[team_id])
        m_teams[team_id] = xr_new<CTeamHierarchyHolder>(this);
    return (*m_teams[team_id]);
}
