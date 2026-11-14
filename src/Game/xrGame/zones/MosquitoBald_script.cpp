#include "pch_script.h"

#include "CustomZone.h" // net1296: CMosquitoBald/CRadioactiveZone - поведения CCustomZone

// net1327 (G4.36): CZoneCampfire убран - костёр это CCustomZone с m_campfire; turn_on/turn_off/is_on - у CCustomZone
// (obj:get_campfire() отдаёт зону-костёр или nil)
IMPLEMENT_SCRIPT_REGISTER_NODE(CCustomZone, CGameObject) // net1327 (было CZoneCampfire, до net1296 - CMosquitoBald)
void CCustomZone::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CCustomZone, CGameObject>("CCustomZone") // жарка, кислота, радиация, огненный шар, костёр - zone_kind
            .def(constructor<>())
            .def("turn_on", &CCustomZone::turn_on_script)
            .def("turn_off", &CCustomZone::turn_off_script)
            .def("is_on", &CCustomZone::is_on)
    ];
}
