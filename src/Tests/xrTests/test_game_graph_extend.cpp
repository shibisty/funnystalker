// net1434: дополнение графа игры уровнями с диска (doc/world_layers_plan.md,
// шаг 1) - разбор потока графа и вставка уровней без ИИ-сетки.
//
// Граф собирается здесь же по байтам: тест не зависит от all.spawn и от xrCore
// (как и сам заголовок), поэтому подключает doctest напрямую, а не tests.h.
// Раскладка - по game_graph_inline.h, она же описана в game_graph_extend.h;
// ожидаемые числа посчитаны руками и стоят в комментариях у проверок.
#include "doctest/doctest.h"

#include "Game/xrAICore/Navigation/game_graph_extend.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace
{
namespace gge = game_graph_extend;

struct bytes
{
    std::vector<uint8_t> d;

    template <typename T>
    bytes& put(T v)
    {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
        d.insert(d.end(), p, p + sizeof(T));
        return *this;
    }

    bytes& str(const char* s)
    {
        d.insert(d.end(), s, s + std::strlen(s) + 1);
        return *this;
    }

    bytes& fill(size_t n, uint8_t v)
    {
        d.insert(d.end(), n, v);
        return *this;
    }
};

template <typename T>
T at(const std::vector<uint8_t>& d, size_t offset)
{
    T v;
    std::memcpy(&v, d.data() + offset, sizeof(T));
    return v;
}

struct vertex_spec
{
    uint8_t level;
    uint8_t edges;
    uint8_t points;
};

// Граф: уровни (имя, номер), вершины с рёбрами и точками смерти подряд, таблица
// соответствия на каждый уровень (ячеек - по счётчику). Идентификатор графа -
// 16 байт 0xAB, версия 10.
std::vector<uint8_t> make_graph(const std::vector<std::pair<const char*, uint8_t>>& levels, const std::vector<vertex_spec>& vertices,
    const std::vector<uint32_t>& cells)
{
    uint32_t edge_count = 0, point_count = 0;
    for (const vertex_spec& v : vertices)
    {
        edge_count += v.edges;
        point_count += v.points;
    }
    bytes b;
    b.put<uint8_t>(10).put<uint16_t>(uint16_t(vertices.size())).put<uint32_t>(edge_count).put<uint32_t>(point_count);
    b.fill(16, 0xAB);
    b.put<uint8_t>(uint8_t(levels.size()));
    for (const auto& [name, id] : levels)
    {
        b.str(name).put(1.f).put(2.f).put(3.f).put<uint8_t>(id).str("section");
        b.fill(16, id);
    }
    const uint32_t vertices_size = uint32_t(vertices.size() * gge::vertex_size);
    uint32_t edge_at = vertices_size, point_at = vertices_size + edge_count * uint32_t(gge::edge_size);
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        const vertex_spec& v = vertices[i];
        b.put(float(i)).put(0.f).put(0.f).put(float(i) + 100.f).put(0.f).put(0.f);
        b.put<uint32_t>(uint32_t(v.level) | (uint32_t(i) << 8)); // уровень и ячейка
        b.fill(4, 0);
        b.put<uint32_t>(edge_at).put<uint32_t>(point_at).put<uint8_t>(v.edges).put<uint8_t>(v.points);
        edge_at += v.edges * uint32_t(gge::edge_size);
        point_at += v.points * uint32_t(gge::death_point_size);
    }
    b.fill(edge_count * gge::edge_size, 0xE0);
    b.fill(point_count * gge::death_point_size, 0xD0);
    for (size_t i = 0; i < levels.size(); ++i)
    {
        b.put<uint32_t>(uint32_t(4 + gge::cross_header_size + cells[i] * 6));
        b.put<uint32_t>(10).put<uint32_t>(cells[i]).put<uint32_t>(1);
        b.fill(16, levels[i].second).fill(16, 0xAB);
        b.fill(cells[i] * 6, 0xC0);
    }
    return b.d;
}

// два уровня (номера 108 и 115), три вершины: 2 рёбра + 1 точка, 0 + 0, 1 ребро
// + 2 точки
std::vector<uint8_t> two_levels()
{
    return make_graph(
        {
            {   "zaton", 108 },
            { "jupiter", 115 }
    },
        { { 108, 2, 1 }, { 108, 0, 0 }, { 115, 1, 2 } }, { 5, 3 });
}
} // namespace

