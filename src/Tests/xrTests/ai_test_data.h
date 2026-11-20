#pragma once
// net1435: общие данные тестов xrAICore - сетка ИИ из девяти клеток в файле level.ai и граф игры по байтам.
// Подключается после заголовков движка (level_graph.h, game_graph.h).
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace ai_test
{
inline Fvector vec(float x, float y, float z)
{
    Fvector v;
    v.set(x, y, z);
    return v;
}

constexpr u32 side = 3; // клеток по стороне; номер клетки = x * side + z
constexpr u32 no_link = NodeCompressed::LINK_MASK;

inline u32 cell_id(u32 x, u32 z)
{
    return x * side + z;
}

// Файл level.ai: заголовок и клетки, отсортированные по упакованной паре (x, z). Связи клетки: 0 - сосед по -x,
// 1 - по +z, 2 - по +x, 3 - по -z. Высота клетки 8 (x = 2, z = 2) - 5 м, остальных - 0.
inline std::vector<u8> make_level_ai()
{
    // Плоскости клеток хранятся сжатой нормалью, а таблицу для её распаковки заполняет запуск ядра
    // (_initialize_cpu), которого в тестах нет. Без таблицы нормаль распаковывается в ноль.
    pvInitializeStatics();

    hdrNODES header{};
    header.version = XRAI_CURRENT_VERSION;
    header.count = side * side;
    header.size = 1.f;    // шаг сетки
    header.size_y = 10.f; // диапазон высот
    header.aabb.vMin.set(0, 0, 0);
    header.aabb.vMax.set(float(side - 1), 10.f, float(side - 1));

    std::vector<u8> bytes(sizeof(header) + header.count * sizeof(NodeCompressed));
    std::memcpy(bytes.data(), &header, sizeof(header));

    const u16 plane_up = pvCompress(vec(0, 1, 0)); // плоскость клетки - горизонтальная
    for (u32 x = 0; x < side; ++x)
    {
        for (u32 z = 0; z < side; ++z)
        {
            NodeCompressed node;
            std::memset(&node, 0, sizeof(node));
            node.link(0, x > 0 ? cell_id(x - 1, z) : no_link);
            node.link(1, z + 1 < side ? cell_id(x, z + 1) : no_link);
            node.link(2, x + 1 < side ? cell_id(x + 1, z) : no_link);
            node.link(3, z > 0 ? cell_id(x, z - 1) : no_link);
            node.plane = plane_up;

            // положение: упакованная пара (x, z) - u32, высота - u16 (доля диапазона высот); поля закрыты, пишем
            // по раскладке: связи 13 байт, укрытия 2 + 2, плоскость 2, затем положение
            const u32 packed_xz = x * side + z;
            const u16 packed_y = (x == 2 && z == 2) ? u16(32768) : u16(0);
            u8* raw = reinterpret_cast<u8*>(&node);
            std::memcpy(raw + 19, &packed_xz, sizeof(packed_xz));
            std::memcpy(raw + 23, &packed_y, sizeof(packed_y));

            std::memcpy(bytes.data() + sizeof(header) + cell_id(x, z) * sizeof(NodeCompressed), &node, sizeof(node));
        }
    }
    return bytes;
}

// Сетка читается из файла через файловую систему. В тестах её нет: на время кейса - пустой CLocatorAPI
// (без fsgame.ltx и обхода диска; файл по полному пути он откроет) и файл level.ai во временной папке.
struct level_sandbox
{
    std::filesystem::path folder;
    bool own_fs = false;
    CLevelGraph* graph = nullptr;

    level_sandbox()
    {
        std::error_code ignored;
        folder = std::filesystem::temp_directory_path() / "xrtests_ai_level";
        std::filesystem::remove_all(folder, ignored);
        std::filesystem::create_directories(folder);
        const std::vector<u8> bytes = make_level_ai();
        std::ofstream file(folder / "level.ai", std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        file.close();

        if (!xr_FS)
        {
            xr_FS = xr_make_unique<CLocatorAPI>();
            own_fs = true;
        }
        const std::string prefix = folder.string() + "\\";
        graph = xr_new<CLevelGraph>(prefix.c_str()); // имя файла (level.ai) класс добавляет сам
    }

    ~level_sandbox()
    {
        xr_delete(graph); // закрывает файл через FS - до её снятия
        if (own_fs)
        {
            xr_FS->_destroy();
            xr_FS = nullptr;
        }
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }
};

// Граф игры для поиска пути: уровень 108 - вершины 0..3, уровень 115 - вершины 4 и 5.
//   0 (0,0,0)  <-> 1 (10,0,0): 10 м      1 <-> 2 (20,0,0): 10 м
//   0          <-> 3 (0,0,5):   5 м      3 <-> 2: 30 м        (объезд через 3 длиннее: 35 против 20)
//   2          <-> 4 (27,0,0):  7 м      (переход на уровень 115)
//   5 (500,0,0) - без рёбер
// Типы местности у всех вершин 1,2,3,4, у вершины 3 - 9,9,9,9. Раскладка потока - см. test_ai_game_graph.cpp.
// Нужен game_graph.h до этого заголовка только тем, кто граф читает; сама сборка - чистые байты.
// with_cells (пакет 13): таблица соответствия уровня 108 получает ячейки под сетку make_level_ai - клетка (x, z)
// принадлежит вершине графа x, расстояние до неё z. Без флага таблицы пусты.
inline std::vector<u8> make_search_graph(bool with_cells = false)
{
    std::vector<u8> data;
    const auto put = [&](const auto& value)
    {
        const u8* bytes = reinterpret_cast<const u8*>(&value);
        data.insert(data.end(), bytes, bytes + sizeof(value));
    };
    const auto text = [&](const char* value)
    {
        data.insert(data.end(), value, value + std::strlen(value) + 1);
    };
    const auto fill = [&](size_t count, u8 value)
    {
        data.insert(data.end(), count, value);
    };

    struct vertex_spec
    {
        float x, z;
        u32 level;
        u8 type;
        std::vector<std::pair<u16, float>> edges;
    };

    const std::vector<vertex_spec> vertices = {
        {   0.f, 0.f, 108, 1,                   { { u16(1), 10.f }, { u16(3), 5.f } } },
        {  10.f, 0.f, 108, 1,                  { { u16(0), 10.f }, { u16(2), 10.f } } },
        {  20.f, 0.f, 108, 1, { { u16(1), 10.f }, { u16(3), 30.f }, { u16(4), 7.f } } },
        {   0.f, 5.f, 108, 9,                   { { u16(0), 5.f }, { u16(2), 30.f } } },
        {  27.f, 0.f, 115, 1,                                     { { u16(2), 7.f } } },
        { 500.f, 0.f, 115, 1,                                                      {} },
    };
    u32 edge_count = 0;
    for (const vertex_spec& vertex : vertices)
        edge_count += static_cast<u32>(vertex.edges.size());

    put(u8(XRAI_VERSION_CS_COP));
    put(u16(vertices.size()));
    put(edge_count);
    put(u32(0)); // точек появления нет
    fill(16, 0xAB);
    put(u8(2));
    const std::pair<const char*, u8> levels[2] = {
        {   "zaton", u8(108) },
        { "jupiter", u8(115) }
    };
    for (const auto& [name, id] : levels)
    {
        text(name);
        put(0.f);
        put(0.f);
        put(0.f);
        put(id);
        text(name);
        fill(16, id);
    }

    const u32 edges_at = static_cast<u32>(vertices.size()) * 42;
    const u32 points_at = edges_at + edge_count * 6;
    u32 edge_index = 0;
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        const vertex_spec& vertex = vertices[i];
        for (int copy = 0; copy < 2; ++copy) // точка на уровне и точка в мире - одинаковые
        {
            put(vertex.x);
            put(0.f);
            put(vertex.z);
        }
        put(u32(vertex.level | (static_cast<u32>(i) << 8)));
        const u8 second = vertex.type == 9 ? u8(9) : u8(2), third = vertex.type == 9 ? u8(9) : u8(3), fourth = vertex.type == 9 ? u8(9) : u8(4);
        put(vertex.type);
        put(second);
        put(third);
        put(fourth);
        put(u32(edges_at + edge_index * 6));
        put(points_at);
        put(u8(vertex.edges.size()));
        put(u8(0));
        edge_index += static_cast<u32>(vertex.edges.size());
    }
    for (const vertex_spec& vertex : vertices)
    {
        for (const auto& [to, distance] : vertex.edges)
        {
            put(to);
            put(distance);
        }
    }
    for (const u8 id : { u8(108), u8(115) }) // таблицы соответствия: размер, заголовок 44 байта, ячейки по 6 байт
    {
        const u32 cells = (with_cells && id == 108) ? side * side : 0;
        put(u32(4 + 44 + cells * 6));
        put(u32(XRAI_VERSION_CS_COP));
        put(cells);
        put(u32(vertices.size()));
        fill(16, id);
        fill(16, 0xAB);
        for (u32 cell = 0; cell < cells; ++cell)
        {
            put(u16(cell / side));
            put(float(cell % side));
        }
    }
    return data;
}
} // namespace ai_test
