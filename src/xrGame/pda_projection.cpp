// net163 (шаг 17.5): ПДА игрока - проекция состояния сервера. См. pda_projection.h.
#include "pch_script.h"
#include "pda_projection.h"
#include "Actor.h"
#include "Level.h"
#include "xrServer.h"
#include "xrServerEntities/xrMessages.h"
#include "GametaskManager.h"
#include "GameTask.h"
#include "map_manager.h"
#include "map_location.h"
#include "map_location_defs.h"
#include "game_news.h"
#include "alife_registry_wrappers.h"
#include "Common/object_broker.h"
#include "UIGameCustom.h" // net164: UpdatePda
#include "trade.h" // net167
#include "Inventory.h" // net167
#include "player_context.h" // net167
#include "xrScriptEngine/script_engine.hpp" // net169

namespace pda_projection
{
enum ESection : u8
{
    eSectionMap = 0,   // состав меток: id, тип, подсказка, флаги, задание, уровень (+ позиции)
    eSectionTasks = 1, // задания по одному: [u32 размер][CGameTask::save]
    eSectionNews = 2,  // новости добавкой
    eSectionPos = 3,   // net164: только позиции меток, квантованные до 2 м
    eSectionPlayer = 4, // net166: деньги актёра и собеседника
    eSectionTrade = 5,  // net167: цены предметов у собеседника, пока идёт разговор
    eSectionStats = 6,  // net169: вкладка статистики ПДА (значения Lua хоста)
    eSectionCount
};
static pcstr section_name(u8 s)
{
    switch (s)
    {
    case eSectionMap: return "map";
    case eSectionTasks: return "tasks";
    case eSectionNews: return "news";
    case eSectionPos: return "pos";
    case eSectionPlayer: return "player";
    case eSectionTrade: return "trade";
    case eSectionStats: return "stats";
    default: return "?";
    }
}

static constexpr u32 s_period_ms = 500;
static constexpr u32 s_chunk_bytes = 12 * 1024;
static constexpr u32 s_news_per_send = 32;

// ---------------------------------------------------------------- сервер

static ClientID s_client{};
static u32 s_crc[eSectionCount]{};
static bool s_sent[eSectionCount]{};
static u32 s_news_sent{0};
static u32 s_last_check{0};

static xrClientData* owner_client(CActor& actor)
{
    if (!OnServer() || !Level().Server)
        return nullptr;
    CSE_Abstract* e = Level().Server->ID_to_entity(actor.ID());
    if (!e || !e->owner || e->owner == Level().Server->GetServerClient())
        return nullptr;
    return e->owner;
}

static void send_section(CActor& actor, xrClientData* cl, u8 section, const u8* data, u32 size)
{
    const u32 chunks = std::max<u32>(1, (size + s_chunk_bytes - 1) / s_chunk_bytes);
    for (u32 chunk = 0; chunk < chunks; ++chunk)
    {
        const u32 offset = chunk * s_chunk_bytes;
        const u32 len = std::min<u32>(s_chunk_bytes, size - std::min(size, offset));
        NET_Packet P;
        CGameObject::u_EventGen(P, GE_PLAYER_PDA_STATE, actor.ID());
        P.w_u8(section);
        P.w_u16(u16(chunk));
        P.w_u16(u16(chunks));
        P.w_u32(size);
        P.w_u16(u16(len));
        if (len)
            P.w(data + offset, len);
        Level().Server->SendTo(cl->ID, P, net_flags(TRUE, TRUE));
    }
    Msg("~ net163 pda -> client 0x%08x: section=%s bytes=%u chunks=%u", cl->ID.value(), section_name(section), size,
        chunks);
}

// crc_source - по чему решать «изменилось ли»; w - что слать. net164: для меток
// это разные вещи - позиции живых НПС меняются каждый кадр, и состав меток
// (а за ним задания) пересоздавался у клиента дважды в секунду, UI держал
// указатели на удалённые задания - вылет в UITaskListWndItem::update_view.
static void check_section(CActor& actor, xrClientData* cl, u8 section, CMemoryWriter& w, CMemoryWriter* crc_source = nullptr)
{
    CMemoryWriter& c = crc_source ? *crc_source : w;
    const u32 crc = c.size() ? crc32(c.pointer(), u32(c.size())) : 0;
    if (s_sent[section] && crc == s_crc[section])
        return;
    s_sent[section] = true;
    s_crc[section] = crc;
    send_section(actor, cl, section, w.pointer(), u32(w.size()));
}

// net169: вкладка статистики. Окно (CUIRankingWnd, CUIAchievements) зовёт
// pda.get_stat(i), pda.get_monster_back/icon, pda.get_favorite_weapon и
// функторы достижений - всё читает xr_statistic и db.actor, то есть живёт в
// Lua сервера. Сервер зовёт их сам и шлёт готовые значения.
static void write_stats(CMemoryWriter& w)
{
    xr_vector<xr_string> stats;
    luabind::functor<luabind::object> get_stat;
    if (GEnv.ScriptEngine->functor("pda.get_stat", get_stat))
    {
        for (int i = 0; i < 32; ++i)
        {
            try
            {
                luabind::object value = get_stat(i);
                if (!value.is_valid() || luabind::type(value) != LUA_TSTRING)
                    break;
                stats.emplace_back(luabind::object_cast<pcstr>(value));
            }
            catch (...)
            {
                break;
            }
        }
    }
    w.w_u8(u8(stats.size()));
    for (const xr_string& str : stats)
        w.w_stringZ(str.c_str());

    for (pcstr name : {"pda.get_monster_back", "pda.get_monster_icon", "pda.get_favorite_weapon"})
    {
        luabind::functor<pcstr> f;
        pcstr value = "";
        if (GEnv.ScriptEngine->functor(name, f))
        {
            try
            {
                value = f();
            }
            catch (...)
            {
                value = "";
            }
        }
        w.w_stringZ(value ? value : "");
    }

    xr_vector<std::pair<shared_str, bool>> achievements;
    if (pSettings->section_exist("achievements"))
    {
        for (const auto& item : pSettings->r_section("achievements").Data)
        {
            if (!pSettings->section_exist(item.first) || !pSettings->line_exist(item.first, "functor"))
                continue;
            pcstr functor_name = pSettings->r_string(item.first, "functor");
            luabind::functor<bool> f;
            bool value = false;
            if (GEnv.ScriptEngine->functor(functor_name, f))
            {
                try
                {
                    value = f();
                }
                catch (...)
                {
                    value = false;
                }
            }
            achievements.emplace_back(functor_name, value);
        }
    }
    w.w_u16(u16(achievements.size()));
    for (const auto& [name, value] : achievements)
    {
        w.w_stringZ(name);
        w.w_u8(value ? 1 : 0);
    }
}

static bool projected(const SLocationKey& key)
{
    return key.location && key.actual && !smart_cast<CRelationMapLocation*>(key.location);
}

// Позиция метки, квантованная до 2 м: мелкие шаги НПС не шевелят CRC.
static Fvector quantized_position(CMapLocation* location)
{
    Fvector p = location->GetLastPosition();
    p.x = 2.f * std::floor(p.x * 0.5f + 0.5f);
    p.y = 2.f * std::floor(p.y * 0.5f + 0.5f);
    p.z = 2.f * std::floor(p.z * 0.5f + 0.5f);
    return p;
}

// full - с позициями (отправляется), shape - без (по нему CRC состава).
static void write_map(CMemoryWriter& full, CMemoryWriter& shape)
{
    u32 count = 0;
    for (const SLocationKey& key : Level().MapManager().Locations())
        if (projected(key))
            ++count;
    full.w_u32(count);
    shape.w_u32(count);
    for (const SLocationKey& key : Level().MapManager().Locations())
    {
        if (!projected(key))
            continue;
        for (CMemoryWriter* w : {&full, &shape})
        {
            w->w_u16(key.object_id);
            w->w_stringZ(key.spot_type);
            key.location->save(*w); // подсказка, флаги, задание-владелец
            w->w_stringZ(key.location->GetLevelName());
        }
        full.w_fvector3(quantized_position(key.location));
    }
}

static void write_positions(CMemoryWriter& w)
{
    u32 count = 0;
    for (const SLocationKey& key : Level().MapManager().Locations())
        if (projected(key))
            ++count;
    w.w_u32(count);
    for (const SLocationKey& key : Level().MapManager().Locations())
    {
        if (!projected(key))
            continue;
        w.w_u16(key.object_id);
        w.w_stringZ(key.spot_type);
        w.w_fvector3(quantized_position(key.location));
        w.w_stringZ(key.location->GetLevelName());
    }
}

// net164: задания по одному с размером - клиент перегружает существующее
// задание на месте (указатели UI остаются живыми) и добавляет новые.
static void write_tasks(CMemoryWriter& w)
{
    vGameTasks& tasks = Level().GameTaskManager().GetGameTasks();
    w.w_u32(u32(tasks.size()));
    for (SGameTaskKey& key : tasks)
    {
        CMemoryWriter one;
        key.game_task->save(one);
        w.w_u32(u32(one.size()));
        w.w(one.pointer(), one.size());
    }
    for (const TASK_ID& id : g_active_task_id)
        w.w_stringZ(id);
}

// Новости: [u32 всего][u32 первая][u32 n][n x GAME_NEWS_DATA]
static bool write_news(CActor& actor, CMemoryWriter& w)
{
    GAME_NEWS_VECTOR& news = actor.game_news_registry->registry().objects();
    const u32 total = u32(news.size());
    if (total == s_news_sent && s_sent[eSectionNews])
        return false;
    u32 first = total < s_news_sent ? 0 : s_news_sent; // реестр очищен - заново
    if (total - first > s_news_per_send)
        first = total - s_news_per_send;
    w.w_u32(total);
    w.w_u32(first);
    w.w_u32(total - first);
    for (u32 i = first; i < total; ++i)
        news[i].save(w);
    s_news_sent = total;
    return true;
}

void server_update()
{
    if (!OnServer() || !Level().Server || !g_actor)
        return;
    if (Device.dwTimeGlobal - s_last_check < s_period_ms)
        return;
    s_last_check = Device.dwTimeGlobal;

    CActor& actor = *Actor();
    xrClientData* cl = owner_client(actor);
    if (!cl)
    {
        s_client = ClientID();
        return;
    }
    if (cl->ID != s_client)
    {
        // Новый владелец (подключился, переподключился) - всё заново.
        s_client = cl->ID;
        for (u8 i = 0; i < eSectionCount; ++i)
            s_sent[i] = false;
        s_news_sent = 0;
        Msg("* net163 pda projection: actor #%u -> client 0x%08x", u32(actor.ID()), cl->ID.value());
    }

    // Порядок важен: метки раньше заданий - задание при загрузке ищет свою
    // метку (SGameTaskObjective::CreateMapLocation(true)).
    {
        CMemoryWriter full, shape;
        write_map(full, shape);
        const bool had = s_sent[eSectionMap];
        const u32 before = s_crc[eSectionMap];
        check_section(actor, cl, eSectionMap, full, &shape);
        const bool map_sent = !had || before != s_crc[eSectionMap];
        CMemoryWriter pos;
        write_positions(pos);
        if (map_sent)
        {
            // позиции уже ушли в составе - запомнить их CRC
            s_sent[eSectionPos] = true;
            s_crc[eSectionPos] = pos.size() ? crc32(pos.pointer(), u32(pos.size())) : 0;
        }
        else
            check_section(actor, cl, eSectionPos, pos);
    }
    {
        CMemoryWriter w;
        write_tasks(w);
        check_section(actor, cl, eSectionTasks, w);
    }
    {
        // net166: деньги - серверные (сделки, награды скриптов); у клиента
        // они только показываются. Собеседник - для окна торговли.
        CMemoryWriter w;
        w.w_u32(actor.get_money());
        CInventoryOwner* partner = actor.IsTalking() ? actor.GetTalkPartner() : nullptr;
        w.w_u16(partner ? partner->object_id() : u16(-1));
        w.w_u32(partner ? partner->get_money() : 0);
        check_section(actor, cl, eSectionPlayer, w);
    }
    {
        // net167: цены - как их видит окно торговли (m_partner_trade, pThis =
        // собеседник): предметы актёра - «собеседник покупает» (true),
        // предметы собеседника - «продаёт» (false).
        CMemoryWriter w;
        CInventoryOwner* partner = actor.IsTalking() ? actor.GetTalkPartner() : nullptr;
        if (partner && partner->IsTradeEnabled())
        {
            CTrade* trade = partner->GetTrade();
            if (trade->pPartner.inv_owner != smart_cast<CInventoryOwner*>(&actor))
                trade->StartTradeEx(&actor);
            player_context ctx(&actor);
            const TIItemContainer& mine = actor.inventory().m_all;
            const TIItemContainer& theirs = partner->inventory().m_all;
            w.w_u16(partner->object_id());
            w.w_u32(u32(mine.size() + theirs.size()));
            for (PIItem item : mine)
            {
                w.w_u16(item->object().ID());
                w.w_u8(1);
                w.w_u32(trade->GetItemPrice(item, true));
            }
            for (PIItem item : theirs)
            {
                w.w_u16(item->object().ID());
                w.w_u8(0);
                w.w_u32(trade->GetItemPrice(item, false));
            }
        }
        else
        {
            w.w_u16(u16(-1));
            w.w_u32(0);
        }
        check_section(actor, cl, eSectionTrade, w);
    }
    {
        CMemoryWriter w;
        player_context ctx(&actor);
        write_stats(w);
        check_section(actor, cl, eSectionStats, w);
    }
    {
        CMemoryWriter w;
        if (write_news(actor, w))
        {
            s_sent[eSectionNews] = true;
            send_section(actor, cl, eSectionNews, w.pointer(), u32(w.size()));
        }
    }
}

// ---------------------------------------------------------------- клиент

struct SIncoming
{
    xr_vector<u8> data;
    u32 size{0};
    u16 chunks{0};
    u16 received{0};
};
static SIncoming s_incoming[eSectionCount];
static xr_vector<std::pair<shared_str, u16>> s_projected_locations;

// net164: задания - на месте. Существующее (по id) перегружается из своих
// байт (CGameTask::load пересоздаёт цели и ищет свою метку), новое
// добавляется. Задания не удаляются никогда: в ЧН их и нет удаления, а UI
// (список заданий, окно карты) держит на них указатели.
static void relink_tasks()
{
    for (SGameTaskKey& key : Level().GameTaskManager().GetGameTasks())
    {
        CGameTask* t = key.game_task;
        for (TASK_OBJECTIVE_ID i = 0, n = t->GetObjectivesCount(); i < n; ++i)
            t->Objective(i).CreateMapLocation(true);
    }
}

static void apply_tasks(const xr_vector<u8>& data)
{
    if (data.empty())
        return;
    vGameTasks& tasks = Level().GameTaskManager().GetGameTasks();
    IReader r(const_cast<u8*>(data.data()), data.size());
    const u32 count = r.r_u32();
    u32 added = 0, updated = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const u32 size = r.r_u32();
        IReader one(const_cast<u8*>(data.data()) + r.tell(), size);
        r.advance(size);
        shared_str id;
        {
            IReader peek(const_cast<u8*>(data.data()) + (r.tell() - size), size);
            load_data(id, peek);
        }
        auto it = std::find_if(tasks.begin(), tasks.end(), [&](const SGameTaskKey& k) { return k.task_id == id; });
        if (it != tasks.end())
        {
            it->game_task->load(one);
            ++updated;
        }
        else
        {
            CGameTask* t = xr_new<CGameTask>();
            t->load(one);
            SGameTaskKey key(t->m_ID);
            key.game_task = t;
            tasks.push_back(key);
            ++added;
        }
    }
    for (TASK_ID& id : g_active_task_id)
    {
        xr_string str;
        r.r_stringZ(str);
        id = str.c_str();
    }
    if (added && CurrentGameUI())
        CurrentGameUI()->UpdatePda();
    Msg("~ net163 pda <- tasks: %u (added=%u updated=%u)", u32(tasks.size()), added, updated);
}

