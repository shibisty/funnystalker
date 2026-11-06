#pragma once
// net255: GE_PLAYER_VEHICLE - клавиша игрока за рулём машины. Клиент -> сервер,
// dest = актёр игрока. Машина живёт на сервере (у клиента она Remote, CCar
// клавиши не принимает), сервер жмёт клавишу у своей машины, если актёр в ней.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
enum class VehicleKey : u8
{
    forward = 0,
    back = 1,
    left = 2,
    right = 3,
    brake = 4,     // ручник / тормоз (kJUMP)
    gear_up = 5,   // kACCEL
    gear_down = 6, // kCROUCH
    engine = 7,    // kENGINE, kDETECTOR
    lights = 8,    // kTORCH
};

[[nodiscard]] constexpr bool wire_valid(VehicleKey key) noexcept
{
    switch (key)
    {
    case VehicleKey::forward:
    case VehicleKey::back:
    case VehicleKey::left:
    case VehicleKey::right:
    case VehicleKey::brake:
    case VehicleKey::gear_up:
    case VehicleKey::gear_down:
    case VehicleKey::engine:
    case VehicleKey::lights:    return true;
    }
    return false;
}

struct VehicleInput
{
    ObjectId car{ ObjectId::none };
    VehicleKey key{ VehicleKey::forward };
    bool pressed{ false };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(car, key, pressed);
    }

    bool operator==(const VehicleInput&) const = default;
};
} // namespace mp::protocol
