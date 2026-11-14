#include "pch_script.h"

#include "Torch.h"
#include "items/pda/PDA.h"
#include "CustomDetector.h" // net1340: один класс детектора

IMPLEMENT_SCRIPT_REGISTER_NODE(CTorch, CGameObject) // net1257
void CTorch::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CTorch, CGameObject>("CTorch")
            .def(constructor<>()),
        class_<CPda, CGameObject>("CPda")
            .def(constructor<>()),
        class_<CCustomDetector, CGameObject>("CCustomDetector") // net1340: «Отклик», «Медведь», «Велес», научный - detector_ui
            .def(constructor<>())
    ];
}
