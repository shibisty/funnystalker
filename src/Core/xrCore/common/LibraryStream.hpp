#pragma once
// mm3 (doc/library_plan.md LW2): поток мира библиотеки - что из мира держать в памяти и что из этого рисовать.
//
// Перенос отбора из просмотрщика мувимейкера (suu/core/world_stream.py): какие ячейки нужны камере, группы
// расстановок ячейки (модель x квадрат 32 м), уровень модели по экранной ошибке, трава по плотности, запросы на
// чтение (модели, уровни, текстуры - ближайшее первым) и команды кадра для косвенного рисования.
// Рендера здесь нет: владелец (рендер) читает файлы и держит буферы видеокарты, потоку говорит, что пришло и где
// лежит, и спрашивает, что рисовать и что читать. Только стандартная библиотека.
//
// Арифметика повторяет редактор действие за действием (double, порядок сложения, без быстрой математики), поэтому
// из одной камеры оба выбирают одни и те же группы, уровни и команды: тест сверяет их с эталоном редактора.
// Имён near и far здесь нет: заголовки Windows объявляют их макросами.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "LibraryWorld.hpp"

#if defined(_MSC_VER)
// Проекты собираются с /fp:fast; здесь важна повторяемость: те же действия дают те же числа, что у редактора.
#    pragma float_control(precise, on, push)
#    pragma fp_contract(off)
#endif

namespace xray::library
{
constexpr int stream_max_lod = 6;   // уровней модели, которые поток различает (остальные - как последний)
constexpr double stream_bin = 32.0; // м: расстановки ячейки группируются по модели и по квадрату с такой стороной
// mm17: м: дальность травы, о которой ячейка не говорит; расстояния, взятые из игры, при ней верны как есть и
// растут и убывают вместе с ней
constexpr double stream_grass_range = 70.0;

enum StreamPass : int
{
    PASS_SOLID = 0,     // непрозрачное, грани с одной стороны
    PASS_TWO_SIDED = 1, // двустороннее и вырезанное по альфе (и отражённые расстановки)
    PASS_BLEND = 2      // полупрозрачное
};

// Цвет части без текстуры цвета - по имени материала (0 - серый)
enum StreamTint : int
{
    TINT_NONE = 0,
    TINT_WATER = 1,
    TINT_WIRE = 2,
    TINT_GLASS = 3,
    TINT_GROUND = 4,
    TINT_HIDDEN = -1 // не поверхность (эффекты, туман): не рисуется
};

#pragma pack(push, 1)

struct DrawCommand // 20 байт: аргументы косвенного вызова (D3D12_DRAW_INDEXED_ARGUMENTS, glMultiDrawElementsIndirect)
{
    std::uint32_t count;         // индексов
    std::uint32_t instances;     // расстановок
    std::uint32_t first;         // первый индекс
    std::int32_t base_vertex;    // первая вершина уровня модели
    std::uint32_t base_instance; // первая матрица группы в общем буфере
};

struct DrawRecord // 64 байта: запись команды для шейдера
{
    float offset[3] = {}; // угол ячейки минус начало координат кадра
    float layer = 0.f;     // слой в массиве текстур
    float alpha = 0.f;     // порог вырезания (0 - нет)
    float lod = 0.f;       // какой уровень модели рисуется
    float tint = 0.f;      // StreamTint
    float no_shadow = 0.f; // mm17: 1 - в игре тени не отбрасывает: в список карты тени не идёт
    float normal[2] = { -1.f, 0.f }; // mm21: рельеф - массив текстур и слой; массив -1 - нет (или ещё нет)
    float mask[2] = { -1.f, 0.f };   // гладкость, металл или высота, затенение - так же
    float material = 0.f;  // строка Stream::material_table
    float detail[2] = { -1.f, 0.f }; // mm24: плитка, чья мелкая рябь ложится на запечённый цвет, - так же
    float shape[2] = { -1.f, 0.f };  // mm24: рельеф самой вещи (швы, вмятины, кромки): лежит, как цвет, под мелким рельефом плитки
    float pad[3] = {};
};

// mm21: числа материала, как их читает шейдер (docs/formats: materials.json; suu/core/world_stream.py: MATERIAL).
struct MaterialNumbers // 96 байт
{
    float tile[2] = { 1.f, 1.f };        // повтор картинок цвета и маски
    float tile_normal[2] = { 1.f, 1.f }; // повтор рельефа
    float tint[3] = { 1.f, 1.f, 1.f };   // множитель цвета (как он лежит в картинке)
    float relief = 1.f;                  // сила рельефа
    float rough[4] = { 0.f, 0.f, 0.f, 0.85f }; // шероховатость = маска.r * x + светлота цвета * y + рельеф.a * z + w
    float metal[2] = { 0.f, 0.f };             // металл = маска.g * x + y
    float ao[2] = { 0.f, 0.f };                // затенение: доля от маска.b и от рельеф.b
    float shade = 0.f;                         // MaterialShade
    float height = 0.f;                        // 1 - маска.g - высота (для объёмного рельефа)
    // mm23: полупрозрачное. scatter 1 - картинка цвета это лист из нескольких видов (tile - доля листа на один вид), и какой
    // достался вещи, решает её место. opacity - какую долю закрывает то, что на стекле (грязь, краска): больше нуля - столько
    // от прозрачности картинки цвета, меньше нуля - ровно -opacity, картинка ни при чём.
    float scatter = 0.f, opacity = 0.f;
    // mm24: больше нуля - картинки лежат по месту в мире, повтор на столько метров; uv сетки и tile ни при чём
    float world = 0.f;
    float shape_relief = 1.f; // mm24: сила рельефа самой вещи
    float pad[2] = {};
};

enum MaterialShade : int
{
    SHADE_PLAIN = 0,
    SHADE_LEAF = 1, // лист: свет проходит насквозь
    SHADE_SKIN = 2,
    SHADE_WATER = 3,
    SHADE_UNLIT = 4,
    SHADE_GLASS = 5 // mm23: прозрачное стекло; tint - во что оно красит прошедший свет
};

#pragma pack(pop)
static_assert(sizeof(DrawCommand) == 20 && sizeof(DrawRecord) == 80 && sizeof(MaterialNumbers) == 96, "layout");

struct DrawRun // команды подряд с одним проходом и одним массивом текстур
{
    int pass;            // StreamPass
    int texture_array;   // -1 - заглушка
    std::uint32_t first; // первая команда
    std::uint32_t count;
};

namespace detail
{
inline bool has_any(const std::string& lower, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (lower.find(w) != std::string::npos)
            return true;
    return false;
}

// последняя часть пути, без учёта регистра
inline std::string lower_name(std::string_view material)
{
    const std::size_t slash = material.rfind('/');
    std::string name(slash == std::string_view::npos ? material : material.substr(slash + 1));
    for (char& c : name)
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    return name;
}
} // namespace detail

// mm22: порог вырезания части (0 - не вырезается). У картинки с запечённой прозрачностью (mat:) перенос кладёт порог
// материала игры на 128 из 255; при 0,35 листом считалась и пустота между листьями дальних крон (97) - крона стояла
// сплошным каркасом.
inline float cut_of(int kind, const std::string& texture)
{
    return kind != 1 ? 0.0f : texture.compare(0, 4, "mat:") == 0 ? 0.5f : 0.35f;
}

// Цвет части без текстуры по имени её материала (последняя часть пути, без учёта регистра).
inline int tint_of(std::string_view material)
{
    const std::string name = detail::lower_name(material);
    if (detail::has_any(name, { "vfx", "bloom", "aurora", "flare", "shaft", "godray", "fake_interior", "volum", "fog" }))
        return TINT_HIDDEN;
    if (detail::has_any(name, { "water", "river", "lake", "pond", "swamp", "duckweed" }))
        return TINT_WATER;
    if (detail::has_any(name, { "wire", "cable" }))
        return TINT_WIRE;
    if (detail::has_any(name, { "glass" }))
        return TINT_GLASS;
    if (detail::has_any(name, { "ground", "land", "terrain", "soil" }))
        return TINT_GROUND;
    return TINT_NONE;
}

// mm16: вид части модели в её собственных материалах (без замен ячейки): -1 - часть не рисуется, 0 непрозрачная,
// 1 вырезанная по альфе, 2 полупрозрачная. Правило то же, что у строк рисования (Stream::rows_of): у части без
// текстуры вид решает имя материала.
inline int part_kind(const MeshPart& p)
{
    if (!p.texture.empty())
        return p.kind;
    const int tint = tint_of(p.material);
    if (tint == TINT_HIDDEN)
        return -1;
    return (tint == TINT_WATER || tint == TINT_GLASS) ? 2 : p.kind;
}

// ---------------------------------------------------------------------------------------------- ячейки мира
struct IndexedCell
{
    int layer = 0; // номер в CellIndex::layers
    int level = 0, ix = 0, iy = 0;
    double box[4] = {}; // x0, z0, x1, z1
    std::string tag;
};

// Все ячейки слоёв мира, в которых лежат расстановки.
class CellIndex
{
public:
    std::string world;
    std::vector<Layer> layers;
    std::vector<IndexedCell> cells;
    std::vector<double> share; // на какую долю запрошенной дальности берутся мелкие ячейки слоя (по радиусам игры)
    std::vector<char> hidden;  // слой выключен (трава): его ячейки не берутся

