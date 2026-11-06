#pragma once
// net1218 (G3.1c-12): инвентарь (механизм) сообщает окну актёра (домен) - без классов UI. Тела - inventory_ui.cpp
// (DOMAIN): CurrentGameUI, меню актёра (обыск трупа), раскладка пояса (InventoryUtilities).
class CInventoryOwner;
class CInventoryItem;

namespace inventory_ui
{
void on_take(CInventoryOwner* owner, CInventoryItem* item); // предмет взят: своё окно или обыск этого трупа
void on_reject(CInventoryOwner* owner, CInventoryItem* item); // предмет выброшен (своё окно)
void on_eaten(bool refresh_cell); // съеден игроком: обновить ячейку, снять выделение
bool free_room_in_belt(xr_vector<CInventoryItem*>& belt, CInventoryItem* item, int width, int height);
} // namespace inventory_ui
