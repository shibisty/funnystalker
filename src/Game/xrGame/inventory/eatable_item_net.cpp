// net1215 (G3.1c-9): эффект предмета удалённому игроку (net313) - домен.
#include "StdAfx.h"
#include "eatable_item_net.h"
#include "actor/Actor.h" // net313
#include "mp/core/session.h"
#include "mp/protocol/item_effect.h"

namespace eatable_item_net::impl // net1243: тела таблицы eatable_item_net::hooks (регистрация - ниже)
{
void forward_effect(CEntityAlive* entity_alive, const shared_str& section)
{
    // net313: кооператив - актёр удалённого игрока: его состояние считает его клиент, действие - туда
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        if (CActor* actor = smart_cast<CActor*>(entity_alive); actor && mp::session::is_remote_player(*server, *actor))
        {
            const bool sent = mp::session::send_to_owner(*server, *actor, mp::protocol::ItemEffect{ section });
            DiagMsg("~ net313 item effect: [%s] -> player actor #%u%s", section.c_str(), u32(actor->ID()),
                sent ? "" : " - not sent");
        }
}
} // namespace eatable_item_net::impl

static const bool s_eatable_item_net_hooks = [] // net1243 (G1b.5): регистрация тел в таблице механизма
{
    eatable_item_net::hooks_t& h = eatable_item_net::hooks;
    h.forward_effect = &eatable_item_net::impl::forward_effect;
    return true;
}();