// net164: метки - разницей. Ушедшие снимаются (MapLocationRelcase отвязывает
// задания), оставшиеся обновляются на месте, новые добавляются; затем задания
// заново ищут свои метки.
static void apply_map(const xr_vector<u8>& data)
{
    CMapManager& maps = Level().MapManager();
    IReader r(const_cast<u8*>(data.data()), data.size());
    const u32 count = r.r_u32();
    xr_vector<std::pair<shared_str, u16>> incoming;
    incoming.reserve(count);
    u32 added = 0, removed = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const u16 id = r.r_u16();
        xr_string type_str;
        r.r_stringZ(type_str);
        const shared_str type = type_str.c_str();
        CMapLocation* location = maps.GetMapLocation(type, id);
        const bool fresh = !location || !location->IsRemoteProjected();
        if (!location)
        {
            location = maps.AddMapLocation(type, id);
            ++added;
        }
        location->load(r);
        xr_string level;
        r.r_stringZ(level);
        Fvector pos;
        r.r_fvector3(pos);
        location->SetRemotePosition(pos, level.c_str());
        incoming.emplace_back(type, id);
        if (fresh && std::find(s_projected_locations.begin(), s_projected_locations.end(), incoming.back()) ==
                s_projected_locations.end())
            s_projected_locations.push_back(incoming.back());
    }
    for (auto it = s_projected_locations.begin(); it != s_projected_locations.end();)
    {
        if (std::find(incoming.begin(), incoming.end(), *it) == incoming.end())
        {
            maps.RemoveMapLocation(it->first, it->second);
            it = s_projected_locations.erase(it);
            ++removed;
        }
        else
            ++it;
    }
    relink_tasks();
    Msg("~ net163 pda <- map: %u locations (added=%u removed=%u)", count, added, removed);
}

