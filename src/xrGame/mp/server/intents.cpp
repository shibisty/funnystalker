// net190 (R3): диспетчер намерений игрока - см. intents.h
#include "StdAfx.h"

#include "mp/core/player_context.h"
#include "mp/server/intents.h"
#include "mp/server/present.h" // net319
#include "mp/server/talk.h"
#include "mp/server/upgrade.h"

namespace mp::server
{
namespace
{
// Перегрузка на нагрузку каждого намерения реестра: забыли - не соберётся
// (static_assert в protocol::receive).
struct IntentHandlers
{
    const ServerAuthority& server;
    CActor& actor;

    void operator()(const protocol::UseObject& msg) const
    {
        use_object(server, actor, msg);
    }

    void operator()(const protocol::DialogSelect& msg) const // net162
    {
        player_context ctx(&actor);
        talk::select(server, actor, msg.value.c_str());
    }

    void operator()(const protocol::DialogClose&) const // net162
    {
        player_context ctx(&actor);
        talk::close(server, actor);
    }

    void operator()(const protocol::TradeIntent& msg) const
    {
        trade(server, actor, msg);
    }

    void operator()(const protocol::UpgradeIntent& msg) const
    {
        upgrade::handle(server, actor, msg);
    }

    void operator()(const protocol::VehicleInput& msg) const // net255
    {
        vehicle_input(server, actor, msg);
    }

    void operator()(const protocol::TutorialIntent& msg) const // net319
    {
        present::tutorial_intent(server, actor, msg);
    }
};
} // namespace

protocol::Received on_intent(const ServerAuthority& server, CActor& actor, protocol::PlayerMsg msg, NET_Packet& packet)
{
    return protocol::receive<protocol::Side::server>(msg, packet, IntentHandlers{ server, actor });
}
} // namespace mp::server
