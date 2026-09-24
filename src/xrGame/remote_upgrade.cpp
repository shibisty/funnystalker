// net171 (шаг 17.4c): апгрейд и ремонт у механика через сервер - см. remote_upgrade.h
#include "pch_script.h"
#include "remote_upgrade.h"
#include "Actor.h"
#include "Level.h"
#include "xrServer.h"
#include "xrServerEntities/xrMessages.h"
#include "inventory_item.h"
#include "InventoryOwner.h"
#include "eatable_item.h"
#include "character_info.h"
#include "inventory_upgrade_manager.h"
#include "inventory_upgrade.h"
#include "inventory_upgrade_root.h"
#include "player_context.h"
#include "UIGameCustom.h"
#include "ui/UIActorMenu.h"
#include "xrScriptEngine/script_engine.hpp"

namespace remote_upgrade
{
enum : u8
{
    opQuery = 0,
    opInstall = 1,
    opRepair = 2,
    opView = 0x80,
};

static constexpr u32 view_size_limit = 12 * 1024;

// ---------------------------------------------------------------- клиент

static xr_map<u16, SView> s_views;
static xr_set<u16> s_installed;
static u16 s_mechanic = u16(-1);

bool remote() { return g_pGameLevel && Level().IsPuppetClient(); }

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

static void send_intent(u8 op, u16 item, pcstr upgrade)
{
    CActor* actor = Actor();
    if (!actor || s_mechanic == u16(-1))
        return;
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_PLAYER_UPGRADE, actor->ID());
    P.w_u8(op);
    P.w_u16(item);
    P.w_u16(s_mechanic);
    if (op == opInstall)
        P.w_stringZ(upgrade ? upgrade : "");
    CGameObject::u_EventSend(P);
}

void request(u16 item) { send_intent(opQuery, item, nullptr); }

void install(u16 item, pcstr upgrade)
{
    s_installed.insert(item);
    send_intent(opInstall, item, upgrade);
}

void repair(u16 item) { send_intent(opRepair, item, nullptr); }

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

bool take_installed(u16 item) { return s_installed.erase(item) != 0; }

