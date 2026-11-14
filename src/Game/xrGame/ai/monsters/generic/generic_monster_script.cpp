#include "pch_script.h"

#include "generic_monster.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CGenericMonster, CGameObject) // net1344 (G5.1): было CTushkano, CFracture
void CGenericMonster::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CGenericMonster, CGameObject>("CGenericMonster")
            .def(constructor<>())
            .def("force_visibility_state", &CGenericMonster::force_visibility_state) // net1353
    ];
}
