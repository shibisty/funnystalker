#pragma once
// net186 (R1): отправка сообщений игрока GE_PLAYER_* (mp/protocol).
//
// Заголовок события берётся из реестра по типу нагрузки (event_of), сама
// нагрузка пишется кодеком. Направление задаёт тип: намерение (is_intent)
// уходит только на сервер, вид (is_view) - только клиенту; перепутать событие,
// нагрузку или сторону нельзя - не соберётся. Не записалось (предел пакета,
// недопустимое значение) - строка в лог, сообщение не уходит.
#include "mp/core/role.h"
#include "mp/protocol/messages.h"

namespace player_msg
{
namespace detail
{
void begin(NET_Packet& P, u16 event, u16 actor);
void send_to_server(NET_Packet& P);
void send_to_client(ClientID client, NET_Packet& P);
void encode_failed(pcstr name, u16 actor, u32 size);
} // namespace detail

// Клиент -> сервер: намерение игрока от имени его актёра. net187: только в
// роли клиента (жетон ClientView).
template <class Payload>
bool to_server(const mp::ClientView&, u16 actor, const Payload& payload)
{
    static_assert(mp::protocol::is_intent<Payload>, "only client -> server payloads go to the server");
    NET_Packet P;
    detail::begin(P, mp::protocol::event_of<Payload>, actor);
    if (!mp::protocol::write(P, payload))
    {
        detail::encode_failed(mp::protocol::name_of<Payload>, actor, mp::protocol::encoded_size(payload));
        return false;
    }
    detail::send_to_server(P);
    return true;
}

// Сервер -> клиент: вид для актёра actor его владельцу client. net187: только
// в роли сервера (жетон ServerAuthority); владельца даёт mp::session.
template <class Payload>
bool to_client(const mp::ServerAuthority&, ClientID client, u16 actor, const Payload& payload)
{
    static_assert(mp::protocol::is_view<Payload>, "only server -> client payloads go to a client");
    NET_Packet P;
    detail::begin(P, mp::protocol::event_of<Payload>, actor);
    if (!mp::protocol::write(P, payload))
    {
        detail::encode_failed(mp::protocol::name_of<Payload>, actor, mp::protocol::encoded_size(payload));
        return false;
    }
    detail::send_to_client(client, P);
    return true;
}
} // namespace player_msg
