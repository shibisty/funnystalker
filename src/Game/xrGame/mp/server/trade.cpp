// net190 (R3): сделка игрока на сервере (net166) - из CActor::OnEvent. См.
// CTrade::TransferItem: у клиента сделку проводит сервер.
#include "StdAfx.h"

#include "mp/core/player_context.h"
#include "mp/server/intent_guard.h"
#include "mp/server/intents.h"
#include "mp/server/rules.h"

#include "actor/Actor.h"
#include "inventory/InventoryOwner.h"
#include "inventory/inventory_item.h"
#include "trade/trade.h"

namespace mp::server
{
void trade(const ServerAuthority& server, CActor& actor, const protocol::TradeIntent& msg)
{
    const IntentGuard guard(server, actor, "trade");
    // Сделка - только между этим актёром и его собеседником.
    CInventoryOwner* talk_partner = actor.GetTalkPartner();
    const ObjectId partner_id = talk_partner ? object_id(talk_partner->object_id()) : ObjectId::none;
    if (!rules::trade_parties_valid(guard.actor_id(), msg.this_id, msg.partner_id, actor.IsTalking(), partner_id))
    {
        guard.reject("this #%u partner #%u, talking=%d, talk partner #%u", u32(raw(msg.this_id)), u32(raw(msg.partner_id)), actor.IsTalking() ? 1 : 0,
            u32(raw(partner_id)));
        return;
    }
    CInventoryOwner* this_owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(raw(msg.this_id)));
    CInventoryOwner* partner_owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(raw(msg.partner_id)));
    if (!this_owner || !partner_owner)
    {
        guard.reject("trade party not found (this #%u, partner #%u)", u32(raw(msg.this_id)), u32(raw(msg.partner_id)));
        return;
    }
    CTrade* deal = this_owner->GetTrade();
    if (deal->pPartner.inv_owner != partner_owner)
        deal->StartTradeEx(partner_owner);

    player_context ctx(&actor);
    switch (msg.op)
    {
    case protocol::TradeOp::summary: // итог сделки: колбэк торговца для скриптов
        deal->OnPerformTrade(msg.money_get, msg.money_put);
        return;
    case protocol::TradeOp::transfer: break;
    }

    // Перевод предмета: pThis покупает (buying) - предмет у pPartner, иначе у pThis.
    const bool buying = msg.buying;
    const bool free = msg.for_free;
    CInventoryOwner* seller = buying ? partner_owner : this_owner;
    CInventoryOwner* buyer = buying ? this_owner : partner_owner;
    CInventoryItem* item = guard.require_held_by(msg.item, object_id(seller->object_id()));
    if (!item)
        return;
    const u32 price = deal->GetItemPrice(item, buying, free);
    if (!rules::can_afford(buyer->get_money(), price, free, buyer->InfinitiveMoney()))
    {
        guard.reject("[%s] can't afford [%s] (%u > %u)", buyer->Name(), item->object().cName().c_str(), price, buyer->get_money());
        return;
    }
    deal->TransferItem(item, buying, free);
    this_owner->set_money(this_owner->get_money(), true);
    partner_owner->set_money(partner_owner->get_money(), true);
    DiagMsg("~ net166 trade: [%s] -> [%s] item [%s] price %u, money %u/%u", seller->Name(), buyer->Name(), item->object().cName().c_str(), price,
        this_owner->get_money(), partner_owner->get_money());
}
} // namespace mp::server
