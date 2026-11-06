#pragma once
// net190 (R3, doc/refactor_mp.md §4): проверки намерения игрока на сервере.
//
// Раньше каждый обработчик проверял своё и писал отказ своими словами
// (net158 use, net166 trade, net171 upgrade). Здесь общие проверки -
// собеседник, свой предмет, дистанция - и один формат отказа:
//
//     ! mp intent <имя> rejected: actor #<id>: <причина>
//
// Решения - mp/server/rules.h (тесты), здесь - сбор значений из мира.
#include "../core/ids.h"
#include "../core/role.h"

class CActor;
class CGameObject;
class CInventoryItem;
class CInventoryOwner;

namespace mp::server
{
class IntentGuard
{
public:
    IntentGuard(const ServerAuthority& server, CActor& actor, pcstr intent) noexcept;

    // Собеседник актёра, если актёр сейчас говорит именно с expected.
    [[nodiscard]] CInventoryOwner* require_talking_to(ObjectId expected) const;
    // Предмет, если он лежит в инвентаре owner.
    [[nodiscard]] CInventoryItem* require_held_by(ObjectId item, ObjectId owner) const;
    // Объект, если он есть и рядом с актёром (rules::within_use_reach);
    // distance - расстояние до него.
    [[nodiscard]] CGameObject* require_near(ObjectId object, float& distance) const;

    // Отказ по своей причине (printf-формат).
    void reject(pcstr format, ...) const;

    [[nodiscard]] CActor& actor() const noexcept
    {
        return m_actor;
    }

    [[nodiscard]] ObjectId actor_id() const noexcept;

private:
    CActor& m_actor;
    pcstr m_intent;
};
} // namespace mp::server
