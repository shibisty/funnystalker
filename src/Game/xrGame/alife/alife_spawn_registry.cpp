////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_spawn_registry.cpp
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife spawn registry
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_spawn_registry.h"
#include "Core/xrCore/common/object_broker.h"
#include "game/game_base.h"
#include "ai/ai_space.h"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "Core/xrCore/common/LevelGameDef.h" // net1423: точки возрождения из level.game
#include "Game/xrAICore/Navigation/game_graph_extend.h" // net1434: вставка уровней в поток графа

// ---------------------------------------------------------------------------------------------------------------
// net1423 (doc/world_layers_plan.md, шаг 1): уровень существует сам.
//
// Перечень уровней мира был заголовком графа игры внутри файла спавна: уровень, которого компилятор спавна не
// включил в граф (сетевые карты), для симуляции не существовал - на него нельзя перейти, на нём нет сейвов и
// сюжетных скриптов. Здесь граф дополняется при загрузке: каждый уровень с диска ($game_levels$/<имя>/level),
// которого в графе нет, получает запись уровня, одну вершину графа (в точке возрождения из level.game) и таблицу
// соответствия без ячеек - признак «ИИ-сетки нет» (AISpaceBase::Load). Файл спавна не меняется; идентификаторы
// графа и спавна прежние, вершины только дописываются в конец - сейвы остаются годными.
//
// Раскладка потока графа (game_graph_inline.h): заголовок, вершины, рёбра, точки смерти, таблицы соответствия по
// возрастанию номера уровня. Смещения рёбер и точек в вершине - от начала массива вершин, поэтому при вставке
// новых вершин все они сдвигаются на размер вставки.
namespace
{
struct ExtraLevel
{
    xr_string name;
    Fvector point;
};

// Первая точка возрождения актёра из level.game; нет файла или точек - начало координат.
bool level_spawn_point(pcstr name, Fvector& point)
{
    string_path file, relative;
    strconcat(sizeof(relative), relative, name, "\\level.game");
    if (!FS.exist(file, "$game_levels$", relative))
        return false;
    IReader* F = FS.r_open(file);
    if (!F)
        return false;

    bool found = false;
    if (IReader* O = F->open_chunk(RPOINT_CHUNK))
    {
        for (int id = 0; !found && O->find_chunk(id); ++id)
        {
            Fvector position, angle;
            O->r_fvector3(position);
            O->r_fvector3(angle);
            O->r_u8(); // команда
            if (O->r_u8() == rptActorSpawn)
            {
                point = position;
                found = true;
            }
        }
        O->close();
    }
    FS.r_close(F);
    return found;
}

// Уровни с диска ($game_levels$/<имя>/level), которых нет в графе.
void collect_extra_levels(const game_graph_extend::layout& graph, xr_vector<ExtraLevel>& out)
{
    xr_vector<char*>* folders = FS.file_list_open("$game_levels$", FS_ListFolders | FS_RootOnly);
    if (!folders)
        return;
    for (pcstr folder : *folders)
    {
        string_path name;
        xr_strcpy(name, folder);
        size_t length = xr_strlen(name);
        while (length && (name[length - 1] == '\\' || name[length - 1] == '/'))
            name[--length] = 0;
        if (!length)
            continue;
        xr_strlwr(name);
        if (game_graph_extend::has_level(graph, name))
            continue;

        string_path file, relative;
        strconcat(sizeof(relative), relative, name, "\\level");
        if (!FS.exist(file, "$game_levels$", relative))
            continue;

        ExtraLevel extra;
        extra.name = name;
        extra.point.set(0.f, 0.f, 0.f);
        level_spawn_point(name, extra.point);
        out.push_back(extra);
    }
    FS.file_list_close(folders);
    // По имени: номера новых уровней и вершин зависят только от состава папок, а не от порядка обхода диска.
    std::sort(out.begin(), out.end(), [](const ExtraLevel& a, const ExtraLevel& b) { return a.name < b.name; });
}
} // namespace