void client_apply(CActor& actor, NET_Packet& P)
{
    if (P.r_u8() != opView)
        return;
    SView v;
    v.item = P.r_u16();
    v.mechanic = P.r_u16();
    v.can_upgrade = P.r_u8() != 0;
    v.condition = P.r_float();
    v.repair = P.r_u8();
    P.r_stringZ(v.repair_question);
    const u32 money = P.r_u32();
    xr_vector<shared_str> installed(P.r_u16());
    for (shared_str& id : installed)
        P.r_stringZ(id);
    v.upgrades.resize(P.r_u16());
    for (SUpgrade& u : v.upgrades)
    {
        P.r_stringZ(u.id);
        u.state = P.r_u8();
        u.known = P.r_u8() != 0;
        P.r_stringZ(u.prereq);
        P.r_stringZ(u.cost);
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

    Msg("~ net171 upgrade view <- item #%u mechanic #%u can=%d upgrades=%u installed=%u repair=%u money=%u",
        u32(v.item), u32(v.mechanic), v.can_upgrade ? 1 : 0, u32(v.upgrades.size()), u32(installed.size()),
        u32(v.repair), money);

    const u16 item_id = v.item;
    s_views[item_id] = std::move(v);

    if (CUIGameCustom* ui = CurrentGameUI())
        ui->GetActorMenu().RemoteUpgradeRefresh(item_id);
}

// ---------------------------------------------------------------- сервер

static xrClientData* owner_client(CActor& actor)
{
    if (!OnServer() || !Level().Server)
        return nullptr;
    CSE_Abstract* e = Level().Server->ID_to_entity(actor.ID());
    if (!e || !e->owner || e->owner == Level().Server->GetServerClient())
        return nullptr;
    return e->owner;
}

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
    if (smart_cast<CEatableItem*>(&item) &&
        !READ_IF_EXISTS(pSettings, r_bool, item.m_section_id.c_str(), "allow_repair", false))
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

static void send_view(CActor& actor, CInventoryItem& item, CInventoryOwner& mechanic)
{
    xrClientData* cl = owner_client(actor);
    if (!cl)
        return;
    using namespace inventory::upgrade;
    Manager& mgr = manager();
    const bool can = can_upgrade_item(item, mechanic);
    shared_str question;
    const u8 repair = repair_state(item, mechanic, question);

    NET_Packet P;
    CGameObject::u_EventGen(P, GE_PLAYER_UPGRADE, actor.ID());
    P.w_u8(opView);
    P.w_u16(item.object_id());
    P.w_u16(mechanic.object_id());
    P.w_u8(can ? 1 : 0);
    P.w_float(item.GetCondition());
    P.w_u8(repair);
    P.w_stringZ(question);
    P.w_u32(actor.get_money());
    const CInventoryItem::Upgrades_type& installed = item.upgardes();
    P.w_u16(u16(installed.size()));
    for (const shared_str& id : installed)
        P.w_stringZ(id);

    const u32 count_pos = P.w_tell();
    u16 count = 0;
    P.w_u16(count);
    Root* root = can ? mgr.get_root(item.m_section_id) : nullptr;
    if (root)
    {
        luabind::functor<pcstr> cost_f;
        const bool has_cost = GEnv.ScriptEngine->functor("inventory_upgrades.get_upgrade_cost", cost_f);
        for (Upgrade* upgrade : root->contained_upgrades())
        {
            if (P.w_tell() > view_size_limit)
            {
                Msg("! net171 upgrade view of [%s] truncated at %u upgrades", item.m_section_id.c_str(), u32(count));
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
            P.w_stringZ(upgrade->id());
            P.w_u8(u8(state));
            P.w_u8(upgrade->is_known() ? 1 : 0);
            P.w_stringZ(prereq);
            P.w_stringZ(cost);
            ++count;
        }
    }
    P.w_seek(count_pos, &count, sizeof(count));
    Level().Server->SendTo(cl->ID, P, net_flags(TRUE, TRUE));
}

void server_handle(CActor& actor, NET_Packet& P)
{
    const u8 op = P.r_u8();
    const u16 item_id = P.r_u16();
    const u16 mechanic_id = P.r_u16();
    shared_str upgrade_id;
    if (op == opInstall)
        P.r_stringZ(upgrade_id);

    // Апгрейд - только у механика, с которым этот актёр сейчас говорит, и
    // только своего предмета.
    CInventoryOwner* mechanic = actor.GetTalkPartner();
    if (!actor.IsTalking() || !mechanic || mechanic->object_id() != mechanic_id ||
        !mechanic->SpecificCharacter().upgrade_mechanic())
    {
        Msg("! net171 upgrade rejected: actor #%u is not talking to mechanic #%u", u32(actor.ID()), u32(mechanic_id));
        return;
    }
    CInventoryItem* item = smart_cast<CInventoryItem*>(Level().Objects.net_Find(item_id));
    if (!item || !item->object().H_Parent() || item->object().H_Parent()->ID() != actor.ID())
    {
        Msg("! net171 upgrade rejected: item #%u is not in the inventory of actor #%u", u32(item_id),
            u32(actor.ID()));
        return;
    }

    player_context ctx(&actor);
    using namespace inventory::upgrade;
    Manager& mgr = manager();
    if (op == opInstall)
    {
        bool ok = false;
        Root* root = mgr.get_root(item->m_section_id);
        // Проверки, которые у Manager::upgrade_verify только VERIFY (в Release
        // пусты): неизвестный клиенту id не должен дойти до разыменования.
        if (can_upgrade_item(*item, *mechanic) && root && mgr.get_upgrade(upgrade_id) &&
            root->contain_upgrade(upgrade_id))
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
        Msg("~ net171 upgrade: [%s] item [%s] #%u + [%s] %s, money %u", actor.Name(), item->m_section_id.c_str(),
            u32(item_id), upgrade_id.c_str(), ok ? "installed" : "refused", actor.get_money());
    }
    else if (op == opRepair)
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
        Msg("~ net171 repair: [%s] item [%s] #%u condition %.2f %s, money %u", actor.Name(),
            item->m_section_id.c_str(), u32(item_id), condition, ok ? "repaired" : "refused", actor.get_money());
    }
    send_view(actor, *item, *mechanic);
}
} // namespace remote_upgrade
