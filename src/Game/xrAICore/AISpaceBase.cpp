#include "pch.hpp"
#include "AISpaceBase.hpp"
#include "Navigation/game_graph.h"
#include "Navigation/level_graph.h"
#include "Navigation/PatrolPath/patrol_path_storage.h"
#include "Navigation/graph_engine.h"

AISpaceBase::AISpaceBase() { GEnv.AISpace = this; }
AISpaceBase::~AISpaceBase()
{
    xr_delete(m_patrol_path_storage);
    xr_delete(m_graph_engine);
    VERIFY(!m_game_graph);
    GEnv.AISpace = nullptr;
}

void AISpaceBase::Load(const char* levelName)
{
    ZoneScoped;
    const CGameGraph::SLevel& currentLevel = game_graph().header().level(levelName);
    game_graph().set_current_level(currentLevel.id());

    // net1423 (doc/world_layers_plan.md, шаг 1): уровень без ИИ-сетки. Таблица соответствия с нулём ячеек -
    // признак уровня, добавленного в граф игры из перечня уровней на диске (world_levels_augment_graph): у него
    // нет level.ai, и сверять идентификаторы не с чем. Сетка - пустая, уровень для мира такой же, как прочие.
    if (cross_table().header().level_vertex_count() == 0)
    {
        m_level_graph = xr_new<CLevelGraph>(CLevelGraph::no_ai_tag{});
        m_level_has_ai = false; // net1425
        xr_delete(m_graph_engine);
        m_graph_engine = xr_new<CGraphEngine>(game_graph().header().vertex_count());
        level_graph().level_id(currentLevel.id());
        Msg("* ai space: level '%s' has no AI map - empty level graph", levelName);
        return;
    }

    m_level_graph = xr_new<CLevelGraph>();
    m_level_has_ai = true; // net1425
    auto& crossHeader = cross_table().header();
    auto& levelHeader = level_graph().header();
    auto& gameHeader = game_graph().header();

    // These three used to fail with the reason and nothing else - no level name,
    // no values. On a transition that means the game dies and the log does not
    // say which level's data is wrong, so finding it is a manual sweep. The data
    // needed to say it is right here; it just was not being printed.
    const auto guid_pair = [](string256& out, const xrGUID& a, const xrGUID& b)
    {
        xr_sprintf(out, "%016llx%016llx vs %016llx%016llx", a.g[0], a.g[1], b.g[0], b.g[1]);
    };
    string256 pair;
    string512 message;

    guid_pair(pair, crossHeader.level_guid(), levelHeader.guid());
    xr_sprintf(message, "level '%s': cross table does not correspond to the AI-map (level.gct/level.ai) - %s",
        levelName, pair);
    R_ASSERT2(crossHeader.level_guid() == levelHeader.guid(), message);

    guid_pair(pair, crossHeader.game_guid(), gameHeader.guid());
    xr_sprintf(message, "level '%s': cross table does not correspond to the game graph (level.gct/game.graph) - %s",
        levelName, pair);
    R_ASSERT2(crossHeader.game_guid() == gameHeader.guid(), message);

    u32 vertexCount = _max(gameHeader.vertex_count(), levelHeader.vertex_count());
    xr_delete(m_graph_engine); // net1419: решатель теперь есть всегда - прежний не терять
    m_graph_engine = xr_new<CGraphEngine>(vertexCount);

    guid_pair(pair, currentLevel.guid(), levelHeader.guid());
    xr_sprintf(message, "level '%s': game graph does not correspond to the AI-map (game.graph/level.ai) - %s",
        levelName, pair);
    R_ASSERT2(currentLevel.guid() == levelHeader.guid(), message);
    if (!xr_strcmp(currentLevel.name(), levelName))
        Validate(currentLevel.id());
    level_graph().level_id(currentLevel.id());
}

void AISpaceBase::Unload(bool reload)
{
    if (GEnv.isDedicatedServer)
        return;
    xr_delete(m_graph_engine);
    xr_delete(m_level_graph);
    m_level_has_ai = false; // net1425
    // net1419: решатель графов нужен не только ИИ - на нём работает планировщик действий карты ПДА (CUIMapWnd).
    // Без графа игры он раньше не создавался вовсе, и на уровне без симуляции открытие ПДА падало на
    // VERIFY(m_graph_engine). Теперь он есть всегда, как после Initialize().
    if (!reload)
        m_graph_engine = xr_new<CGraphEngine>(m_game_graph ? game_graph().header().vertex_count() : 1024);
}