TEST_SUITE("game_graph_extend")
{
    TEST_CASE("parse reads the header and finds every block")
    {
        const std::vector<uint8_t> g = two_levels();
        gge::layout graph;
        REQUIRE(gge::parse(g.data(), g.size(), graph));
        CHECK(graph.version == 10);
        CHECK(graph.vertex_count == 3);
        CHECK(graph.edge_count == 3);
        CHECK(graph.death_point_count == 3);
        REQUIRE(graph.levels.size() == 2);
        CHECK(graph.levels[0].name == "zaton");
        CHECK(graph.levels[0].id == 108);
        CHECK(graph.levels[1].name == "jupiter");
        CHECK(graph.levels[1].section == "section");
        // заголовок: 28 постоянных байт + уровни (имя\0 + 12 + 1 + "section\0" +
        // 16): 6+37 и 8+37
        CHECK(graph.vertices_begin == 28 + 43 + 45);
        CHECK(graph.edges_begin == graph.vertices_begin + 3 * 42);
        CHECK(graph.cross_begin == graph.edges_begin + 3 * 6 + 3 * 20);
        CHECK(gge::has_level(graph, "jupiter"));
        CHECK_FALSE(gge::has_level(graph, "mp_atp"));
    }

    TEST_CASE("parse rejects a stream that does not add up")
    {
        std::vector<uint8_t> g = two_levels();
        gge::layout graph;
        CHECK_FALSE(gge::parse(nullptr, 0, graph));
        CHECK_FALSE(gge::parse(g.data(), 10, graph)); // короче постоянной части заголовка
        CHECK_FALSE(gge::parse(g.data(), g.size() - 1,
            graph)); // последняя таблица обрезана
        g.push_back(0);
        CHECK_FALSE(gge::parse(g.data(), g.size(), graph)); // лишний байт после таблиц
        g.pop_back();
        std::vector<uint8_t> broken = g;
        broken[1] = 0xFF; // вершин заявлено больше, чем есть
        broken[2] = 0x7F;
        CHECK_FALSE(gge::parse(broken.data(), broken.size(), graph));
        std::vector<uint8_t> no_end = g;
        std::fill(no_end.begin() + 28, no_end.end(),
            uint8_t(0x41)); // имя уровня без завершающего нуля
        CHECK_FALSE(gge::parse(no_end.data(), no_end.size(), graph));
    }

    TEST_CASE("extend appends levels and keeps what was there")
    {
        const std::vector<uint8_t> g = two_levels();
        gge::layout before;
        REQUIRE(gge::parse(g.data(), g.size(), before));

        std::vector<gge::new_level> add(2);
        add[0].name = "mp_atp";
        add[0].point[0] = 10.f;
        add[0].point[1] = 20.f;
        add[0].point[2] = 30.f;
        add[1].name = "mp_pool";
        std::vector<uint8_t> out;
        REQUIRE(gge::extend(g.data(), g.size(), add, out) == 2);

        gge::layout after;
        REQUIRE(gge::parse(out.data(), out.size(),
            after)); // новый поток сходится сам с собой
        CHECK(after.vertex_count == 5);
        CHECK(after.edge_count == 3);
        CHECK(after.death_point_count == 3);
        REQUIRE(after.levels.size() == 4);
        CHECK(after.levels[0].name == "zaton");
        CHECK(after.levels[1].id == 115);
        CHECK(after.levels[2].name == "mp_atp");
        CHECK(after.levels[2].id == 116); // следующий за наибольшим прежним
        CHECK(after.levels[3].name == "mp_pool");
        CHECK(after.levels[3].id == 117);
        CHECK(std::memcmp(out.data() + 11, g.data() + 11, 16) == 0); // идентификатор графа прежний

        // прежние вершины: всё как было, кроме смещений - они выросли на две
        // вставленные вершины (84 байта)
        for (uint32_t i = 0; i < 3; ++i)
        {
            const size_t was = before.vertices_begin + i * 42, now = after.vertices_begin + i * 42;
            CHECK(std::memcmp(out.data() + now, g.data() + was, 32) == 0);
            CHECK(at<uint32_t>(out, now + 32) == at<uint32_t>(g, was + 32) + 84);
            CHECK(at<uint32_t>(out, now + 36) == at<uint32_t>(g, was + 36) + 84);
            CHECK(out[now + 40] == g[was + 40]);
            CHECK(out[now + 41] == g[was + 41]);
        }
        // смещение рёбер первой вершины по-прежнему указывает на начало рёбер
        CHECK(after.vertices_begin + at<uint32_t>(out, after.vertices_begin + 32) == after.edges_begin);

        // новая вершина: точка появления, номер уровня, ячейка 0, ни рёбер, ни
        // точек
        const size_t v = after.vertices_begin + 3 * 42;
        CHECK(at<float>(out, v) == 10.f);
        CHECK(at<float>(out, v + 4) == 20.f);
        CHECK(at<float>(out, v + 8) == 30.f);
        CHECK(at<float>(out, v + 12) == 20010.f); // смещение уровня на общей карте + точка
        CHECK(at<uint32_t>(out, v + 24) == 116u);
        CHECK(out[v + 40] == 0);
        CHECK(out[v + 41] == 0);
        CHECK(at<uint32_t>(out, v + 42 + 24) == 117u);

        // рёбра, точки и прежние таблицы - байт в байт
        const size_t tail = g.size() - before.edges_begin;
        CHECK(std::memcmp(out.data() + after.edges_begin, g.data() + before.edges_begin, tail) == 0);

        // таблицы новых уровней - в конце: размер 48, ячеек 0, вершин графа 1,
        // идентификатор графа
        const size_t table = out.size() - 2 * 48;
        CHECK(at<uint32_t>(out, table) == 48u);
        CHECK(at<uint32_t>(out, table + 4) == 10u); // версия, как у прежних таблиц
        CHECK(at<uint32_t>(out, table + 8) == 0u);
        CHECK(at<uint32_t>(out, table + 12) == 1u);
        CHECK(out[table + 32] == 0xAB);
        // прирост: записи уровней (имя\0 + 12 + 1 + секция\0 + 16: 43 для mp_atp,
        // 45 для mp_pool), две вершины, две таблицы
        CHECK(out.size() == g.size() + 43 + 45 + 2 * 42 + 2 * 48);
    }

    TEST_CASE("extend skips known and repeated levels")
    {
        const std::vector<uint8_t> g = two_levels();
        std::vector<gge::new_level> add(4);
        add[0].name = "zaton"; // уже в графе
        add[1].name = "mp_atp";
        add[2].name = "mp_atp"; // дважды
        add[3].name = "";       // без имени
        std::vector<uint8_t> out;
        CHECK(gge::extend(g.data(), g.size(), add, out) == 1);
        gge::layout after;
        REQUIRE(gge::parse(out.data(), out.size(), after));
        CHECK(after.levels.size() == 3);

        std::vector<uint8_t> untouched{ 1, 2, 3 };
        CHECK(gge::extend(g.data(), g.size(), { add[0] }, untouched) == 0); // добавлять нечего - out не тронут
        CHECK(untouched.size() == 3);
    }

    TEST_CASE("extend is repeatable and can be applied again")
    {
        const std::vector<uint8_t> g = two_levels();
        std::vector<gge::new_level> add(1);
        add[0].name = "mp_atp";
        std::vector<uint8_t> first, second;
        REQUIRE(gge::extend(g.data(), g.size(), add, first) == 1);
        REQUIRE(gge::extend(g.data(), g.size(), add, second) == 1);
        CHECK(first == second); // от состава уровней, а не от времени или адресов

        add[0].name = "mp_pool"; // второй проход по уже дополненному графу
        std::vector<uint8_t> third;
        REQUIRE(gge::extend(first.data(), first.size(), add, third) == 1);
        gge::layout after;
        REQUIRE(gge::parse(third.data(), third.size(), after));
        CHECK(after.levels.size() == 4);
        CHECK(after.levels[3].id == 117);
        CHECK(after.vertex_count == 5);
    }

    TEST_CASE("extend respects the limits of level and vertex numbers")
    {
        // наибольший номер уровня 253 - свободны только 254 и 255
        const std::vector<uint8_t> g = make_graph(
            {
                { "a", 253 }
        },
            { { 253, 0, 0 } }, { 1 });
        std::vector<gge::new_level> add(5);
        for (size_t i = 0; i < add.size(); ++i)
            add[i].name = "mp_" + std::to_string(i);
        std::vector<uint8_t> out;
        CHECK(gge::extend(g.data(), g.size(), add, out) == 2);
        gge::layout after;
        REQUIRE(gge::parse(out.data(), out.size(), after));
        CHECK(after.levels.back().id == 255);

        gge::layout full;
        full.vertex_count = 0xfffd;
        full.levels.push_back({ "a", {}, 1, "" });
        CHECK(gge::capacity(full, 10) == 1); // до 0xfffe включительно; 0xffff - «нет вершины»
    }

    TEST_CASE("extend refuses a broken graph and a world without levels")
    {
        std::vector<uint8_t> g = two_levels();
        std::vector<gge::new_level> add(1);
        add[0].name = "mp_atp";
        std::vector<uint8_t> out;
        CHECK(gge::extend(g.data(), g.size() - 5, add, out) == 0);
        CHECK(out.empty());
        const std::vector<uint8_t> empty = make_graph({}, {}, {});
        CHECK(gge::extend(empty.data(), empty.size(), add, out) == 0);
    }
}
