#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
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

// net1243 (G1b.5): тела - домен (entity_relations.cpp), для DLL xrGameplay - через таблицу (экземпляр - механизм,
// objects/base/domain_hooks.cpp; заполняет домен при загрузке модуля); объявления выше - справочник.
struct hooks_t // net1243 (G1b.5): тела - домен (entity_relations.cpp) регистрирует при загрузке модуля
{
    void (*on_attack)(CEntityAlive* attacker, CEntityAlive* victim, float damage){};
    void (*on_kill)(CEntityAlive* killer, CEntityAlive* victim){};
    ALife::ERelationType (*relation_type)(const CInventoryOwner* from, const CInventoryOwner* to){};
    void (*clear)(u16 id){};
};
extern XRGAMEPLAY_DATA hooks_t hooks; // экземпляр - механизм (objects/base/domain_hooks.cpp)

inline void on_attack(CEntityAlive* attacker, CEntityAlive* victim, float damage) { hooks.on_attack(attacker, victim, damage); }
inline void on_kill(CEntityAlive* killer, CEntityAlive* victim) { hooks.on_kill(killer, victim); }
inline ALife::ERelationType relation_type(const CInventoryOwner* from, const CInventoryOwner* to) { return hooks.relation_type(from, to); }
inline void clear(u16 id) { hooks.clear(id); }
} // namespace entity_relations
