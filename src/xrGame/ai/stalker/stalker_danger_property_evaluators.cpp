////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_property_evaluators.cpp
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger property evaluators classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "stalker_danger_property_evaluators.h"
#include "debug/ai/ai_trace.h"
#include "ai/stalker/ai_stalker.h"
#include "script/game_object/script_game_object.h"
#include "script/game_object/script_game_object_impl.h"
#include "stalker_decision_space.h"
#include "ai/memory/memory_manager.h"
#include "ai/memory/danger_manager.h"
#include "ai/agent_manager/agent_manager.h"
#include "ai/agent_manager/agent_member_manager.h"
#include "stalker_movement_manager_smart_cover.h"
#include "cover_evaluators.h"
#include "ai/ai_space.h"
#include "ai/cover/cover_manager.h"
#include "ai/cover/cover_point.h"
#include "stalker_movement_restriction.h"
#include "ai/memory/enemy_manager.h"
#include "stalker_animation_manager.h"

using namespace StalkerDecisionSpace;

typedef CStalkerPropertyEvaluator::_value_type _value_type;

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangers
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangers::CStalkerPropertyEvaluatorDangers(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorDangers::evaluate()
{
    if (!m_object->memory().danger().selected())
        return (false);
    return (true);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerUnknown
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangerUnknown::CStalkerPropertyEvaluatorDangerUnknown(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorDangerUnknown::evaluate()
{
    if (!m_object->memory().danger().selected())
        return (false);

    switch (m_object->memory().danger().selected()->type())
    {
    case CDangerObject::eDangerTypeBulletRicochet:
    case CDangerObject::eDangerTypeEntityDeath:
    case CDangerObject::eDangerTypeFreshEntityCorpse: return (true);
    default: return (false);
    };
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerInDirection
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangerInDirection::CStalkerPropertyEvaluatorDangerInDirection(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorDangerInDirection::evaluate()
{
    if (!m_object->memory().danger().selected())
        return (false);

    switch (m_object->memory().danger().selected()->type())
    {
    case CDangerObject::eDangerTypeAttackSound:
    case CDangerObject::eDangerTypeEntityAttacked:
    case CDangerObject::eDangerTypeAttacked:
    // fakes, temporarily
    //		case CDangerObject::eDangerTypeBulletRicochet :
    //		case CDangerObject::eDangerTypeEntityDeath :
    //		case CDangerObject::eDangerTypeFreshEntityCorpse :
    case CDangerObject::eDangerTypeEnemySound: return (true);
    default: return (false);
    };
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerWithGrenade
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangerWithGrenade::CStalkerPropertyEvaluatorDangerWithGrenade(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorDangerWithGrenade::evaluate()
{
    if (!m_object->memory().danger().selected())
        return (false);

    return (CDangerObject::eDangerTypeGrenade == m_object->memory().danger().selected()->type());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerBySound
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangerBySound::CStalkerPropertyEvaluatorDangerBySound(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorDangerBySound::evaluate()
{
    if (!m_object->memory().danger().selected())
        return (false);

    return (false);
    //	return				(CDangerObject::eDangerTypeEnemySound == m_object->memory().danger().selected()->type());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerUnknownCoverActual
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangerUnknownCoverActual::CStalkerPropertyEvaluatorDangerUnknownCoverActual(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name), m_last_frame_id(u32(-1)),
      m_last_result(false)
{
}

// Why this property is computed outside evaluate().
//
// It does not answer a question about the world - it changes the world and then
// reports what it did. compute() picks a cover, reserves it for this stalker in
// the squad through make_suitable(), and writes CoverReached on the planner
// blackboard. Two consequences, both observed rather than reasoned about:
//
// 1. One solve() asks this property up to twice - once from actual(), once from
//    the graph search rebuilding current_state - and the two calls disagreed by
//    construction. The first reserved a cover; the second read that reservation
//    back as "the cover I already hold" and returned true where the first
//    returned false. The A* searched from a world state actual() had rejected.
//    doc/traces/cs-can_kill_info-after-2.txt, frames 23749 and 23971: one frame,
//    one stalker, identical logged inputs, result=0 then result=1.
//
// 2. CoverReached (id 63) is evaluated by CPropertyEvaluatorMember, which reads
//    the same blackboard this one writes. actual() walks conditions in id order
//    and CoverActual is id 62, so this evaluator changes the answer another
//    evaluator gives later in the same pass.
//
// Both go away once the work happens once per tick, before the solver starts.
// prepare() is called from the owning planner's update(); CActionPlanner::update()
// begins with solve(), and nothing runs in between, so the inputs prepare() sees
// are the ones the first evaluate() would have seen.
//
// Per planner, not per stalker, on purpose: there are two instances of this
// evaluator - one in the danger-unknown planner, one in the grenade planner -
// and each keeps its own m_cover_selection_position and reads its own planner's
// blackboard. A stalker-wide preparation phase would merge them, which is a
// behaviour change wearing a refactor's clothes.
void CStalkerPropertyEvaluatorDangerUnknownCoverActual::prepare()
{
    m_last_frame_id = Device.dwFrame;
    m_last_result = compute();
}

_value_type CStalkerPropertyEvaluatorDangerUnknownCoverActual::evaluate()
{
    if (m_last_frame_id == Device.dwFrame)
    {
        // Logged on purpose. "The solver no longer sees two answers" is only
        // proof if the repeated call still arrives - otherwise a quiet session
        // is indistinguishable from a fix.
        if (ai_trace::enabled())
            ai_trace::note(m_object, "danger_cover_read", "result=%d", m_last_result ? 1 : 0);
        return (m_last_result);
    }

    // Reached without a preparation phase for this frame. There is no shadow
    // check on this evaluator - recomputing it costs a squad reservation and a
    // blackboard write that cannot be cheaply undone, and a measurement that
    // changes the game is worse than none - so this counter is the whole
    // verification: it must stay at zero. The equivalent counter on the
    // can_kill attempt is what told the truth there when reasoning did not.
    if (ai_trace::enabled())
        ai_trace::note(m_object, "danger_cover_unprepared", "frame_delta=%d",
            int(Device.dwFrame - m_last_frame_id));

    prepare();
    return (m_last_result);
}

_value_type CStalkerPropertyEvaluatorDangerUnknownCoverActual::compute()
{
    if (!object().memory().danger().selected())
        return (false);

    if (!object().agent_manager().member().member(&object()).cover())
        m_cover_selection_position = object().Position();

    if (!property(StalkerDecisionSpace::eWorldPropertyCoverReached) && object().movement().path_completed())
        m_cover_selection_position = object().Position();

    if (object().m_ce_best->selected() && !object().agent_manager().member().member(&object()).cover())
        object().m_ce_best->invalidate();

    bool result = false, first_time = true;
    const CCoverPoint *point, *last_cover = object().agent_manager().member().member(m_object).cover();
    Fvector position = object().memory().danger().selected()->position();
    for (;;)
    {
        object().m_ce_best->setup(position, 10.f, 170.f, 10.f);
        point = ai().cover_manager().best_cover(
            m_cover_selection_position, 10.f, *object().m_ce_best, CStalkerMovementRestrictor(m_object, true, false));
        if (!point)
        {
            object().m_ce_best->setup(position, 10.f, 170.f, 10.f);
            point = ai().cover_manager().best_cover(m_cover_selection_position, 30.f, *object().m_ce_best,
                CStalkerMovementRestrictor(m_object, true, false));
        }

        if (!first_time)
            break;

        if (point == last_cover)
        {
            result = true;
            break;
        }

        if (last_cover && point && (point->position().distance_to_sqr(last_cover->position()) <= 1.f))
        {
            point = last_cover;
            result = true;
            break;
        }

        if (m_cover_selection_position.similar(object().Position()))
            break;

        m_cover_selection_position = object().Position();
        result = false;
        first_time = false;
    }

    object().agent_manager().location().make_suitable(m_object, point);

    if (!result)
        m_storage->set_property(eWorldPropertyCoverReached, false);

    if (ai_trace::enabled())
    {
        const Fvector p = point ? point->position() : Fvector().set(0.f, 0.f, 0.f);
        ai_trace::note(m_object, "danger_unknown_cover_actual",
            "result=%d;point=%.2f,%.2f,%.2f;sel=%.2f,%.2f,%.2f",
            result ? 1 : 0, VPUSH(p), VPUSH(m_cover_selection_position));
    }

    return (result);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerGrenadeExploded
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorDangerGrenadeExploded::CStalkerPropertyEvaluatorDangerGrenadeExploded(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorDangerGrenadeExploded::evaluate()
{
    if (!m_object->memory().danger().selected())
        return (false);

    if (CDangerObject::eDangerTypeGrenade != m_object->memory().danger().selected()->type())
        return (false);

    return (!m_object->memory().danger().selected()->dependent_object());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorGrenadeToExplode
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorGrenadeToExplode::CStalkerPropertyEvaluatorGrenadeToExplode(
    CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorGrenadeToExplode::evaluate()
{
    if (object().animation().global_selector())
        return (false);

    if (!m_object->memory().danger().selected())
        return (false);

    if (CDangerObject::eDangerTypeGrenade != m_object->memory().danger().selected()->type())
        return (false);

    return (!!m_object->memory().danger().selected()->dependent_object());
}

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemyWounded
//////////////////////////////////////////////////////////////////////////

CStalkerPropertyEvaluatorEnemyWounded::CStalkerPropertyEvaluatorEnemyWounded(CAI_Stalker* object, LPCSTR evaluator_name)
    : inherited(object ? object->lua_game_object() : 0, evaluator_name)
{
}

_value_type CStalkerPropertyEvaluatorEnemyWounded::evaluate()
{
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(enemy);
    if (!stalker)
        return (false);

    return (stalker->wounded(&object().movement().restrictions()));
}
