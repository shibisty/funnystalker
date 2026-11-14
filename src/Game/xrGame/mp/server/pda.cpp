// net193 (R5): ПДА игрока на сервере - см. pda.h. Перенесено из
// pda_projection.cpp (net163-net169): сбор разделов из мира; формат - в
// mp/protocol/pda.h.
#include "pch_script.h"

#include "mp/core/player_context.h"
#include "mp/core/session.h"
#include "mp/protocol/pda.h"
#include "mp/server/pda.h"

#include "Engine/xrEngine/script/script_engine.hpp"
#include "actor/Actor.h"
#include "alife/alife_registry_wrappers.h"
#include "gameplay/map/map_location.h"
#include "gameplay/map/map_location_defs.h"
#include "gameplay/map/map_manager.h"
#include "gameplay/news/game_news.h"
#include "gameplay/tasks/GameTask.h"
#include "gameplay/tasks/GametaskManager.h"
#include "inventory/Inventory.h"
#include "level/Level.h"
#include "trade/trade.h"

namespace mp::server::pda
{
namespace
{
using protocol::PdaSection;

constexpr u32 period_ms = 500;

// Что уже ушло текущему владельцу.
struct Sent
{
    ClientID client{};
    u32 crc[protocol::pda_section_count]{};
    bool sent[protocol::pda_section_count]{};
    u32 news{ 0 };
    u32 last_check{ 0 };

