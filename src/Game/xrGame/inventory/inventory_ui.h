#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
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

// net1243 (G1b.5): тела - домен (inventory_ui.cpp), для DLL xrGameplay - через таблицу (экземпляр - механизм,
// objects/base/domain_hooks.cpp; заполняет домен при загрузке модуля); объявления выше - справочник.
struct hooks_t // net1243 (G1b.5): тела - домен (inventory_ui.cpp) регистрирует при загрузке модуля
{
    void (*on_take)(CInventoryOwner* owner, CInventoryItem* item){};
    void (*on_reject)(CInventoryOwner* owner, CInventoryItem* item){};
    void (*on_eaten)(bool refresh_cell){};
    bool (*free_room_in_belt)(xr_vector<CInventoryItem*>& belt, CInventoryItem* item, int width, int height){};
};
extern XRGAMEPLAY_DATA hooks_t hooks; // экземпляр - механизм (objects/base/domain_hooks.cpp)

inline void on_take(CInventoryOwner* owner, CInventoryItem* item) { hooks.on_take(owner, item); }
inline void on_reject(CInventoryOwner* owner, CInventoryItem* item) { hooks.on_reject(owner, item); }
inline void on_eaten(bool refresh_cell) { hooks.on_eaten(refresh_cell); }
inline bool free_room_in_belt(xr_vector<CInventoryItem*>& belt, CInventoryItem* item, int width, int height) { return hooks.free_room_in_belt(belt, item, width, height); }
} // namespace inventory_ui
