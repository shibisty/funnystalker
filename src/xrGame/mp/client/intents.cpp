// net192 (R4): намерения игрока с клиента - см. intents.h
#include "StdAfx.h"

#include "mp/client/intents.h"
#include "player_msg.h"

#include "Actor.h"

namespace mp::client
{
void use_object(const ClientView& client, const CActor& actor, ObjectId object)
{
    player_msg::to_server(client, actor.ID(), protocol::UseObject{ object });
}

void trade(const ClientView& client, const CActor& actor, const protocol::TradeIntent& intent)
{
    player_msg::to_server(client, actor.ID(), intent);
}
} // namespace mp::client
