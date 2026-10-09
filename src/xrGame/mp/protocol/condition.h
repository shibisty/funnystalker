#pragma once
// net316: GE_PLAYER_CONDITION - изменение состояния актёра скриптом хоста владельцу актёра.
//
// Скрипты мира исполняются у хоста (db.actor - актёр игрока в контексте его хода, net173). Свойства
// db.actor.health, psy_health, power, satiety, radiation, bleeding - приращения (CEntityCondition::
// Change*), set_health_ex - здоровье целиком. Но состояние актёра игрока считает его клиент
// (UpdateCondition - у Local-актёра, здоровье клиент шлёт серверу), у копии на хосте приращение
// пропадало - как влияния предметов до net313. Сервер шлёт то же изменение владельцу, клиент
// применяет его к своему актёру той же функцией. Сервер -> владелец актёра, dest = актёр игрока.
#include "codec.h"

namespace mp::protocol
{
enum class ConditionParam : u8
{
    health = 0, // приращение (ChangeHealth)
    psy_health = 1,
    power = 2,
    satiety = 3,
    radiation = 4,
    bleeding = 5,
    health_set = 6, // здоровье целиком (set_health_ex)
};

[[nodiscard]] constexpr bool wire_valid(ConditionParam p) noexcept
{
    switch (p)
    {
    case ConditionParam::health:
    case ConditionParam::psy_health:
    case ConditionParam::power:
    case ConditionParam::satiety:
    case ConditionParam::radiation:
    case ConditionParam::bleeding:
    case ConditionParam::health_set: return true;
    }
    return false;
}

[[nodiscard]] constexpr pcstr condition_name(ConditionParam p) noexcept
{
    switch (p)
    {
    case ConditionParam::health:     return "health";
    case ConditionParam::psy_health: return "psy_health";
    case ConditionParam::power:      return "power";
    case ConditionParam::satiety:    return "satiety";
    case ConditionParam::radiation:  return "radiation";
    case ConditionParam::bleeding:   return "bleeding";
    case ConditionParam::health_set: return "health_set";
    }
    return "?";
}

struct ConditionChange
{
    ConditionParam param{ ConditionParam::health };
    float value{ 0.f };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(param, value);
    }

    bool operator==(const ConditionChange&) const = default;
};
} // namespace mp::protocol
