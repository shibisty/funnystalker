// net1220 (G3.1c-13): отношения по событиям живого существа - домен.
#include "pch_script.h"
#include "entity_relations.h"
#include "entity_alive.h"
#include "gameplay/relations/relation_registry.h"
#include "inventory/InventoryOwner.h"

namespace entity_relations
{
void on_attack(CEntityAlive* attacker, CEntityAlive* victim, float damage)
{
    RELATION_REGISTRY().FightRegister(attacker->ID(), victim->ID(), victim->tfGetRelationType(attacker), damage);
    RELATION_REGISTRY().Action(attacker, victim, RELATION_REGISTRY::ATTACK);
}

void on_kill(CEntityAlive* killer, CEntityAlive* victim) { RELATION_REGISTRY().Action(killer, victim, RELATION_REGISTRY::KILL); }
ALife::ERelationType relation_type(const CInventoryOwner* from, const CInventoryOwner* to)
{
    return RELATION_REGISTRY().GetRelationType(from, to);
}
void clear(u16 id) { RELATION_REGISTRY().ClearRelations(id); }
} // namespace entity_relations
