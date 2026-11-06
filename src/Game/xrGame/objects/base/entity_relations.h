#pragma once
// net1220 (G3.1c-13): отношения (RELATION_REGISTRY - домен) по событиям живого существа: атака, убийство.
// CEntityAlive (механизм) зовёт; тела - entity_relations.cpp (DOMAIN).
class CEntityAlive;
class CInventoryOwner;

namespace entity_relations
{
void on_attack(CEntityAlive* attacker, CEntityAlive* victim, float damage); // FightRegister + ATTACK
void on_kill(CEntityAlive* killer, CEntityAlive* victim); // KILL
// net1224: отношение персонажа к другому по реестру (eRelationTypeDummy - нет записи); снос записей A-Life-объекта
ALife::ERelationType relation_type(const CInventoryOwner* from, const CInventoryOwner* to);
void clear(u16 id);
} // namespace entity_relations