    void build(const Manifest& manifest, std::initializer_list<std::string_view> kinds = { "content", "foliage", "terrain", "grass" })
    {
        world = manifest.name;
        layers.clear();
        cells.clear();
        for (const Layer& la : manifest.layers)
            if (std::find(kinds.begin(), kinds.end(), std::string_view(la.kind)) != kinds.end())
                layers.push_back(la);
        double ref = 0.0;
        bool content = false;
        for (std::size_t li = 0; li < layers.size(); ++li)
        {
            const Layer& la = layers[li];
            if (la.kind == "content")
            {
                ref = content ? (std::max)(ref, la.radius) : la.radius;
                content = true;
            }
            std::vector<CellRef> sorted = la.cells; // по уровням вверх, внутри уровня - порядок файла
            std::stable_sort(sorted.begin(), sorted.end(),
                [](const CellRef& a, const CellRef& b)
                {
                    return a.level < b.level;
                });
            for (const CellRef& c : sorted)
            {
                IndexedCell ic;
                ic.layer = static_cast<int>(li);
                ic.level = c.level;
                ic.ix = c.ix;
                ic.iy = c.iy;
                ic.tag = c.tag;
                double x, z;
                la.corner(c.level, c.ix, c.iy, x, z);
                const double side = la.side(c.level);
                ic.box[0] = x;
                ic.box[1] = z;
                ic.box[2] = x + side;
                ic.box[3] = z + side;
                cells.push_back(std::move(ic));
            }
        }
        if (!content || ref == 0.0)
            ref = 1.0;
        share.clear();
        for (const Layer& la : layers)
            share.push_back(la.radius > 0 ? la.radius / ref : 1.0);
        hidden.assign(layers.size(), 0);
    }

    std::size_t size() const
    {
        return cells.size();
    }

    // Путь файла ячейки от корня части библиотеки.
    std::string rel(std::size_t i) const
    {
        const IndexedCell& c = cells[i];
        return cell_path(world, layers[static_cast<std::size_t>(c.layer)].name, c.level, c.ix, c.iy, c.tag);
    }

    // От точки до коробки ячейки (0 - внутри).
    double distance(std::size_t i, double x, double z) const
    {
        const double* b = cells[i].box;
        const double dx = (std::max)((std::max)(b[0] - x, x - b[2]), 0.0);
        const double dz = (std::max)((std::max)(b[1] - z, z - b[3]), 0.0);
        return std::sqrt(dx * dx + dz * dz);
    }

    // Как далеко берётся ячейка при запрошенной дальности: доля слоя, вдвое дальше на каждый уровень вверх
    // (крупное лежит в крупных ячейках), но не больше чем в восемь раз.
    double reach(std::size_t i, double range) const
    {
        const IndexedCell& c = cells[i];
        const std::size_t li = static_cast<std::size_t>(c.layer);
        const double s = hidden[li] ? -1.0 : share[li];
        return range * s * (std::min)(std::ldexp(1.0, c.level), 8.0);
    }

    // Ячейки, которые нужно иметь, - ближайшая первой; distances - их расстояния.
    std::vector<int> nearby(double x, double z, double range, double slack = 1.0, std::vector<double>* distances = nullptr) const
    {
        std::vector<std::pair<double, int>> found;
        for (std::size_t i = 0; i < cells.size(); ++i)
        {
            const double d = distance(i, x, z);
            if (d <= reach(i, range) * slack)
                found.emplace_back(d, static_cast<int>(i));
        }
        std::stable_sort(found.begin(), found.end(),
            [](const auto& a, const auto& b)
            {
                return a.first < b.first;
            });
        std::vector<int> out;
        out.reserve(found.size());
        if (distances)
            distances->clear();
        for (const auto& f : found)
        {
            out.push_back(f.second);
            if (distances)
                distances->push_back(f.first);
        }
        return out;
    }
};

// ---------------------------------------------------------------------------------------------- ячейка в группах
// Расстановки ячейки, разложенные по группам (запись модели x квадрат stream_bin): так их берёт видеокарта.
struct LoadedCell
{
    double corner[3] = {};
    std::size_t n = 0; // расстановок
    std::vector<CellModel> entries;
    std::vector<CellLight> lights;
    std::string layer;
    int level = 0;
    bool grass = false;
    std::vector<float> mats; // n x 3 x 4: матрица расстановки строками, на которые шейдер умножает точку
    // группы: запись модели, первая матрица, число, центр от угла ячейки, разброс, наибольший масштаб, отражение
    std::vector<std::int32_t> g_entry, g_start, g_count;
    std::vector<float> g_center; // по три на группу
    std::vector<float> g_spread, g_scale;
    std::vector<char> g_mirror;
    // выставляет Stream::add_cell
    std::uint32_t base = 0; // где матрицы ячейки лежат в общем буфере
    std::vector<float> places; // mm24: места расстановок от угла ячейки, по три числа (у травы их нет): кто ближе к камере
    std::vector<int> looks; // вид (модель под набором материалов) каждой записи

