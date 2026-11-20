// net1435 (пакет 12): xrAICore - поиск пути (CGraphEngine) по сетке ИИ уровня и по графу игры.
//
// Один решатель (A*) на все графы; чем граф отличается, знает «проводник» (path manager), а он выбирается по типу
// графа и типу параметров. Тест прогоняет те же вызовы, что делает игра: путь НПС по клеткам уровня, путь по графу
// игры с маской типов местности (симуляция, маршрут на карте ПДА), поиск ближайшей вершины нужного уровня
// (переход между уровнями, jump_to_level).
#include "tests.h"

#if defined(XR_PLATFORM_WINDOWS) // нужна xrAICore.dll: ссылка на неё есть только в проекте Visual Studio

// clang-format off
#include "Engine/xrEngine/stdafx.h"
#include "Engine/xrEngine/profiler.h"
#include "Game/xrAICore/AISpaceBase.hpp"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Game/xrAICore/Navigation/graph_engine.h"
#include "ai_test_data.h"
// clang-format on

using namespace ai_test;

namespace
{
// Путь по сетке годен, если каждый шаг - в соседнюю клетку и ни одна клетка пути не закрыта.
bool valid_grid_path(const CLevelGraph& graph, const xr_vector<u32>& path)
{
    for (size_t i = 0; i < path.size(); ++i)
    {
        if (!graph.is_accessible(path[i]))
            return false;
        if (i == 0)
            continue;
        bool neighbour = false;
        for (u32 link = 0; link < 4; ++link)
            neighbour = neighbour || graph.value(path[i - 1], link) == path[i];
        if (!neighbour)
            return false;
    }
    return true;
}

GameGraph::TERRAIN_VECTOR terrain(u8 first)
{
    GameGraph::STerrainPlace place;
    place.tMask.push_back(first);
    for (int i = 0; i < 3; ++i)
        place.tMask.push_back(255); // 255 - «любой»
    return GameGraph::TERRAIN_VECTOR{ place };
}
} // namespace