    void reset(ClientID to)
    {
        client = to;
        for (bool& s : sent)
            s = false;
        news = 0;
    }
};

Sent s_sent;

[[nodiscard]] u32 crc_of(const xr_vector<u8>& bytes)
{
    return bytes.empty() ? 0 : crc32(bytes.data(), u32(bytes.size()));
}

[[nodiscard]] xr_vector<u8> bytes_of(const CMemoryWriter& w)
{
    const u8* p = w.pointer();
    return xr_vector<u8>(p, p + w.size());
}

void send_section(const ServerAuthority& server, const session::Owner& owner, PdaSection section, const xr_vector<u8>& bytes)
{
    const xr_vector<protocol::PdaChunk> chunks = protocol::split_section(section, bytes);
    for (const protocol::PdaChunk& chunk : chunks)
        player_msg::to_client(server, owner.client, owner.actor, chunk);
    DiagMsg("~ net163 pda -> client 0x%08x: section=%s bytes=%u chunks=%u", owner.client.value(), protocol::section_name(section), u32(bytes.size()),
        u32(chunks.size()));
}

// Раздел - владельцу, если изменился. crc_bytes - по чему решать «изменилось
// ли» (net164: у меток это состав без позиций - позиции живых НПС меняются
// каждый кадр, и состав меток (а за ним задания) пересоздавался у клиента
// дважды в секунду, UI держал указатели на удалённые задания - вылет в
// UITaskListWndItem::update_view). true - отправлен.
bool check_section(const ServerAuthority& server, const session::Owner& owner, PdaSection section, const xr_vector<u8>& bytes,
    const xr_vector<u8>* crc_bytes = nullptr)
{
    const u8 i = protocol::index_of(section);
    const u32 crc = crc_of(crc_bytes ? *crc_bytes : bytes);
    if (s_sent.sent[i] && crc == s_sent.crc[i])
        return false;
    s_sent.sent[i] = true;
    s_sent.crc[i] = crc;
    send_section(server, owner, section, bytes);
    return true;
}

template <protocol::PdaSectionMessage M>
[[nodiscard]] xr_vector<u8> encoded(const M& section)
{
    xr_vector<u8> bytes;
    if (!protocol::encode(section, bytes))
        Msg("! net193 pda: section %s does not encode", protocol::section_name(M::section));
    return bytes;
}

// ---------------------------------------------------------------- метки

[[nodiscard]] bool projected(const SLocationKey& key)
{
    return key.location && key.actual && !smart_cast<CRelationMapLocation*>(key.location);
}

// Позиция метки, квантованная до 2 м: мелкие шаги НПС не шевелят CRC.
[[nodiscard]] Fvector quantized_position(CMapLocation& location)
{
    Fvector p = location.GetLastPosition();
    p.x = 2.f * std::floor(p.x * 0.5f + 0.5f);
    p.y = 2.f * std::floor(p.y * 0.5f + 0.5f);
    p.z = 2.f * std::floor(p.z * 0.5f + 0.5f);
    return p;
}

[[nodiscard]] protocol::PdaMap collect_map()
{
    protocol::PdaMap map;
    for (const SLocationKey& key : Level().MapManager().Locations())
    {
        if (!projected(key))
            continue;
        protocol::PdaSpot& spot = map.spots.emplace_back();
        spot.id = object_id(key.object_id);
        spot.spot = key.spot_type;
        CMemoryWriter state;
        key.location->save(state); // подсказка, флаги, задание-владелец
        spot.state = bytes_of(state);
        spot.level = key.location->GetLevelName();
        spot.pos = quantized_position(*key.location);
    }
    return map;
}

// Состав меток - то же без позиций.
[[nodiscard]] protocol::PdaMap shape_of(protocol::PdaMap map)
{
    for (protocol::PdaSpot& spot : map.spots)
        spot.pos = Fvector{};
    return map;
}

[[nodiscard]] protocol::PdaPositions positions_of(const protocol::PdaMap& map)
{
    protocol::PdaPositions positions;
    positions.spots.reserve(map.spots.size());
    for (const protocol::PdaSpot& spot : map.spots)
        positions.spots.push_back({ spot.id, spot.spot, spot.pos, spot.level });
    return positions;
}

// ---------------------------------------------------------------- задания

// net164: задания по одному - клиент перегружает существующее задание на
// месте (указатели UI остаются живыми) и добавляет новые.
[[nodiscard]] protocol::PdaTasks collect_tasks()
{
    protocol::PdaTasks tasks;
    for (SGameTaskKey& key : Level().GameTaskManager().GetGameTasks())
    {
        CMemoryWriter state;
        key.game_task->save(state);
        tasks.tasks.push_back({ bytes_of(state) });
    }
    for (const TASK_ID& id : g_active_task_id)
        tasks.active.push_back(id);
    return tasks;
}

// ---------------------------------------------------------------- новости

// Новое с прошлой отправки; пусто - нечего слать.
[[nodiscard]] std::optional<protocol::PdaNews> collect_news(CActor& actor)
{
    GAME_NEWS_VECTOR& news = actor.game_news_registry->registry().objects();
    const u32 total = u32(news.size());
    if (total == s_sent.news && s_sent.sent[protocol::index_of(PdaSection::news)])
        return std::nullopt;
    u32 first = total < s_sent.news ? 0 : s_sent.news; // реестр очищен - заново
    if (total - first > protocol::PdaNews::max_items)
        first = total - protocol::PdaNews::max_items;
    protocol::PdaNews out;
    out.total = total;
    out.first = first;
    for (u32 i = first; i < total; ++i)
    {
        CMemoryWriter state;
        news[i].save(state);
        out.items.push_back({ bytes_of(state) });
    }
    s_sent.news = total;
    return out;
}

// ---------------------------------------------------------------- деньги, торговля

[[nodiscard]] CInventoryOwner* talk_partner(CActor& actor)
{
    return actor.IsTalking() ? actor.GetTalkPartner() : nullptr;
}

// net166: деньги - серверные (сделки, награды скриптов); у клиента они только
// показываются. Собеседник - для окна торговли.
[[nodiscard]] protocol::PdaPlayer collect_player(CActor& actor)
{
    protocol::PdaPlayer player;
    player.money = actor.get_money();
    if (CInventoryOwner* partner = talk_partner(actor))
    {
        player.partner = object_id(partner->object_id());
        player.partner_money = partner->get_money();
    }
    return player;
}

// net167: цены - как их видит окно торговли (m_partner_trade, pThis =
// собеседник): предметы актёра - «собеседник покупает», предметы собеседника -
// «продаёт».
[[nodiscard]] protocol::PdaTrade collect_trade(CActor& actor)
{
    protocol::PdaTrade out;
    CInventoryOwner* partner = talk_partner(actor);
    if (!partner || !partner->IsTradeEnabled())
        return out;
    CTrade* trade = partner->GetTrade();
    if (trade->pPartner.inv_owner != smart_cast<CInventoryOwner*>(&actor))
        trade->StartTradeEx(&actor);
    player_context ctx(&actor);
    out.partner = object_id(partner->object_id());
    for (PIItem item : actor.inventory().m_all)
        out.prices.push_back({ object_id(item->object().ID()), true, trade->GetItemPrice(item, true) });
    for (PIItem item : partner->inventory().m_all)
        out.prices.push_back({ object_id(item->object().ID()), false, trade->GetItemPrice(item, false) });
    return out;
}

// ---------------------------------------------------------------- статистика

[[nodiscard]] shared_str script_string(pcstr function)
{
    luabind::functor<pcstr> f;
    if (!GEnv.ScriptEngine->functor(function, f))
        return "";
    try
    {
        pcstr value = f();
        return value ? value : "";
    }
    catch (...)
    {
        return "";
    }
}

[[nodiscard]] bool script_bool(pcstr function)
{
    luabind::functor<bool> f;
    if (!GEnv.ScriptEngine->functor(function, f))
        return false;
    try
    {
        return f();
    }
    catch (...)
    {
        return false;
    }
}

// net169: вкладка статистики. Окно (CUIRankingWnd, CUIAchievements) зовёт
// pda.get_stat(i), pda.get_monster_back/icon, pda.get_favorite_weapon и
// функторы достижений - всё читает xr_statistic и db.actor, то есть живёт в
// Lua сервера. Сервер зовёт их сам (от имени актёра) и шлёт готовые значения.
[[nodiscard]] protocol::PdaStats collect_stats()
{
    protocol::PdaStats out;
    luabind::functor<luabind::object> get_stat;
    if (GEnv.ScriptEngine->functor("pda.get_stat", get_stat))
    {
        for (int i = 0; i < int(protocol::PdaStats::max_stats); ++i)
        {
            try
            {
                luabind::object value = get_stat(i);
                if (!value.is_valid() || luabind::type(value) != LUA_TSTRING)
                    break;
                out.stats.emplace_back(luabind::object_cast<pcstr>(value));
            }
            catch (...)
            {
                break;
            }
        }
    }
    out.monster_back = script_string("pda.get_monster_back");
    out.monster_icon = script_string("pda.get_monster_icon");
    out.favorite_weapon = script_string("pda.get_favorite_weapon");

    if (pSettings->section_exist("achievements"))
    {
        for (const auto& item : pSettings->r_section("achievements").Data)
        {
            if (!pSettings->section_exist(item.first) || !pSettings->line_exist(item.first, "functor"))
                continue;
            pcstr functor = pSettings->r_string(item.first, "functor");
            out.achievements.push_back({ functor, script_bool(functor) });
        }
    }
    return out;
}
} // namespace

void update(const ServerAuthority& server)
{
    if (!g_actor)
        return;
    if (Device.dwTimeGlobal - s_sent.last_check < period_ms)
        return;
    s_sent.last_check = Device.dwTimeGlobal;

    CActor& actor = *Actor();
    const std::optional<session::Owner> owner = session::owner_of(server, actor);
    if (!owner)
    {
        s_sent.client = ClientID();
        return;
    }
    if (owner->client != s_sent.client)
    {
        // Новый владелец (подключился, переподключился) - всё заново.
        s_sent.reset(owner->client);
        Msg("* net163 pda projection: actor #%u -> client 0x%08x", u32(actor.ID()), owner->client.value());
    }

    // Порядок важен: метки раньше заданий - задание при загрузке ищет свою
    // метку (SGameTaskObjective::CreateMapLocation(true)).
    {
        const protocol::PdaMap map = collect_map();
        const xr_vector<u8> shape = encoded(shape_of(map));
        const xr_vector<u8> positions = encoded(positions_of(map));
        if (check_section(server, *owner, PdaSection::map, encoded(map), &shape))
        {
            // позиции уже ушли в составе - запомнить их CRC
            const u8 pos = protocol::index_of(PdaSection::pos);
            s_sent.sent[pos] = true;
            s_sent.crc[pos] = crc_of(positions);
        }
        else
            check_section(server, *owner, PdaSection::pos, positions);
    }
    check_section(server, *owner, PdaSection::tasks, encoded(collect_tasks()));
    check_section(server, *owner, PdaSection::player, encoded(collect_player(actor)));
    check_section(server, *owner, PdaSection::trade, encoded(collect_trade(actor)));
    {
        player_context ctx(&actor);
        check_section(server, *owner, PdaSection::stats, encoded(collect_stats()));
    }
    if (const std::optional<protocol::PdaNews> news = collect_news(actor))
    {
        s_sent.sent[protocol::index_of(PdaSection::news)] = true;
        send_section(server, *owner, PdaSection::news, encoded(*news));
    }
}
} // namespace mp::server::pda
