////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_abstract.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife mnster abstract class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "debug/ai/ai_trace.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "ai/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_group_registry.h"
#include "gameplay/relations/relation_registry.h"
#include "alife/alife_time_manager.h"
#include "alife/alife_graph_registry.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife/alife_object_registry.h"
#include "ai/eval/ef_storage.h"
#include "ai/eval/ef_pattern.h"
#include "alife_monster_brain.h"
#include "alife_monster_movement_manager.h"
#include "alife_monster_detail_path_manager.h"

void CSE_ALifeMonsterAbstract::add_online(const bool& update_registries)
{
    inherited1::add_online(update_registries);
    brain().on_switch_online();
}

void CSE_ALifeMonsterAbstract::add_offline(
    const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries)
{
    inherited1::add_offline(saved_children, update_registries);
    brain().on_switch_offline();
}

void CSE_ALifeMonsterAbstract::on_register()
{
    inherited1::on_register();
    brain().on_register();
}

void CSE_ALifeMonsterAbstract::on_unregister()
{
    inherited1::on_unregister();
    RELATION_REGISTRY().ClearRelations(ID);
    brain().on_unregister();
    if (m_group_id != ALife::INVALID_OBJECT_ID)
        ai().alife().groups().object(m_group_id).unregister_member(ID);
}

void CSE_ALifeMonsterAbstract::update()
{
    if (!bfActive())
        return;

    // Замер 4a. Три числа на одну строку, потому что поодиночке каждое врёт:
    //   online   - сколько обновлений досталось онлайновым (правило 9: доказать,
    //              что ветка вообще работает, иначе пустая трасса неотличима);
    //   assigned - сколько из них закончились назначенной работой;
    //   changed  - сколько сменили смарт-террейн. Именно changed отвечает на
    //              вопрос, делает ли правка что-нибудь, а не просто крутится.
    if (ai_trace::enabled())
    {
        static u32 s_online = 0;
        static u32 s_assigned = 0;
        static u32 s_changed = 0;

        const bool online = m_bOnline;
        const u16 before = m_smart_terrain_id;

        brain().update();

        if (online)
        {
            ++s_online;
            if (m_smart_terrain_id != ALife::INVALID_TERRAIN_ID)
                ++s_assigned;

            // Шаг обхода реестра - 10 объектов на тик при тысяче в нём, то есть
            // одно обновление на объект примерно раз в сто тиков. Печатать раз
            // в 200 срабатываний, как у частых счётчиков, здесь бессмысленно:
            // первая запись дала "online=1" и больше ничего, и по ней нельзя
            // отличить единицу от ста девяноста девяти.
            if (s_online == 1 || (s_online % 20) == 0)
                ai_trace::note(nullptr, "alife_online_brain", "kind=%s;online=%u;assigned=%u;changed=%u", "monster",
                    s_online, s_assigned, s_changed);

            // Смена работы - редкое событие и главный ответ шага, поэтому
            // пишется каждая, а не счётчиком. Если их окажется много - счётчик
            // рядом это покажет, и тогда правка отбирает работу у скриптов.
            if (m_smart_terrain_id != before)
            {
                ++s_changed;
                ai_trace::note(nullptr, "alife_online_task", "kind=%s;id=%u;from=%u;to=%u;total=%u", "monster", u32(ID),
                    u32(before), u32(m_smart_terrain_id), s_changed);
            }
        }

        return;
    }

    brain().update();
    /**
        GameGraph::_GRAPH_ID	start_game_vertex_id = m_tGraphID;
        bool				bContinue = true;
        while (bContinue && bfActive()) {
            vfCheckForPopulationChanges();
            bContinue		= false;
            if (move_offline() && (m_tNextGraphID != m_tGraphID)) {
                ALife::_TIME_ID				tCurTime = ai().alife().time_manager().game_time();
                m_fDistanceFromPoint		+= float(tCurTime -
    m_tTimeID)/1000.f/ai().alife().time_manager().normal_time_factor()*m_fCurSpeed;
                if (m_fDistanceToPoint - m_fDistanceFromPoint < EPS_L) {
                    bContinue = true;
                    if ((m_fDistanceFromPoint - m_fDistanceToPoint > EPS_L) && (m_fCurSpeed > EPS_L))
                        m_tTimeID			= tCurTime - ALife::_TIME_ID(iFloor((m_fDistanceFromPoint -
    m_fDistanceToPoint)*1000.f/m_fCurSpeed));
                    m_fDistanceToPoint		= m_fDistanceFromPoint	= 0.0f;
                    m_tPrevGraphID			= m_tGraphID;
                    alife().graph().change	(this,m_tGraphID,m_tNextGraphID);
                    CSE_ALifeGroupAbstract	*tpALifeGroupAbstract = smart_cast<CSE_ALifeGroupAbstract*>(this);
                    if (tpALifeGroupAbstract)
                        tpALifeGroupAbstract->m_bCreateSpawnPositions = true;
                }
            }
            if (move_offline() && (m_tNextGraphID == m_tGraphID)) {
                GameGraph::_GRAPH_ID tGraphID = m_tNextGraphID;
                CGameGraph::const_iterator	i,e;
                GameGraph::TERRAIN_VECTOR	&tpaTerrain = m_tpaTerrain;
                int							iPointCount = (int)tpaTerrain.size();
                int							iBranches = 0;
                ai().game_graph().begin		(tGraphID,i,e);
                for ( ; i != e; ++i)
                    if ((*i).vertex_id() != m_tPrevGraphID)
                        for (int j=0; j<iPointCount; ++j)
                            if
    (ai().game_graph().mask(tpaTerrain[j].tMask,ai().game_graph().vertex((*i).vertex_id())->vertex_type()))
                                ++iBranches;
                bool						bOk = false;
                ai().game_graph().begin		(tGraphID,i,e);
                if (!iBranches) {
                    for ( ; i != e; ++i) {
                        for (int j=0; j<iPointCount; ++j)
                            if
    (ai().game_graph().mask(tpaTerrain[j].tMask,ai().game_graph().vertex((*i).vertex_id())->vertex_type())) {
                                m_tNextGraphID = (*i).vertex_id();
                                m_fDistanceToPoint = (*i).distance();
                                bOk = true;
                                break;
                            }
                        if (bOk)
                            break;
                    }
                }
                else {
                    int iChosenBranch = randI(0,iBranches);
                    iBranches = 0;
                    for ( ; i != e; ++i)
                        if ((*i).vertex_id() != m_tPrevGraphID) {
                            for (int j=0; j<iPointCount; ++j)
                                if
    (ai().game_graph().mask(tpaTerrain[j].tMask,ai().game_graph().vertex((*i).vertex_id())->vertex_type()) &&
    ((*i).vertex_id() != m_tPrevGraphID)) {
                                    if (iBranches == iChosenBranch) {
                                        m_tNextGraphID	= (*i).vertex_id();
                                        m_fDistanceToPoint = (*i).distance();
                                        bOk = true;
                                        break;
                                    }
                                    ++iBranches;
                                }
                                if (bOk)
                                    break;
                        }
                }
                if (!bOk) {
                    m_fCurSpeed			= 0.0f;
                    m_fDistanceToPoint	= 0.0f;
                    bContinue			= false;
                }
                else
                    m_fCurSpeed			= m_fGoingSpeed;
            }
            if (start_game_vertex_id != m_tGraphID) {
    #pragma todo("Do not forget to uncomment here!!!")
    //			alife().check_for_interaction(this);
                start_game_vertex_id	= m_tGraphID;
            }
        }
        m_tTimeID					= ai().alife().time_manager().game_time();
    **/
}

