// net1435 (пакет 13): xrAICore - патрульные пути (CPatrolPoint, CPatrolPath, CPatrolPathStorage).
//
// Патрульный путь - именованный набор точек со связями: по нему ходят НПС, на его точки ссылаются скрипты
// (точки спавна, укрытия, «смотреть туда»). Редактор уровней пишет пути «сырыми» (координата, флаги, имя);
// при сборке мира каждая точка привязывается к клетке ИИ-сетки и к вершине графа игры, и уже так пути лежат в
// all.spawn. Тест проходит обе дороги: чтение сырых данных на сетке 3 х 3 и сохранение/загрузку готовых.
#include "tests.h"

#if defined(XR_PLATFORM_WINDOWS) // нужна xrAICore.dll: ссылка на неё есть только в проекте Visual Studio

// clang-format off
#include "Engine/xrEngine/stdafx.h"
#include "Engine/xrEngine/profiler.h"
#include "Core/xrCore/common/LevelGameDef.h"
#include "Game/xrAICore/AISpaceBase.hpp"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Game/xrAICore/Navigation/graph_engine.h"
#include "Game/xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "Game/xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "ai_test_data.h"
#include "ai_test_space.h"
// clang-format on

using namespace ai_test;

namespace
{
constexpr u32 no_cell = u32(-1);
constexpr u16 no_vertex = u16(-1);

// Сетка 3 х 3 (уровень 108) и граф игры, в чьей таблице клетка (x, z) принадлежит вершине x.
struct patrol_world : level_sandbox
{
    std::vector<u8> bytes = make_search_graph(true);
    IReader reader{ bytes.data(), bytes.size() };
    CGameGraph game{ reader };

    patrol_world()
    {
        game.set_current_level(108);
        graph->level_id(108);
    }

    const CGameLevelCrossTable* cross() const
    {
        return &game.cross_table();
    }
};

struct way_point
{
    Fvector position;
    u32 flags;
    const char* name;
};

struct way_link
{
    u16 from, to;
    float probability;
};

// Точки и связи пути так, как их пишет редактор уровней.
void write_points_and_links(IWriter& stream, const std::vector<way_point>& points, const std::vector<way_link>& links)
{
    stream.open_chunk(WAYOBJECT_CHUNK_POINTS);
    stream.w_u16(u16(points.size()));
    for (const way_point& point : points)
    {
        stream.w_fvector3(point.position);
        stream.w_u32(point.flags);
        stream.w_stringZ(point.name);
    }
    stream.close_chunk();

    stream.open_chunk(WAYOBJECT_CHUNK_LINKS);
    stream.w_u16(u16(links.size()));
    for (const way_link& link : links)
    {
        stream.w_u16(link.from);
        stream.w_u16(link.to);
        stream.w_float(link.probability);
    }
    stream.close_chunk();
}

void write_way(IWriter& stream, u32 index, const char* name, const std::vector<way_point>& points, const std::vector<way_link>& links)
{
    stream.open_chunk(index);
    stream.open_chunk(WAYOBJECT_CHUNK_VERSION);
    stream.w_u16(WAYOBJECT_VERSION);
    stream.close_chunk();
    stream.open_chunk(WAYOBJECT_CHUNK_NAME);
    stream.w_stringZ(name);
    stream.close_chunk();
    write_points_and_links(stream, points, links);
    stream.close_chunk();
}

const std::vector<way_point> walk_points = {
    {  vec(0.f, 0.f,  0.f), 1,  "wp_gate" },
    { vec(1.2f, 0.f, 0.9f), 2,  "wp_yard" },
    {  vec(2.f, 5.f,  2.f), 4, "wp_tower" }, // клетка 8 поднята на 5 м
};
const std::vector<way_link> walk_links = {
    { 0, 1,   1.f },
    { 1, 2, 0.25f },
    { 1, 0, 0.75f }
};

// Файл путей уровня: «прогулка» из трёх точек и «пост» из одной.
void write_level_ways(IWriter& stream)
{
    stream.open_chunk(WAY_PATROLPATH_CHUNK);
    write_way(stream, 0, "guard_walk", walk_points, walk_links);
    write_way(stream, 1, "guard_post",
        {
            { vec(2.f, 0.f, 0.f), 8, "wp_post" }
    },
        {});
    stream.close_chunk();
}

// Сырая точка в потоке - как внутри пути.
CPatrolPoint raw_point(const CPatrolPath& path, const CLevelGraph* level, const CGameLevelCrossTable* cross, const CGameGraph* game, const way_point& source)
{
    CMemoryWriter stream;
    stream.w_fvector3(source.position);
    stream.w_u32(source.flags);
    stream.w_stringZ(source.name);
    IReader reader(stream.pointer(), stream.size());
    CPatrolPoint point(&path);
    point.load_raw(level, cross, game, reader);
    return point;
}
} // namespace

