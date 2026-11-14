#include "pch_script.h"

#include "holder_custom.h"

// net1257: узел экспорта - здесь (один на оба модуля), класс экспортируется по членам
IMPLEMENT_SCRIPT_REGISTER_NODE(CHolderCustom)

void CHolderCustom::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CHolderCustom>("holder")
            .def("engaged", &CHolderCustom::Engaged)
            .def("Action", &CHolderCustom::Action)
            // .def("SetParam", (void (CHolderCustom::*)(int,Fvector2))&CHolderCustom::SetParam)
            .def("SetParam", (void (CHolderCustom::*)(int, Fvector)) & CHolderCustom::SetParam)
            .def("SetEnterLocked", &CHolderCustom::SetEnterLocked)
            .def("SetExitLocked", &CHolderCustom::SetExitLocked)
    ];
}