    std::size_t groups() const
    {
        return g_entry.size();
    }
};

// Число на расстановку ячейки, зависящее только от её места в файле и от ячейки: трава, упорядоченная по нему
// внутри группы, лежит без всякого порядка, и первые k из группы - ровное её прореживание (splitmix64).
inline std::uint64_t scatter(std::uint64_t index, std::uint64_t seed)
{
    std::uint64_t x = (index + seed) * 0x9E3779B97F4A7C15ull;
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return x;
}

inline bool load_cell(const std::uint8_t* data, std::size_t size, LoadedCell& out, double bin_side = 0.0)
{
    Cell cell;
    if (!read_cell(data, size, cell))
        return false;
    out = LoadedCell();
    const std::size_t n = cell.placements.size();
    out.n = n;
    for (int k = 0; k < 3; ++k)
        out.corner[k] = cell.corner[k];
    out.entries = std::move(cell.models);
    out.lights = std::move(cell.lights);
    out.layer = cell.layer;
    out.level = cell.level;
    out.grass = n != 0 && (cell.placements[0].flags & 0xFF) == PLACE_GRASS;
    if (!n)
        return true;
    const std::vector<Placement>& p = cell.placements;
    if (bin_side <= 0.0) // mm17: сторона квадрата - как сказано в ячейке
        bin_side = cell.bin > 0.0 ? cell.bin : stream_bin;
    // квадрат расстановки и ключ группы: модель, затем квадрат
    const float bin = static_cast<float>(bin_side);
    std::vector<std::int64_t> sx(n), sz(n), key(n);
    std::int64_t min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        sx[i] = static_cast<std::int64_t>(std::floor(p[i].m[3][0] / bin));
        sz[i] = static_cast<std::int64_t>(std::floor(p[i].m[3][2] / bin));
        min_x = i ? (std::min)(min_x, sx[i]) : sx[i];
        min_z = i ? (std::min)(min_z, sz[i]) : sz[i];
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        sx[i] -= min_x;
        sz[i] -= min_z;
        max_x = (std::max)(max_x, sx[i]);
        max_z = (std::max)(max_z, sz[i]);
    }
    for (std::size_t i = 0; i < n; ++i)
        key[i] = (static_cast<std::int64_t>(p[i].model) * (max_x + 1) + sx[i]) * (max_z + 1) + sz[i];
    std::vector<std::uint32_t> order(n);
    for (std::size_t i = 0; i < n; ++i)
        order[i] = static_cast<std::uint32_t>(i);
    if (out.grass)
    {
        const std::uint64_t seed = static_cast<std::uint64_t>(static_cast<std::int64_t>(cell.ix) * 7919 + cell.iy) & 0xFFFFFFFFull;
        std::vector<std::uint64_t> rank(n);
        for (std::size_t i = 0; i < n; ++i)
            rank[i] = scatter(i, seed);
        std::stable_sort(order.begin(), order.end(),
            [&](std::uint32_t a, std::uint32_t b)
            {
                return key[a] != key[b] ? key[a] < key[b] : rank[a] < rank[b];
            });
    }
    else
        std::stable_sort(order.begin(), order.end(),
            [&](std::uint32_t a, std::uint32_t b)
            {
                return key[a] < key[b];
            });
    out.mats.resize(n * 12);
    double run[3] = { 0.0, 0.0, 0.0 }; // суммы мест от первой расстановки ячейки, одна за другой
    std::size_t start = 0;
    while (start < n)
    {
        std::size_t end = start + 1;
        while (end < n && key[order[end]] == key[order[start]])
            ++end;
        const double before[3] = { run[0], run[1], run[2] };
        for (std::size_t i = start; i < end; ++i)
            for (int k = 0; k < 3; ++k)
                run[k] = run[k] + static_cast<double>(p[order[i]].m[3][k]);
        const double count = static_cast<double>(end - start);
        const double centre[3] = { (run[0] - before[0]) / count, (run[1] - before[1]) / count, (run[2] - before[2]) / count };
        double spread = 0.0, scale = 0.0, det_min = 0.0;
        for (std::size_t i = start; i < end; ++i)
        {
            const Placement& q = p[order[i]];
            const double o0 = static_cast<double>(q.m[3][0]) - centre[0];
            const double o1 = static_cast<double>(q.m[3][1]) - centre[1];
            const double o2 = static_cast<double>(q.m[3][2]) - centre[2];
            spread = (std::max)(spread, std::sqrt(o0 * o0 + o1 * o1 + o2 * o2));
            double a[3][3];
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    a[r][c] = static_cast<double>(q.m[r][c]);
            double longest = 0.0;
            for (int r = 0; r < 3; ++r)
                longest = (std::max)(longest, std::sqrt(a[r][0] * a[r][0] + a[r][1] * a[r][1] + a[r][2] * a[r][2]));
            scale = (std::max)(scale, longest);
            const double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
            det_min = i == start ? det : (std::min)(det_min, det);
            float* m = out.mats.data() + i * 12;
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 4; ++c)
                    m[r * 4 + c] = q.m[c][r];
        }
        out.g_entry.push_back(static_cast<std::int32_t>(p[order[start]].model));
        out.g_start.push_back(static_cast<std::int32_t>(start));
        out.g_count.push_back(static_cast<std::int32_t>(end - start));
        for (int k = 0; k < 3; ++k)
            out.g_center.push_back(static_cast<float>(centre[k]));
        out.g_spread.push_back(static_cast<float>(spread));
        out.g_scale.push_back(static_cast<float>(scale));
        out.g_mirror.push_back(det_min < 0 ? 1 : 0);
        start = end;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------- материалы
struct StreamMaterial
{
    std::string texture;
    int kind = 0; // 0 непрозрачный, 1 вырезанный, 2 полупрозрачный
    bool two_sided = false;
    bool hidden = false; // слот под этим материалом не рисуется
    // mm21: картинки рельефа и маски ("" - нет) и числа
    std::string normal, mask;
    std::string detail; // mm24: плитка основы слоистого материала; повторяется, как рельеф (tile_normal)
    std::string shape;  // mm24: рельеф самой вещи; лежит, как цвет
    MaterialNumbers numbers;
};

using StreamMaterials = std::unordered_map<std::string, StreamMaterial>;

namespace detail
{
// mm23: стекло, о котором библиотека не говорит ничего: гладкое, чуть голубоватое, немного пыльное.
inline void plain_glass(MaterialNumbers& m, bool picture)
{
    m.shade = static_cast<float>(SHADE_GLASS);
    m.opacity = picture ? 0.7f : -0.12f;
    if (picture)
        return;
    m.tint[0] = 0.97f;
    m.tint[1] = 0.99f;
    m.rough[3] = 0.1f;
}

// Полупрозрачное в библиотеке, перенесённой до 26.12.2026: что из него стекло, там не сказано (решает имя материала), а
// наклейке без маски (трещина, песок, плакат) досталась гладкость стекла.
inline void settle_blend(const std::string& name, StreamMaterial& m)
{
    if (m.kind != 2 || m.numbers.shade != static_cast<float>(SHADE_PLAIN))
        return;
    if (tint_of(name) == TINT_GLASS)
        plain_glass(m.numbers, !m.texture.empty());
    else if (!m.texture.empty() && m.mask.empty() && m.numbers.rough[0] == 0.f && m.numbers.rough[1] == 0.f && m.numbers.rough[2] == 0.f)
        m.numbers.rough[3] = (std::max)(m.numbers.rough[3], 0.8f);
}

// Осколки на земле и в рамах в самой игре непрозрачны: чёрная глянцевая картинка только изображает стекло. Обычный кадр
// такими их и рисует, а для луча это стекло (dg_library.cpp, RT_ROW_GLASS).
inline void settle_shards(const std::string& name, StreamMaterial& m)
{
    if (m.kind != 0 || m.numbers.shade != static_cast<float>(SHADE_PLAIN) || !has_any(lower_name(name), { "glass_broken" }))
        return;
    m.numbers.shade = static_cast<float>(SHADE_GLASS);
    m.numbers.opacity = -0.1f;
    m.numbers.tint[0] = 0.97f;
    m.numbers.tint[1] = 0.99f;
    m.numbers.tint[2] = 1.f;
}

// Числа материала из записи materials.json; чего в ней нет - по умолчанию.
inline MaterialNumbers material_numbers(const Json& v)
{
    MaterialNumbers m;
    const auto take = [](const Json& from, float* to, std::size_t n)
    {
        for (std::size_t i = 0; i < n && from.size() == n; ++i)
            to[i] = static_cast<float>(from[i].num(to[i]));
    };
    take(v["tile"], m.tile, 2);
    m.tile_normal[0] = m.tile[0]; // не сказано - как у цвета
    m.tile_normal[1] = m.tile[1];
    take(v["tile_normal"], m.tile_normal, 2);
    take(v["tint"], m.tint, 3);
    m.relief = static_cast<float>(v["relief"].num(1.0));
    take(v["rough"], m.rough, 4);
    take(v["metal"], m.metal, 2);
    take(v["ao"], m.ao, 2);
    const std::string shade = v["shade"].str();
    m.shade = static_cast<float>(shade == "leaf" ? SHADE_LEAF : shade == "skin" ? SHADE_SKIN : shade == "water" ? SHADE_WATER : shade == "unlit" ? SHADE_UNLIT :
            shade == "glass"                         ? SHADE_GLASS :
                                                       SHADE_PLAIN);
    m.height = static_cast<float>(v["height"].num());
    m.scatter = v["scatter"].num() > 0.0 ? 1.f : 0.f;
    m.opacity = static_cast<float>(v["opacity"].num());
    m.world = static_cast<float>((std::max)(v["world"].num(), 0.0)); // mm24
    m.shape_relief = static_cast<float>(v["shape_relief"].num(1.0));
    return m;
}
} // namespace detail

// worlds/<мир>/materials.json: материалы мира - родные у моделей (mm21) и те, что ячейки ставят вместо них. Запись таблицы
// важнее того, что о материале сказано в части модели.
inline bool read_materials(std::string_view json, StreamMaterials& out)
{
    out.clear();
    Json j;
    if (json.empty())
        return true;
    if (!parse_json(json, j) || !j.is_object())
        return false;
    for (std::size_t i = 0; i < j.keys.size(); ++i)
    {
        const Json& v = j.values[i];
        if (!v.is_object() || v.keys.empty())
            continue;
        StreamMaterial m;
        m.texture = v["texture"].str();
        m.kind = static_cast<int>(v["kind"].integer());
        m.two_sided = v["two_sided"].flag();
        m.hidden = v["hidden"].flag();
        m.normal = v["normal"].str();
        m.mask = v["mask"].str();
        m.detail = v["detail"].str();
        m.shape = v["shape"].str();
        m.numbers = detail::material_numbers(v);
        if (v["opacity"].is_null()) // mm23
        {
            detail::settle_blend(j.keys[i], m);
            detail::settle_shards(j.keys[i], m);
        }
        out.emplace(j.keys[i], std::move(m));
    }
    return true;
}

// ---------------------------------------------------------------------------------------------- поток
struct MeshRequest
{
    int model;
    int lod;
    double distance;
};

struct TextureRequest // номер текстуры (Stream::texture_ref), расстояние и (mm24) какой стороны она нужна; 0 - как у владельца
{
    int first;
    double second;
    std::uint32_t side;
};

// mm24: размер текстуры - по нужде. Сколько точек картинки приходится на пиксель, известно: расстояние до вещи, сколько
// метров на ней занимает картинка (IndexRange::density, MaterialNumbers::world). Ближняя вещь получает картинку целиком,
// дальняя - уменьшенную; подошли ближе - читается крупнее, прежняя служит, пока новая не легла.
struct TextureSizes
{
    std::uint32_t most = 0;    // наибольшая сторона; 0 - размером ведает владелец, он один на все
    std::uint32_t least = 128; // и наименьшая
    double texels = 2.0;       // точек картинки на пиксель у только что прочитанной; читается заново, когда их меньше одной
    std::uint64_t budget = 0;  // байт на все нужные; не помещаются - все нужды уменьшаются поровну (0 - не считать)
};

struct StreamRequests // что прочитать, ближайшее первым
{
    std::vector<std::pair<std::string, double>> models; // модели, заголовка которых ещё нет: ключ, расстояние
    std::vector<MeshRequest> meshes;                    // уровни моделей
    std::vector<TextureRequest> textures;
};

struct IndexRange // диапазон индексов части в уровне модели
{
    std::uint32_t part, first, count;
    float density = 0.f; // mm24: сколько повторов картинки на метр поверхности (part_density); 0 - неизвестно
};

// mm24: сколько единиц uv на метр поверхности: корень из отношения площадей.
inline float part_density(const MeshVertex* vertices, const std::uint32_t* indices, std::size_t count)
{
    double metres = 0.0, turns = 0.0;
    for (std::size_t k = 0; k + 3 <= count; k += 3)
    {
        const MeshVertex& a = vertices[indices[k]];
        const MeshVertex& b = vertices[indices[k + 1]];
        const MeshVertex& c = vertices[indices[k + 2]];
        const double u[3] = { double(b.pos[0]) - a.pos[0], double(b.pos[1]) - a.pos[1], double(b.pos[2]) - a.pos[2] };
        const double v[3] = { double(c.pos[0]) - a.pos[0], double(c.pos[1]) - a.pos[1], double(c.pos[2]) - a.pos[2] };
        const double n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
        metres += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        turns += std::fabs((double(b.uv[0]) - a.uv[0]) * (double(c.uv[1]) - a.uv[1]) - (double(b.uv[1]) - a.uv[1]) * (double(c.uv[0]) - a.uv[0]));
    }
    return metres > 0.0 ? static_cast<float>(std::sqrt(turns / metres)) : 0.f;
}

struct StreamStats
{
    std::size_t groups = 0, selected = 0, cells = 0, models = 0, unknown = 0;
};

struct FrameStats
{
    std::uint64_t commands = 0, instances = 0, triangles = 0;
};

class Stream
{
public:
    using Lods = std::array<std::int64_t, stream_max_lod>;

