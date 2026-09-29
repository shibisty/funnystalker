// net192 (R4): намерения игрока с клиента - см. intents.h
#include "StdAfx.h"

#include "mp/client/intents.h"
#include "actor/player_msg.h"

#include "actor/Actor.h"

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

void vehicle_input(const ClientView& client, const CActor& actor, const protocol::VehicleInput& input)
{
    player_msg::to_server(client, actor.ID(), input);
}

void tutorial(const ClientView& client, const CActor& actor, const protocol::TutorialIntent& intent)
{
    player_msg::to_server(client, actor.ID(), intent);
    Msg("~ net319 tutorial [%s] #%u -> server: %s", intent.tutorial.c_str(), intent.serial,
        intent.op == protocol::TutorialOp::done ? "closed" : intent.function.c_str());
}
} // namespace mp::client
