////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_alife_planner.cpp
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker ALife planner
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "stalker_alife_planner.h"
#include "stalker_alife_actions.h"
#include "stalker_alife_task_actions.h"
#include "stalker_decision_space.h"
#include "stalker_property_evaluators.h"
#include "debug/ai/ai_trace.h"
#include "ai/stalker/ai_stalker.h"
#include "script/game_object/script_game_object.h"
#include "script/game_object/script_game_object_impl.h"

using namespace StalkerDecisionSpace;

CStalkerALifePlanner::CStalkerALifePlanner(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
CStalkerALifePlanner::~CStalkerALifePlanner() {}
void CStalkerALifePlanner::setup(CAI_Stalker* object, CPropertyStorage* storage)
{
    inherited::setup(object, storage);

    clear();
    add_evaluators();
    add_actions();
}

// Знаменатель к smart_task_rate. Первая запись дала ноль вызовов эвалюатора
// за 17208 строк трассы, и ноль сам по себе неоднозначен: планировщик мог не
// тикать вовсе (бой держал верхний уровень в другой ветке), а мог тикать и не
// спрашивать про работу. Это разные ответы, и различает их только счётчик
// тиков рядом со счётчиком вызовов - правило 7.
void CStalkerALifePlanner::update()
{
    if (ai_trace::enabled())
    {
        static u32 s_ticks = 0;
        static u32 s_first_frame = 0;

        ++s_ticks;
        if (s_ticks == 1)
            s_first_frame = Device.dwFrame;

        if (s_ticks == 1 || (s_ticks % 200) == 0)
            ai_trace::note(m_object, "alife_planner_tick", "ticks=%u;frames=%u", s_ticks,
                u32(Device.dwFrame - s_first_frame));
    }

    inherited::update();
}

void CStalkerALifePlanner::add_evaluators()
{
    add_evaluator(eWorldPropertyPuzzleSolved, xr_new<CStalkerPropertyEvaluatorConst>(false, "zone puzzle solved"));
    add_evaluator(
        eWorldPropertySmartTerrainTask, xr_new<CStalkerPropertyEvaluatorSmartTerrainTask>(m_object, "under smart terrain"));
    add_evaluator(eWorldPropertyALife, xr_new<CStalkerPropertyEvaluatorALife>(m_object, "ALife Simulator"));
}

void CStalkerALifePlanner::add_actions()
{
    CStalkerActionBase* action;

    action = xr_new<CStalkerActionNoALife>(m_object, "free_no_alife");
    add_condition(action, eWorldPropertyALife, false);
    add_condition(action, eWorldPropertyPuzzleSolved, false);
    add_effect(action, eWorldPropertyPuzzleSolved, true);
    add_operator(eWorldOperatorALifeEmulation, action);

    action = xr_new<CStalkerActionSmartTerrain>(m_object, "smart terrain : get task location");
    add_condition(action, eWorldPropertyALife, true);
    add_condition(action, eWorldPropertySmartTerrainTask, true);
    add_effect(action, eWorldPropertySmartTerrainTask, false);
    add_operator(eWorldOperatorSmartTerrainTask, action);

    action = xr_new<CStalkerActionSolveZonePuzzle>(m_object, "solve_zone_puzzle");
    add_condition(action, eWorldPropertyALife, true);
    add_condition(action, eWorldPropertySmartTerrainTask, false);
    add_condition(action, eWorldPropertyPuzzleSolved, false);
    add_effect(action, eWorldPropertyPuzzleSolved, true);
    add_operator(eWorldOperatorSolveZonePuzzle, action);
}
