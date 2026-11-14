// net1218 (G3.1c-12): уведомления окна актёра от инвентаря - домен.
#include "pch_script.h"
#include "inventory_ui.h"
#include "InventoryOwner.h"
#include "inventory_item.h"
#include "level/Level.h"
#include "ui/game/UIGameCustom.h"
#include "ui/UIActorMenu.h"
#include "ui/UIInventoryUtilities.h"
#include "xrMessages.h"

namespace inventory_ui::impl // net1243: тела таблицы inventory_ui::hooks (регистрация - ниже)
{
void on_take(CInventoryOwner* owner, CInventoryItem* item)
{
    if (!CurrentGameUI())
        return;
    IGameObject* pActor_owner = smart_cast<IGameObject*>(owner);
    if (Level().CurrentViewEntity() == pActor_owner)
    {
        CurrentGameUI()->OnInventoryAction(item, GE_OWNERSHIP_TAKE);
    }
    else if (CurrentGameUI()->GetActorMenu().GetMenuMode() == mmDeadBodySearch)
    {
        if (owner == CurrentGameUI()->GetActorMenu().GetPartner())
            CurrentGameUI()->OnInventoryAction(item, GE_OWNERSHIP_TAKE);
    }
}

void on_reject(CInventoryOwner* owner, CInventoryItem* item)
{
    if (!CurrentGameUI())
        return;
    IGameObject* pActor_owner = smart_cast<IGameObject*>(owner);
    if (Level().CurrentViewEntity() == pActor_owner)
        CurrentGameUI()->OnInventoryAction(item, GE_OWNERSHIP_REJECT);
}

void on_eaten(bool refresh_cell)
{
    if (refresh_cell)
        CurrentGameUI()->GetActorMenu().RefreshCurrentItemCell();
    CurrentGameUI()->GetActorMenu().SetCurrentItem(nullptr);
}

bool free_room_in_belt(xr_vector<CInventoryItem*>& belt, CInventoryItem* item, int width, int height)
{
    return InventoryUtilities::FreeRoom_inBelt(belt, item, width, height);
}
} // namespace inventory_ui::impl

static const bool s_inventory_ui_hooks = [] // net1243 (G1b.5): регистрация тел в таблице механизма
{
    inventory_ui::hooks_t& h = inventory_ui::hooks;
    h.on_take = &inventory_ui::impl::on_take;
    h.on_reject = &inventory_ui::impl::on_reject;
    h.on_eaten = &inventory_ui::impl::on_eaten;
    h.free_room_in_belt = &inventory_ui::impl::free_room_in_belt;
    return true;
}();