// net167: таблица цен у текущего собеседника.
static u16 s_trade_partner{u16(-1)};
static xr_map<u32, u32> s_trade_prices; // (item << 1 | buying) -> цена

bool client_trade_price(u16 trader, u16 item, bool buying, u32& price)
{
    if (trader != s_trade_partner)
        return false;
    auto it = s_trade_prices.find((u32(item) << 1) | (buying ? 1u : 0u));
    if (it == s_trade_prices.end())
        return false;
    price = it->second;
    return true;
}

static void apply_trade(const xr_vector<u8>& data)
{
    IReader r(const_cast<u8*>(data.data()), data.size());
    s_trade_partner = r.r_u16();
    const u32 n = r.r_u32();
    s_trade_prices.clear();
    for (u32 i = 0; i < n; ++i)
    {
        const u16 item = r.r_u16();
        const u8 buying = r.r_u8();
        const u32 price = r.r_u32();
        s_trade_prices[(u32(item) << 1) | buying] = price;
    }
    if (CurrentGameUI())
        CurrentGameUI()->UpdateActorMenu();
}

// net169: значения вкладки статистики с сервера.
static bool s_stats_valid{false};
static xr_vector<shared_str> s_stats;
static xr_map<shared_str, shared_str> s_named;
static xr_map<shared_str, bool> s_achievements;

