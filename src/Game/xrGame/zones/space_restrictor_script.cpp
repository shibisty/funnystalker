#include "pch_script.h"

#include "space_restrictor.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CSpaceRestrictor, CGameObject) // net1257
void CSpaceRestrictor::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CSpaceRestrictor, CGameObject>("CSpaceRestrictor")
            .def(constructor<>())
    ];
}
