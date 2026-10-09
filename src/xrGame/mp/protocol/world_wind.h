#pragma once
// net372 (W3): GE_PLAYER_WORLD_WIND - ветер вручную для проверок (консоль
// world_wind у клиента). Клиент -> сервер, dest = актёр игрока. Мир живёт на
// сервере: сервер ставит ветер у себя, клиенты получают его в пакете времени.
// Поле < 0 - не задано (ветер от погоды).
#include "codec.h"

namespace mp::protocol
{
struct WorldWindIntent
{
    float speed{ -1.f };       // м/с
    float heading_deg{ -1.f }; // куда дует
    float gust{ -1.f };        // размах порывов, доля

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(speed, heading_deg, gust);
    }

    bool operator==(const WorldWindIntent&) const = default;
};
} // namespace mp::protocol
