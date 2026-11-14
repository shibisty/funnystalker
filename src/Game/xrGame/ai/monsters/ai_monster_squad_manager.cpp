#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "ai_monster_squad_manager.h"
#include "ai_monster_squad.h"
#include "objects/base/Entity.h"

//////////////////////////////////////////////////////////////////////////
// SQUAD MANAGER Implementation
//////////////////////////////////////////////////////////////////////////
XRGAMEPLAY_DATA CMonsterSquadManager* g_monster_squad = 0;

CMonsterSquadManager::CMonsterSquadManager() {}
CMonsterSquadManager::~CMonsterSquadManager()
{
    for (u32 team_id = 0; team_id < team.size(); team_id++)
    {
        for (u32 squad_id = 0; squad_id < team[team_id].size(); squad_id++)
        {
            for (u32 group_id = 0; group_id < team[team_id][squad_id].size(); group_id++)
            {
                xr_delete(team[team_id][squad_id][group_id]);
            }
        }
    }
}

void CMonsterSquadManager::register_member(u8 team_id, u8 squad_id, u8 group_id, CEntity* e)
{
    CMonsterSquad* pSquad;

    // нет team - создать team, squad и group
    if (team_id >= team.size())
    {
        team.resize(team_id + 1);
        team[team_id].resize(squad_id + 1);
        team[team_id][squad_id].resize(group_id + 1);

        for (u32 i = 0; i < group_id; i++)
            team[team_id][squad_id][i] = 0;

        pSquad = xr_new<CMonsterSquad>();
        team[team_id][squad_id][group_id] = pSquad;

        // есть team, нет squad - создать squad
    }
    else if (squad_id >= team[team_id].size())
    {
        team[team_id].resize(squad_id + 1);
        team[team_id][squad_id].resize(group_id + 1);

        for (u32 i = 0; i < group_id; i++)
            team[team_id][squad_id][i] = 0;

        pSquad = xr_new<CMonsterSquad>();
        team[team_id][squad_id][group_id] = pSquad;

        // есть team, squad, нет group
    }
    else if (group_id >= team[team_id][squad_id].size())
    {
        u32 prev_size = team[team_id][squad_id].size();
        team[team_id][squad_id].resize(group_id + 1);

        for (u32 i = prev_size; i < group_id; i++)
            team[team_id][squad_id][i] = 0;

        pSquad = xr_new<CMonsterSquad>();
        team[team_id][squad_id][group_id] = pSquad;
    }
    else
    {
        if (team[team_id][squad_id][group_id] == 0)
        {
            pSquad = xr_new<CMonsterSquad>();
            team[team_id][squad_id][group_id] = pSquad;
        }
        else
        {
            // TODO: Verify IT!
            pSquad = team[team_id][squad_id][group_id];
        }
    }

    pSquad->RegisterMember(e);
}

// net120: снятие из отряда монстров - третий реестр с той же болезнью, что
// закрыта в net118.
//
// Отряд искали по ТЕКУЩИМ team/squad/group, а регистрировали объект с той
// тройкой, что была у него при регистрации. У куклы тройка приезжает с хоста и
// меняется напрямую - и снятие уходило не в тот отряд. Дальше срабатывал
// get_squad: VERIFY в релизе пуст, поэтому индексы вне диапазона читали память
// за концом векторов, а пустой слот давал нулевой указатель. Стек вылета при
// выходе из CoP показал ровно это: CBaseMonster::net_Destroy, строка 384.
//
// Просто пропустить снятие нельзя: объект остался бы висячим указателем в
// чужом отряде, и по нему пошёл бы следующий обход. Поэтому если по тройке не
// нашлось - ищем по всем отрядам и снимаем оттуда, где он есть. Путь этот
// теперь исполняется только при рассинхронизации тройки, так что цена обхода
// значения не имеет.
void CMonsterSquadManager::remove_member(u8 team_id, u8 squad_id, u8 group_id, CEntity* e)
{
    CMonsterSquad* squad = get_squad(team_id, squad_id, group_id);
    if (squad && squad->HasMember(e))
    {
        squad->RemoveMember(e);
        return;
    }

    for (MONSTER_LEVEL_VEC& level : team)
        for (MONSTER_SQUAD_VEC& squads : level)
            for (CMonsterSquad* other : squads)
                if (other && other->HasMember(e))
                {
                    static u32 s_report = 0;
                    if (Device.dwTimeGlobal - s_report > 1000)
                    {
                        s_report = Device.dwTimeGlobal;
                        Msg("! monster squad: [%s] was registered in another squad, not in [%u/%u/%u]",
                            e->cName().c_str(), u32(team_id), u32(squad_id), u32(group_id));
                    }
                    other->RemoveMember(e);
                    return;
                }
}

CMonsterSquad* CMonsterSquadManager::get_squad(u8 team_id, u8 squad_id, u8 group_id)
{
    // net120: проверка вместо VERIFY - он в релизе пуст, а индексация вне
    // диапазона здесь читала чужую память и возвращала мусорный указатель.
    if (team_id >= team.size())
        return nullptr;
    if (squad_id >= team[team_id].size())
        return nullptr;
    if (group_id >= team[team_id][squad_id].size())
        return nullptr;
    return team[team_id][squad_id][group_id];
}

CMonsterSquad* CMonsterSquadManager::get_squad(const CEntity* entity)
{
    return get_squad((u8)entity->g_Team(), (u8)entity->g_Squad(), (u8)entity->g_Group());
}

void CMonsterSquadManager::update(CEntity* entity)
{
    CMonsterSquad* squad = monster_squad().get_squad(entity);
    if (squad && squad->SquadActive() && (squad->GetLeader() == entity))
    {
        squad->UpdateSquadCommands();
    }
}

void CMonsterSquadManager::remove_links(IGameObject* O)
{
    for (u32 team_id = 0; team_id < team.size(); team_id++)
    {
        for (u32 squad_id = 0; squad_id < team[team_id].size(); squad_id++)
        {
            for (u32 group_id = 0; group_id < team[team_id][squad_id].size(); group_id++)
            {
                CMonsterSquad* squad = team[team_id][squad_id][group_id];
                if (squad)
                    squad->remove_links(O);
            }
        }
    }
}