    explicit Stream(const CellIndex& index, StreamMaterials materials = {}) : m_index(&index), m_materials(std::move(materials))
    {
        m_table.emplace_back(); // строка 0 - материал, которого в таблице мира нет
    }

    // ---- что пришло
    // Ячейки, которые пора прочитать (ближайшая первой), и те, что можно отпустить (дальше дальности с запасом).
    void want_cells(double x, double z, double range, std::vector<int>& read, std::vector<int>& drop, double slack = 1.25) const
    {
        read.clear();
        drop.clear();
        for (int i : m_index->nearby(x, z, range))
            if (!m_cells.count(i))
                read.push_back(i);
        const std::vector<int> kept = m_index->nearby(x, z, range, slack);
        const std::unordered_set<int> keep(kept.begin(), kept.end());
        for (int i : m_order)
            if (!keep.count(i))
                drop.push_back(i);
    }

    // Ячейка прочитана (load_cell), её матрицы лежат в общем буфере с base.
    void add_cell(int i, LoadedCell cell, std::uint32_t base)
    {
        cell.base = base;
        cell.looks.clear();
        for (const CellModel& e : cell.entries)
            cell.looks.push_back(look(e.key, e.ovr));
        if (!m_cells.count(i))
            m_order.push_back(i);
        m_cells[i] = std::move(cell);
        m_dirty = true;
    }

    bool drop_cell(int i)
    {
        m_dirty = true;
        const auto it = std::find(m_order.begin(), m_order.end(), i);
        if (it != m_order.end())
            m_order.erase(it);
        return m_cells.erase(i) != 0;
    }

    bool has_cell(int i) const
    {
        return m_cells.count(i) != 0;
    }

    const LoadedCell* cell(int i) const
    {
        const auto it = m_cells.find(i);
        return it == m_cells.end() ? nullptr : &it->second;
    }

    // mm22: лампы лежащих ячеек, что достают до шара range вокруг cam, ближние первыми, не больше most. Место лампы - в мире
    // библиотеки. Указатели живут, пока ячейки на месте.
    std::vector<const CellLight*> lights_near(const double* cam, double range, std::size_t most) const
    {
        std::vector<std::pair<double, const CellLight*>> found;
        for (int i : m_order)
            for (const CellLight& l : m_cells.at(i).lights)
            {
                const double d[3] = { l.pos[0] - cam[0], l.pos[1] - cam[1], l.pos[2] - cam[2] };
                const double far_by = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - static_cast<double>(l.range);
                if (l.intensity > 0.f && l.range > 0.f && far_by <= range)
                    found.push_back({ far_by, &l });
            }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        if (found.size() > most)
            found.resize(most);
        std::vector<const CellLight*> out;
        out.reserve(found.size());
        for (const auto& f : found)
            out.push_back(f.second);
        return out;
    }

    // Заголовок модели прочитан (nullptr - файла нет). -> номер модели
    int model_head(const std::string& key, const MeshHead* head)
    {
        const int m = model(key);
        const std::size_t mi = static_cast<std::size_t>(m);
        if (!head || head->lods.empty() || head->parts.empty())
        {
            m_state[mi] = 2;
            return m;
        }
        if (m_state[mi] == 1)
            return m;
        const std::size_t lods = (std::min)(head->lods.size(), static_cast<std::size_t>(stream_max_lod));
        m_parts[mi] = head->parts;
        m_nlod[mi] = static_cast<int>(lods);
        for (std::size_t j = 0; j < lods; ++j)
            m_err[mi][j] = head->lods[j].error;
        double extent[3]; // самая дальняя от начала модели точка её коробки
        for (int k = 0; k < 3; ++k)
            extent[k] = (std::max)(std::fabs(head->box[0][k]), std::fabs(head->box[1][k]));
        m_radius[mi] = static_cast<float>(std::sqrt(extent[0] * extent[0] + extent[1] * extent[1] + extent[2] * extent[2]));
        m_part0[mi] = static_cast<std::int64_t>(m_first.size());
        Lods zero;
        zero.fill(0);
        m_first.resize(m_first.size() + head->parts.size(), zero);
        m_count.resize(m_count.size() + head->parts.size(), zero);
        m_density.resize(m_density.size() + head->parts.size(), 0.f);
        m_state[mi] = 1;
        for (int l : m_looks[mi])
            rows_of(l);
        m_dirty = true;
        return m;
    }

    // Уровень модели лежит на видеокарте: вершины с base_vertex, индексы с first_index; ranges - индексы частей
    // внутри уровня.
    void mesh_loaded(int m, int lod, std::int64_t base_vertex, std::int64_t first_index, const std::vector<IndexRange>& ranges)
    {
        const std::size_t mi = static_cast<std::size_t>(m), li = static_cast<std::size_t>(lod);
        const std::size_t p0 = static_cast<std::size_t>(m_part0[mi]);
        for (std::size_t k = 0; k < m_parts[mi].size(); ++k)
            m_count[p0 + k][li] = 0;
        for (const IndexRange& r : ranges)
        {
            m_first[p0 + r.part][li] = first_index + static_cast<std::int64_t>(r.first);
            m_count[p0 + r.part][li] = static_cast<std::int64_t>(r.count);
            if (r.density > 0.f)
                m_density[p0 + r.part] = r.density; // mm24
        }
        m_base_vertex[mi][li] = base_vertex;
        m_loaded[mi][li] = 1;
        m_used[mi][li] = m_tick;
        resolve(mi);
    }

    void mesh_dropped(int m, int lod)
    {
        m_loaded[static_cast<std::size_t>(m)][static_cast<std::size_t>(lod)] = 0;
        resolve(static_cast<std::size_t>(m));
    }

    // Текстура лежит в массиве текстур (array < 0: её нет - рисуется заглушка).
    // mm24: side - какой стороны просили, full - какая у файла, bytes - сколько байт легло.
    void tex_loaded(int t, int array, int layer, std::uint32_t side = 0, std::uint32_t full = 0, std::uint64_t bytes = 0)
    {
        const std::size_t ti = static_cast<std::size_t>(t);
        m_tstate[ti] = array >= 0 ? 1 : 2;
        m_tarray[ti] = array;
        m_tlayer[ti] = layer;
        m_tused[ti] = m_tick;
        TextureNeed& n = m_tneed[ti];
        n.side = full ? (std::min)(side, full) : side;
        n.full = full;
        const double real = static_cast<double>((std::min)(side, full));
        if (bytes && real > 0.0)
            n.unit = static_cast<double>(bytes) / (real * real);
    }

    void tex_dropped(int t)
    {
        m_tstate[static_cast<std::size_t>(t)] = 0;
        m_tarray[static_cast<std::size_t>(t)] = -1;
        m_tneed[static_cast<std::size_t>(t)].side = 0;
    }

    // mm24: размеры текстур - по нужде (select).
    void texture_sizes(const TextureSizes& sizes)
    {
        m_sizes = sizes;
    }

    const TextureSizes& texture_sizes() const
    {
        return m_sizes;
    }

    // Текстуре (или её новому размеру) не нашлось места: какое-то время её не просят, а те, что крупнее нужного, просят
    // уменьшить. broken - файл не читается: прежняя остаётся навсегда.
    void tex_refused(int t, bool broken = false)
    {
        m_tneed[static_cast<std::size_t>(t)].wait = broken ? (std::numeric_limits<std::int64_t>::max)() : m_tick + refused_ticks;
        if (!broken)
            m_tight = m_tick + 2 * refused_ticks;
    }

    // Сколько отборов текстура никому не нужна; -1 - нужна.
    std::int64_t tex_idle(int t) const
    {
        const std::int64_t age = m_tick - m_tused[static_cast<std::size_t>(t)];
        return age >= 2 ? age : -1;
    }

