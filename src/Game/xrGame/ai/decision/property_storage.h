////////////////////////////////////////////////////////////////////////////
//	Module 		: property_storage.h
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Property storage class
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Game/xrAICore/Navigation/graph_engine_space.h"

class XRGAMEPLAY_API CPropertyStorage
{
public:
    typedef GraphEngineSpace::_solver_condition_type _condition_type;
    typedef GraphEngineSpace::_solver_value_type _value_type;
    typedef GraphEngineSpace::CSolverConditionValue CConditionValue;
    typedef GraphEngineSpace::CSolverConditionStorage CConditionStorage;

public:
    CConditionStorage m_storage;

public:
    IC void clear();
    IC void set_property(const _condition_type& condition_id, const _value_type& value);
    IC const _value_type& property(const _condition_type& condition_id) const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "property_storage_inline.h"
