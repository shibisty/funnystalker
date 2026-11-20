// net1435 (пакет 10): xrAICore - граф игры (CGameGraph) и обобщённый граф (CGraphAbstract).
//
// Граф игры - карта мира для симуляции: вершины с уровнем и координатами, рёбра-переходы, точки появления, таблицы
// «ячейка ИИ-сетки уровня -> вершина графа». Он лежит внутри all.spawn; движок читает его прямо из байтов потока.
// Тест собирает маленький граф по байтам, читает его настоящим CGameGraph и проверяет каждое обращение; затем
// дополняет граф уровнем без ИИ-сетки (game_graph_extend, net1434) и читает результат тем же классом - это то,
// что происходит при загрузке мира с картами без симуляции.
//
// net1435 (пакет 12): класс берётся из xrAICore.dll, как и в остальных тестах xrAICore. Раньше тест определял
// XRAICORE_API пустым и обходился без dll, но два определения одного класса (своё и из dll) в одной программе
// не уживаются: компоновщик нашёл деструктор дважды.
#include "tests.h"

#include "Core/xrCore/common/LevelStructure.hpp"

// clang-format off
#include "Game/xrAICore/AISpaceBase.hpp"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "Game/xrAICore/Navigation/game_graph_extend.h"
#include "Game/xrAICore/Navigation/graph_abstract.h"
// clang-format on

#include <cstring>
#include <string>
#include <vector>

namespace
{
struct graph_bytes
{
    std::vector<u8> data;

    template <typename T>
    graph_bytes& put(T value)
    {
        const u8* bytes = reinterpret_cast<const u8*>(&value);
        data.insert(data.end(), bytes, bytes + sizeof(T));
        return *this;
    }

    graph_bytes& text(const char* value)
    {
        data.insert(data.end(), value, value + std::strlen(value) + 1);
        return *this;
    }

    graph_bytes& fill(size_t count, u8 value)
    {
        data.insert(data.end(), count, value);
        return *this;
    }
};

constexpr u32 vertex_size = 42, edge_size = 6, point_size = 20;

// Два уровня (zaton - 108, jupiter - 115), три вершины:
//   0 (zaton):   рёбра -> 1 (10 м), -> 2 (25 м); одна точка появления
//   1 (zaton):   ребро -> 0 (10 м)
//   2 (jupiter): ребро -> 0 (25 м); две точки появления
// Таблицы: zaton - 4 ячейки (вершины 0, 0, 1, 1), jupiter - 2 ячейки (вершина 2).
std::vector<u8> make_graph()
{
    graph_bytes b;
    b.put<u8>(XRAI_VERSION_CS_COP).put<u16>(3).put<u32>(4).put<u32>(3);
    b.fill(16, 0xAB); // идентификатор графа
    b.put<u8>(2);
    b.text("zaton").put(100.f).put(0.f).put(-50.f).put<u8>(108).text("zaton_section").fill(16, 0x11);
    b.text("jupiter").put(0.f).put(0.f).put(0.f).put<u8>(115).text("jupiter_section").fill(16, 0x22);

    const u32 edges_at = 3 * vertex_size;
    const u32 points_at = edges_at + 4 * edge_size;
    const auto vertex = [&](float x, u32 level, u32 node, u32 edge_index, u8 edges, u32 point_index, u8 points)
    {
        b.put(x).put(1.f).put(2.f);                    // точка на уровне
        b.put(x + 1000.f).put(0.f).put(0.f);           // точка в мире
        b.put<u32>(level | (node << 8));               // уровень (8 бит) и ячейка ИИ-сетки (24 бита)
        b.put<u8>(1).put<u8>(2).put<u8>(3).put<u8>(4); // типы местности
        b.put<u32>(edges_at + edge_index * edge_size).put<u32>(points_at + point_index * point_size);
        b.put<u8>(edges).put<u8>(points);
    };
    vertex(10.f, 108, 7, 0, 2, 0, 1);
    vertex(20.f, 108, 8, 2, 1, 1, 0);
    vertex(30.f, 115, 9, 3, 1, 1, 2);

    b.put<u16>(1).put(10.f).put<u16>(2).put(25.f); // рёбра вершины 0
    b.put<u16>(0).put(10.f);                       // вершины 1
    b.put<u16>(0).put(25.f);                       // вершины 2

    b.put(1.f).put(2.f).put(3.f).put<u32>(70).put(0.5f); // точка появления вершины 0
    b.put(4.f).put(5.f).put(6.f).put<u32>(90).put(1.5f); // вершины 2
    b.put(7.f).put(8.f).put(9.f).put<u32>(91).put(2.5f);

    // таблицы по возрастанию номера уровня: размер (вместе с полем размера), заголовок 44 байта, ячейки по 6 байт
    b.put<u32>(4 + 44 + 4 * 6).put<u32>(XRAI_VERSION_CS_COP).put<u32>(4).put<u32>(3).fill(16, 0x11).fill(16, 0xAB);
    b.put<u16>(0).put(0.5f).put<u16>(0).put(1.5f).put<u16>(1).put(2.5f).put<u16>(1).put(3.5f);
    b.put<u32>(4 + 44 + 2 * 6).put<u32>(XRAI_VERSION_CS_COP).put<u32>(2).put<u32>(3).fill(16, 0x22).fill(16, 0xAB);
    b.put<u16>(2).put(0.25f).put<u16>(2).put(0.75f);
    return b.data;
}

Fvector vec(float x, float y, float z)
{
    Fvector v;
    v.set(x, y, z);
    return v;
}

// Таблица соответствия при разрушении закрывает свой файл через файловую систему, даже когда читалась из памяти.
// В тестах файловой системы нет - на время кейса ставится пустой объект (без путей и без обхода диска).
struct fs_stub
{
    bool own = false;

