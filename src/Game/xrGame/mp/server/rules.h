#pragma once
// net190 (R3, doc/refactor_mp.md §4): правила проверки намерений игрока.
//
// Решающая часть проверок - на простых значениях, без мира: её покрывают
// тесты (src/xrTests/test_intent_rules.cpp). Собирает значения из мира и
// пишет отказ в лог IntentGuard (intent_guard.h).
#include "../core/ids.h"

namespace mp::server::rules
{
// use: объект рядом с актёром. Клиент видел его под прицелом; на сервере -
// только «рядом» (рассинхрон позы клиента и сервера - доли метра), чтобы
// намерение нельзя было послать на другой конец уровня.
inline constexpr float use_reach = 4.f;

[[nodiscard]] constexpr bool within_use_reach(float distance, float object_radius) noexcept
{
    return distance <= use_reach + object_radius;
}

[[nodiscard]] constexpr float use_reach_of(float object_radius) noexcept
{
    return use_reach + object_radius;
}

// Актёр говорит именно с expected.
[[nodiscard]] constexpr bool talking_to(bool talking, ObjectId partner, ObjectId expected) noexcept
{
    return talking && valid(partner) && partner == expected;
}

// Сделка - только между актёром и его текущим собеседником: одна сторона -
// сам актёр, другая - тот, с кем он говорит.
[[nodiscard]] constexpr bool trade_parties_valid(ObjectId actor, ObjectId this_id, ObjectId partner_id, bool talking, ObjectId talk_partner) noexcept
{
    if (this_id != actor && partner_id != actor)
        return false;
    const ObjectId other = this_id == actor ? partner_id : this_id;
    return talking_to(talking, talk_partner, other);
}

// Предмет лежит в инвентаре owner (родитель предмета - owner).
[[nodiscard]] constexpr bool held_by(ObjectId parent, ObjectId owner) noexcept
{
    return valid(parent) && parent == owner;
}

// Покупатель может заплатить.
[[nodiscard]] constexpr bool can_afford(u32 money, u32 price, bool free, bool infinite_money) noexcept
{
    return free || infinite_money || money >= price;
}
} // namespace mp::server::rules
