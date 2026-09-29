#pragma once
// net187 (R2, doc/refactor_mp.md §4): клиент <-> актёр на сервере.
//
// Одна функция вместо четырёх копий owner_client (разговор, апгрейд, ПДА, вид
// игрока): владелец актёра - клиент, за которым сервер закрепил его
// серверный объект (CSE_Abstract::owner). Актёр хоста (A-Life) удалённым
// игроком не считается.
#include "actor/player_msg.h"
#include "role.h"

class CActor;

namespace mp::session
{
struct Owner
{
    ClientID client; // куда слать
    u16 actor;       // id актёра (dest события)
};

// Сервер: удалённый клиент-владелец актёра; пусто - актёр хоста или вне сервера.
[[nodiscard]] std::optional<Owner> owner_of(const ServerAuthority& server, const CActor& actor);

[[nodiscard]] inline bool is_remote_player(const ServerAuthority& server, const CActor& actor)
{
    return owner_of(server, actor).has_value();
}

// Сервер: вид (mp/protocol) владельцу актёра. false - владельца нет или
// сообщение не записалось.
template <class Payload>
bool send_to_owner(const ServerAuthority& server, const CActor& actor, const Payload& payload)
{
    const std::optional<Owner> owner = owner_of(server, actor);
    return owner && player_msg::to_client(server, owner->client, owner->actor, payload);
}
} // namespace mp::session
