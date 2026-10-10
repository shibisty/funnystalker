// net192 (R4): окно апгрейда на клиенте - см. upgrade.h. Перенесено из
// remote_upgrade.cpp (net171) без изменения логики.
#include "StdAfx.h"

#include "actor/player_msg.h"
#include "mp/client/upgrade.h"

#include "actor/Actor.h"
#include "inventory/InventoryOwner.h"
#include "inventory/inventory_item.h"
#include "ui/UIActorMenu.h"
#include "ui/game/UIGameCustom.h"

namespace mp::client::upgrade
{
using protocol::UpgradeOp;

static xr_map<u16, SView> s_views;
static xr_set<u16> s_installed;
static u16 s_mechanic = u16(-1);

bool active()
{
    return current_role() == Role::client;
}

void begin(u16 mechanic)
{
    s_views.clear();
    s_installed.clear();
    s_mechanic = mechanic;
}

void reset()
{
    s_views.clear();
    s_installed.clear();
    s_mechanic = u16(-1);
}

static void send_intent(UpgradeOp op, u16 item, pcstr upgrade)
{
    CActor* actor = Actor();
    const std::optional<ClientView> client = as_client();
    if (!actor || !client || s_mechanic == u16(-1))
        return;
    protocol::UpgradeIntent intent;
    intent.op = op;
    intent.item = object_id(item);
    intent.mechanic = object_id(s_mechanic);
    if (op == UpgradeOp::install)
        intent.upgrade = upgrade ? upgrade : "";
    player_msg::to_server(*client, actor->ID(), intent);
}

void request(u16 item)
{
    send_intent(UpgradeOp::query, item, nullptr);
}

void install(u16 item, pcstr upgrade)
{
    s_installed.insert(item);
    send_intent(UpgradeOp::install, item, upgrade);
}

void repair(u16 item)
{
    send_intent(UpgradeOp::repair, item, nullptr);
}

const SView* view(u16 item)
{
    const auto it = s_views.find(item);
    return it != s_views.end() ? &it->second : nullptr;
}

const SUpgrade* find(u16 item, const shared_str& upgrade)
{
    const SView* v = view(item);
    if (!v)
        return nullptr;
    for (const SUpgrade& u : v->upgrades)
        if (u.id._get() == upgrade._get())
            return &u;
    return nullptr;
}

bool take_installed(u16 item)
{
    return s_installed.erase(item) != 0;
}

void apply(const ClientView&, CActor& actor, const protocol::UpgradeView& msg)
{
    SView v;
    v.item = raw(msg.item);
    v.mechanic = raw(msg.mechanic);
    v.can_upgrade = msg.can_upgrade;
    v.condition = msg.condition;
    v.repair = static_cast<u8>(msg.repair);
    v.repair_question = msg.repair_question;
    const u32 money = msg.money;
    const xr_vector<shared_str>& installed = msg.installed;
    v.upgrades.reserve(msg.upgrades.size());
    for (const protocol::UpgradeEntry& e : msg.upgrades)
    {
        SUpgrade u;
        u.id = e.id;
        u.state = e.state;
        u.known = e.known;
        u.prereq = e.prereq;
        u.cost = e.cost;
        v.upgrades.push_back(u);
    }

    // Деньги и предмет - как у сервера сейчас, не дожидаясь проекции ПДА и
    // рассылки GE_INSTALL_UPGRADE (вид может прийти раньше неё).
    actor.set_money(money, false);
    if (CInventoryItem* item = smart_cast<CInventoryItem*>(Level().Objects.net_Find(v.item)))
    {
        item->SetCondition(v.condition);
        for (const shared_str& id : installed)
            item->net_install_upgrade(id);
    }

    DiagMsg("~ net171 upgrade view <- item #%u mechanic #%u can=%d upgrades=%u installed=%u repair=%u money=%u", u32(v.item), u32(v.mechanic),
        v.can_upgrade ? 1 : 0, u32(v.upgrades.size()), u32(installed.size()), u32(v.repair), money);

    const u16 item_id = v.item;
    s_views[item_id] = std::move(v);

    if (CUIGameCustom* ui = CurrentGameUI())
        ui->GetActorMenu().RemoteUpgradeRefresh(item_id);
}
} // namespace mp::client::upgrade