void CSE_ALifeMonsterAbstract::on_location_change() const { brain().on_location_change(); }
CSE_ALifeItemWeapon* CSE_ALifeMonsterAbstract::tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower)
{
    m_tpCurrentBestWeapon = 0;
    fHitPower = m_fHitPower;
    tHitType = m_tHitType;
    return (m_tpCurrentBestWeapon);
}

ALife::EMeetActionType CSE_ALifeMonsterAbstract::tfGetActionType(
    CSE_ALifeSchedulable* tpALifeSchedulable, int iGroupIndex, bool bMutualDetection)
{
    return (ALife::eMeetActionTypeIgnore);
    /**
    if (ALife::eCombatTypeMonsterMonster == ai().alife().combat_type()) {
        CSE_ALifeMonsterAbstract	*l_tpALifeMonsterAbstract =
    smart_cast<CSE_ALifeMonsterAbstract*>(tpALifeSchedulable);
        R_ASSERT2					(l_tpALifeMonsterAbstract,"Inconsistent meet action type");
        return						(ALife::eRelationTypeFriend ==
    ai().alife().relation_type(this,smart_cast<CSE_ALifeMonsterAbstract*>(tpALifeSchedulable)) ?
    ALife::eMeetActionTypeIgnore : ((bMutualDetection || alife().choose_combat_action(iGroupIndex) ==
    ALife::eCombatActionAttack) ? ALife::eMeetActionTypeAttack : ALife::eMeetActionTypeIgnore));
    }
    else
        if (ALife::eCombatTypeSmartTerrain == ai().alife().combat_type()) {
            CSE_ALifeSmartZone		*smart_zone = smart_cast<CSE_ALifeSmartZone*>(tpALifeSchedulable);
            VERIFY					(smart_zone);
            return					(smart_zone->tfGetActionType(this,iGroupIndex ? 0 : 1,bMutualDetection));
        }
        else
            return					(ALife::eMeetActionTypeAttack);
    **/
}

