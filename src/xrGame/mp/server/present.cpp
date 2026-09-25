// net190 (R3): «вид игрока» от скрипта сервера - см. present.h
#include "StdAfx.h"

#include "mp/core/player_context.h"
#include "mp/core/session.h"
#include "mp/server/present.h"

#include "Actor.h"

namespace mp::server::present
{
void to_owner(const ServerAuthority& server, CActor& actor, const protocol::PresentCmd& cmd)
{
    session::send_to_owner(server, actor, cmd);
}

void to_acting(const ServerAuthority& server, const protocol::PresentCmd& cmd)
{
    CActor* target = player_context::acting();
    if (!target)
        target = Actor();
    if (target)
        to_owner(server, *target, cmd);
}

void actor_position(const ServerAuthority& server, CActor& actor, const Fvector& pos)
{
    to_owner(server, actor, protocol::PresentCmd{ .op = protocol::PresentOp::set_actor_position, .pos = pos });
}

void actor_direction(const ServerAuthority& server, CActor& actor, float dir)
{
    to_owner(server, actor, protocol::PresentCmd{ .op = protocol::PresentOp::set_actor_direction, .f1 = dir });
}
} // namespace mp::server::present
