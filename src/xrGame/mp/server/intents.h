#pragma once
// net190 (R3, doc/refactor_mp.md §2): намерения игрока на сервере.
//
// Точка входа - CActor::OnPlayerMsg на сервере: нагрузка сообщения читается
// по реестру mp/protocol и уходит обработчику ниже. Обработчики берут жетон
// сервера и проверяют намерение через IntentGuard (intent_guard.h).
#include "../core/role.h"
#include "../protocol/messages.h"

class CActor;

namespace mp::server
{
// Прочитать намерение msg из пакета и исполнить от имени actor.
[[nodiscard]] protocol::Received on_intent(const ServerAuthority& server, CActor& actor, protocol::PlayerMsg msg, NET_Packet& packet);

// Обработчики (use.cpp, trade.cpp; разговор - talk.h, апгрейд - upgrade.h).
void use_object(const ServerAuthority& server, CActor& actor, const protocol::UseObject& msg);
void trade(const ServerAuthority& server, CActor& actor, const protocol::TradeIntent& msg);
// net255: клавиша за рулём (vehicle.cpp)
void vehicle_input(const ServerAuthority& server, CActor& actor, const protocol::VehicleInput& msg);
} // namespace mp::server