static void apply_stats(const xr_vector<u8>& data)
{
    IReader r(const_cast<u8*>(data.data()), data.size());
    s_stats.clear();
    const u8 n = r.r_u8();
    for (u8 i = 0; i < n; ++i)
    {
        xr_string str;
        r.r_stringZ(str);
        s_stats.emplace_back(str.c_str());
    }
    for (pcstr name : {"pda.get_monster_back", "pda.get_monster_icon", "pda.get_favorite_weapon"})
    {
        xr_string str;
        r.r_stringZ(str);
        s_named[name] = str.c_str();
    }
    s_achievements.clear();
    const u16 na = r.r_u16();
    for (u16 i = 0; i < na; ++i)
    {
        xr_string name;
        r.r_stringZ(name);
        s_achievements[name.c_str()] = r.r_u8() != 0;
    }
    s_stats_valid = true;
}

bool client_stat(u32 index, shared_str& value)
{
    if (!s_stats_valid || index >= s_stats.size())
        return false;
    value = s_stats[index];
    return true;
}

bool client_named_string(pcstr function, shared_str& value)
{
    auto it = s_named.find(function);
    if (!s_stats_valid || it == s_named.end())
        return false;
    value = it->second;
    return true;
}

bool client_achievement(pcstr functor, bool& value)
{
    auto it = s_achievements.find(functor);
    if (!s_stats_valid || it == s_achievements.end())
        return false;
    value = it->second;
    return true;
}

