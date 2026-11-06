// net192 (R4): намерения игрока с клиента - см. intents.h
#include "StdAfx.h"

#include "actor/player_msg.h"
#include "mp/client/intents.h"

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
    DiagMsg("~ net319 tutorial [%s] #%u -> server: %s", intent.tutorial.c_str(), intent.serial,
        intent.op == protocol::TutorialOp::done ? "closed" : intent.function.c_str());
}

void world_wind(const ClientView& client, const CActor& actor, const protocol::WorldWindIntent& intent) // net372
{
    player_msg::to_server(client, actor.ID(), intent);
    DiagMsg("~ world_wind -> server: speed=%.1f heading=%.0f gust=%.2f", intent.speed, intent.heading_deg, intent.gust);
}

void world_fire(const ClientView& client, const CActor& actor, const protocol::WorldFireIntent& intent) // net415
{
    player_msg::to_server(client, actor.ID(), intent);
    if (intent.op == protocol::FireOp::ignite)
        DiagMsg("~ world_fire -> server: ignite [%.1f,%.1f,%.1f] r=%.1f", intent.point.x, intent.point.y, intent.point.z, intent.radius);
    else
        DiagMsg("~ world_fire -> server: clear");
}
} // namespace mp::client
