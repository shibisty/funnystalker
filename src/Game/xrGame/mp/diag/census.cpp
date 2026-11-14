// net194 (R6): перепись событий - см. census.h. Перенесено из Level.cpp и
// xrServer_process_event*.cpp (net153).
#include "StdAfx.h"
#include "objects/base/player.h" // net1182: игрок без CActor

#include "mp/diag/census.h"
#include "mp/diag/diag.h"
#include "mp/protocol/messages.h"

#include "gameplay/map/map_location.h"
#include "gameplay/map/map_manager.h"
#include "inventory/Inventory.h"
#include "items/pda/PDA.h"
#include "level/Level.h"
#include "xrMessages.h"

namespace mp::diag::census
{
pcstr event_name(u16 type)
{
    // net186: имена сообщений игрока - из реестра mp/protocol.
    if (const protocol::MsgInfo* msg = protocol::find(type))
        return msg->name;
    switch (type)
    {
    case GE_RESPAWN:                   return "respawn";
    case GE_OWNERSHIP_TAKE:            return "take";
    case GE_OWNERSHIP_TAKE_MP_FORCED:  return "take_forced";
    case GE_OWNERSHIP_REJECT:          return "reject";
    case GE_TRANSFER_AMMO:             return "transfer_ammo";
    case GE_HIT:                       return "hit";
    case GE_DIE:                       return "die";
    case GE_ASSIGN_KILLER:             return "assign_killer";
    case GE_DESTROY:                   return "destroy";
    case GE_DESTROY_REJECT:            return "destroy_reject";
    case GE_TELEPORT_OBJECT:           return "teleport";
    case GE_BUY:                       return "buy";
    case GE_INFO_TRANSFER:             return "info";
    case GE_TRADE_SELL:                return "trade_sell";
    case GE_TRADE_BUY:                 return "trade_buy";
    case GE_WPN_AMMO_ADD:              return "wpn_ammo_add";
    case GE_WPN_STATE_CHANGE:          return "wpn_state";
    case GE_ADDON_ATTACH:              return "addon_attach";
    case GE_ADDON_DETACH:              return "addon_detach";
    case GE_ADDON_CHANGE:              return "addon_change";
    case GE_INSTALL_UPGRADE:           return "upgrade";
    case GE_GRENADE_EXPLODE:           return "grenade";
    case GE_INV_ACTION:                return "inv_action";
    case GE_INV_BOX_STATUS:            return "inv_box";
    case GE_INV_OWNER_STATUS:          return "inv_owner";
    case GE_ZONE_STATE_CHANGE:         return "zone_state";
    case GE_MOVE_ACTOR:                return "move_actor";
    case GE_ACTOR_JUMPING:             return "jump";
    case GE_ACTOR_MAX_POWER:           return "max_power";
    case GE_ACTOR_MAX_HEALTH:          return "max_health";
    case GE_CHANGE_POS:                return "change_pos";
    case GE_GAME_EVENT:                return "game_event";
    case GE_CHANGE_VISUAL:             return "visual";
    case GE_MONEY:                     return "money";
    case GEG_PLAYER_ACTIVATE_SLOT:     return "p_slot";
    case GEG_PLAYER_ITEM2SLOT:         return "p_item2slot";
    case GEG_PLAYER_ITEM2BELT:         return "p_item2belt";
    case GEG_PLAYER_ITEM2RUCK:         return "p_item2ruck";
    case GEG_PLAYER_ITEM_EAT:          return "p_eat";
    case GEG_PLAYER_ITEM_SELL:         return "p_sell";
    case GEG_PLAYER_ACTIVATEARTEFACT:  return "p_artefact";
    case GEG_PLAYER_WEAPON_HIDE_STATE: return "p_wpn_hide";
    case GEG_PLAYER_DISABLE_SPRINT:    return "p_no_sprint";
    case GEG_PLAYER_ATTACH_HOLDER:     return "p_attach";
    case GEG_PLAYER_DETACH_HOLDER:     return "p_detach";
    case GEG_PLAYER_USE_BOOSTER:       return "p_booster";
    case GE_HIT_STATISTIC:             return "hit_stat";
    case GE_KILL_SOMEONE:              return "kill";
    case GE_FREEZE_OBJECT:             return "freeze";
    case GE_LAUNCH_ROCKET:             return "rocket";
    case GE_WORLD_SOUND:               return "world_sound"; // net197
    case GE_WORLD_FIRE:                return "world_fire";  // net412
    default:                           return nullptr;
    }
}

#if XR_DIAG // net750: перепись - только Debug/Mixed; event_name выше нужна всегда
namespace
{
struct Counts
{
    xr_map<u16, u32> by_type;
    u32 total{ 0 };

    void add(u16 type)
    {
        ++by_type[type];
        ++total;
    }
};

void append(string2048& out, pcstr label, const xr_map<u16, u32>& counts)
{
    string64 one;
    xr_strcat(out, label);
    xr_strcat(out, "{");
    for (const auto& [type, count] : counts)
    {
        if (pcstr name = event_name(type))
            xr_sprintf(one, "%s=%u ", name, count);
        else
            xr_sprintf(one, "#%u=%u ", u32(type), count);
        xr_strcat(out, one);
    }
    xr_strcat(out, "} ");
}

// Не чаще раза в секунду и только при изменении суммы.
struct Throttle
{
    u32 last{ 0 };
    u32 reported{ 0 };

