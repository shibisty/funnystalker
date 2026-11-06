// net192 (R4): окно разговора клиента - см. talk.h. apply_view перенесён из
// actor_communication.cpp (net162, net166) без изменения логики.
#include "StdAfx.h"

#include "actor/player_msg.h"
#include "mp/client/talk.h"

#include "actor/Actor.h"
#include "inventory/InventoryOwner.h"
#include "ui/UITalkWnd.h"
#include "ui/game/UIGameSP.h"

namespace mp::client::talk
{
void apply_view(const ClientView&, CActor& actor, const protocol::DialogView& v)
{
    CUIGameSP* ui = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (!ui)
        return;
    if (!v.open)
    {
        ui->TalkMenu->RemoteClose();
        return;
    }
    const u16 partner_id = raw(v.partner);
    const bool disable_break = v.no_break;

    CUITalkWnd::SRemoteView view;
    view.topic = v.topic;
    for (const protocol::TalkLine& line : v.answers)
        view.answers.push_back({ line.is_me, line.speaker, line.text });
    for (const protocol::TalkOption& option : v.options)
        view.options.push_back({ option.text, option.value, option.finalizer });
    CInventoryOwner* partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(partner_id));
    if (!partner)
    {
        Msg("! net162 talk view: partner #%u not found on client", u32(partner_id));
        return;
    }
    // net166: разрешение торговли на клиенте - как на сервере (окно торговли
    // проверяет его у обоих).
    if (v.trade)
        partner->EnableTrade();
    else
        partner->DisableTrade();
    view.trade = v.trade;
    view.mechanic = v.mechanic;
    ui->TalkMenu->RemoteApply(&actor, partner, disable_break, view);
}

void select(const ClientView& client, const CActor& actor, const shared_str& value)
{
    player_msg::to_server(client, actor.ID(), protocol::DialogSelect{ value });
}

void close(const ClientView& client, const CActor& actor)
{
    player_msg::to_server(client, actor.ID(), protocol::DialogClose{});
}
} // namespace mp::client::talk