    // Во сколько раз нужды уменьшены, чтобы поместиться (1 - не уменьшены), и сколько байт заняли бы все нужные.
    double texture_share() const
    {
        return m_share;
    }

    std::uint64_t texture_wish() const
    {
        return static_cast<std::uint64_t>(m_wish_bytes);
    }

    std::uint32_t texture_side(int t) const
    {
        return m_tneed[static_cast<std::size_t>(t)].side;
    }

    // ---- справки для владельца
    std::size_t models() const
    {
        return m_keys.size();
    }

    const std::string& model_key(int m) const
    {
        return m_keys[static_cast<std::size_t>(m)];
    }

    int model_of(const std::string& key) const
    {
        const auto it = m_model_of.find(key);
        return it == m_model_of.end() ? -1 : it->second;
    }

    int model_state(int m) const
    {
        return m_state[static_cast<std::size_t>(m)];
    } // 0 не читана, 1 известна, 2 нет файла

    int model_lods(int m) const
    {
        return m_nlod[static_cast<std::size_t>(m)];
    }

    const std::vector<MeshPart>& model_parts(int m) const
    {
        return m_parts[static_cast<std::size_t>(m)];
    }

    bool mesh_is_loaded(int m, int lod) const
    {
        return m_loaded[static_cast<std::size_t>(m)][static_cast<std::size_t>(lod)] != 0;
    }

    std::size_t textures() const
    {
        return m_trefs.size();
    }

    const std::string& texture_ref(int t) const
    {
        return m_trefs[static_cast<std::size_t>(t)];
    }

    int texture_state(int t) const
    {
        return m_tstate[static_cast<std::size_t>(t)];
    } // 0 не просили, 1 лежит, 2 нет

    // mm21: числа материалов, что встретились, - строка на материал (DrawRecord::material); только растёт.
    const std::vector<MaterialNumbers>& material_table() const
    {
        return m_table;
    }

    const std::vector<int>& cells_in_memory() const
    {
        return m_order;
    }

    const StreamStats& stats() const
    {
        return m_stats;
    }

    std::int64_t tick() const
    {
        return m_tick;
    }

    // ---- что рисовать
    // Что стоит рисовать с места камеры. tan_pixel - тангенс угла одного пикселя. Трава судится не по размеру, а по
    // тому, где её показывает игра (mm17): доля расстановок каждой группы - по расстоянию до её середины: между
    // первыми двумя расстояниями ячейки трава появляется (карточки, что стоят вместо дальней травы), между
    // последними двумя пропадает; всё - в grass_range / stream_grass_range раз дальше; из этого рисуется grass_share.
    // Трава без расстояний рисуется в пределах grass_range, с расстоянием реже.
    StreamRequests select(const double cam[3], double tan_pixel, double err_px = 1.0, double min_px = 2.0, std::size_t max_requests = 64,
        double grass_range = 70.0, double grass_share = 1.0)
    {
        ++m_tick;
        if (m_dirty)
            rebuild();
        const std::size_t groups = m_glook.size();
        const double inf = std::numeric_limits<double>::infinity();
        std::vector<double> dc(groups), d(groups);
        std::vector<float> bound(groups);
        std::vector<char> ok(groups);
        std::vector<std::int64_t> shown(groups);
        std::vector<int> want(groups), draw(groups);
        const double farther = (std::max)(grass_range / stream_grass_range, 0.01);
        StreamRequests req;
        for (std::size_t g = 0; g < groups; ++g)
        {
            const std::size_t m = static_cast<std::size_t>(m_gmodel[g]);
            const double t0 = m_gcenter[g][0] - cam[0], t1 = m_gcenter[g][1] - cam[1], t2 = m_gcenter[g][2] - cam[2];
            dc[g] = std::sqrt(t0 * t0 + t1 * t1 + t2 * t2);
            const float size = m_radius[m] * m_gscale[g];
            bound[g] = m_gspread[g] + size;
            d[g] = (std::max)(dc[g] - static_cast<double>(bound[g]), 0.0);
            const bool known = m_state[m] == 1;
            const bool grass = m_ggrass[g] != 0;
            const std::array<double, 4>& at = m_gshown[g];
            const bool own = grass && at[3] > 0.0; // mm17: ячейка говорит, где её показывать
            bool good = known && (grass ? own || d[g] <= grass_range : static_cast<double>(size) >= d[g] * (tan_pixel * min_px));
            const double part = d[g] / (std::max)(grass_range, 1.0);
            double share = (std::min)((std::max)(1.0 - part * part, 0.0), 1.0);
            if (own)
            {
                const double x = dc[g] / farther;
                const double come = x >= at[1] ? 1.0 : (x <= at[0] ? 0.0 : (x - at[0]) / (at[1] > at[0] ? at[1] - at[0] : 1.0));
                const double gone = x < at[2] ? 1.0 : (x >= at[3] ? 0.0 : (at[3] - x) / (at[3] > at[2] ? at[3] - at[2] : 1.0));
                share = come * gone;
            }
            share = share * grass_share;
            shown[g] = grass ? static_cast<std::int64_t>(std::ceil(static_cast<double>(m_gcount[g]) * share)) : m_gcount[g];
            good = good && shown[g] > 0;
            const double want_err = (std::max)(d[g], 0.5) * (tan_pixel * err_px);
            int fine = 0;
            for (int j = 0; j < stream_max_lod; ++j)
                fine += static_cast<double>(m_err[m][static_cast<std::size_t>(j)]) <= want_err ? 1 : 0;
            want[g] = (std::min)((std::max)(fine - 1, 0), (std::max)(m_nlod[m] - 1, 0));
            draw[g] = m_resolve[m][static_cast<std::size_t>(want[g])];
            ok[g] = good ? 1 : 0;
        }
        // модели, которых ещё никто не читал, - по ближайшей группе, что их называет
        {
            std::vector<double> best(m_keys.size(), inf);
            bool any = false;
            for (std::size_t g = 0; g < groups; ++g)
            {
                const std::size_t m = static_cast<std::size_t>(m_gmodel[g]);
                if (m_state[m] == 0)
                {
                    best[m] = (std::min)(best[m], dc[g]);
                    any = true;
                }
            }
            if (any)
                for (std::size_t i : nearest(best, max_requests))
                    if (best[i] < inf)
                        req.models.emplace_back(m_keys[i], best[i]);
        }
        // уровни, которых не хватает: рисуется другой или никакой
        {
            std::map<std::int64_t, double> best; // модель * stream_max_lod + уровень, по возрастанию
            for (std::size_t g = 0; g < groups; ++g)
                if (ok[g] && draw[g] != want[g])
                {
                    const std::int64_t code = static_cast<std::int64_t>(m_gmodel[g]) * stream_max_lod + want[g];
                    const auto it = best.find(code);
                    if (it == best.end())
                        best.emplace(code, d[g]);
                    else
                        it->second = (std::min)(it->second, d[g]);
                }
            std::vector<std::int64_t> codes;
            std::vector<double> dist;
            for (const auto& kv : best)
            {
                codes.push_back(kv.first);
                dist.push_back(kv.second);
            }
            for (std::size_t i : nearest(dist, max_requests))
                req.meshes.push_back({ static_cast<int>(codes[i] / stream_max_lod), static_cast<int>(codes[i] % stream_max_lod), dist[i] });
        }
        for (std::size_t g = 0; g < groups; ++g)
        {
            ok[g] = ok[g] && draw[g] >= 0 ? 1 : 0;
            if (ok[g])
                m_used[static_cast<std::size_t>(m_gmodel[g])][static_cast<std::size_t>(draw[g])] = m_tick;
        }

        // команды: строка вида на группу, у которой есть что рисовать
        struct Item
        {
            std::size_t group, row;
            int lod;
            std::int64_t count, key, order;
            int tex, arr;
        };

        std::vector<Item> items;
        std::vector<double> tex_best(m_trefs.size(), inf);
        bool tex_need = false;
        const bool sized = m_sizes.most > 0; // mm24
        std::vector<double> close(sized ? groups : 0, -1.0);
        m_wished.clear();
        for (std::size_t c = 0; c < m_cgroup.size(); ++c)
        {
            const std::size_t g = m_cgroup[c], r = m_crow[c];
            if (!ok[g])
                continue;
            const int lod = draw[g];
            const std::int64_t count = m_count[static_cast<std::size_t>(m_rpart[r])][static_cast<std::size_t>(lod)];
            if (count <= 0)
                continue;
            const int tex = m_rtex[r];
            const std::size_t ti = static_cast<std::size_t>(tex);
            const int arr = m_tarray[ti];
            m_tused[ti] = m_tick;
            // mm21: сначала цвет; рельеф и маску просим, когда он уже лежит (или его нет)
            const bool waits = m_tstate[ti] == 0;
            if (waits)
            {
                tex_best[ti] = (std::min)(tex_best[ti], d[g]);
                tex_need = true;
            }
            const std::size_t maps[2] = { static_cast<std::size_t>(m_rnormal[r]), static_cast<std::size_t>(m_rmask[r]) };
            for (const std::size_t t : maps)
            {
                m_tused[t] = m_tick;
                if (!waits && m_tstate[t] == 0)
                {
                    tex_best[t] = (std::min)(tex_best[t], d[g]);
                    tex_need = true;
                }
            }
            const std::size_t more[2] = { static_cast<std::size_t>(m_rdetail[r]), static_cast<std::size_t>(m_rshape[r]) }; // mm24
            for (const std::size_t t : more)
            {
                m_tused[t] = m_tick;
                if (!waits && m_tstate[t] == 0)
                {
                    tex_best[t] = (std::min)(tex_best[t], d[g]);
                    tex_need = true;
                }
            }
            if (sized)
            {
                if (close[g] < 0.0)
                    close[g] = closest(g, cam, d[g], dc[g]);
                const MaterialNumbers& look = m_table[static_cast<std::size_t>(m_rmat[r])];
                const float density = m_density[static_cast<std::size_t>(m_rpart[r])];
                // метров поверхности на картинку: у цвета и маски, у рельефа и плитки
                const auto metres = [&](const float tile[2])
                {
                    if (look.world > 0.f)
                        return static_cast<double>(look.world);
                    const double turns = static_cast<double>((std::min)(std::fabs(tile[0]), std::fabs(tile[1])));
                    return density > 0.f && turns > 0.0 ? static_cast<double>(m_gscale[g]) / (static_cast<double>(density) * turns) : 0.0;
                };
                const double pixel = (std::max)(close[g], stream_eye) * tan_pixel;
                const double flat = metres(look.tile) / pixel, fine = metres(look.tile_normal) / pixel;
                wish(ti, flat, close[g]);
                wish(maps[1], flat, close[g]);
                wish(maps[0], fine, close[g]);
                wish(more[0], fine, close[g]);
                wish(more[1], flat, close[g]);
            }
            const int pass = (m_gmirror[g] && m_rpass[r] == PASS_SOLID) ? static_cast<int>(PASS_TWO_SIDED) : m_rpass[r];
            // проход и массив текстур (0 - заглушка): команды с одним ключом идут подряд
            const std::int64_t key = static_cast<std::int64_t>(pass) * 4096 + (std::max)(arr, -1) + 1;
            // внутри прогона подряд идут те, у кого общие и два других массива
            const std::int64_t order = (key * 4096 + (std::max)(m_tarray[maps[0]], -1) + 1) * 4096 + (std::max)(m_tarray[maps[1]], -1) + 1;
            items.push_back({ g, r, lod, count, key, order, tex, arr });
        }
        if (sized)
            size_textures(tex_best, max_requests, req.textures);
        else if (tex_need)
            for (std::size_t i : nearest(tex_best, max_requests))
                if (tex_best[i] < inf)
                    req.textures.push_back({ static_cast<int>(i), tex_best[i], 0 });
        std::stable_sort(items.begin(), items.end(),
            [](const Item& a, const Item& b)
            {
                return a.order < b.order;
            });
        m_sel.clear();
        m_sel.reserve(items.size());
        for (const Item& it : items)
        {
            Selected s;
            const std::size_t g = it.group, r = it.row, li = static_cast<std::size_t>(it.lod);
            s.key = it.key;
            s.command.count = static_cast<std::uint32_t>(it.count);
            s.command.instances = static_cast<std::uint32_t>(shown[g]);
            s.command.first = static_cast<std::uint32_t>(m_first[static_cast<std::size_t>(m_rpart[r])][li]);
            s.command.base_vertex = static_cast<std::int32_t>(m_base_vertex[static_cast<std::size_t>(m_rmodel[r])][li]);
            s.command.base_instance = static_cast<std::uint32_t>(m_gbase[g]);
            for (int k = 0; k < 3; ++k)
            {
                s.center[k] = m_gcenter[g][static_cast<std::size_t>(k)];
                s.corner[k] = m_gcorner[g][static_cast<std::size_t>(k)];
            }
            s.bound = static_cast<double>(bound[g]);
            s.layer = it.arr >= 0 ? static_cast<float>(m_tlayer[static_cast<std::size_t>(it.tex)]) : 0.0f;
            s.alpha = m_ralpha[r];
            s.lod = static_cast<float>(it.lod);
            s.tint = m_rtint[r];
            s.no_shadow = m_gno_shadow[g] ? 1.0f : 0.0f;
            const auto put = [this](float* to, int tex)
            {
                const int arr = (std::max)(m_tarray[static_cast<std::size_t>(tex)], -1);
                to[0] = static_cast<float>(arr);
                to[1] = arr >= 0 ? static_cast<float>(m_tlayer[static_cast<std::size_t>(tex)]) : 0.0f;
            };
            put(s.normal, m_rnormal[r]);
            put(s.mask, m_rmask[r]);
            put(s.detail, m_rdetail[r]); // mm24
            put(s.shape, m_rshape[r]);
            s.material = static_cast<float>(m_rmat[r]);
            m_sel.push_back(s);
        }
        m_stats.groups = groups;
        m_stats.selected = m_sel.size();
        m_stats.cells = m_cells.size();
        m_stats.models = 0;
        m_stats.unknown = 0;
        for (std::int8_t s : m_state)
        {
            m_stats.models += s == 1 ? 1u : 0u;
            m_stats.unknown += s == 0 ? 1u : 0u;
        }
        return req;
    }

