// net1435 (пакет 11): xrAICore - сетка ИИ уровня (CLevelGraph).
//
// Сетка ИИ - клетки пола уровня, по которым ходят НПС: по ней ищутся «в какой клетке эта точка», соседи, прямая
// видимость по полу. Тест: пустая сетка уровня без ИИ (net1423, карты без симуляции) и настоящий CLevelGraph на
// собранном по байтам файле level.ai из девяти клеток 3 х 3 с шагом 1 м.
//
// В отличие от графа игры, CLevelGraph живёт в xrAICore.dll - xrTests на неё ссылается.
#include "tests.h"

#include "Engine/xrEngine/stdafx.h"

// clang-format off
#include "Game/xrAICore/AISpaceBase.hpp"
#include "Game/xrAICore/Navigation/level_graph.h"
// clang-format on

#include "ai_test_data.h"

using namespace ai_test;

TEST_SUITE("ai_level_graph")
{
    TEST_CASE("a level without AI has an empty grid that still answers questions")
    {
        CLevelGraph graph{ CLevelGraph::no_ai_tag{} };

        CHECK(graph.header().version() == u32(XRAI_CURRENT_VERSION));
        CHECK(graph.header().vertex_count() == 0);
        CHECK(graph.header().cell_size() == doctest::Approx(0.7f));
        CHECK(graph.header().box().vMin.similar(vec(-1024, -1024, -1024)));
        CHECK(graph.header().box().vMax.similar(vec(1024, 1024, 1024)));
        CHECK(graph.begin() == graph.end());

        // ни одна клетка не годна - по этому остальной код и понимает, что сетки нет
        CHECK_FALSE(graph.valid_vertex_id(0));
        CHECK_FALSE(graph.valid_vertex_id(u32(-1)));
        CHECK_FALSE(graph.is_accessible(0));
        CHECK(graph.valid_vertex_position(vec(0, 0, 0)));   // точка внутри границ - допустимый вопрос
        CHECK(graph.vertex_id(vec(10, 0, -20)) == u32(-1)); // ответ: клетки нет
        CHECK_FALSE(graph.valid_vertex_position(vec(5000, 0, 0)));

        // номер уровня хранится и на пустой сетке
        CHECK(graph.level_id() == GameGraph::_LEVEL_ID(-1));
        graph.level_id(GameGraph::_LEVEL_ID(116));
        CHECK(graph.level_id() == 116);
    }

    TEST_CASE_FIXTURE(level_sandbox, "grid from level.ai: cells, their positions and the cell under a point")
    {
        REQUIRE(graph->header().vertex_count() == 9);
        CHECK(graph->header().cell_size() == 1.f);
        CHECK(graph->row_length() == 3);
        CHECK(graph->max_x() == 2);
        CHECK(graph->max_z() == 2);
        CHECK(graph->end() - graph->begin() == 9);
        CHECK(graph->valid_vertex_id(8));
        CHECK_FALSE(graph->valid_vertex_id(9));

        for (u32 x = 0; x < side; ++x)
        {
            for (u32 z = 0; z < side; ++z)
            {
                const u32 id = cell_id(x, z);
                CAPTURE(id);
                const float y = id == 8 ? 5.f : 0.f;
                // центр клетки
                CHECK(graph->vertex_position(id).similar(vec(float(x), y, float(z)), 0.001f));
                // любая точка в пределах половины шага от центра - эта клетка
                CHECK(graph->vertex_id(vec(float(x) + 0.3f, y + 0.5f, float(z) - 0.2f)) == id);
                CHECK(graph->inside(id, vec(float(x) - 0.4f, y, float(z) + 0.4f)));
                CHECK(graph->vertex_plane_y(id) == doctest::Approx(y).epsilon(0.001));
            }
        }
        CHECK_FALSE(graph->inside(4, vec(2, 0, 1)));
        CHECK(graph->vertex(graph->vertex(4)) == 4); // номер <-> указатель
        CHECK(graph->vertex_id(graph->vertex(7)) == 7);
        CHECK(graph->vertex_plane_y(4, 1.3f, 0.8f) == doctest::Approx(0.f).epsilon(0.001)); // пол ровный

        // границы сетки шире крайних центров на полшага
        CHECK(graph->valid_vertex_position(vec(-0.4f, 0, 0)));
        CHECK_FALSE(graph->valid_vertex_position(vec(-0.6f, 0, 0)));
        CHECK(graph->valid_vertex_position(vec(2.4f, 0, 2.4f)));
        CHECK_FALSE(graph->valid_vertex_position(vec(0, 0, 2.6f)));
    }

    TEST_CASE_FIXTURE(level_sandbox, "neighbours of a cell and blocked cells")
    {
        CLevelGraph::const_iterator link, end;
        graph->begin(4u, link, end); // у клетки всегда четыре связи
        CHECK(link == 0);
        CHECK(end == 4);

        // центральная клетка: соседи по -x, +z, +x, -z
        CHECK(graph->value(4u, 0) == cell_id(0, 1));
        CHECK(graph->value(4u, 1) == cell_id(1, 2));
        CHECK(graph->value(4u, 2) == cell_id(2, 1));
        CHECK(graph->value(4u, 3) == cell_id(1, 0));

        // угловая: связи наружу есть, но ведут в негодную клетку
        CHECK_FALSE(graph->valid_vertex_id(graph->value(0u, 0)));
        CHECK(graph->value(0u, 1) == cell_id(0, 1));
        CHECK(graph->value(0u, 2) == cell_id(1, 0));
        CHECK_FALSE(graph->valid_vertex_id(graph->value(0u, 3)));

        // клетку можно закрыть (занята, дверь) и открыть обратно
        CHECK(graph->is_accessible(4));
        graph->set_mask(4u);
        CHECK_FALSE(graph->is_accessible(4));
        CHECK(graph->is_accessible(5));
        graph->clear_mask(4u);
        CHECK(graph->is_accessible(4));
        CHECK_FALSE(graph->is_accessible(99)); // клетки нет - недоступна
    }

    TEST_CASE_FIXTURE(level_sandbox, "a straight walk over the grid: reachable, blocked, outside")
    {
        const u32 start = cell_id(0, 1), middle = cell_id(1, 1), finish = cell_id(2, 1);
        Fvector2 from, to, outside;
        from.set(0.f, 1.f);
        to.set(2.f, 1.f);
        outside.set(10.f, 1.f);

        // «дойду ли по прямой»: номер клетки назначения или «нет»
        CHECK(graph->check_position_in_direction_slow(start, from, to) == finish);
        CHECK(graph->check_position_in_direction_slow(start, from, outside) == u32(-1));

        // Прямой путь: точка старта и точки пересечения границ клеток, каждая - с клеткой, ИЗ которой выходят.
        // Саму цель и её клетку функция в список не кладёт - это делает вызывающий.
        xr_vector<Fvector> points;
        xr_vector<u32> cells;
        REQUIRE(graph->create_straight_path(start, vec(0, 0, 1), vec(2, 0, 1), points, cells, true));
        REQUIRE(cells.size() == 3);
        REQUIRE(points.size() == 3);
        CHECK(cells[0] == start);
        CHECK(cells[1] == start);
        CHECK(cells[2] == middle);
        CHECK(points[0].similar(vec(0, 0, 1), 0.001f));
        CHECK(points[1].similar(vec(0.5f, 0, 1), 0.001f)); // граница между клетками 0 и 1 по x
        CHECK(points[2].similar(vec(1.5f, 0, 1), 0.001f));

        // закрытая клетка на пути: «дойду ли» отвечает «нет»...
        graph->set_mask(middle);
        CHECK(graph->check_position_in_direction_slow(start, from, to) == u32(-1));
        // ...а построение прямого пути, как есть, закрытых клеток не замечает и путь строит. Вариант этой же
        // функции для двумерных точек с произвольным типом узла (в заголовке) закрытые клетки проверяет.
        CHECK(graph->create_straight_path(start, vec(0, 0, 1), vec(2, 0, 1), points, cells, true));
        graph->clear_mask(middle);
        CHECK(graph->check_position_in_direction_slow(start, from, to) == finish);

        // цель за границами сетки
        CHECK_FALSE(graph->create_straight_path(start, vec(0, 0, 1), vec(10, 0, 1), points, cells, true));
    }
}