static void apply_positions(const xr_vector<u8>& data)
{
    CMapManager& maps = Level().MapManager();
    IReader r(const_cast<u8*>(data.data()), data.size());
    const u32 count = r.r_u32();
    for (u32 i = 0; i < count; ++i)
    {
        const u16 id = r.r_u16();
        xr_string type;
        r.r_stringZ(type);
        Fvector pos;
        r.r_fvector3(pos);
        xr_string level;
        r.r_stringZ(level);
        if (CMapLocation* location = maps.GetMapLocation(type.c_str(), id))
            location->SetRemotePosition(pos, level.c_str());
    }
}

static void apply_news(CActor& actor, const xr_vector<u8>& data)
{
    IReader r(const_cast<u8*>(data.data()), data.size());
    const u32 total = r.r_u32();
    const u32 first = r.r_u32();
    const u32 n = r.r_u32();
    GAME_NEWS_VECTOR& news = actor.game_news_registry->registry().objects();
    if (first == 0 && total >= n && news.size() > total)
        news.clear(); // реестр на сервере очищен
    for (u32 i = 0; i < n; ++i)
    {
        GAME_NEWS_DATA item;
        item.load(r);
        if (first + i < news.size())
            continue; // уже есть
        actor.AddGameNews(std::move(item));
    }
}