    [[nodiscard]] bool due(u32 sum)
    {
        const u32 now = Device.dwTimeGlobal;
        if (now - last < 1000 || sum == reported)
            return false;
        last = now;
        reported = sum;
        return true;
    }
};

// ---------------------------------------------------------------- клиент

Counts s_sent, s_recv;
u32 s_unknown_dest{ 0 };
Throttle s_client_throttle;

void client_report()
{
    if (!s_client_throttle.due(s_sent.total + s_recv.total + s_unknown_dest))
        return;
    string2048 out = "";
    append(out, "sent", s_sent.by_type);
    append(out, "recv", s_recv.by_type);

    string256 inv = "";
    if (Player())
    {
        const CInventoryOwner& owner = *smart_cast<CInventoryOwner*>(Player());
        const CInventory& I = owner.inventory();
        u32 slots = 0;
        for (u16 i = I.FirstSlot(); i <= I.LastSlot(); ++i)
            if (I.ItemFromSlot(i))
                ++slots;
        // ПДА актёра: сколько контактов чувствует, сколько меток отношений
        // заведено и сколько из них актуальны (рисуются) - net154.
        u32 contacts = 0, rel_locs = 0, rel_actual = 0;
        if (CPda* pda = smart_cast<CPda*>(I.ItemFromSlot(PDA_SLOT)))
            contacts = pda->ActiveContactsNum();
        for (const SLocationKey& key : Level().MapManager().Locations())
        {
            if (smart_cast<CRelationMapLocation*>(key.location))
            {
                ++rel_locs;
                if (key.actual) // результат последнего CMapManager::Update
                    ++rel_actual;
            }
        }
        xr_sprintf(inv, "items=%u ruck=%u belt=%u slots=%u money=%u pda_contacts=%u rel_locs=%u rel_actual=%u", u32(I.m_all.size()), u32(I.m_ruck.size()),
            u32(I.m_belt.size()), slots, owner.get_money(), contacts, rel_locs, rel_actual);
    }
    log(Channel::events, "client [%s] %sunknown_dest=%u %s", OnServer() ? "host" : "client", out, s_unknown_dest, inv);
}

// ---------------------------------------------------------------- сервер

xr_map<u16, u32> s_from_clients;
u32 s_server_total{ 0 };
u32 s_no_receiver{ 0 };
u32 s_ownership[ownership_count]{};
Throttle s_server_throttle;
} // namespace

void client_sent_domain(const NET_Packet& packet)
{
    if (!enabled(Channel::events))
        return;
    // Пакет собран u_EventGen: [u16 M_EVENT][u32 time][u16 type][u16 dest].
    if (packet.B.count < 10)
        return;
    u16 msg = 0, type = 0;
    std::memcpy(&msg, packet.B.data, sizeof(msg));
    if (msg != M_EVENT)
        return;
    std::memcpy(&type, packet.B.data + 6, sizeof(type));
    s_sent.add(type);
    client_report();
}

void client_received_domain(u16 type)
{
    if (!enabled(Channel::events))
        return;
    s_recv.add(type);
    client_report();
}

void client_unknown_dest_domain()
{
    if (enabled(Channel::events))
        ++s_unknown_dest;
}

void server_event_domain(u16 type, bool has_receiver)
{
    if (!enabled(Channel::events))
        return;
    ++s_from_clients[type];
    ++s_server_total;
    if (!has_receiver)
        ++s_no_receiver;
    server_report();
}

void ownership_domain(Ownership what)
{
    if (enabled(Channel::events))
        ++s_ownership[static_cast<u8>(what)];
}

void server_report_domain()
{
    if (!enabled(Channel::events))
        return;
    const u32* o = s_ownership;
    if (!s_server_throttle.due(s_server_total + s_no_receiver + o[u8(Ownership::take)]))
        return;
    string2048 out = "";
    append(out, "from_clients", s_from_clients);
    log(Channel::events,
        "server %sno_receiver=%u | ownership: take=%u ok=%u no_parent=%u no_entity=%u parent_invalid=%u "
        "entity_invalid=%u has_parent=%u untrusted=%u dead=%u touch_reject=%u",
        out, s_no_receiver, o[u8(Ownership::take)], o[u8(Ownership::ok)], o[u8(Ownership::no_parent)], o[u8(Ownership::no_entity)],
        o[u8(Ownership::parent_invalid)], o[u8(Ownership::entity_invalid)], o[u8(Ownership::has_parent)], o[u8(Ownership::untrusted)], o[u8(Ownership::dead)],
        o[u8(Ownership::touch_reject)]);
}
// net1249 (G1b.16): регистрация тел в таблице механизма
static const bool s_census_hooks = []
{
    hooks_t& h = hooks;
    h.client_sent = &client_sent_domain;
    h.client_received = &client_received_domain;
    h.client_unknown_dest = &client_unknown_dest_domain;
    h.server_event = &server_event_domain;
    h.ownership = &ownership_domain;
    h.server_report = &server_report_domain;
    return true;
}();
#endif // XR_DIAG

} // namespace mp::diag::census