TEST_SUITE("ai_path_search")
{
    TEST_CASE_FIXTURE(level_sandbox, "level grid: a path between two cells goes through neighbours")
    {
        CGraphEngine engine(1024);
        GraphEngineSpace::CBaseParameters params;
        xr_vector<u32> path;

        REQUIRE(engine.search(*graph, cell_id(0, 0), cell_id(2, 2), &path, params));
        REQUIRE(path.size() == 5); // четыре шага по клеткам, короче нельзя
        CHECK(path.front() == cell_id(0, 0));
        CHECK(path.back() == cell_id(2, 2));
        CHECK(valid_grid_path(*graph, path));

        // путь «на месте» - одна клетка
        REQUIRE(engine.search(*graph, cell_id(1, 1), cell_id(1, 1), &path, params));
        REQUIRE(path.size() == 1);
        CHECK(path[0] == cell_id(1, 1));

        // решатель переиспользуется: следующий поиск не зависит от прошлого
        REQUIRE(engine.search(*graph, cell_id(2, 0), cell_id(0, 2), &path, params));
        CHECK(path.size() == 5);
        CHECK(valid_grid_path(*graph, path));
    }

    TEST_CASE_FIXTURE(level_sandbox, "level grid: closed cells are walked around; a wall means no path")
    {
        CGraphEngine engine(1024);
        GraphEngineSpace::CBaseParameters params;
        xr_vector<u32> path;

        // закрыты две клетки среднего столбца (x = 1): из (0,0) в (2,0) остаётся обход через z = 2
        graph->set_mask(cell_id(1, 0));
        graph->set_mask(cell_id(1, 1));
        REQUIRE(engine.search(*graph, cell_id(0, 0), cell_id(2, 0), &path, params));
        CHECK(path.size() == 7);
        CHECK(path.front() == cell_id(0, 0));
        CHECK(path.back() == cell_id(2, 0));
        CHECK(valid_grid_path(*graph, path));
        CHECK(std::find(path.begin(), path.end(), cell_id(1, 2)) != path.end()); // единственный проход

        // закрыт весь столбец - пути нет
        graph->set_mask(cell_id(1, 2));
        CHECK_FALSE(engine.search(*graph, cell_id(0, 0), cell_id(2, 0), &path, params));

        // после неудачи решатель работает дальше
        graph->clear_mask(cell_id(1, 0));
        graph->clear_mask(cell_id(1, 1));
        graph->clear_mask(cell_id(1, 2));
        REQUIRE(engine.search(*graph, cell_id(0, 0), cell_id(2, 0), &path, params));
        CHECK(path.size() == 3);
    }

    TEST_CASE_FIXTURE(level_sandbox, "level grid: search limits stop the search")
    {
        CGraphEngine engine(1024);
        xr_vector<u32> path;

        GraphEngineSpace::CBaseParameters short_range(1.f); // предел оценки длины пути, м
        CHECK_FALSE(engine.search(*graph, cell_id(0, 0), cell_id(2, 2), &path, short_range));

        GraphEngineSpace::CBaseParameters one_step(1000.f, 1); // предел числа шагов решателя
        CHECK_FALSE(engine.search(*graph, cell_id(0, 0), cell_id(2, 2), &path, one_step));

        GraphEngineSpace::CBaseParameters unlimited;
        CHECK(engine.search(*graph, cell_id(0, 0), cell_id(2, 2), &path, unlimited));
    }

    TEST_CASE("game graph: the shortest path by edge lengths, vertex types and closed vertices")
    {
        std::vector<u8> bytes = make_search_graph();
        IReader reader(bytes.data(), bytes.size());
        CGameGraph graph(reader);
        REQUIRE(graph.header().vertex_count() == 6);
        REQUIRE(graph.header().edge_count() == 10);

        CGraphEngine engine(graph.header().vertex_count());
        xr_vector<u32> path;

        // любая местность: короткая дорога 0 -> 1 -> 2 (20 м), а не 0 -> 3 -> 2 (35 м)
        GameGraph::TERRAIN_VECTOR any_terrain = terrain(255);
        GraphEngineSpace::CGameVertexParams any(any_terrain);
        REQUIRE(engine.search(graph, u32(0), u32(2), &path, any));
        CHECK(path == xr_vector<u32>{ 0, 1, 2 });

        // вершина 1 закрыта: объезд через 3
        graph.accessible(1, false);
        REQUIRE(engine.search(graph, u32(0), u32(2), &path, any));
        CHECK(path == xr_vector<u32>{ 0, 3, 2 });

        // тому, кому годится только местность типа 1, через вершину 3 (тип 9) нельзя: пути нет
        GameGraph::TERRAIN_VECTOR first_terrain = terrain(1);
        GraphEngineSpace::CGameVertexParams typed(first_terrain);
        CHECK_FALSE(engine.search(graph, u32(0), u32(2), &path, typed));
        graph.accessible(1, true);
        REQUIRE(engine.search(graph, u32(0), u32(2), &path, typed));
        CHECK(path == xr_vector<u32>{ 0, 1, 2 });

        // через границу уровней и до вершины без рёбер
        REQUIRE(engine.search(graph, u32(3), u32(4), &path, any));
        CHECK(path == xr_vector<u32>{ 3, 0, 1, 2, 4 }); // 5 + 10 + 10 + 7 = 32 против 30 + 7 = 37
        CHECK_FALSE(engine.search(graph, u32(0), u32(5), &path, any));
    }

    TEST_CASE("game graph: the nearest vertex of another level")
    {
        std::vector<u8> bytes = make_search_graph();
        IReader reader(bytes.data(), bytes.size());
        CGameGraph graph(reader);
        CGraphEngine engine(graph.header().vertex_count());

        // так игра ищет, куда поставить игрока при переходе на уровень: цель не задана, годится первая же
        // (ближайшая по дороге) вершина нужного уровня
        GraphEngineSpace::CGameLevelParams to_jupiter(115);
        REQUIRE(engine.search(graph, u32(0), u32(GameGraph::_GRAPH_ID(-1)), nullptr, to_jupiter));
        CHECK(to_jupiter.selected_vertex_id() == 4);

        xr_vector<u32> path;
        GraphEngineSpace::CGameLevelParams with_path(115);
        REQUIRE(engine.search(graph, u32(3), u32(GameGraph::_GRAPH_ID(-1)), &path, with_path));
        CHECK(with_path.selected_vertex_id() == 4);
        CHECK(path.front() == 3);
        CHECK(path.back() == 4);

        // уровень, на который дороги нет
        GraphEngineSpace::CGameLevelParams nowhere(200);
        CHECK_FALSE(engine.search(graph, u32(0), u32(GameGraph::_GRAPH_ID(-1)), nullptr, nowhere));
        CHECK(nowhere.selected_vertex_id() == u32(-1));

        // стоим уже на нужном уровне - это и есть ответ
        GraphEngineSpace::CGameLevelParams here(108);
        REQUIRE(engine.search(graph, u32(1), u32(GameGraph::_GRAPH_ID(-1)), nullptr, here));
        CHECK(here.selected_vertex_id() == 1);
    }
}

#endif // XR_PLATFORM_WINDOWS
