////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_property_evaluators.h
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger property evaluators classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai/decision/wrapper_abstract.h"
#include "ai/decision/property_evaluator_const.h"
#include "ai/decision/property_evaluator_member.h"
#include "ai/memory/danger_object.h"

class CAI_Stalker;

typedef CWrapperAbstract2<CAI_Stalker, CPropertyEvaluator> CStalkerPropertyEvaluator;
typedef CWrapperAbstract2<CAI_Stalker, CPropertyEvaluatorConst> CStalkerPropertyEvaluatorConst;
typedef CWrapperAbstract2<CAI_Stalker, CPropertyEvaluatorMember> CStalkerPropertyEvaluatorMember;

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangers
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangers : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorDangers(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerUnknown
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangerUnknown : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorDangerUnknown(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerInDirection
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangerInDirection : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorDangerInDirection(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerWithGrenade
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangerWithGrenade : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorDangerWithGrenade(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerBySound
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangerBySound : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorDangerBySound(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerUnknownCoverActual
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangerUnknownCoverActual : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

private:
    Fvector m_cover_selection_position;
    u32 m_last_frame_id;
    bool m_last_result;

    // Everything this property needs to decide, including the writes: the cover
    // search, the squad reservation via make_suitable(), and CoverReached on the
    // planner blackboard.
    _value_type compute();

public:
    CStalkerPropertyEvaluatorDangerUnknownCoverActual(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");

    // Perception phase. Called from the owning planner's update(), immediately
    // before solve(). After this, evaluate() is a read.
    void prepare();

    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorDangerGrenadeExploded
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorDangerGrenadeExploded : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorDangerGrenadeExploded(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorGrenadeToExplode
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorGrenadeToExplode : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorGrenadeToExplode(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemyWounded
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorEnemyWounded : public CStalkerPropertyEvaluator
{
protected:
    typedef CStalkerPropertyEvaluator inherited;

public:
    CStalkerPropertyEvaluatorEnemyWounded(CAI_Stalker* object = 0, LPCSTR evaluator_name = "");
    virtual _value_type evaluate();
};
