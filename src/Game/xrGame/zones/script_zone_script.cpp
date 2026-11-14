////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone_script.cpp
//	Created 	: 10.10.2003
//  Modified 	: 11.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Script zone object script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "script_zone.h"
#include "smart_zone.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CScriptZone, CGameObject) // net1257
void CScriptZone::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CScriptZone, IFactoryObject>("ce_script_zone")
            .def(constructor<>())
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSmartZone, CGameObject) // net1257
void CSmartZone::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CSmartZone, IFactoryObject>("ce_smart_zone")
            .def(constructor<>())
    ];
}
