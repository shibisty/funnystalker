// net187 (R2): клиент <-> актёр на сервере - см. session.h
#include "StdAfx.h"
#include "mp/core/session.h"

#ifdef _MSC_VER
#    pragma warning(push, 2) // заголовки движка - на его уровне предупреждений
#endif
#include "actor/Actor.h"
#include "server/xrServer.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

namespace mp::session
{
std::optional<Owner> owner_of(const ServerAuthority&, const CActor& actor)
{
    xrServer* server = Level().Server;
    if (!server)
        return std::nullopt;
    const u16 id = actor.ID();
    CSE_Abstract* entity = server->ID_to_entity(id);
    if (!entity || !entity->owner || entity->owner == server->GetServerClient())
        return std::nullopt;
    return Owner{ entity->owner->ID, id };
}
} // namespace mp::session
