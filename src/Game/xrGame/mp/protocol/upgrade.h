#pragma once
// net186 (R1): GE_PLAYER_UPGRADE (net171, mp/server/upgrade.h, mp/client/upgrade.h) - апгрейд и
// ремонт у механика через сервер. Одно событие в обе стороны, первый байт
// различает: 0..2 - намерение клиента, 0x80 - вид окна от сервера.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
enum class UpgradeOp : u8
{
    query = 0,   // показать вид предмета
    install = 1, // поставить апгрейд
    repair = 2,  // починить
};

[[nodiscard]] constexpr bool wire_valid(UpgradeOp op) noexcept
{
    switch (op)
    {
    case UpgradeOp::query:
    case UpgradeOp::install:
    case UpgradeOp::repair:  return true;
    }
    return false;
}

// Клиент -> сервер, dest = актёр игрока.
struct UpgradeIntent
{
    UpgradeOp op{ UpgradeOp::query };
    ObjectId item{ ObjectId::none };
    ObjectId mechanic{ ObjectId::none };
    shared_str upgrade; // только install

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(op, item, mechanic);
        if (op == UpgradeOp::install)
            ar(upgrade);
    }

    bool operator==(const UpgradeIntent&) const = default;
};

enum class RepairState : u8
{
    none = 0, // не нужен или нельзя
    allowed = 1,
    refused = 2, // нельзя, причина - repair_question
};

[[nodiscard]] constexpr bool wire_valid(RepairState s) noexcept
{
    switch (s)
    {
    case RepairState::none:
    case RepairState::allowed:
    case RepairState::refused: return true;
    }
    return false;
}

struct UpgradeEntry
{
    shared_str id;
    u8 state{ 0 }; // inventory::upgrade::UpgradeStateResult
    bool known{ false };
    shared_str prereq; // Upgrade::get_prerequisites на сервере
    shared_str cost;   // inventory_upgrades.get_upgrade_cost

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(id, state, known, prereq, cost);
    }

    bool operator==(const UpgradeEntry&) const = default;
};

// Сервер -> владелец актёра: вид окна апгрейда для предмета.
struct UpgradeView
{
    static constexpr u8 tag = 0x80; // отличает вид от UpgradeIntent
    static constexpr u32 max_upgrades = 1024;
    // Сервер перестаёт добавлять апгрейды, когда вид перерос этот размер.
    static constexpr u32 size_budget = 12 * 1024;

    ObjectId item{ ObjectId::none };
    ObjectId mechanic{ ObjectId::none };
    bool can_upgrade{ false }; // inventory_upgrades.can_upgrade_item
    float condition{ 1.f };
    RepairState repair{ RepairState::none };
    shared_str repair_question;
    u32 money{ 0 }; // деньги актёра на сервере
    xr_vector<shared_str> installed;
    xr_vector<UpgradeEntry> upgrades;

    template <class Ar>
    void serialize(Ar& ar)
    {
        u8 t = tag;
        ar(t);
        if (t != tag)
            ar.fail();
        ar(item, mechanic, can_upgrade, condition, repair, repair_question, money);
        ar(list<u16>(installed, max_upgrades), list<u16>(upgrades, max_upgrades));
    }

    bool operator==(const UpgradeView&) const = default;
};
} // namespace mp::protocol
