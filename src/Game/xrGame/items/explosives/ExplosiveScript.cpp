#include "pch_script.h"

#include "Explosive.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CExplosive) // net1257
void CExplosive::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CExplosive>("explosive")
            .def("explode", &CExplosive::Explode)
    ];
}