TEST_SUITE("ai_patrol")
{
    TEST_CASE_FIXTURE(patrol_world, "patrol point: raw data are bound to a cell of the AI grid and a game vertex")
    {
        const CPatrolPath path("test_path");

        const CPatrolPoint yard = raw_point(path, graph, cross(), &game, walk_points[1]);
        CHECK(yard.name() == "wp_yard");
        CHECK(yard.flags() == 2);
        CHECK(yard.position().similar(vec(1.2f, 0.f, 0.9f))); // точка внутри своей клетки - не сдвигается
        CHECK(yard.level_vertex_id(graph, cross(), &game) == cell_id(1, 1));
        CHECK(yard.game_vertex_id(graph, cross(), &game) == 1);

        // клетка ищется по высоте тоже: точка на вышке попадает в поднятую клетку
        const CPatrolPoint tower = raw_point(path, graph, cross(), &game, walk_points[2]);
        CHECK(tower.level_vertex_id(graph, cross(), &game) == cell_id(2, 2));
        CHECK(tower.game_vertex_id(graph, cross(), &game) == 2);

        // точка за пределами сетки остаётся без клетки и без вершины; координата и имя целы
        const CPatrolPoint lost = raw_point(path, graph, cross(), &game, { vec(50.f, 0.f, 50.f), 3, "wp_lost" });
        CHECK(lost.level_vertex_id(nullptr, nullptr, nullptr) == no_cell);
        CHECK(lost.game_vertex_id(nullptr, nullptr, nullptr) == no_vertex);
        CHECK(lost.position().similar(vec(50.f, 0.f, 50.f)));
        CHECK(lost.name() == "wp_lost");

        // без сетки (уровень без ИИ) привязки нет ни у одной точки
        const CPatrolPoint unbound = raw_point(path, nullptr, nullptr, nullptr, walk_points[1]);
        CHECK(unbound.level_vertex_id(nullptr, nullptr, nullptr) == no_cell);
        CHECK(unbound.game_vertex_id(nullptr, nullptr, nullptr) == no_vertex);
        CHECK(unbound.flags() == 2);
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol point: made by hand, a point outside its cell moves to the cell centre")
    {
        const CPatrolPath path("test_path");

        const CPatrolPoint inside(graph, cross(), &game, &path, vec(1.2f, 0.f, 0.9f), cell_id(1, 1), 7, "inside");
        CHECK(inside.position().similar(vec(1.2f, 0.f, 0.9f)));
        CHECK(inside.level_vertex_id(graph, cross(), &game) == cell_id(1, 1));
        CHECK(inside.game_vertex_id(graph, cross(), &game) == 1);
        CHECK(inside.flags() == 7);
        CHECK(inside.name() == "inside");

        // клетка названа другая: её номер главнее координаты
        const CPatrolPoint moved(graph, cross(), &game, &path, vec(1.2f, 0.f, 0.9f), cell_id(0, 2), 0, "moved");
        CHECK(moved.position().similar(vec(0.f, 0.f, 2.f), 0.001f));
        CHECK(moved.level_vertex_id(graph, cross(), &game) == cell_id(0, 2));
        CHECK(moved.game_vertex_id(graph, cross(), &game) == 0);

        // клетки нет: точка остаётся как есть, вершина графа - «нет» (раньше поле оставалось незаполненным)
        const CPatrolPoint loose(graph, cross(), &game, &path, vec(1.2f, 0.f, 0.9f), no_cell, 0, "loose");
        CHECK(loose.position().similar(vec(1.2f, 0.f, 0.9f)));
        CHECK(loose.level_vertex_id(nullptr, nullptr, nullptr) == no_cell);
        CHECK(loose.game_vertex_id(nullptr, nullptr, nullptr) == no_vertex);

        const CPatrolPoint no_grid(nullptr, nullptr, nullptr, &path, vec(1.f, 0.f, 1.f), cell_id(1, 1), 0, "no_grid");
        CHECK(no_grid.level_vertex_id(nullptr, nullptr, nullptr) == cell_id(1, 1)); // номер клетки принят на веру
        CHECK(no_grid.game_vertex_id(nullptr, nullptr, nullptr) == no_vertex);
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol point: saving and loading keep the binding")
    {
        const CPatrolPath path("test_path");
        CPatrolPoint tower = raw_point(path, graph, cross(), &game, walk_points[2]);

        CMemoryWriter saved;
        tower.save(saved);
        // имя с нулём, координата, флаги, клетка (u32), вершина графа (u16)
        REQUIRE(saved.size() == xr_strlen("wp_tower") + 1 + 12 + 4 + 4 + 2);

        IReader reader(saved.pointer(), saved.size());
        CPatrolPoint loaded(&path);
        loaded.load(reader);
        CHECK(reader.eof());
        CHECK(loaded.name() == "wp_tower");
        CHECK(loaded.flags() == 4);
        CHECK(loaded.position().similar(tower.position()));
        CHECK(loaded.level_vertex_id(graph, cross(), &game) == cell_id(2, 2));
        CHECK(loaded.game_vertex_id(graph, cross(), &game) == 2);
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol point: for the game it answers through the current AI space")
    {
        const CPatrolPath path("test_path");
        CPatrolPoint yard = raw_point(path, graph, cross(), &game, walk_points[1]);
        ai_space_stub space(&game, graph); // текущий уровень - 108

        CHECK(yard.level_vertex_id() == cell_id(1, 1));
        CHECK(yard.game_vertex_id() == 1);

        // Точка чужого уровня (вершина 4 - уровень 115): её клетку нельзя сверить с загруженной сеткой, номер
        // отдаётся как записан. Такую точку получаем правкой сохранённых байтов: клетка 777, вершина 4.
        CMemoryWriter saved;
        yard.save(saved);
        std::vector<u8> patched(saved.pointer(), saved.pointer() + saved.size());
        const u32 far_cell = 777;
        const u16 far_vertex = 4;
        std::memcpy(patched.data() + patched.size() - 6, &far_cell, sizeof(far_cell));
        std::memcpy(patched.data() + patched.size() - 2, &far_vertex, sizeof(far_vertex));

        IReader reader(patched.data(), patched.size());
        CPatrolPoint far_point(&path);
        far_point.load(reader);
        CHECK(far_point.level_vertex_id() == 777);
        CHECK(far_point.game_vertex_id() == 4);
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol path: points and links from raw data; search by name and by position")
    {
        CMemoryWriter stream;
        write_points_and_links(stream, walk_points, walk_links);
        IReader reader(stream.pointer(), stream.size());

        CPatrolPath path("guard_walk");
        path.load_raw(graph, cross(), &game, reader);

        REQUIRE(path.vertex_count() == 3);
        CHECK(path.edge_count() == 3);
        REQUIRE(path.vertex(1) != nullptr);
        CHECK(path.vertex(1)->data().name() == "wp_yard");
        CHECK(path.vertex(1)->data().level_vertex_id(graph, cross(), &game) == cell_id(1, 1));
        CHECK(path.vertex(2)->data().game_vertex_id(graph, cross(), &game) == 2);
        CHECK(path.vertex(3) == nullptr);

        // связи направленные, вес - вероятность выбора
        CHECK(path.vertex(0)->edges().size() == 1);
        CHECK(path.vertex(1)->edges().size() == 2);
        CHECK(path.vertex(2)->edges().empty());
        REQUIRE(path.edge(1, 2) != nullptr);
        CHECK(path.edge(1, 2)->weight() == 0.25f);
        REQUIRE(path.edge(1, 0) != nullptr);
        CHECK(path.edge(1, 0)->weight() == 0.75f);
        CHECK(path.edge(0, 1) != nullptr);
        CHECK(path.edge(2, 1) == nullptr);
        CHECK(path.edge(0, 2) == nullptr);

        // по имени
        REQUIRE(path.point(shared_str("wp_tower")) != nullptr);
        CHECK(path.point(shared_str("wp_tower"))->vertex_id() == 2);
        CHECK(path.point(shared_str("wp_nowhere")) == nullptr);

        // ближайшая к координате
        REQUIRE(path.point(vec(0.2f, 0.f, 0.1f)) != nullptr);
        CHECK(path.point(vec(0.2f, 0.f, 0.1f))->vertex_id() == 0);
        CHECK(path.point(vec(1.9f, 4.f, 1.9f))->vertex_id() == 2);
        CHECK(path.point(vec(1.9f, 0.f, 1.9f))->vertex_id() == 1); // по расстоянию в пространстве: вышка над головой дальше

        // ближайшая из годных: отбор задаёт вызывающий (в игре - «точка доступна НПС»)
        const auto on_ground = [](const Fvector& position)
        {
            return position.y < 1.f;
        };
        CHECK(path.point(vec(1.9f, 4.f, 1.9f), on_ground)->vertex_id() == 1);
        const auto none = [](const Fvector&)
        {
            return false;
        };
        CHECK(path.point(vec(0.f, 0.f, 0.f), none) == nullptr);

        // пустой путь
        const CPatrolPath empty("empty");
        CHECK(empty.vertex_count() == 0);
        CHECK(empty.point(vec(0.f, 0.f, 0.f)) == nullptr);
        CHECK(empty.point(shared_str("wp_gate")) == nullptr);
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol storage: all paths of a level from raw data")
    {
        CMemoryWriter stream;
        write_level_ways(stream);
        IReader reader(stream.pointer(), stream.size());

        CPatrolPathStorage storage;
        storage.load_raw(graph, cross(), &game, reader);

        REQUIRE(storage.patrol_paths().size() == 2);
        const CPatrolPath* walk = storage.path("guard_walk");
        REQUIRE(walk != nullptr);
        CHECK(walk->vertex_count() == 3);
        CHECK(walk->edge_count() == 3);
        const CPatrolPath* post = storage.path("guard_post");
        REQUIRE(post != nullptr);
        REQUIRE(post->vertex_count() == 1);
        CHECK(post->edge_count() == 0);
        CHECK(post->vertex(0)->data().name() == "wp_post");
        CHECK(post->vertex(0)->data().flags() == 8);
        CHECK(post->vertex(0)->data().level_vertex_id(graph, cross(), &game) == cell_id(2, 0));
        CHECK(post->vertex(0)->data().game_vertex_id(graph, cross(), &game) == 2);

        CHECK(storage.path("guard_sleep", true) == nullptr); // «нет такого пути» без остановки игры

        // в файле уровня путей может не быть вовсе
        CMemoryWriter other;
        other.open_chunk(WAY_PATROLPATH_CHUNK + 100);
        other.w_u32(0);
        other.close_chunk();
        IReader other_reader(other.pointer(), other.size());
        CPatrolPathStorage empty;
        empty.load_raw(graph, cross(), &game, other_reader);
        CHECK(empty.patrol_paths().empty());
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol storage: saving and loading keep paths, points and links")
    {
        CMemoryWriter stream;
        write_level_ways(stream);
        IReader reader(stream.pointer(), stream.size());
        CPatrolPathStorage storage;
        storage.load_raw(graph, cross(), &game, reader);

        CMemoryWriter saved;
        storage.save(saved);
        IReader saved_reader(saved.pointer(), saved.size());
        CPatrolPathStorage loaded;
        loaded.load(saved_reader);

        REQUIRE(loaded.patrol_paths().size() == 2);
        for (const char* name : { "guard_walk", "guard_post" })
        {
            CAPTURE(name);
            const CPatrolPath* before = storage.path(name);
            const CPatrolPath* after = loaded.path(name, true);
            REQUIRE(after != nullptr);
            CHECK(after != before);
            REQUIRE(after->vertex_count() == before->vertex_count());
            CHECK(after->edge_count() == before->edge_count());
            for (u32 id = 0; id < before->vertex_count(); ++id)
            {
                CAPTURE(id);
                REQUIRE(after->vertex(id) != nullptr);
                const CPatrolPoint& was = before->vertex(id)->data();
                const CPatrolPoint& now = after->vertex(id)->data();
                CHECK(now.name() == was.name());
                CHECK(now.flags() == was.flags());
                CHECK(now.position().similar(was.position()));
                CHECK(now.level_vertex_id(graph, cross(), &game) == was.level_vertex_id(graph, cross(), &game));
                CHECK(now.game_vertex_id(graph, cross(), &game) == was.game_vertex_id(graph, cross(), &game));

                REQUIRE(after->vertex(id)->edges().size() == before->vertex(id)->edges().size());
                for (const auto& edge : before->vertex(id)->edges())
                {
                    REQUIRE(after->edge(id, edge.vertex_id()) != nullptr);
                    CHECK(after->edge(id, edge.vertex_id())->weight() == edge.weight());
                }
            }
        }

        // повторная загрузка заменяет содержимое, а не добавляет к нему
        IReader again(saved.pointer(), saved.size());
        loaded.load(again);
        CHECK(loaded.patrol_paths().size() == 2);
        CHECK(loaded.path("guard_walk", true)->vertex_count() == 3);
    }

    TEST_CASE_FIXTURE(patrol_world, "patrol storage: a second name for a path")
    {
        CMemoryWriter stream;
        write_level_ways(stream);
        IReader reader(stream.pointer(), stream.size());

        {
            CPatrolPathStorage storage;
            storage.load_raw(graph, cross(), &game, reader);

            const CPatrolPath* walk = storage.path("guard_walk");
            CHECK(storage.add_alias_if_exist("guard_walk", "night_walk") == walk);
            CHECK(storage.path("night_walk", true) == walk); // тот же путь, не копия
            CHECK(storage.patrol_paths().size() == 3);

            CHECK(storage.add_alias_if_exist("guard_sleep", "night_sleep") == nullptr);
            CHECK(storage.path("night_sleep", true) == nullptr);
            CHECK(storage.patrol_paths().size() == 3);
        } // путь под двумя именами удаляется один раз (раньше - дважды)

        CHECK(graph->valid_vertex_id(0)); // дошли сюда - память цела
    }
}

#endif // XR_PLATFORM_WINDOWS
