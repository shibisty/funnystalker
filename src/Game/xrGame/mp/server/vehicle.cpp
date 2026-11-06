// net255: клавиша игрока за рулём - см. mp/protocol/vehicle.h.
#include "StdAfx.h"

#include "mp/server/intent_guard.h"
#include "mp/server/intents.h"

#include "actor/Actor.h"
#include "vehicles/car/Car.h"
#include "Engine/xrEngine/xr_level_controller.h"

namespace mp::server
{
namespace
{
[[nodiscard]] int car_command(protocol::VehicleKey key) noexcept
{
    switch (key)
    {
    case protocol::VehicleKey::forward:   return kFWD;
    case protocol::VehicleKey::back:      return kBACK;
    case protocol::VehicleKey::left:      return kL_STRAFE;
    case protocol::VehicleKey::right:     return kR_STRAFE;
    case protocol::VehicleKey::brake:     return kJUMP;
    case protocol::VehicleKey::gear_up:   return kACCEL;
    case protocol::VehicleKey::gear_down: return kCROUCH;
    case protocol::VehicleKey::engine:    return kENGINE;
    case protocol::VehicleKey::lights:    return kTORCH;
    }
    return kNOTBINDED;
}
} // namespace

// Исполняется на сервере: машина у него Local, клавиша жмётся как у водителя
// одиночной игры. Актёр должен сидеть именно в этой машине.
void vehicle_input(const ServerAuthority& server, CActor& actor, const protocol::VehicleInput& msg)
{
    const IntentGuard guard(server, actor, "vehicle");
    CCar* car = smart_cast<CCar*>(actor.Holder());
    if (!car || object_id(car->ID()) != msg.car)
    {
        guard.reject("not driving #%u", u32(raw(msg.car)));
        return;
    }
    const int cmd = car_command(msg.key);
    if (msg.pressed)
        car->OnKeyboardPress(cmd);
    else
        car->OnKeyboardRelease(cmd);
    static u32 logged = 0;
    if (logged < 32)
    {
        ++logged;
        DiagMsg("~ net255 vehicle: actor #%u -> [%s] key %u %s", u32(actor.ID()), car->cName().c_str(), u32(msg.key), msg.pressed ? "down" : "up");
    }
}
} // namespace mp::server
