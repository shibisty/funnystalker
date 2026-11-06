#pragma once
// net192 (R4): виды с сервера на клиенте. Точка входа - CActor::OnPlayerMsg в
// роли клиента: нагрузка сообщения читается по реестру mp/protocol и уходит
// применителю ниже (разговор, ПДА, вид игрока, апгрейд).
#include "../core/role.h"
#include "../protocol/messages.h"

class CActor;

namespace mp::client
{
// Прочитать вид msg из пакета и применить к actor.
[[nodiscard]] protocol::Received on_view(const ClientView& client, CActor& actor, protocol::PlayerMsg msg, NET_Packet& packet);
} // namespace mp::client