    // Отобранные команды, которые перед камерой. planes - по четыре числа: точка p внутри, когда
    // normal . (p - cam) + d >= 0 у каждой плоскости; origin - место, от которого считает видеокарта.
    FrameStats frame(const double cam[3], const double* planes, std::size_t plane_count, const double origin[3], std::vector<DrawCommand>& commands,
        std::vector<DrawRecord>& records, std::vector<DrawRun>& runs) const
    {
        commands.clear();
        records.clear();
        runs.clear();
        FrameStats st;
        std::int64_t last_key = -1;
        for (const Selected& s : m_sel)
        {
            const double r0 = s.center[0] - cam[0], r1 = s.center[1] - cam[1], r2 = s.center[2] - cam[2];
            bool visible = true;
            for (std::size_t k = 0; k < plane_count && visible; ++k)
            {
                const double* pl = planes + k * 4;
                visible = r0 * pl[0] + r1 * pl[1] + r2 * pl[2] + pl[3] >= -s.bound;
            }
            if (!visible)
                continue;
            if (commands.empty() || s.key != last_key)
            {
                runs.push_back({ static_cast<int>(s.key / 4096), static_cast<int>(s.key % 4096) - 1, static_cast<std::uint32_t>(commands.size()), 0 });
                last_key = s.key;
            }
            ++runs.back().count;
            commands.push_back(s.command);
            DrawRecord rec;
            for (int k = 0; k < 3; ++k)
                rec.offset[k] = static_cast<float>(s.corner[k] - origin[k]);
            rec.layer = s.layer;
            rec.alpha = s.alpha;
            rec.lod = s.lod;
            rec.tint = s.tint;
            rec.no_shadow = s.no_shadow;
            for (int k = 0; k < 2; ++k)
            {
                rec.normal[k] = s.normal[k];
                rec.mask[k] = s.mask[k];
                rec.detail[k] = s.detail[k];
                rec.shape[k] = s.shape[k];
            }
            rec.material = s.material;
            records.push_back(rec);
            st.instances += s.command.instances;
            st.triangles += static_cast<std::uint64_t>(s.command.count / 3) * s.command.instances;
        }
        st.commands = commands.size();
        return st;
    }

    // ---- что можно отпустить
    // Уровни моделей, которые никто не рисовал age отборов, - дольше всех простаивающий первым.
    std::vector<std::pair<int, int>> idle_meshes(std::int64_t age) const
    {
        std::vector<std::pair<std::int64_t, std::pair<int, int>>> found;
        for (std::size_t m = 0; m < m_keys.size(); ++m)
            for (std::size_t j = 0; j < static_cast<std::size_t>(stream_max_lod); ++j)
                if (m_loaded[m][j] && m_used[m][j] < m_tick - age)
                    found.push_back({
                        m_used[m][j], { static_cast<int>(m), static_cast<int>(j) }
                    });
        std::stable_sort(found.begin(), found.end(),
            [](const auto& a, const auto& b)
            {
                return a.first < b.first;
            });
        std::vector<std::pair<int, int>> out;
        for (const auto& f : found)
            out.push_back(f.second);
        return out;
    }

    std::vector<int> idle_textures(std::int64_t age) const
    {
        std::vector<std::pair<std::int64_t, int>> found;
        for (std::size_t t = 0; t < m_trefs.size(); ++t)
            if (m_tstate[t] == 1 && m_tused[t] < m_tick - age)
                found.emplace_back(m_tused[t], static_cast<int>(t));
        std::stable_sort(found.begin(), found.end(),
            [](const auto& a, const auto& b)
            {
                return a.first < b.first;
            });
        std::vector<int> out;
        for (const auto& f : found)
            out.push_back(f.second);
        return out;
    }

private:
    struct Selected
    {
        std::int64_t key;
        DrawCommand command;
        double center[3], corner[3], bound;
        float layer, alpha, lod, tint, no_shadow;
        float normal[2], mask[2], material; // mm21
        float detail[2], shape[2];          // mm24
    };

