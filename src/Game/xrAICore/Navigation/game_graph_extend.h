#pragma once
// net1434: дополнение графа игры уровнями, которых в нём нет, - чистая работа с
// байтами потока графа.
//
// Вынесено из alife_spawn_registry.cpp (net1423, doc/world_layers_plan.md, шаг
// 1), чтобы проверяться тестами без движка: только стандартная библиотека.
// Перечень уровней с диска и точки возрождения собирает вызывающий.
//
// Раскладка потока (game_graph_inline.h, проверена на all.spawn Зова Припяти):
//   заголовок: версия u8, число вершин u16, число рёбер u32, число точек смерти
//   u32, идентификатор 16 байт,
//              число уровней u8, уровни { имя\0, смещение 3 float, номер u8,
//              секция\0, идентификатор 16 байт };
//   вершины по 42 байта: локальная точка 3 float, мировая 3 float, номер уровня
//   (8 бит) и ячейка (24 бита),
//              типы 4 байта, смещение рёбер u32, смещение точек u32, число
//              рёбер u8, число точек u8; смещения - от начала массива вершин;
//   рёбра по 6 байт, точки смерти по 20 байт;
//   таблицы соответствия по возрастанию номера уровня: размер u32 (вместе с
//   самим полем), заголовок 44 байта
//              { версия u32, число ячеек u32, число вершин графа u32,
//              идентификатор уровня, идентификатор графа }, ячейки по 6 байт.
// У нового уровня одна вершина без рёбер и таблица без ячеек - признак
// «ИИ-сетки нет» (AISpaceBase::Load).
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace game_graph_extend
{
constexpr size_t vertex_size = 42;
constexpr size_t edge_size = 6;
constexpr size_t death_point_size = 20;
constexpr size_t cross_header_size = 44;
constexpr size_t guid_size = 16;
// версия, число вершин, число рёбер, число точек, идентификатор, число уровней
constexpr size_t fixed_header_size = 1 + 2 + 4 + 4 + guid_size + 1;

struct level_info
{
    std::string name;
    float offset[3]{};
    uint8_t id{};
    std::string section;
};

struct layout
{
    uint8_t version{};
    uint32_t vertex_count{};
    uint32_t edge_count{};
    uint32_t death_point_count{};
    std::vector<level_info> levels;
    size_t vertices_begin{}; // конец заголовка
    size_t edges_begin{};
    size_t cross_begin{};
    size_t size{};
};

struct new_level
{
    std::string name;
    float point[3]{}; // где появляется игрок: локальные координаты уровня
};

namespace detail
{
template <typename T>
inline T get(const uint8_t* data, size_t at)
{
    T value;
    std::memcpy(&value, data + at, sizeof(T));
    return value;
}

template <typename T>
inline void put(std::vector<uint8_t>& out, T value)
{
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

inline void put_string(std::vector<uint8_t>& out, const std::string& text)
{
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0);
}

inline bool read_string(const uint8_t* data, size_t size, size_t& at, std::string& out)
{
    const size_t start = at;
    while (at < size && data[at])
        ++at;
    if (at >= size)
        return false;
    out.assign(reinterpret_cast<const char*>(data + start), at - start);
    ++at;
    return true;
}

// идентификатор уровня без ИИ-сетки: сверять его не с чем, нужен только
// повторяемый (FNV-1a имени)
inline void name_guid(const std::string& name, uint8_t out[guid_size])
{
    uint64_t hash = 1469598103934665603ull;
    for (const char c : name)
    {
        hash ^= uint8_t(c);
        hash *= 1099511628211ull;
    }
    std::memset(out, 0, guid_size);
    std::memcpy(out, &hash, sizeof(hash));
}
} // namespace detail

// Разобрать поток графа. false - поток короче, чем обещает его заголовок, или
// таблицы не сходятся с концом.
inline bool parse(const uint8_t* data, size_t size, layout& out)
{
    out = layout{};
    out.size = size;
    if (!data || size < fixed_header_size)
        return false;
    out.version = data[0];
    out.vertex_count = detail::get<uint16_t>(data, 1);
    out.edge_count = detail::get<uint32_t>(data, 3);
    out.death_point_count = detail::get<uint32_t>(data, 7);
    const uint32_t level_count = data[fixed_header_size - 1];

    size_t at = fixed_header_size;
    for (uint32_t i = 0; i < level_count; ++i)
    {
        level_info level;
        if (!detail::read_string(data, size, at, level.name) || at + 12 + 1 > size)
            return false;
        std::memcpy(level.offset, data + at, 12);
        at += 12;
        level.id = data[at++];
        if (!detail::read_string(data, size, at, level.section) || at + guid_size > size)
            return false;
        at += guid_size;
        out.levels.push_back(level);
    }
    out.vertices_begin = at;
    out.edges_begin = at + size_t(out.vertex_count) * vertex_size;
    out.cross_begin = out.edges_begin + size_t(out.edge_count) * edge_size + size_t(out.death_point_count) * death_point_size;
    if (out.cross_begin > size)
        return false;

    // таблицы соответствия: по одной на уровень, цепочка размеров должна
    // кончиться ровно в конце потока
    size_t cross = out.cross_begin;
    for (uint32_t i = 0; i < level_count; ++i)
    {
        if (cross + 4 + cross_header_size > size)
            return false;
        const uint32_t table = detail::get<uint32_t>(data, cross);
        if (table < 4 + cross_header_size || cross + table > size)
            return false;
        cross += table;
    }
    return cross == size;
}

inline bool has_level(const layout& graph, const std::string& name)
{
    return std::any_of(graph.levels.begin(), graph.levels.end(),
        [&](const level_info& level)
        {
            return level.name == name;
        });
}

// Сколько уровней из списка можно добавить: номер уровня - u8, число вершин -
// u16 (0xffff занят под «нет вершины»).
inline size_t capacity(const layout& graph, size_t wanted)
{
    uint32_t max_id = 0;
    for (const level_info& level : graph.levels)
        max_id = (std::max<uint32_t>)(max_id, level.id);
    const size_t by_levels = max_id < 255 ? 255 - max_id : 0;
    const size_t by_vertices = graph.vertex_count < 0xfffe ? 0xfffe - graph.vertex_count : 0;
    return (std::min)({ wanted, by_levels, by_vertices }); // скобки - от макросов min/max из Windows.h
}

// Дополнить граф уровнями. Уровни, которые уже есть в графе, пропускаются;
// порядок добавления - как в списке (вызывающий сортирует по имени, чтобы
// номера не зависели от обхода диска). Идентификатор графа не меняется.
// Возвращает число добавленных; 0 - out не тронут. Мир без уровней не
// дополняется (не с чего взять версию таблиц).
inline size_t extend(const uint8_t* data, size_t size, const std::vector<new_level>& wanted, std::vector<uint8_t>& out)
{
    layout graph;
    if (!parse(data, size, graph) || graph.levels.empty())
        return 0;

    std::vector<new_level> add;
    for (const new_level& level : wanted)
    {
        const bool repeated = std::any_of(add.begin(), add.end(),
            [&](const new_level& other)
            {
                return other.name == level.name;
            });
        if (!level.name.empty() && !repeated && !has_level(graph, level.name))
            add.push_back(level);
    }
    add.resize(capacity(graph, add.size()));
    if (add.empty())
        return 0;

    uint32_t max_id = 0;
    for (const level_info& level : graph.levels)
        max_id = (std::max<uint32_t>)(max_id, level.id);
    const uint32_t cross_version = detail::get<uint32_t>(data, graph.cross_begin + 4);
    const uint32_t inserted = uint32_t(add.size() * vertex_size);
    const size_t old_vertices_size = size_t(graph.vertex_count) * vertex_size;
    const auto place = [](size_t index,
                        float out3[3]) { // место на общей карте - в стороне от
                                         // настоящих уровней
    out3[0] = 20000.f + 2000.f * float(index);
    out3[1] = 0.f;
    out3[2] = 20000.f;
  };

    std::vector<uint8_t> result;
    result.reserve(size + add.size() * 256);

    // заголовок
    result.push_back(graph.version);
    detail::put<uint16_t>(result, uint16_t(graph.vertex_count + add.size()));
    result.insert(result.end(), data + 3,
        data + 3 + 4 + 4 + guid_size); // рёбра, точки, идентификатор
    result.push_back(uint8_t(graph.levels.size() + add.size()));
    result.insert(result.end(), data + fixed_header_size,
        data + graph.vertices_begin); // прежние уровни
    for (size_t i = 0; i < add.size(); ++i)
    {
        float offset[3];
        place(i, offset);
        uint8_t guid[guid_size];
        detail::name_guid(add[i].name, guid);
        detail::put_string(result, add[i].name);
        result.insert(result.end(), reinterpret_cast<const uint8_t*>(offset), reinterpret_cast<const uint8_t*>(offset) + 12);
        result.push_back(uint8_t(max_id + 1 + i));
        detail::put_string(result, add[i].name); // секция
        result.insert(result.end(), guid, guid + guid_size);
    }

    // прежние вершины: смещения рёбер и точек сдвигаются на размер вставки
    const size_t vertices_out = result.size();
    result.insert(result.end(), data + graph.vertices_begin, data + graph.edges_begin);
    for (uint32_t i = 0; i < graph.vertex_count; ++i)
    {
        uint8_t* vertex = result.data() + vertices_out + size_t(i) * vertex_size;
        const uint32_t edges = detail::get<uint32_t>(vertex, 32) + inserted;
        const uint32_t points = detail::get<uint32_t>(vertex, 36) + inserted;
        std::memcpy(vertex + 32, &edges, 4);
        std::memcpy(vertex + 36, &points, 4);
    }
    // новые вершины: без рёбер и точек, ячейка ИИ-сетки 0 (сетки нет)
    const uint32_t after_vertices = uint32_t(old_vertices_size) + inserted;
    for (size_t i = 0; i < add.size(); ++i)
    {
        uint8_t vertex[vertex_size]{};
        float global[3];
        place(i, global);
        for (int k = 0; k < 3; ++k)
            global[k] += add[i].point[k];
        const uint32_t level_and_node = uint32_t(max_id + 1 + i) & 0xffu;
        std::memcpy(vertex, add[i].point, 12);
        std::memcpy(vertex + 12, global, 12);
        std::memcpy(vertex + 24, &level_and_node, 4);
        std::memcpy(vertex + 32, &after_vertices, 4);
        std::memcpy(vertex + 36, &after_vertices, 4);
        result.insert(result.end(), vertex, vertex + vertex_size);
    }

    // рёбра, точки смерти и прежние таблицы - как были
    result.insert(result.end(), data + graph.edges_begin, data + size);
    // таблицы новых уровней: номера больше прежних, значит по возрастанию номера
    // они в конце
    for (size_t i = 0; i < add.size(); ++i)
    {
        uint8_t guid[guid_size];
        detail::name_guid(add[i].name, guid);
        detail::put<uint32_t>(result,
            uint32_t(4 + cross_header_size)); // размер вместе с полем размера
        detail::put<uint32_t>(result, cross_version);
        detail::put<uint32_t>(result, 0); // ячеек нет
        detail::put<uint32_t>(result, 1); // одна вершина графа
        result.insert(result.end(), guid, guid + guid_size);
        result.insert(result.end(), data + 11,
            data + 11 + guid_size); // идентификатор графа
    }

    out.swap(result);
    return add.size();
}
} // namespace game_graph_extend