// net1434: сама вставка - game_graph_extend.h (чистая работа с байтами, покрыта xrTests: test_game_graph_extend.cpp);
// здесь только то, что требует движка, - перечень уровней на диске и точки возрождения.
IReader* world_levels_augment_graph(IReader& chunk, u8*& buffer)
{
    buffer = nullptr;
    const u8* const begin = static_cast<const u8*>(chunk.pointer());
    const size_t total = chunk.elapsed();
    if (!total || begin[0] < XRAI_VERSION_PRIQUEL) // у графа ТЧ таблицы соответствия лежат отдельными файлами
        return nullptr;

    game_graph_extend::layout graph;
    if (!game_graph_extend::parse(begin, total, graph))
    {
        Msg("! world: game graph layout is not what was expected - levels from disk are not added");
        return nullptr;
    }

    xr_vector<ExtraLevel> extra;
    collect_extra_levels(graph, extra);
    if (extra.empty())
        return nullptr;

    std::vector<game_graph_extend::new_level> wanted;
    for (const ExtraLevel& level : extra)
    {
        game_graph_extend::new_level add;
        add.name = level.name.c_str();
        add.point[0] = level.point.x;
        add.point[1] = level.point.y;
        add.point[2] = level.point.z;
        wanted.push_back(add);
    }
    std::vector<u8> extended;
    const size_t added = game_graph_extend::extend(begin, total, wanted, extended);
    if (!added)
    {
        Msg("! world: %u level(s) on disk are not in the game graph and could not be added", u32(extra.size()));
        return nullptr;
    }

    xr_string names;
    for (size_t i = 0; i < added; ++i)
        names += (names.empty() ? "" : ", ") + extra[i].name;
    Msg("* world: %u level(s) from disk added to the game graph (levels %u -> %u, vertices %u -> %u): %s", u32(added),
        u32(graph.levels.size()), u32(graph.levels.size() + added), graph.vertex_count,
        u32(graph.vertex_count + added), names.c_str());

    buffer = xr_alloc<u8>(extended.size());
    std::memcpy(buffer, extended.data(), extended.size());
    return xr_new<IReader>(buffer, extended.size());
}

CALifeSpawnRegistry::CALifeSpawnRegistry(LPCSTR section)
{
    m_spawn_name = "";
    seed(u32(CPU::QPC() & 0xffffffff));
    m_game_graph = nullptr;
    m_chunk = nullptr;
    m_file = nullptr;
}

CALifeSpawnRegistry::~CALifeSpawnRegistry()
{
    xr_delete(m_game_graph);
    xr_delete(m_extended_graph); // net1423
    xr_free(m_extended_buffer);
    m_chunk->close();
    FS.r_close(m_file);
}

void CALifeSpawnRegistry::save(IWriter& memory_stream)
{
    Msg("* Saving spawns...");
    memory_stream.open_chunk(SPAWN_CHUNK_DATA);

    memory_stream.open_chunk(0);
    memory_stream.w_stringZ(m_spawn_name);
    memory_stream.w(&header().guid(), sizeof(header().guid()));
    memory_stream.close_chunk();

    memory_stream.open_chunk(1);
    save_updates(memory_stream);
    memory_stream.close_chunk();

    memory_stream.close_chunk();
}

void CALifeSpawnRegistry::load(IReader& file_stream, LPCSTR game_name)
{
    R_ASSERT(FS.exist(game_name));

    IReader *chunk, *chunk0;
    Msg("* Loading spawn registry...");
    R_ASSERT2(file_stream.find_chunk(SPAWN_CHUNK_DATA), "Cannot find chunk SPAWN_CHUNK_DATA!");
    chunk0 = file_stream.open_chunk(SPAWN_CHUNK_DATA);

    xrGUID guid;
    chunk = chunk0->open_chunk(0);
    VERIFY(chunk);
    chunk->r_stringZ(m_spawn_name);
    chunk->r(&guid, sizeof(guid));
    chunk->close();

    string_path file_name;
    bool file_exists = !!FS.exist(file_name, "$game_spawn$", m_spawn_name.c_str(), ".spawn");
    R_ASSERT3(file_exists, "Can't find spawn file:", m_spawn_name.c_str());

    VERIFY(!m_file);
    m_file = FS.r_open(file_name);
    load(*m_file, &guid);

    chunk0->close();
}

void CALifeSpawnRegistry::load(LPCSTR spawn_name)
{
    Msg("* Loading spawn registry...");
    m_spawn_name = spawn_name;
    string_path file_name;
    R_ASSERT3(FS.exist(file_name, "$game_spawn$", m_spawn_name.c_str(), ".spawn"), "Can't find spawn file:", m_spawn_name.c_str());

    VERIFY(!m_file);
    m_file = FS.r_open(file_name);
    load(*m_file);
}