void AISpaceBase::Initialize()
{
    if (GEnv.isDedicatedServer)
        return;
    VERIFY(!m_graph_engine);
    m_graph_engine = xr_new<CGraphEngine>(1024);
    VERIFY(!m_patrol_path_storage);
    m_patrol_path_storage = xr_new<CPatrolPathStorage>();
}

void AISpaceBase::Validate(u32 levelId) const
{
#ifdef DEBUG
    VERIFY(level_graph().header().vertex_count() == cross_table().header().level_vertex_count());
    for (GameGraph::_GRAPH_ID i = 0, n = game_graph().header().vertex_count(); i < n; i++)
    {
        const GameGraph::CGameVertex& vertex = *game_graph().vertex(i);
        if (levelId != vertex.level_id())
            continue;
        u32 vid = vertex.level_vertex_id();
        if (!level_graph().valid_vertex_id(vid) || cross_table().vertex(vid).game_vertex_id() != i ||
            !level_graph().inside(vid, vertex.level_point()))
        {
            Msg("! Graph doesn't correspond to the cross table");
            R_ASSERT2(false, "Graph doesn't correspond to the cross table");
        }
    }
    // Msg("death graph point id : %d", cross_table().vertex(455236).game_vertex_id());
    for (u32 i = 0, n = game_graph().header().vertex_count(); i < n; i++)
    {
        if (levelId != game_graph().vertex(i)->level_id())
            continue;
        CGameGraph::const_spawn_iterator it, end;
        game_graph().begin_spawn(i, it, end);
        // Msg("vertex [%d] has %d death points", i, game_graph().vertex(i)->death_point_count());
        for (; it != end; it++)
            VERIFY(cross_table().vertex(it->level_vertex_id()).game_vertex_id() == i);
    }
// Msg("* Graph corresponds to the cross table");
#endif
}

void AISpaceBase::patrol_path_storage_raw(IReader& stream)
{
    if (GEnv.isDedicatedServer)
        return;
    ZoneScoped;
    xr_delete(m_patrol_path_storage);
    m_patrol_path_storage = xr_new<CPatrolPathStorage>();
    m_patrol_path_storage->load_raw(get_level_graph(), get_cross_table(), get_game_graph(), stream);
}

void AISpaceBase::patrol_path_storage(IReader& stream)
{
    if (GEnv.isDedicatedServer)
        return;
    ZoneScoped;
    xr_delete(m_patrol_path_storage);
    m_patrol_path_storage = xr_new<CPatrolPathStorage>();
    m_patrol_path_storage->load(stream);
}