    // mm24: что известно о нужном размере текстуры
    struct TextureNeed
    {
        double wish = 0.0, near_by = 0.0; // точек по стороне, чтобы на пиксель пришлась одна; расстояние - в последнем отборе
        std::int64_t seen = -1;           // отбор, когда считалось
        std::uint32_t side = 0;           // какой стороны просили ту, что лежит
        std::uint32_t full = 0;           // какая у файла (0 - ещё не известно)
        double unit = 4.0 / 3.0;          // байт на точку, с уровнями
        std::int64_t wait = 0;            // раньше этого отбора не просить
    };

    static constexpr std::int64_t refused_ticks = 60;
    static constexpr double stream_eye = 0.4; // ближе этого к вещам не присматриваются, м

    // Расстояние до ближайшей вещи группы: группа - это до 32 метров одинаковых вещей, и по её шару ближними выходили бы все.
    double closest(std::size_t g, const double cam[3], double d, double dc) const
    {
        const float* at = m_gplace[g];
        if (!at || m_gcount[g] < 2 || dc > 4.0 * static_cast<double>(m_gspread[g]) + 8.0)
            return d;
        double best = std::numeric_limits<double>::infinity();
        for (std::int64_t i = 0; i < m_gcount[g]; ++i, at += 3)
        {
            const double x = m_gcorner[g][0] + static_cast<double>(at[0]) - cam[0], y = m_gcorner[g][1] + static_cast<double>(at[1]) - cam[1],
                         z = m_gcorner[g][2] + static_cast<double>(at[2]) - cam[2];
            best = (std::min)(best, x * x + y * y + z * z);
        }
        return (std::max)(std::sqrt(best) - static_cast<double>(m_radius[static_cast<std::size_t>(m_gmodel[g])] * m_gscale[g]), d);
    }

    void wish(std::size_t t, double points, double distance)
    {
        TextureNeed& n = m_tneed[t];
        if (n.seen != m_tick)
        {
            n.seen = m_tick;
            n.wish = 0.0;
            n.near_by = distance;
            m_wished.push_back(t);
        }
        n.wish = (std::max)(n.wish, points);
        n.near_by = (std::min)(n.near_by, distance);
    }

    // Сторона, которой хватает на столько точек: наименьшая, удваиваясь, но не больше, чем есть в файле и чем разрешено.
    std::uint32_t side_for(const TextureNeed& n, double points) const
    {
        const std::uint32_t top = n.full ? (std::min)(n.full, m_sizes.most) : m_sizes.most;
        std::uint32_t side = (std::max)(m_sizes.least, 4u);
        while (static_cast<double>(side) < points && side < top)
            side *= 2;
        return (std::min)(side, top);
    }

    // Просьбы о текстурах с размерами: сперва те, которых нет, затем те, что мелки, затем - когда места не хватает - те, что
    // крупнее нужного.
    void size_textures(const std::vector<double>& missing, std::size_t limit, std::vector<TextureRequest>& out)
    {
        m_share = 1.0;
        for (;;)
        {
            double all = 0.0;
            for (const std::size_t t : m_wished)
            {
                const TextureNeed& n = m_tneed[t];
                const double side = m_tstate[t] == 2 ? 0.0 : static_cast<double>(side_for(n, n.wish * m_sizes.texels * m_share));
                all += side * side * n.unit;
            }
            m_wish_bytes = all;
            if (!m_sizes.budget || all <= static_cast<double>(m_sizes.budget) || m_share < 0.01)
                break;
            m_share *= 0.8;
        }
        const auto side_of = [&](std::size_t t) { return side_for(m_tneed[t], m_tneed[t].wish * m_sizes.texels * m_share); };
        const auto take = [&](const std::vector<double>& value)
        {
            for (const std::size_t i : nearest(value, limit))
                if (value[i] < std::numeric_limits<double>::infinity() && out.size() < limit)
                    out.push_back({ static_cast<int>(i), value[i], side_of(i) });
        };
        constexpr double inf = std::numeric_limits<double>::infinity();
        std::vector<double> list(m_trefs.size(), inf);
        bool any = false;
        for (const std::size_t t : m_wished)
            if (missing[t] < inf && m_tneed[t].wait <= m_tick)
            {
                list[t] = missing[t];
                any = true;
            }
        if (any)
            take(list);
        for (int turn = 0; turn < 2 && out.size() < limit; ++turn)
        {
            if (turn && m_tick > m_tight)
                break;
            list.assign(m_trefs.size(), inf);
            any = false;
            for (const std::size_t t : m_wished)
            {
                const TextureNeed& n = m_tneed[t];
                if (m_tstate[t] != 1 || n.wait > m_tick)
                    continue;
                if (turn == 0 ? n.side < side_for(n, n.wish * m_share) : n.side > side_of(t))
                {
                    list[t] = turn == 0 ? n.near_by : -n.near_by; // уменьшать - с дальних
                    any = true;
                }
            }
            if (any)
                take(list);
        }
    }

