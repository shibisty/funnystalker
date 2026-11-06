// net193 (R5): ПДА игрока на клиенте - см. pda.h. Перенесено из
// pda_projection.cpp (net163-net169): применение разделов; формат - в
// mp/protocol/pda.h.
#include "StdAfx.h"

#include "mp/client/pda.h"

#include "Core/xrCore/common/object_broker.h"
#include "actor/Actor.h"
#include "alife/alife_registry_wrappers.h"
#include "gameplay/map/map_location.h"
#include "gameplay/map/map_manager.h"
#include "gameplay/news/game_news.h"
#include "gameplay/tasks/GameTask.h"
#include "gameplay/tasks/GametaskManager.h"
#include "level/Level.h"
#include "ui/game/UIGameCustom.h"

namespace mp::client::pda
{
namespace
{
using protocol::PdaSection;

protocol::PdaAssembly s_incoming[protocol::pda_section_count];

// Байты состояния для load() движка (IReader не пишет в них).
[[nodiscard]] IReader reader_of(const xr_vector<u8>& bytes)
{
    return IReader(const_cast<u8*>(bytes.data()), bytes.size());
}

// ---------------------------------------------------------------- задания

// Метки заданий - заново после смены меток или заданий.
void relink_tasks()
{
    for (SGameTaskKey& key : Level().GameTaskManager().GetGameTasks())
    {
        CGameTask* t = key.game_task;
        for (TASK_OBJECTIVE_ID i = 0, n = t->GetObjectivesCount(); i < n; ++i)
            t->Objective(i).CreateMapLocation(true);
    }
}

// net164: задания - на месте. Существующее (по id) перегружается из своих
// байт (CGameTask::load пересоздаёт цели и ищет свою метку), новое
// добавляется. Задания не удаляются никогда: в ЧН их и нет удаления, а UI
// (список заданий, окно карты) держит на них указатели.
void apply(const protocol::PdaTasks& msg)
{
    vGameTasks& tasks = Level().GameTaskManager().GetGameTasks();
    u32 added = 0, updated = 0;
    for (const protocol::PdaTask& task : msg.tasks)
    {
        shared_str id;
        {
            IReader peek = reader_of(task.state);
            load_data(id, peek); // id задания - первым полем CGameTask::save
        }
        IReader state = reader_of(task.state);
        auto it = std::find_if(tasks.begin(), tasks.end(),
            [&](const SGameTaskKey& k)
            {
                return k.task_id == id;
            });
        if (it != tasks.end())
        {
            it->game_task->load(state);
            ++updated;
        }
        else
        {
            CGameTask* t = xr_new<CGameTask>();
            t->load(state);
            SGameTaskKey key(t->m_ID);
            key.game_task = t;
            tasks.push_back(key);
            ++added;
        }
    }
    const size_t active = std::min(msg.active.size(), std::size(g_active_task_id));
    for (size_t i = 0; i < active; ++i)
        g_active_task_id[i] = msg.active[i];
    if (added && CurrentGameUI())
        CurrentGameUI()->UpdatePda();
    DiagMsg("~ net163 pda <- tasks: %u (added=%u updated=%u)", u32(tasks.size()), added, updated);
}

// ---------------------------------------------------------------- метки

// Метки, заведённые проекцией (не контакты ПДА клиента).
xr_vector<std::pair<shared_str, u16>> s_projected_locations;

// net164: метки - разницей. Ушедшие снимаются (MapLocationRelcase отвязывает
// задания), оставшиеся обновляются на месте, новые добавляются; затем задания
// заново ищут свои метки.
void apply(const protocol::PdaMap& msg)
{
    CMapManager& maps = Level().MapManager();
    xr_vector<std::pair<shared_str, u16>> incoming;
    incoming.reserve(msg.spots.size());
    u32 added = 0, removed = 0;
    for (const protocol::PdaSpot& spot : msg.spots)
    {
        const u16 id = raw(spot.id);
        CMapLocation* location = maps.GetMapLocation(spot.spot, id);
        const bool fresh = !location || !location->IsRemoteProjected();
        if (!location)
        {
            location = maps.AddMapLocation(spot.spot, id);
            ++added;
        }
        IReader state = reader_of(spot.state);
        location->load(state);
        location->SetRemotePosition(spot.pos, spot.level);
        incoming.emplace_back(spot.spot, id);
        if (fresh && std::find(s_projected_locations.begin(), s_projected_locations.end(), incoming.back()) == s_projected_locations.end())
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
    DiagMsg("~ net163 pda <- map: %u locations (added=%u removed=%u)", u32(msg.spots.size()), added, removed);
}

void apply(const protocol::PdaPositions& msg)
{
    CMapManager& maps = Level().MapManager();
    for (const protocol::PdaPosition& spot : msg.spots)
        if (CMapLocation* location = maps.GetMapLocation(spot.spot, raw(spot.id)))
            location->SetRemotePosition(spot.pos, spot.level);
}

// ---------------------------------------------------------------- новости

void apply(CActor& actor, const protocol::PdaNews& msg)
{
    GAME_NEWS_VECTOR& news = actor.game_news_registry->registry().objects();
    if (msg.first == 0 && news.size() > msg.total)
        news.clear(); // реестр на сервере очищен
    for (size_t i = 0; i < msg.items.size(); ++i)
    {
        GAME_NEWS_DATA item;
        IReader state = reader_of(msg.items[i].state);
        item.load(state);
        if (msg.first + i < news.size())
            continue; // уже есть
        actor.AddGameNews(std::move(item));
    }
}

// ---------------------------------------------------------------- деньги, торговля

void apply(CActor& actor, const protocol::PdaPlayer& msg)
{
    actor.set_money(msg.money, false);
    if (valid(msg.partner))
        if (CInventoryOwner* partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(raw(msg.partner))))
            partner->set_money(msg.partner_money, false);
    if (CurrentGameUI())
        CurrentGameUI()->UpdateActorMenu();
}

// net167: таблица цен у текущего собеседника.
ObjectId s_trade_partner{ ObjectId::none };
xr_map<u32, u32> s_trade_prices; // (item << 1 | buying) -> цена

[[nodiscard]] u32 price_key(ObjectId item, bool buying)
{
    return (u32(raw(item)) << 1) | (buying ? 1u : 0u);
}

void apply(const protocol::PdaTrade& msg)
{
    s_trade_partner = msg.partner;
    s_trade_prices.clear();
    for (const protocol::PdaPrice& p : msg.prices)
        s_trade_prices[price_key(p.item, p.buying)] = p.price;
    if (CurrentGameUI())
        CurrentGameUI()->UpdateActorMenu();
}

// ---------------------------------------------------------------- статистика

// net169: значения вкладки статистики с сервера.
std::optional<protocol::PdaStats> s_stats;

void apply(protocol::PdaStats&& msg)
{
    s_stats = std::move(msg);
}

// ---------------------------------------------------------------- разбор раздела

template <protocol::PdaSectionMessage M>
[[nodiscard]] bool decode(const xr_vector<u8>& bytes, M& msg)
{
    if (protocol::decode(bytes.data(), u32(bytes.size()), msg))
        return true;
    Msg("! net193 pda <- %s: section does not decode (%u bytes) - dropped", protocol::section_name(M::section), u32(bytes.size()));
    return false;
}

void apply_section(CActor& actor, PdaSection section, const xr_vector<u8>& bytes)
{
    switch (section)
    {
    case PdaSection::map:
    {
        protocol::PdaMap msg;
        if (decode(bytes, msg))
            apply(msg);
        return;
    }
    case PdaSection::tasks:
    {
        protocol::PdaTasks msg;
        if (decode(bytes, msg))
            apply(msg);
        return;
    }
    case PdaSection::news:
    {
        protocol::PdaNews msg;
        if (decode(bytes, msg))
            apply(actor, msg);
        return;
    }
    case PdaSection::pos:
    {
        protocol::PdaPositions msg;
        if (decode(bytes, msg))
            apply(msg);
        return;
    }
    case PdaSection::player:
    {
        protocol::PdaPlayer msg;
        if (decode(bytes, msg))
            apply(actor, msg);
        return;
    }
    case PdaSection::trade:
    {
        protocol::PdaTrade msg;
        if (decode(bytes, msg))
            apply(msg);
        return;
    }
    case PdaSection::stats:
    {
        protocol::PdaStats msg;
        if (decode(bytes, msg))
            apply(std::move(msg));
        return;
    }
    }
}
} // namespace

void receive(const ClientView&, CActor& actor, const protocol::PdaChunk& msg)
{
    protocol::PdaAssembly& in = s_incoming[protocol::index_of(msg.section)];
    switch (in.push(msg))
    {
    case protocol::PdaAssembly::Push::partial: return;
    case protocol::PdaAssembly::Push::dropped:
        Msg("! net163 pda <- %s: chunk %u/%u out of order - dropped", protocol::section_name(msg.section), u32(msg.chunk), u32(msg.chunks));
        return;
    case protocol::PdaAssembly::Push::complete: apply_section(actor, msg.section, in.data()); return;
    }
}

bool trade_price(ObjectId trader, ObjectId item, bool buying, u32& price)
{
    if (trader != s_trade_partner)
        return false;
    const auto it = s_trade_prices.find(price_key(item, buying));
    if (it == s_trade_prices.end())
        return false;
    price = it->second;
    return true;
}

bool stat(u32 index, shared_str& value)
{
    if (!s_stats || index >= s_stats->stats.size())
        return false;
    value = s_stats->stats[index];
    return true;
}

bool named_string(pcstr function, shared_str& value)
{
    if (!s_stats)
        return false;
    if (!xr_strcmp(function, "pda.get_monster_back"))
        value = s_stats->monster_back;
    else if (!xr_strcmp(function, "pda.get_monster_icon"))
        value = s_stats->monster_icon;
    else if (!xr_strcmp(function, "pda.get_favorite_weapon"))
        value = s_stats->favorite_weapon;
    else
        return false;
    return true;
}

bool achievement(pcstr functor, bool& value)
{
    if (!s_stats)
        return false;
    for (const protocol::PdaAchievement& a : s_stats->achievements)
    {
        if (!xr_strcmp(a.functor, functor))
        {
            value = a.value;
            return true;
        }
    }
    return false;
}
} // namespace mp::client::pda