bool CSE_ALifeMonsterAbstract::bfActive()
{
    CSE_ALifeGroupAbstract* l_tpALifeGroupAbstract = smart_cast<CSE_ALifeGroupAbstract*>(this);
    return (interactive() && ((l_tpALifeGroupAbstract && (l_tpALifeGroupAbstract->m_wCount > 0)) ||
                                      (!l_tpALifeGroupAbstract && (get_health() > EPS_L))));
}

CSE_ALifeDynamicObject* CSE_ALifeMonsterAbstract::tpfGetBestDetector()
{
    CSE_ALifeGroupAbstract* l_tpALifeGroupAbstract = smart_cast<CSE_ALifeGroupAbstract*>(this);
    if (!l_tpALifeGroupAbstract)
        return (this);
    else
    {
        if (!l_tpALifeGroupAbstract->m_wCount)
            return (0);
        else
            return (ai().alife().objects().object(l_tpALifeGroupAbstract->m_tpMembers[0]));
    }
}

void CSE_ALifeMonsterAbstract::vfCheckForPopulationChanges()
{
    CSE_ALifeGroupAbstract* l_tpALifeGroupAbstract = smart_cast<CSE_ALifeGroupAbstract*>(this);
    if (!l_tpALifeGroupAbstract || !bfActive() || m_bOnline)
        return;

    ai().ef_storage().alife_evaluation(true);
    ALife::_TIME_ID l_tTimeID = ai().alife().time_manager().game_time();
    if (l_tTimeID >= l_tpALifeGroupAbstract->m_tNextBirthTime)
    {
        ai().ef_storage().alife().member() = this;
        l_tpALifeGroupAbstract->m_tNextBirthTime =
            l_tTimeID + ALife::_TIME_ID(ai().ef_storage().m_pfBirthSpeed->ffGetValue() * 24 * 60 * 60 * 1000);
        if (randF(100) < ai().ef_storage().m_pfBirthProbability->ffGetValue())
        {
            u32 l_dwBornCount = iFloor(float(l_tpALifeGroupAbstract->m_wCount) * randF(.5f, 1.5f) *
                    ai().ef_storage().m_pfBirthPercentage->ffGetValue() / 100.f +
                .5f);
            if (l_dwBornCount)
            {
                l_tpALifeGroupAbstract->m_tpMembers.resize(l_tpALifeGroupAbstract->m_wCount + l_dwBornCount);
                ALife::OBJECT_IT I = l_tpALifeGroupAbstract->m_tpMembers.begin() + l_tpALifeGroupAbstract->m_wCount;
                ALife::OBJECT_IT E = l_tpALifeGroupAbstract->m_tpMembers.end();
                for (; I != E; ++I)
                {
                    CSE_Abstract* l_tpAbstract = alife().create(l_tpALifeGroupAbstract, this);
                    *I = l_tpAbstract->ID;
                }
                l_tpALifeGroupAbstract->m_wCount = l_tpALifeGroupAbstract->m_wCount + u16(l_dwBornCount);
            }
        }
    }
}

Fvector CSE_ALifeMonsterAbstract::draw_level_position() const
{
#if 0
	brain().update				();
#endif
    return (brain().movement().detail().draw_level_position());
}

bool CSE_ALifeMonsterAbstract::redundant() const
{
    if (g_Alive())
        return (false);

    if (m_bOnline)
        return (false);

    if (m_story_id != INVALID_STORY_ID)
        return (false);

    if (!m_game_death_time)
        return (false);

    ALife::_TIME_ID current_time = alife().time_manager().game_time();
    VERIFY2(m_game_death_time <= current_time,
        make_string("incorrect death time for monster %s[death time = %I64d][current time = %I64d]", name_replace(),
            m_game_death_time, current_time));
    if ((m_game_death_time + m_stay_after_death_time_interval) > current_time)
        return (false);

    return (true);
}