    fs_stub()
    {
        if (!xr_FS)
        {
            xr_FS = xr_make_unique<CLocatorAPI>();
            own = true;
        }
    }

    ~fs_stub()
    {
        if (own)
            xr_FS = nullptr;
    }
};
} // namespace

TEST_SUITE("ai_game_graph")
{
    TEST_CASE("header: counts and levels by number and by name")
    {
        std::vector<u8> bytes = make_graph();
        IReader reader(bytes.data(), bytes.size());
        CGameGraph graph(reader);

        CHECK(graph.header().version() == XRAI_VERSION_CS_COP);
        CHECK(graph.header().vertex_count() == 3);
        CHECK(graph.header().edge_count() == 4);
        CHECK(graph.header().death_point_count() == 3);
        CHECK(graph.header().level_count() == 2);
        CHECK(graph.header().guid().g[0] == 0xABABABABABABABABull);

        CHECK(graph.header().level_exist(GameGraph::_LEVEL_ID(108)));
        CHECK_FALSE(graph.header().level_exist(GameGraph::_LEVEL_ID(1)));
        CHECK(graph.header().level_exist("jupiter"));
        CHECK_FALSE(graph.header().level_exist("pripyat"));
        CHECK_FALSE(graph.header().level_exist("Jupiter")); // имя уровня - с учётом регистра

        const GameGraph::SLevel& zaton = graph.header().level(GameGraph::_LEVEL_ID(108));
        CHECK(std::string(zaton.name().c_str()) == "zaton");
        CHECK(std::string(zaton.section().c_str()) == "zaton_section");
        CHECK(zaton.offset().similar(vec(100, 0, -50)));
        CHECK(zaton.guid().g[1] == 0x1111111111111111ull);
        CHECK(graph.header().level("jupiter").id() == 115);
        CHECK(graph.header().level("pripyat", true) == nullptr); // «мягкий» поиск: нет уровня - nullptr
    }

    TEST_CASE("vertices, edges and spawn points are read straight from the stream")
    {
        std::vector<u8> bytes = make_graph();
        IReader reader(bytes.data(), bytes.size());
        CGameGraph graph(reader);

        CHECK(graph.valid_vertex_id(2));
        CHECK_FALSE(graph.valid_vertex_id(3));

        const CGameGraph::CGameVertex* first = graph.vertex(0);
        CHECK(first->level_id() == 108);
        CHECK(first->level_vertex_id() == 7);
        CHECK(first->level_point().similar(vec(10, 1, 2)));
        CHECK(first->game_point().similar(vec(1010, 0, 0)));
        CHECK(first->edge_count() == 2);
        CHECK(first->death_point_count() == 1);
        CHECK(first->vertex_type()[2] == 3);
        CHECK(graph.vertex(2)->level_id() == 115);
        CHECK(graph.vertex(2)->level_vertex_id() == 9);
        CHECK(graph.vertex_id(graph.vertex(1)) == 1);

        CGameGraph::const_iterator edge, end;
        graph.begin(0, edge, end);
        REQUIRE(end - edge == 2);
        CHECK(graph.value(0, edge) == 1);
        CHECK(graph.edge_weight(edge) == 10.f);
        ++edge;
        CHECK(graph.value(0, edge) == 2);
        CHECK(graph.edge_weight(edge) == 25.f);
        graph.begin(1, edge, end);
        CHECK(end - edge == 1);

        CHECK(graph.distance(0, 2) == 25.f);
        CHECK(graph.distance(2, 0) == 25.f);
        CHECK(graph.distance(1, 0) == 10.f);

        CGameGraph::const_spawn_iterator point, last;
        graph.begin_spawn(2, point, last);
        REQUIRE(last - point == 2);
        CHECK(point->level_point().similar(vec(4, 5, 6)));
        CHECK(point->level_vertex_id() == 90);
        CHECK(point->distance() == 1.5f);
        CHECK((point + 1)->level_vertex_id() == 91);
        graph.begin_spawn(1, point, last);
        CHECK(last == point); // у вершины 1 точек нет

        // вершину можно закрыть для поиска пути и открыть обратно; сам поток при этом не меняется
        CHECK(graph.accessible(1));
        graph.accessible(1, false);
        CHECK_FALSE(graph.accessible(1));
        CHECK(graph.accessible(0));
        graph.accessible(1, true);
        CHECK(graph.accessible(1));

        GameGraph::_GRAPH_ID invalid = 0;
        graph.set_invalid_vertex(invalid);
        CHECK(invalid == 0xFFFF);
        CHECK_FALSE(graph.valid_vertex_id(invalid));

        // маска типов местности: 255 - «любой»
        const GameGraph::_LOCATION_ID any_second[4] = { 1, 255, 3, 4 };
        const GameGraph::_LOCATION_ID other[4] = { 1, 2, 9, 4 };
        CHECK(graph.mask(any_second, first->vertex_type()));
        CHECK_FALSE(graph.mask(other, first->vertex_type()));
    }

    TEST_CASE("the cross table of the current level maps AI cells to graph vertices")
    {
        fs_stub fs;
        std::vector<u8> bytes = make_graph();
        IReader reader(bytes.data(), bytes.size());
        CGameGraph graph(reader);

        graph.set_current_level(108);
        CHECK(graph.cross_table().header().version() == XRAI_VERSION_CS_COP);
        CHECK(graph.cross_table().header().level_vertex_count() == 4);
        CHECK(graph.cross_table().header().game_vertex_count() == 3);
        CHECK(graph.cross_table().header().level_guid().g[0] == 0x1111111111111111ull);
        CHECK(graph.cross_table().vertex(0).game_vertex_id() == 0);
        CHECK(graph.cross_table().vertex(2).game_vertex_id() == 1);
        CHECK(graph.cross_table().vertex(2).distance() == 2.5f);
        CHECK(graph.current_level_vertex() == 0); // первая вершина графа на этом уровне

        graph.set_current_level(115); // таблица второго уровня лежит следом за первой
        CHECK(graph.cross_table().header().level_vertex_count() == 2);
        CHECK(graph.cross_table().vertex(1).game_vertex_id() == 2);
        CHECK(graph.cross_table().vertex(1).distance() == 0.75f);
        CHECK(graph.current_level_vertex() == 2);
    }

    TEST_CASE("saving the graph gives the same bytes")
    {
        std::vector<u8> bytes = make_graph();
        IReader reader(bytes.data(), bytes.size());
        CGameGraph graph(reader);

        CMemoryWriter writer;
        graph.save(writer);
        REQUIRE(writer.size() == bytes.size());
        CHECK(std::memcmp(writer.pointer(), bytes.data(), bytes.size()) == 0);
    }

    TEST_CASE("a graph extended with a level without AI is read by the same class")
    {
        fs_stub fs;
        const std::vector<u8> original = make_graph();
        std::vector<game_graph_extend::new_level> wanted(2);
        wanted[0].name = "mp_atp";
        wanted[0].point[0] = 1.f;
        wanted[0].point[1] = 2.f;
        wanted[0].point[2] = 3.f;
        wanted[1].name = "zaton"; // уже есть в графе - пропускается

        std::vector<u8> extended;
        REQUIRE(game_graph_extend::extend(original.data(), original.size(), wanted, extended) == 1);

        IReader reader(extended.data(), extended.size());
        CGameGraph graph(reader);
        CHECK(graph.header().level_count() == 3);
        CHECK(graph.header().vertex_count() == 4);
        CHECK(graph.header().edge_count() == 4);
        CHECK(graph.header().guid().g[0] == 0xABABABABABABABABull); // идентификатор графа прежний

        const GameGraph::SLevel* added = graph.header().level("mp_atp", true);
        REQUIRE(added != nullptr);
        CHECK(added->id() == 116); // следующий номер после наибольшего

        // новая вершина: на новом уровне, в точке появления, без рёбер
        const CGameGraph::CGameVertex* vertex = graph.vertex(3);
        CHECK(vertex->level_id() == 116);
        CHECK(vertex->level_point().similar(vec(1, 2, 3)));
        CHECK(vertex->edge_count() == 0);
        CHECK(vertex->death_point_count() == 0);

        // прежнее на месте: рёбра и точки сдвинулись в потоке, но читаются те же
        CHECK(graph.vertex(0)->level_point().similar(vec(10, 1, 2)));
        CHECK(graph.distance(0, 2) == 25.f);
        CHECK(graph.distance(1, 0) == 10.f);
        CGameGraph::const_spawn_iterator point, last;
        graph.begin_spawn(2, point, last);
        REQUIRE(last - point == 2);
        CHECK(point->level_vertex_id() == 90);

        graph.set_current_level(108);
        CHECK(graph.cross_table().header().level_vertex_count() == 4);
        CHECK(graph.cross_table().vertex(2).game_vertex_id() == 1);

        // у нового уровня таблица без ячеек - по этому признаку движок понимает, что ИИ-сетки нет
        graph.set_current_level(116);
        CHECK(graph.cross_table().header().level_vertex_count() == 0);
        CHECK(graph.current_level_vertex() == 3);
    }
}