static bool ignore_save_incompatibility() { return (!!strstr(Core.Params, "-ignore_save_incompatibility")); }
void CALifeSpawnRegistry::load(IReader& file_stream, xrGUID* save_guid)
{
    IReader* chunk;
    chunk = file_stream.open_chunk(0);
    m_header.load(*chunk);
    chunk->close();
    R_ASSERT2(!save_guid || (*save_guid == header().guid()) || ignore_save_incompatibility(),
        "Saved game doesn't correspond to the spawn : DELETE SAVED GAME!");

    chunk = file_stream.open_chunk(1);
    m_spawns.load(*chunk);
    chunk->close();

    chunk = file_stream.open_chunk(2);
    load_data(m_artefact_spawn_positions, *chunk);
    chunk->close();

    chunk = file_stream.open_chunk(3);
    R_ASSERT2(chunk, "Spawn version mismatch - REBUILD SPAWN!");
    ai().patrol_path_storage(*chunk);
    chunk->close();

    VERIFY(!m_chunk);
    if (header().version() >= XRAI_VERSION_PRIQUEL)
        m_chunk = file_stream.open_chunk(4);
    else // XRAI_VERSION_SOC and below
    {
        string_path file_name;
        FS.update_path(file_name, "$game_data$", GRAPH_NAME);
        m_chunk = FS.r_open(file_name);
    }
    R_ASSERT2(m_chunk, "Spawn version mismatch - REBUILD SPAWN!");

    VERIFY(!m_game_graph);
    // net1423: уровни с диска, которых нет в графе, дописываются в его копию в памяти
    m_extended_graph = world_levels_augment_graph(*m_chunk, m_extended_buffer);
    m_game_graph = xr_new<CGameGraph>(m_extended_graph ? *m_extended_graph : *m_chunk);
    ai().SetGameGraph(m_game_graph);

    R_ASSERT2((header().graph_guid() == ai().game_graph().header().guid()) || ignore_save_incompatibility(),
        "Spawn doesn't correspond to the graph : REBUILD SPAWN!");

    build_story_spawns();

    build_root_spawns();

    Msg("* %d spawn points are successfully loaded", m_spawns.vertex_count());
}

void CALifeSpawnRegistry::save_updates(IWriter& stream)
{
    SPAWN_GRAPH::vertex_iterator I = m_spawns.vertices().begin();
    SPAWN_GRAPH::vertex_iterator E = m_spawns.vertices().end();
    for (; I != E; ++I)
    {
        stream.open_chunk((*I).second->vertex_id());
        (*I).second->data()->save_update(stream);
        stream.close_chunk();
    }
}

void CALifeSpawnRegistry::load_updates(IReader& stream)
{
    u32 vertex_id;
    for (IReader* chunk = stream.open_chunk_iterator(vertex_id); chunk;
         chunk = stream.open_chunk_iterator(vertex_id, chunk))
    {
        VERIFY(u32(ALife::_SPAWN_ID(-1)) > vertex_id);
        const SPAWN_GRAPH::CVertex* vertex = m_spawns.vertex(ALife::_SPAWN_ID(vertex_id));
        VERIFY(vertex);
        vertex->data()->load_update(*chunk);
    }
}

void CALifeSpawnRegistry::build_root_spawns()
{
    m_temp0.clear();
    m_temp1.clear();

    {
        SPAWN_GRAPH::const_vertex_iterator I = m_spawns.vertices().begin();
        SPAWN_GRAPH::const_vertex_iterator E = m_spawns.vertices().end();
        for (; I != E; ++I)
            m_temp0.push_back((*I).second->vertex_id());
    }

    {
        SPAWN_GRAPH::const_vertex_iterator I = m_spawns.vertices().begin();
        SPAWN_GRAPH::const_vertex_iterator E = m_spawns.vertices().end();
        for (; I != E; ++I)
        {
            SPAWN_GRAPH::const_iterator i = (*I).second->edges().begin();
            SPAWN_GRAPH::const_iterator e = (*I).second->edges().end();
            for (; i != e; ++i)
                m_temp1.push_back((*i).vertex_id());
        }
    }

    process_spawns(m_temp0);
    process_spawns(m_temp1);

    m_spawn_roots.resize(m_temp0.size() + m_temp1.size());
    xr_vector<ALife::_SPAWN_ID>::iterator I =
        std::set_difference(m_temp0.begin(), m_temp0.end(), m_temp1.begin(), m_temp1.end(), m_spawn_roots.begin());

    m_spawn_roots.erase(I, m_spawn_roots.end());
}

void CALifeSpawnRegistry::build_story_spawns()
{
    SPAWN_GRAPH::const_vertex_iterator I = m_spawns.vertices().begin();
    SPAWN_GRAPH::const_vertex_iterator E = m_spawns.vertices().end();
    for (; I != E; ++I)
    {
        CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(&(*I).second->data()->object());
        VERIFY(object);
        if (object->m_spawn_story_id == INVALID_SPAWN_STORY_ID)
            continue;

        m_spawn_story_ids.emplace(object->m_spawn_story_id, (*I).first);
    }
}
