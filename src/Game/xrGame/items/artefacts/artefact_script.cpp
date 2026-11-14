#include "pch_script.h"
#include "Artefact.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CArtefact, CGameObject) // net1257
void CArtefact::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CArtefact, CGameObject>("CArtefact")
            .def(constructor<>())
            .def("FollowByPath", &CArtefact::FollowByPath)
            .def("SwitchVisibility", &CArtefact::SwitchVisibility)
            .def("GetAfRank", &CArtefact::GetAfRank)
    ];
}
