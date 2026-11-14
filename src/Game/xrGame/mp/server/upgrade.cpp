// net190 (R3): апгрейд и ремонт у механика на сервере (net171, net173) - см.
// upgrade.h. Перенесён из remote_upgrade.cpp; проверки - IntentGuard.
#include "pch_script.h"

#include "mp/core/player_context.h"
#include "mp/core/session.h"
#include "mp/server/intent_guard.h"
#include "mp/server/upgrade.h"

#include "Engine/xrEngine/script/script_engine.hpp"
#include "actor/Actor.h"
#include "character_info.h"
#include "inventory/InventoryOwner.h"
#include "inventory/eatable_item.h"
#include "inventory/inventory_item.h"
#include "inventory/upgrades/inventory_upgrade.h"
#include "inventory/upgrades/inventory_upgrade_manager.h"
#include "inventory/upgrades/inventory_upgrade_root.h"

namespace mp::server::upgrade
{
// Как CUIActorMenu::CanUpgradeItem; заодно ставит скрипту механика и скидку
// (mechanic_name, cur_price_percent) для условий и цен ниже.
static bool can_upgrade_item(CInventoryItem& item, CInventoryOwner& mechanic)
{
    // net173: inventory_upgrades.script проверяет условия апгрейдов по
    // глобальной victim - её ставит xr_motivator при использовании любого НПС
    // любым игроком. Перед каждым расчётом - механик этого разговора.
    luabind::functor<void> need_victim;
    if (GEnv.ScriptEngine->functor("inventory_upgrades.need_victim", need_victim))
        if (CGameObject* go = smart_cast<CGameObject*>(&mechanic))
            need_victim(go->lua_game_object());
    luabind::functor<bool> funct;
    if (!GEnv.ScriptEngine->functor("inventory_upgrades.can_upgrade_item", funct))
        return false;
    return funct(item.m_section_id.c_str(), mechanic.CharacterInfo().Profile().c_str());
}

// Как CUIActorMenu::TryRepairItem.
static u8 repair_state(CInventoryItem& item, CInventoryOwner& mechanic, shared_str& question)
{
    if (item.GetCondition() > 0.99f)
        return 0;
    if (smart_cast<CEatableItem*>(&item) && !READ_IF_EXISTS(pSettings, r_bool, item.m_section_id.c_str(), "allow_repair", false))
        return 0;
    pcstr item_name = item.m_section_id.c_str();
    const shared_str partner_profile = mechanic.CharacterInfo().Profile();
    pcstr partner = partner_profile.c_str();
    luabind::functor<bool> can_f;
    luabind::functor<pcstr> question_f;
    if (!GEnv.ScriptEngine->functor("inventory_upgrades.can_repair_item", can_f) ||
        !GEnv.ScriptEngine->functor("inventory_upgrades.question_repair_item", question_f))
        return 0;
    const bool can = can_f(item_name, item.GetCondition(), partner);
    question = question_f(item_name, item.GetCondition(), can, partner);
    return can ? 1 : 2;
}

static void send_view(const ServerAuthority& server, CActor& actor, CInventoryItem& item, CInventoryOwner& mechanic)
{
    const std::optional<mp::session::Owner> owner = mp::session::owner_of(server, actor); // net187
    if (!owner)
        return;
    using namespace inventory::upgrade;
    Manager& mgr = manager();
    const bool can = can_upgrade_item(item, mechanic);
    shared_str question;
    const u8 repair = repair_state(item, mechanic, question);

    // net186: вид - mp::protocol::UpgradeView; апгрейды добавляются, пока
    // вид не перерос UpgradeView::size_budget.
    mp::protocol::UpgradeView view;
    view.item = mp::object_id(item.object_id());
    view.mechanic = mp::object_id(mechanic.object_id());
    view.can_upgrade = can;
    view.condition = item.GetCondition();
    view.repair = static_cast<mp::protocol::RepairState>(repair);
    view.repair_question = question;
    view.money = actor.get_money();
    const CInventoryItem::Upgrades_type& installed = item.upgardes();
    view.installed.assign(installed.begin(), installed.end());
    u32 view_size = mp::protocol::encoded_size(view);

    Root* root = can ? mgr.get_root(item.m_section_id) : nullptr;
    if (root)
    {
        luabind::functor<pcstr> cost_f;
        const bool has_cost = GEnv.ScriptEngine->functor("inventory_upgrades.get_upgrade_cost", cost_f);
        for (Upgrade* upgrade : root->contained_upgrades())
        {
            if (view_size > mp::protocol::UpgradeView::size_budget)
            {
                Msg("! net171 upgrade view of [%s] truncated at %u upgrades", item.m_section_id.c_str(), u32(view.upgrades.size()));
                break;
            }
            // Те же вызовы, что у окна одиночной игры (UIUpgrade::update_item,
            // UIInvUpgradeInfo::init_upgrade), в том же порядке.
            const UpgradeStateResult state = upgrade->can_install(item, false);
            shared_str prereq, cost;
            if (upgrade->is_known())
            {
                if (has_cost)
                    cost = cost_f(upgrade->section());
                if (state != result_e_installed && state != result_e_unknown)
                    prereq = upgrade->get_prerequisites();
            }
            mp::protocol::UpgradeEntry entry{ upgrade->id(), u8(state), upgrade->is_known(), prereq, cost };
            view_size += mp::protocol::encoded_size(entry);
            view.upgrades.push_back(std::move(entry));
        }
    }
    player_msg::to_client(server, owner->client, owner->actor, view);
}

void handle(const ServerAuthority& server, CActor& actor, const protocol::UpgradeIntent& msg)
{
    // Апгрейд - только у механика, с которым этот актёр сейчас говорит, и
    // только своего предмета.
    const IntentGuard guard(server, actor, "upgrade");
    CInventoryOwner* mechanic = guard.require_talking_to(msg.mechanic);
    if (!mechanic)
        return;
    if (!mechanic->SpecificCharacter().upgrade_mechanic())
    {
        guard.reject("#%u is not a mechanic", u32(raw(msg.mechanic)));
        return;
    }
    CInventoryItem* item = guard.require_held_by(msg.item, guard.actor_id());
    if (!item)
        return;

    const u16 item_id = raw(msg.item);
    player_context ctx(&actor);
    using namespace inventory::upgrade;
    Manager& mgr = manager();
    switch (msg.op)
    {
    case protocol::UpgradeOp::query: break;
    case protocol::UpgradeOp::install:
    {
        shared_str upgrade_id = msg.upgrade;
        bool ok = false;
        Root* root = mgr.get_root(item->m_section_id);
        // Проверки, которые у Manager::upgrade_verify только VERIFY (в Release
        // пусты): неизвестный клиенту id не должен дойти до разыменования.
        if (can_upgrade_item(*item, *mechanic) && root && mgr.get_upgrade(upgrade_id) && root->contain_upgrade(upgrade_id))
        {
            ok = mgr.upgrade_install(*item, upgrade_id, false);
            if (ok)
            {
                // Alundaio: как CUIInventoryUpgradeWnd::OnMesBoxYes
                luabind::functor<void> funct;
                if (GEnv.ScriptEngine->functor("inventory_upgrades.effect_upgrade_item", funct))
                    funct(item->cast_game_object()->lua_game_object(), upgrade_id.c_str());
            }
        }
        DiagMsg("~ net171 upgrade: [%s] item [%s] #%u + [%s] %s, money %u", actor.Name(), item->m_section_id.c_str(), u32(item_id), upgrade_id.c_str(),
            ok ? "installed" : "refused", actor.get_money());
        break;
    }
    case protocol::UpgradeOp::repair:
    {
        shared_str question;
        const float condition = item->GetCondition();
        const bool ok = repair_state(*item, *mechanic, question) == 1;
        if (ok)
        {
            // Как CUIActorMenu::RepairEffect_CurItem
            luabind::functor<void> funct;
            if (GEnv.ScriptEngine->functor("inventory_upgrades.effect_repair_item", funct))
                funct(item->m_section_id.c_str(), condition);
            item->SetCondition(1.0f);
        }
        DiagMsg("~ net171 repair: [%s] item [%s] #%u condition %.2f %s, money %u", actor.Name(), item->m_section_id.c_str(), u32(item_id), condition,
            ok ? "repaired" : "refused", actor.get_money());
        break;
    }
    }
    send_view(server, actor, *item, *mechanic);
}
} // namespace mp::server::upgrade
