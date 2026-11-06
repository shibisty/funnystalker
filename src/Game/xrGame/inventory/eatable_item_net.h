#pragma once
// net1215 (G3.1c-9): кооператив (net313) - эффект съеденного предмета для удалённого игрока уходит его клиенту.
// Механизм (CEatableItem) зовёт; тело - eatable_item_net.cpp (DOMAIN: актёр, mp-сессия, протокол).
class CEntityAlive;

namespace eatable_item_net
{
void forward_effect(CEntityAlive* entity_alive, const shared_str& section);
} // namespace eatable_item_net
