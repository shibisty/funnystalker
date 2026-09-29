// net186 (R1): отправка сообщений игрока - см. player_msg.h
#include "StdAfx.h"
#include "player_msg.h"
#include "objects/base/GameObject.h"
#include "level/Level.h"
#include "server/xrServer.h"

namespace player_msg::detail
{
void begin(NET_Packet& P, u16 event, u16 actor)
{
    CGameObject::u_EventGen(P, event, actor);
}

void send_to_server(NET_Packet& P)
{
    CGameObject::u_EventSend(P);
}

void send_to_client(ClientID client, NET_Packet& P)
{
    if (Level().Server)
        Level().Server->SendTo(client, P, net_flags(TRUE, TRUE));
}

void encode_failed(pcstr name, u16 actor, u32 size)
{
    Msg("! net186 %s for actor #%u not sent: message does not fit the packet (%u bytes, 0 - invalid value)", name, u32(actor), size);
}
} // namespace player_msg::detail