    // Номера по возрастанию значения, равные - по номеру; не больше limit.
    static std::vector<std::size_t> nearest(const std::vector<double>& value, std::size_t limit)
    {
        std::vector<std::size_t> order(value.size());
        for (std::size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::stable_sort(order.begin(), order.end(),
            [&](std::size_t a, std::size_t b)
            {
                return value[a] < value[b];
            });
        if (order.size() > limit)
            order.resize(limit);
        return order;
    }

    int model(const std::string& key)
    {
        const auto it = m_model_of.find(key);
        if (it != m_model_of.end())
            return it->second;
        const int i = static_cast<int>(m_keys.size());
        m_model_of.emplace(key, i);
        m_keys.push_back(key);
        m_state.push_back(0);
        m_parts.emplace_back();
        m_looks.emplace_back();
        m_radius.push_back(0.0f);
        m_nlod.push_back(0);
        std::array<float, stream_max_lod> err;
        err.fill(std::numeric_limits<float>::infinity());
        m_err.push_back(err);
        Lods zero;
        zero.fill(0);
        m_base_vertex.push_back(zero);
        m_used.push_back(zero);
        std::array<char, stream_max_lod> none;
        none.fill(0);
        m_loaded.push_back(none);
        std::array<int, stream_max_lod> unresolved;
        unresolved.fill(-1);
        m_resolve.push_back(unresolved);
        m_part0.push_back(0);
        return i;
    }

    // Вид: модель под одним набором материалов.
    int look(const std::string& key, const std::vector<std::string>& ovr)
    {
        const std::pair<std::string, std::vector<std::string>> k(key, ovr);
        const auto it = m_look_of.find(k);
        if (it != m_look_of.end())
            return it->second;
        const int i = static_cast<int>(m_lmodel.size());
        m_look_of.emplace(k, i);
        const int m = model(key);
        m_lmodel.push_back(m);
        m_lovr.push_back(ovr);
        m_looks[static_cast<std::size_t>(m)].push_back(i);
        m_lrow0.push_back(0);
        m_lrows.push_back(0);
        if (m_state[static_cast<std::size_t>(m)] == 1)
            rows_of(i);
        return i;
    }

    int texture(const std::string& ref)
    {
        const auto it = m_tex_of.find(ref);
        if (it != m_tex_of.end())
            return it->second;
        const int i = static_cast<int>(m_trefs.size());
        m_tex_of.emplace(ref, i);
        m_trefs.push_back(ref);
        m_tstate.push_back(ref.empty() ? 2 : 0);
        m_tarray.push_back(-1);
        m_tlayer.push_back(0);
        m_tused.push_back(0);
        m_tneed.emplace_back();
        return i;
    }

    int numbers(const std::string& name, const MaterialNumbers& row)
    {
        const auto [at, fresh] = m_mat_of.emplace(name, static_cast<int>(m_table.size()));
        if (fresh)
            m_table.push_back(row);
        return at->second;
    }

    // Строки вида, когда заголовок его модели известен: строка на часть, которая рисуется.
    void rows_of(int look_index)
    {
        const std::size_t l = static_cast<std::size_t>(look_index);
        const int m = m_lmodel[l];
        const std::size_t mi = static_cast<std::size_t>(m);
        const std::vector<std::string>& ovr = m_lovr[l];
        const std::size_t row0 = m_rmodel.size();
        for (std::size_t pi = 0; pi < m_parts[mi].size(); ++pi)
        {
            const MeshPart& p = m_parts[mi][pi];
            std::string tex = p.texture, mat = p.material;
            int kind = p.kind;
            bool two = p.two_sided;
            const std::size_t slot = static_cast<std::size_t>(p.slot);
            // mm21: и о родном материале части говорит таблица мира, если он в ней есть
            auto o = m_materials.end();
            if (p.slot >= 0 && slot < ovr.size() && !ovr[slot].empty())
            {
                o = m_materials.find(ovr[slot]);
                if (o != m_materials.end())
                    mat = ovr[slot];
            }
            if (o == m_materials.end())
                o = m_materials.find(mat);
            const StreamMaterial* look = o != m_materials.end() ? &o->second : nullptr;
            if (look)
            {
                if (look->hidden)
                    continue;
                tex = look->texture;
                kind = look->kind;
                two = look->two_sided;
            }
            int tint = TINT_NONE;
            if (tex.empty())
            {
                tint = tint_of(mat);
                if (tint == TINT_HIDDEN)
                    continue;
                if (tint == TINT_WATER || tint == TINT_GLASS)
                    kind = 2;
            }
            const int pass = kind == 2 ? PASS_BLEND : ((two || kind == 1) ? PASS_TWO_SIDED : PASS_SOLID);
            m_rmodel.push_back(m);
            m_rpart.push_back(m_part0[mi] + static_cast<std::int64_t>(pi));
            m_rtex.push_back(texture(tex));
            m_rpass.push_back(pass);
            m_ralpha.push_back(cut_of(kind, tex));
            m_rtint.push_back(static_cast<float>(tint));
            m_rnormal.push_back(texture(look ? look->normal : std::string()));
            m_rmask.push_back(texture(look ? look->mask : std::string()));
            m_rdetail.push_back(texture(look ? look->detail : std::string())); // mm24
            m_rshape.push_back(texture(look ? look->shape : std::string()));
            m_rmat.push_back(look ? numbers(mat, look->numbers) : 0);
        }
        m_lrow0[l] = static_cast<std::int64_t>(row0);
        m_lrows[l] = static_cast<std::int64_t>(m_rmodel.size() - row0);
    }

    // Какой из лежащих уровней рисуется вместо каждого желаемого: он сам, иначе ближайший грубее, иначе точнее.
    void resolve(std::size_t m)
    {
        const int n = m_nlod[m];
        for (int j = 0; j < stream_max_lod; ++j)
        {
            const int w = (std::min)(j, n - 1);
            int pick = -1;
            for (int k = w; k < n && pick < 0; ++k)
                if (m_loaded[m][static_cast<std::size_t>(k)])
                    pick = k;
            for (int k = w - 1; k >= 0 && pick < 0; --k)
                if (m_loaded[m][static_cast<std::size_t>(k)])
                    pick = k;
            m_resolve[m][static_cast<std::size_t>(j)] = pick;
        }
    }

    // Группы всех ячеек в памяти и строки их видов - подряд, в порядке прихода ячеек.
    void rebuild()
    {
        m_glook.clear();
        m_gmodel.clear();
        m_gbase.clear();
        m_gcount.clear();
        m_gcenter.clear();
        m_gcorner.clear();
        m_gspread.clear();
        m_gscale.clear();
        m_gmirror.clear();
        m_ggrass.clear();
        m_gshown.clear();
        m_gplace.clear();
        m_gno_shadow.clear();
        m_cgroup.clear();
        m_crow.clear();
        for (int i : m_order)
        {
            const LoadedCell& c = m_cells.at(i);
            for (std::size_t g = 0; g < c.groups(); ++g)
            {
                const int l = c.looks[static_cast<std::size_t>(c.g_entry[g])];
                const std::size_t li = static_cast<std::size_t>(l);
                m_glook.push_back(l);
                m_gmodel.push_back(m_lmodel[li]);
                m_gbase.push_back(static_cast<std::int64_t>(c.base) + c.g_start[g]);
                m_gcount.push_back(c.g_count[g]);
                m_gcenter.push_back({ c.corner[0] + static_cast<double>(c.g_center[g * 3]), c.corner[1] + static_cast<double>(c.g_center[g * 3 + 1]),
                    c.corner[2] + static_cast<double>(c.g_center[g * 3 + 2]) });
                m_gcorner.push_back({ c.corner[0], c.corner[1], c.corner[2] });
                m_gspread.push_back(c.g_spread[g]);
                m_gscale.push_back(c.g_scale[g]);
                m_gmirror.push_back(c.g_mirror[g]);
                m_ggrass.push_back(c.grass ? 1 : 0);
                m_gplace.push_back(c.places.empty() ? nullptr : c.places.data() + static_cast<std::size_t>(c.g_start[g]) * 3);
                const CellModel& e = c.entries[static_cast<std::size_t>(c.g_entry[g])];
                m_gshown.push_back({ e.show[0], e.show[1], e.show[2], e.show[3] });
                m_gno_shadow.push_back(e.shadow ? 0 : 1);
                const std::size_t group = m_glook.size() - 1;
                for (std::int64_t k = 0; k < m_lrows[li]; ++k)
                {
                    m_cgroup.push_back(group);
                    m_crow.push_back(static_cast<std::size_t>(m_lrow0[li] + k));
                }
            }
        }
        m_dirty = false;
    }

    const CellIndex* m_index;
    StreamMaterials m_materials;
    std::unordered_map<int, LoadedCell> m_cells;
    std::vector<int> m_order; // ячейки в порядке прихода
    // модели: то, что называют ячейки
    std::vector<std::string> m_keys;
    std::unordered_map<std::string, int> m_model_of;
    std::vector<std::int8_t> m_state;
    std::vector<std::vector<MeshPart>> m_parts;
    std::vector<std::vector<int>> m_looks;
    std::vector<float> m_radius;
    std::vector<int> m_nlod;
    std::vector<std::array<float, stream_max_lod>> m_err;
    std::vector<Lods> m_base_vertex, m_used;
    std::vector<std::array<char, stream_max_lod>> m_loaded;
    std::vector<std::array<int, stream_max_lod>> m_resolve;
    std::vector<std::int64_t> m_part0; // где части модели начинаются в m_first / m_count
    std::vector<Lods> m_first, m_count;
    std::vector<float> m_density; // mm24: IndexRange::density
    // виды
    std::map<std::pair<std::string, std::vector<std::string>>, int> m_look_of;
    std::vector<int> m_lmodel;
    std::vector<std::vector<std::string>> m_lovr;
    std::vector<std::int64_t> m_lrow0, m_lrows;
    // строки: часть вида, как она рисуется
    std::vector<int> m_rmodel;
    std::vector<std::int64_t> m_rpart;
    std::vector<int> m_rtex, m_rpass;
    std::vector<float> m_ralpha, m_rtint;
    std::vector<int> m_rnormal, m_rmask, m_rmat; // mm21: текстуры рельефа и маски, строка m_table
    std::vector<int> m_rdetail, m_rshape;        // mm24
    std::unordered_map<std::string, int> m_mat_of;
    std::vector<MaterialNumbers> m_table;
    // текстуры
    std::unordered_map<std::string, int> m_tex_of;
    std::vector<std::string> m_trefs;
    std::vector<std::int8_t> m_tstate;
    std::vector<int> m_tarray, m_tlayer;
    std::vector<std::int64_t> m_tused;
    std::vector<TextureNeed> m_tneed; // mm24
    std::vector<std::size_t> m_wished; // текстуры последнего отбора
    TextureSizes m_sizes;
    double m_share = 1.0, m_wish_bytes = 0.0;
    std::int64_t m_tight = -1; // до этого отбора места не хватает: крупнее нужного - уменьшать
    // группы ячеек в памяти
    std::vector<int> m_glook, m_gmodel;
    std::vector<std::int64_t> m_gbase, m_gcount;
    std::vector<std::array<double, 3>> m_gcenter, m_gcorner;
    std::vector<float> m_gspread, m_gscale;
    std::vector<char> m_gmirror, m_ggrass, m_gno_shadow;
    std::vector<std::array<double, 4>> m_gshown; // mm17: CellModel::show
    std::vector<const float*> m_gplace;          // mm24: LoadedCell::places группы
    std::vector<std::size_t> m_cgroup, m_crow;
    std::vector<Selected> m_sel;
    StreamStats m_stats;
    std::int64_t m_tick = 0;
    bool m_dirty = true;
};

// Пять плоскостей вида камеры (ближней нет) для Stream::frame: по четыре числа.
inline std::array<double, 20> frustum_planes(const double forward[3], const double right[3], const double up[3], double tan_x, double tan_y, double far_plane)
{
    std::array<double, 20> out{};
    const double* side[2] = { right, up };
    const double tangent[2] = { tan_x, tan_y };
    std::size_t at = 0;
    for (int axis = 0; axis < 2; ++axis)
        for (int sign = 0; sign < 2; ++sign)
        {
            double n[3];
            for (int k = 0; k < 3; ++k)
                n[k] = sign == 0 ? forward[k] * tangent[axis] + side[axis][k] : forward[k] * tangent[axis] - side[axis][k];
            const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (int k = 0; k < 3; ++k)
                out[at + static_cast<std::size_t>(k)] = n[k] / length;
            out[at + 3] = 0.0;
            at += 4;
        }
    for (int k = 0; k < 3; ++k)
        out[at + static_cast<std::size_t>(k)] = -forward[k];
    out[at + 3] = far_plane;
    return out;
}
} // namespace xray::library

#if defined(_MSC_VER)
#    pragma float_control(pop)
#endif