// net84: проверка целостности геймдаты одним проходом по всем уровням графа.
//
// Раньше несовпадение GUID или несобранный уровень всплывали только на самом
// переходе: игра падала на R_ASSERT в Load, а какой именно уровень испорчен и
// чем - приходилось выяснять руками (дважды за один день это стоило часов).
// Данные для ответа есть уже в момент загрузки графа, до того как игрок куда-то
// пойдёт. Здесь мы называем все проблемы сразу и ничего не роняем: жёсткие
// проверки на переходе остаются на своём месте и по-прежнему ловят то, что сюда
// не попало.
void AISpaceBase::ValidateGameData() const
{
    if (GEnv.isDedicatedServer || !m_game_graph)
        return;

    ZoneScoped;

    CTimer timer;
    timer.Start();

    CGameGraph& graph = game_graph();
    const CGameGraph::CHeader& gameHeader = graph.header();

    // У CS/CoP кросс-таблицы лежат внутри самого графа, и достать любую можно
    // прямо здесь. У SoC это отдельный файл рядом с уровнем, который читается
    // через $level$ - без загруженного уровня его не открыть, поэтому там
    // сверяем только level.ai.
    const bool embedded_cross_tables = gameHeader.version() >= XRAI_VERSION_PRIQUEL;

    Msg("* gamedata check: game graph v%u, guid %016llx%016llx, %u level(s)%s", u32(gameHeader.version()),
        gameHeader.guid().g[0], gameHeader.guid().g[1], u32(gameHeader.levels().size()),
        embedded_cross_tables ? "" : " (cross tables are per-level files, not checked here)");

    u32 missing = 0, mismatched = 0;

    for (const auto& pair : gameHeader.levels())
    {
        const GameGraph::SLevel& level = pair.second;
        pcstr name = level.name().c_str();
        const u32 id = u32(level.id());

        string_path folder, relative, full;
        strconcat(sizeof(folder), folder, name, "\\");

        // Тот же набор, по которому движок решает, что уровень вообще собран
        // (IGame_Persistent::Level_Append). Без него переход не состоится, даже
        // если AI-сетка на месте.
        bool files_ok = true;
        for (pcstr file : { "level", "level.ltx", "level.geom", "level.cform" })
        {
            strconcat(sizeof(relative), relative, folder, file);
            if (!FS.exist("$game_levels$", relative))
            {
                Msg("! gamedata check: level '%s' (id %u): %s is missing", name, id, relative);
                files_ok = false;
            }
        }

        strconcat(sizeof(relative), relative, folder, LEVEL_GRAPH_NAME);
        if (!FS.exist(full, "$game_levels$", relative))
        {
            Msg("! gamedata check: level '%s' (id %u): %s is missing - AI is not compiled for this level", name, id,
                relative);
            ++missing;
            continue;
        }
        if (!files_ok)
            ++missing;

        // Читаем только заголовок: level.ai весит десятки мегабайт, а нужны
        // первые sizeof(hdrNODES) байт.
        hdrNODES header = {};
        IReader* reader = FS.r_open(full);
        if (!reader || reader->elapsed() < int(sizeof(header)))
        {
            Msg("! gamedata check: level '%s' (id %u): %s is unreadable or truncated", name, id, relative);
            if (reader)
                FS.r_close(reader);
            ++missing;
            continue;
        }
        reader->r(&header, sizeof(header));
        FS.r_close(reader);

        bool ok = true;
        if (header.version < XRAI_VERSION_ALLOWED || header.version > XRAI_CURRENT_VERSION)
        {
            Msg("! gamedata check: level '%s' (id %u): level.ai version %u, engine supports %u..%u", name, id,
                header.version, u32(XRAI_VERSION_ALLOWED), u32(XRAI_CURRENT_VERSION));
            ok = false;
        }
        if (header.guid != level.guid())
        {
            Msg("! gamedata check: level '%s' (id %u): level.ai guid %016llx%016llx, game graph expects "
                "%016llx%016llx - a transition to this level would fail",
                name, id, header.guid.g[0], header.guid.g[1], level.guid().g[0], level.guid().g[1]);
            ok = false;
        }

        if (embedded_cross_tables)
        {
            graph.set_current_level(level.id());
            const CGameLevelCrossTable::CHeader& cross = graph.cross_table().header();
            if (cross.level_guid() != header.guid)
            {
                Msg("! gamedata check: level '%s' (id %u): cross table does not correspond to the AI-map - "
                    "%016llx%016llx vs %016llx%016llx",
                    name, id, cross.level_guid().g[0], cross.level_guid().g[1], header.guid.g[0], header.guid.g[1]);
                ok = false;
            }
            if (cross.game_guid() != gameHeader.guid())
            {
                Msg("! gamedata check: level '%s' (id %u): cross table does not correspond to the game graph - "
                    "%016llx%016llx vs %016llx%016llx",
                    name, id, cross.game_guid().g[0], cross.game_guid().g[1], gameHeader.guid().g[0],
                    gameHeader.guid().g[1]);
                ok = false;
            }
            if (cross.level_vertex_count() != header.count)
            {
                Msg("! gamedata check: level '%s' (id %u): cross table knows %u vertices, level.ai has %u", name, id,
                    cross.level_vertex_count(), header.count);
                ok = false;
            }
        }

        if (!ok)
            ++mismatched;
    }

    if (missing || mismatched)
        Msg("! gamedata check: %u level(s) in %.3fs - %u incomplete, %u mismatched, see '!' lines above",
            u32(gameHeader.levels().size()), timer.GetElapsed_sec(), missing, mismatched);
    else
        Msg("* gamedata check: %u level(s) in %.3fs - everything matches", u32(gameHeader.levels().size()),
            timer.GetElapsed_sec());
}

void AISpaceBase::SetGameGraph(CGameGraph* gameGraph)
{
    if (gameGraph)
    {
        VERIFY(!m_game_graph);
        m_game_graph = gameGraph;
        xr_delete(m_graph_engine);
        m_graph_engine = xr_new<CGraphEngine>(game_graph().header().vertex_count());
        ValidateGameData(); // net84
    }
    else
    {
        VERIFY(m_game_graph);
        m_game_graph = nullptr;
        xr_delete(m_graph_engine);
        m_graph_engine = xr_new<CGraphEngine>(1024); // net1419: граф игры ушёл - решатель остаётся (см. Unload)
    }
}

const CGameLevelCrossTable& AISpaceBase::cross_table() const { return game_graph().cross_table(); }
const CGameLevelCrossTable* AISpaceBase::get_cross_table() const { return &game_graph().cross_table(); }