void client_receive(CActor& actor, NET_Packet& P)
{
    const u8 section = P.r_u8();
    const u16 chunk = P.r_u16();
    const u16 chunks = P.r_u16();
    const u32 size = P.r_u32();
    const u16 len = P.r_u16();
    if (section >= eSectionCount || !chunks || chunk >= chunks)
        return;
    SIncoming& in = s_incoming[section];
    if (chunk == 0)
    {
        in.data.assign(size, 0);
        in.size = size;
        in.chunks = chunks;
        in.received = 0;
    }
    if (in.chunks != chunks || in.size != size || chunk != in.received)
    {
        Msg("! net163 pda <- %s: chunk %u/%u out of order - dropped", section_name(section), u32(chunk), u32(chunks));
        in.received = 0;
        in.chunks = 0;
        return;
    }
    const u32 offset = u32(chunk) * s_chunk_bytes;
    if (len && offset + len <= in.data.size())
        P.r(in.data.data() + offset, len);
    if (++in.received < in.chunks)
        return;

    switch (section)
    {
    case eSectionMap: apply_map(in.data); break;
    case eSectionTasks: apply_tasks(in.data); break;
    case eSectionPos: apply_positions(in.data); break;
    case eSectionTrade: apply_trade(in.data); break;
    case eSectionStats: apply_stats(in.data); break;
    case eSectionPlayer:
    {
        IReader r(in.data.data(), in.data.size());
        const u32 money = r.r_u32();
        const u16 partner_id = r.r_u16();
        const u32 partner_money = r.r_u32();
        actor.set_money(money, false);
        if (partner_id != u16(-1))
            if (CInventoryOwner* partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(partner_id)))
                partner->set_money(partner_money, false);
        if (CurrentGameUI())
            CurrentGameUI()->UpdateActorMenu();
        break;
    }
    case eSectionNews: apply_news(actor, in.data); break;
    }
    in.chunks = 0;
}
} // namespace pda_projection