TEST_SUITE("ai_graph_abstract")
{
    TEST_CASE("vertices and weighted edges; removing a vertex removes its edges in both directions")
    {
        CGraphAbstract<> graph;
        CHECK(graph.empty());
        for (u32 id : { 10u, 20u, 30u })
            graph.add_vertex(Loki::EmptyType(), id);
        CHECK(graph.vertex_count() == 3);
        CHECK(graph.vertex(20) != nullptr);
        CHECK(graph.vertex(99) == nullptr);

        graph.add_edge(10, 20, 1.5f);     // одно направление
        graph.add_edge(20, 30, 2.f, 7.f); // туда 2, обратно 7
        CHECK(graph.edge_count() == 3);
        REQUIRE(graph.edge(10, 20) != nullptr);
        CHECK(graph.edge(10, 20)->weight() == 1.5f);
        CHECK(graph.edge(20, 10) == nullptr); // обратного ребра нет
        CHECK(graph.edge(20, 30)->weight() == 2.f);
        CHECK(graph.edge(30, 20)->weight() == 7.f);
        CHECK(graph.edge(99, 10) == nullptr);

        CGraphAbstract<>::const_iterator edge, end;
        graph.begin(u32(20), edge, end);
        REQUIRE(end - edge == 1);
        CHECK(graph.value(20, edge) == 30);
        CHECK(graph.get_edge_weight(20, 30, edge) == 2.f);

        graph.remove_edge(30, 20);
        CHECK(graph.edge_count() == 2);
        CHECK(graph.edge(30, 20) == nullptr);

        graph.remove_vertex(20); // уходят и 10 -> 20, и 20 -> 30
        CHECK(graph.vertex_count() == 2);
        CHECK(graph.edge_count() == 0);
        CHECK(graph.edge(10, 20) == nullptr);
        graph.begin(u32(10), edge, end);
        CHECK(edge == end);

        graph.clear();
        CHECK(graph.empty());
    }
}
