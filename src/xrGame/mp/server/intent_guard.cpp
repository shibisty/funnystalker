// net190 (R3): проверки намерения игрока - см. intent_guard.h
#include "StdAfx.h"

#include "mp/server/intent_guard.h"
#include "mp/server/rules.h"

#include "actor/Actor.h"
#include "inventory/InventoryOwner.h"
#include "inventory/inventory_item.h"

#include <cstdarg>
#include <cstdio>

namespace mp::server
{
IntentGuard::IntentGuard(const ServerAuthority&, CActor& actor, pcstr intent) noexcept : m_actor(actor), m_intent(intent) {}

ObjectId IntentGuard::actor_id() const noexcept
{
    return object_id(m_actor.ID());
}

void IntentGuard::reject(pcstr format, ...) const
{
    string512 reason;
    va_list args;
    va_start(args, format);
    std::vsnprintf(reason, sizeof(reason), format, args);
    va_end(args);
    Msg("! mp intent %s rejected: actor #%u: %s", m_intent, u32(m_actor.ID()), reason);
}

CInventoryOwner* IntentGuard::require_talking_to(ObjectId expected) const
{
    CInventoryOwner* partner = m_actor.GetTalkPartner();
    const ObjectId partner_id = partner ? object_id(partner->object_id()) : ObjectId::none;
    if (!rules::talking_to(m_actor.IsTalking(), partner_id, expected))
    {
        reject("not talking to #%u (talking=%d, partner #%u)", u32(raw(expected)), m_actor.IsTalking() ? 1 : 0, u32(raw(partner_id)));
        return nullptr;
    }
    return partner;
}

CInventoryItem* IntentGuard::require_held_by(ObjectId item, ObjectId owner) const
{
    CInventoryItem* found = smart_cast<CInventoryItem*>(Level().Objects.net_Find(raw(item)));
    const IGameObject* parent = found ? found->object().H_Parent() : nullptr;
    const ObjectId parent_id = parent ? object_id(parent->ID()) : ObjectId::none;
    if (!found || !rules::held_by(parent_id, owner))
    {
        reject("item #%u is not in the inventory of #%u", u32(raw(item)), u32(raw(owner)));
        return nullptr;
    }
    return found;
}

CGameObject* IntentGuard::require_near(ObjectId object, float& distance) const
{
    CGameObject* found = smart_cast<CGameObject*>(Level().Objects.net_Find(raw(object)));
    if (!found)
    {
        reject("object #%u not found", u32(raw(object)));
        return nullptr;
    }
    distance = m_actor.Position().distance_to(found->Position());
    if (!rules::within_use_reach(distance, found->Radius()))
    {
        reject("[%s] #%u is too far: %.1f > %.1f", found->cName().c_str(), u32(raw(object)), distance, rules::use_reach_of(found->Radius()));
        return nullptr;
    }
    return found;
}
} // namespace mp::server
