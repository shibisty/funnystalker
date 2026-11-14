#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net1215 (G3.1c-9): кооператив (net313) - эффект съеденного предмета для удалённого игрока уходит его клиенту.
// Механизм (CEatableItem) зовёт; тело - eatable_item_net.cpp (DOMAIN: актёр, mp-сессия, протокол).
class CEntityAlive;

namespace eatable_item_net
{
void forward_effect(CEntityAlive* entity_alive, const shared_str& section);

// net1243 (G1b.5): тела - домен (eatable_item_net.cpp), для DLL xrGameplay - через таблицу (экземпляр - механизм,
// objects/base/domain_hooks.cpp; заполняет домен при загрузке модуля); объявления выше - справочник.
struct hooks_t // net1243 (G1b.5): тела - домен (eatable_item_net.cpp) регистрирует при загрузке модуля
{
    void (*forward_effect)(CEntityAlive* entity_alive, const shared_str& section){};
};
extern XRGAMEPLAY_DATA hooks_t hooks; // экземпляр - механизм (objects/base/domain_hooks.cpp)

inline void forward_effect(CEntityAlive* entity_alive, const shared_str& section) { hooks.forward_effect(entity_alive, section); }
} // namespace eatable_item_net
