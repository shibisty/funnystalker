#pragma once
// net186 (R1): GE_PLAYER_USE_OBJECT (net158) - игрок использовал объект
// (F по двери, рычагу, НПС). Клиент -> сервер, dest = актёр игрока.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
struct UseObject
{
    ObjectId object{ ObjectId::none };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(object);
    }

    bool operator==(const UseObject&) const = default;
};
} // namespace mp::protocol
