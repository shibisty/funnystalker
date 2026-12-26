#pragma once
// mm1 (doc/library_plan.md LW1): файлы мира библиотеки мувимейкера, формат версии 0 (doc/formats/world_format.md).
//
// Мир - набор мелких файлов, которые читаются по мере надобности:
//   worlds/<мир>/world.ltx + cells.json        манифест: слои (сетки ячеек) и номера всех ячеек
//   worlds/<мир>/cells/<слой>/L<k>/X<i>Y<j>.cell  ячейка: расстановка (какая модель, где) и лампы; геометрии нет
//   assets/mesh/<kk>/<ключ>.mesh               модель, один раз: своё пространство, уровни детализации
//   worlds/<мир>/terrain/X<bx>Y<by>.hf / .wm   плитка земли: высоты / веса слоёв земли
// Файл - чанки X-Ray (u32 id, u32 размер, тело), чанк 1 - заголовок JSON, дальше массивы как есть.
// Пространство - X-Ray (метры, y вверх), матрицы - строками (точка * M); место расстановки считается от угла
// ячейки (угол - в заголовке, double), поэтому float хватает при любом размере мира.
// Здесь только разбор из памяти: откуда взять байты (россыпь, архив) - LibraryArchive.hpp. Стандартная библиотека.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "LibraryJson.hpp"

#if defined(_MSC_VER)
// mm3: проекты собираются с /fp:fast, а числа ячейки (трава из 8 байт) должны выходить те же, что у редактора.
#    pragma float_control(precise, on, push)
#endif

namespace xray::library
{
constexpr std::uint32_t world_version = 0;

enum WorldChunk : std::uint32_t
{
    LW_HEAD = 1,       // JSON: magic, version и поля файла
    LW_PLACEMENTS = 2, // .cell: Placement[]; .hf: u16[]; .wm: u8[][4]
    LW_COMPACT = 3,    // .cell травы: CompactPlacement[] (8 байт), по моделям подряд
    LW_LOD = 16        // .mesh: уровень L - LW_LOD + 4L + (0 точки f32x3, 1 нормали i8x4, 2 uv f32x2, 3 треугольники)
};

enum PlacementKind : std::uint32_t
{
    PLACE_MESH = 0,
    PLACE_TREE = 1,
    PLACE_BUSH = 2,
    PLACE_GRASS = 3
};

constexpr std::uint32_t placement_spline = 0x100; // модель изогнута по сплайну (это своя модель со своим ключом)

#pragma pack(push, 1)

struct Placement // 64 байта
{
    std::uint32_t model; // номер в списке моделей ячейки
    std::uint32_t flags; // младший байт - PlacementKind
    std::uint64_t id;    // свой номер расстановки: тот же после повторной декомпиляции
    float m[4][3];       // строки: три оси (поворот и масштаб), затем место от угла ячейки
};

struct CompactPlacement // 8 байт
{
    std::uint16_t x, y, z; // место: origin + значение * step, от угла ячейки
    std::uint8_t yaw;      // поворот вокруг вертикали, 1/256 круга
    std::uint8_t scale;    // масштаб, 1/32
};

struct MeshVertex // 24 байта - как лежит в буфере вершин
{
    float pos[3];
    std::int8_t nor[4]; // нормаль / 127
    float uv[2];
};

#pragma pack(pop)
static_assert(sizeof(Placement) == 64 && sizeof(CompactPlacement) == 8 && sizeof(MeshVertex) == 24, "layout");

struct ChunkView
{
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
};

// Чанк файла по номеру (нет - пустой вид). Файл мал, чанков единицы - линейный проход.
inline ChunkView find_chunk(const std::uint8_t* data, std::size_t n, std::uint32_t id)
{
    std::size_t p = 0;
    while (p + 8 <= n)
    {
        std::uint32_t cid, len;
        std::memcpy(&cid, data + p, 4);
        std::memcpy(&len, data + p + 4, 4);
        if (p + 8 + len > n)
            break;
        if (cid == id)
            return { data + p + 8, len };
        p += 8 + std::size_t(len);
    }
    return {};
}

// Заголовок файла: JSON чанка 1 с нужным magic и версией не новее нашей.
inline bool read_head(const std::uint8_t* data, std::size_t n, std::string_view magic, Json& head)
{
    const ChunkView c = find_chunk(data, n, LW_HEAD);
    if (!c.data || !parse_json(std::string_view(reinterpret_cast<const char*>(c.data), c.size), head))
        return false;
    return head["magic"].str() == magic && head["version"].integer(-1) >= 0 && head["version"].integer() <= std::int64_t(world_version);
}

// ---------------------------------------------------------------------------------------------- ячейка
struct CellModel
{
    std::string key;              // ключ модели: assets/mesh/<kk>/<key>.mesh
    std::vector<std::string> ovr; // материал на слот вместо своего ("" - свой); пусто - всё своё
    // mm17: где игра показывает растение, м от камеры: начинает появляться, видно всё, начинает пропадать, пропало;
    // show[3] = 0 - в ячейке не сказано
    double show[4] = {};
    bool shadow = true; // mm17: отбрасывает тень
};

struct CellLight
{
    std::string kind; // point | spot | rect
    double pos[3] = {}, dir[3] = {};
    float color[3] = { 1, 1, 1 };
    float intensity = 0, range = 0, cone[2] = {};
    bool shadows = false;
    float temperature = 0; // mm24: цветовая температура, К; 0 - не сказана
    bool indirect = false; // помощник: светит только в отражённый свет
    std::string of;        // светильник, к которому лампа относится: BP_L_ind_lamp_02
};

constexpr double lamp_warm = 2700.0; // нить накала: такими делаются белые лампы светильников (lw_lamps)

// Линейный цвет температуры, яркость 1 - как у Unreal (FLinearColor::MakeFromColorTemperature); то же - lamps.kelvin
// мувимейкера.
inline void kelvin_colour(double t, double out[3])
{
    t = (std::min)((std::max)(t, 1000.0), 15000.0);
    const double u = (0.860117757 + 1.54118254e-4 * t + 1.28641212e-7 * t * t) / (1 + 8.42420235e-4 * t + 7.08145163e-7 * t * t);
    const double v = (0.317398726 + 4.22806245e-5 * t + 4.20481691e-8 * t * t) / (1 - 2.89741816e-5 * t + 1.61456053e-7 * t * t);
    const double x = 3 * u / (2 * u - 8 * v + 4), y = 2 * v / (2 * u - 8 * v + 4), a = x / y, c = (1 - x - y) / y;
    out[0] = (std::max)(3.2404542 * a - 1.5371385 - 0.4985314 * c, 0.0);
    out[1] = (std::max)(-0.9692660 * a + 1.8760108 + 0.0415560 * c, 0.0);
    out[2] = (std::max)(0.0556434 * a - 0.2040259 + 1.0572252 * c, 0.0);
}

// Линейный цвет лампы без её силы: свой цвет на цвет температуры. warm: белая лампа светильника светит как нить накала
// такой температуры - так светят лампы первых игр; 0 - как в самой игре. Холодные нарочно (от 6600 К) и цветные не
// трогаются.
inline void lamp_colour(const CellLight& l, double warm, double out[3])
{
    double tint[3], most = 0.0, least = 1.0;
    for (int k = 0; k < 3; ++k)
    {
        tint[k] = (std::min)((std::max)(static_cast<double>(l.color[k]), 0.0), 1.0);
        most = (std::max)(most, tint[k]);
        least = (std::min)(least, tint[k]);
    }
    std::string name = l.of;
    for (char& c : name)
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    const bool white = most > 0.0 && most - least <= 0.12 * most && (l.temperature <= 0.f || (l.temperature >= 4500.f && l.temperature <= 6600.f));
    if (warm > 0.0 && white && name.find("lamp") != std::string::npos)
        return kelvin_colour(warm, out);
    out[0] = out[1] = out[2] = 1.0;
    if (l.temperature > 0.f)
        kelvin_colour(l.temperature, out);
    for (int k = 0; k < 3; ++k)
        out[k] *= std::pow(tint[k], 2.2);
}

struct Cell
{
    std::string layer, tag, source;
    int level = 0, ix = 0, iy = 0;
    double corner[3] = {};
    std::vector<CellModel> models;
    std::vector<Placement> placements;
    std::vector<CellLight> lights;
    bool compact = false; // расстановка лежала по 8 байт (трава): номеров и наклона нет
    double bin = 0.0;     // mm17: сторона квадрата группы, м (0 - как у потока)
};

inline std::string cell_path(std::string_view world, std::string_view layer, int level, int ix, int iy, std::string_view tag = {})
{
    std::string p =
        "worlds/" + std::string(world) + "/cells/" + std::string(layer) + "/L" + std::to_string(level) + "/X" + std::to_string(ix) + "Y" + std::to_string(iy);
    if (!tag.empty())
        p += "_" + std::string(tag);
    return p + ".cell";
}

inline bool read_cell(const std::uint8_t* data, std::size_t n, Cell& out)
{
    Json h;
    if (!read_head(data, n, "SMWC", h))
        return false;
    out = Cell();
    out.layer = h["layer"].str();
    out.tag = h["tag"].str();
    out.source = h["source"].str();
    out.level = int(h["level"].integer());
    out.ix = int(h["ix"].integer());
    out.iy = int(h["iy"].integer());
    for (int k = 0; k < 3; ++k)
        out.corner[k] = h["corner"][std::size_t(k)].num();
    out.bin = h["bin"].num(); // mm17
    for (const Json& m : h["models"].array)
    {
        CellModel cm;
        cm.key = m["key"].str();
        for (const Json& o : m["ovr"].array)
            cm.ovr.push_back(o.str());
        const Json& show = m["show"]; // mm17
        if (show.array.size() == 4 && show[std::size_t(3)].num() > 0.0)
            for (std::size_t k = 0; k < 4; ++k)
                cm.show[k] = show[k].num();
        cm.shadow = m["shadow"].flag(true);
        out.models.push_back(std::move(cm));
    }
    for (const Json& l : h["lights"].array)
    {
        CellLight cl;
        cl.kind = l["kind"].str();
        for (std::size_t k = 0; k < 3; ++k)
        {
            cl.pos[k] = l["pos"][k].num();
            cl.dir[k] = l["dir"][k].num();
            cl.color[k] = float(l["color"][k].num(1.0));
        }
        cl.intensity = float(l["intensity"].num());
        cl.range = float(l["range"].num());
        cl.cone[0] = float(l["cone"][std::size_t(0)].num());
        cl.cone[1] = float(l["cone"][std::size_t(1)].num());
        cl.shadows = l["shadows"].flag();
        cl.temperature = float(l["temperature"].num());
        cl.indirect = l["indirect"].flag();
        cl.of = l["of"].str();
        out.lights.push_back(std::move(cl));
    }
    const std::size_t count = std::size_t(h["instances"].integer());
    if (count > n) // записей не больше, чем байт в файле: иначе заголовок испорчен
        return false;
    const ChunkView cc = find_chunk(data, n, LW_COMPACT);
    const Json& c = h["compact"];
    if (cc.data && c.is_object())
    { // по 8 байт: раскрываются в те же записи
        if (cc.size != count * sizeof(CompactPlacement))
            return false;
        const double step[3] = { c["step"][std::size_t(0)].num(), c["step"][std::size_t(1)].num(), c["step"][std::size_t(2)].num() };
        const double org[3] = { c["origin"][std::size_t(0)].num(), c["origin"][std::size_t(1)].num(), c["origin"][std::size_t(2)].num() };
        const double scale = c["scale"].num(1.0 / 32.0);
        const std::uint32_t flags = std::uint32_t(c["flags"].integer());
        out.compact = true;
        out.placements.resize(count);
        std::size_t i = 0;
        std::uint32_t model = 0;
        for (const Json& cnt : c["counts"].array)
        {
            for (std::int64_t k = 0, e = cnt.integer(); k < e; ++k, ++i)
            {
                if (i >= count)
                    return false;
                CompactPlacement r;
                std::memcpy(&r, cc.data + i * sizeof(r), sizeof(r));
                Placement& p = out.placements[i];
                p = Placement();
                p.model = model;
                p.flags = flags;
                p.id = i + 1;
                const double a = double(r.yaw) * (6.283185307179586 / 256.0), s = double(r.scale) * scale;
                p.m[0][0] = float(std::cos(a) * s);
                p.m[0][2] = float(-std::sin(a) * s);
                p.m[1][1] = float(s);
                p.m[2][0] = float(std::sin(a) * s);
                p.m[2][2] = float(std::cos(a) * s);
                p.m[3][0] = float(org[0] + double(r.x) * step[0]);
                p.m[3][1] = float(org[1] + double(r.y) * step[1]);
                p.m[3][2] = float(org[2] + double(r.z) * step[2]);
            }
            ++model;
        }
        return i == count && model <= out.models.size();
    }
    const ChunkView pc = find_chunk(data, n, LW_PLACEMENTS);
    if (pc.size != count * sizeof(Placement))
        return false;
    out.placements.resize(count);
    if (count)
        std::memcpy(out.placements.data(), pc.data, pc.size);
    for (const Placement& p : out.placements)
        if (p.model >= out.models.size())
            return false;
    return true;
}

// ---------------------------------------------------------------------------------------------- модель
struct MeshPart
{
    int slot = 0; // слот материала исходной модели: в нём считает ovr ячейки
    std::string material, texture;
    int kind = 0; // 0 непрозрачный, 1 вырезанный, 2 полупрозрачный
    bool two_sided = false;
};

struct MeshRange
{
    std::uint32_t part, first, count; // часть; первый треугольник; треугольников
};

struct MeshLodInfo
{
    float error = 0; // м: насколько уровень может отстоять от исходной поверхности
    std::uint32_t points = 0, triangles = 0;
    bool wide = false; // индексы u32 (иначе u16)
    std::vector<MeshRange> ranges;
};

struct MeshHead
{
    std::string key, name;
    double box[2][3] = {}; // как в файле: радиус модели поток считает из него в double
    std::vector<MeshPart> parts;
    std::vector<MeshLodInfo> lods; // от точного к грубому
};

struct MeshLod
{
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices; // по три на треугольник
};

inline std::string mesh_path(std::string_view key)
{
    return "assets/mesh/" + std::string(key.substr(0, 2)) + "/" + std::string(key) + ".mesh";
}

inline bool read_mesh_head(const std::uint8_t* data, std::size_t n, MeshHead& out)
{
    Json h;
    if (!read_head(data, n, "SMWM", h))
        return false;
    out = MeshHead();
    out.key = h["key"].str();
    out.name = h["name"].str();
    for (std::size_t a = 0; a < 2; ++a)
        for (std::size_t k = 0; k < 3; ++k)
            out.box[a][k] = h["box"][a][k].num();
    std::size_t pi = 0;
    for (const Json& p : h["parts"].array)
    {
        MeshPart mp;
        mp.slot = int(p["slot"].integer(std::int64_t(pi))); // файлы до mm: слота нет - по порядку частей
        mp.material = p["material"].str();
        mp.texture = p["texture"].str();
        mp.kind = int(p["kind"].integer());
        mp.two_sided = p["two_sided"].flag();
        out.parts.push_back(std::move(mp));
        ++pi;
    }
    for (const Json& l : h["lods"].array)
    {
        MeshLodInfo li;
        li.error = float(l["error"].num());
        li.points = std::uint32_t(l["points"].integer());
        li.triangles = std::uint32_t(l["triangles"].integer());
        li.wide = l["wide"].flag();
        for (const Json& r : l["ranges"].array)
        {
            const MeshRange mr = { std::uint32_t(r[std::size_t(0)].integer()), std::uint32_t(r[std::size_t(1)].integer()),
                std::uint32_t(r[std::size_t(2)].integer()) };
            if (mr.part >= out.parts.size() || mr.first > li.triangles || mr.count > li.triangles - mr.first)
                return false; // диапазон вне своей части или вне треугольников уровня
            li.ranges.push_back(mr);
        }
        out.lods.push_back(std::move(li));
    }
    return !out.lods.empty();
}

// Один уровень модели (остальные не трогаются). lod за пределами - самый грубый.
inline bool read_mesh_lod(const std::uint8_t* data, std::size_t n, const MeshHead& head, std::size_t lod, MeshLod& out)
{
    if (head.lods.empty())
        return false;
    if (lod >= head.lods.size())
        lod = head.lods.size() - 1;
    const MeshLodInfo& li = head.lods[lod];
    const std::uint32_t base = LW_LOD + 4u * std::uint32_t(lod);
    const ChunkView pos = find_chunk(data, n, base);
    const ChunkView nor = find_chunk(data, n, base + 1);
    const ChunkView uv = find_chunk(data, n, base + 2);
    const ChunkView idx = find_chunk(data, n, base + 3);
    const std::size_t pts = li.points, tri = li.triangles;
    if (pos.size != pts * 12 || nor.size != pts * 4 || uv.size != pts * 8 || idx.size != tri * 3 * (li.wide ? 4u : 2u))
        return false;
    out.vertices.resize(pts);
    for (std::size_t i = 0; i < pts; ++i)
    {
        std::memcpy(out.vertices[i].pos, pos.data + i * 12, 12);
        std::memcpy(out.vertices[i].nor, nor.data + i * 4, 4);
        std::memcpy(out.vertices[i].uv, uv.data + i * 8, 8);
    }
    out.indices.resize(tri * 3);
    if (li.wide)
        std::memcpy(out.indices.data(), idx.data, idx.size);
    else
        for (std::size_t i = 0; i < tri * 3; ++i)
        {
            std::uint16_t v;
            std::memcpy(&v, idx.data + i * 2, 2);
            out.indices[i] = v;
        }
    for (std::uint32_t v : out.indices)
        if (v >= pts)
            return false;
    return true;
}

// Уровень для расстояния: самый грубый, чья ошибка на экране меньше pixels пикселей (pixel_angle - радиан на пиксель).
inline std::size_t pick_lod(const MeshHead& head, float distance, float pixel_angle, float pixels = 1.0f)
{
    std::size_t best = 0;
    const float allow = (distance > 0.01f ? distance : 0.01f) * pixel_angle * pixels;
    for (std::size_t i = 0; i < head.lods.size(); ++i)
        if (head.lods[i].error <= allow)
            best = i;
    return best;
}

// ---------------------------------------------------------------------------------------------- земля
struct Tile
{
    int bx = 0, by = 0, quads = 0;
    double origin[3] = {}, ax[3] = {}, ay[3] = {}, up[3] = {}; // точка (i, j): origin + i ax + j ay + (raw scale + bias) up
    double scale = 1.0 / 128.0, bias = -256.0;
    std::vector<std::uint16_t> heights; // (quads + 1)^2, строка j, столбец i

    double height(int i, int j) const
    {
        return double(heights[std::size_t(j) * std::size_t(quads + 1) + std::size_t(i)]) * scale + bias;
    }
};

struct Mask
{
    int bx = 0, by = 0, size = 0;
    std::vector<std::string> layers;   // до четырёх слоёв земли (terrain/layers.json)
    std::vector<std::uint8_t> weights; // size^2 * 4: веса этих слоёв в точке, в сумме 255
};

inline std::string tile_path(std::string_view world, int bx, int by, bool mask = false)
{
    return "worlds/" + std::string(world) + "/terrain/X" + std::to_string(bx) + "Y" + std::to_string(by) + (mask ? ".wm" : ".hf");
}

inline bool read_tile(const std::uint8_t* data, std::size_t n, Tile& out)
{
    Json h;
    if (!read_head(data, n, "SMWT", h))
        return false;
    out = Tile();
    out.bx = int(h["bx"].integer());
    out.by = int(h["by"].integer());
    out.quads = int(h["quads"].integer());
    for (std::size_t k = 0; k < 3; ++k)
    {
        out.origin[k] = h["origin"][k].num();
        out.ax[k] = h["ax"][k].num();
        out.ay[k] = h["ay"][k].num();
        out.up[k] = h["up"][k].num();
    }
    out.scale = h["scale"].num(1.0 / 128.0);
    out.bias = h["bias"].num(-256.0);
    if (out.quads < 1 || out.quads > 65535)
        return false;
    const ChunkView c = find_chunk(data, n, LW_PLACEMENTS);
    const std::size_t pts = std::size_t(out.quads + 1) * std::size_t(out.quads + 1);
    if (c.size != pts * 2)
        return false;
    out.heights.resize(pts);
    std::memcpy(out.heights.data(), c.data, c.size);
    return true;
}

inline bool read_mask(const std::uint8_t* data, std::size_t n, Mask& out)
{
    Json h;
    if (!read_head(data, n, "SMWW", h))
        return false;
    out = Mask();
    out.bx = int(h["bx"].integer());
    out.by = int(h["by"].integer());
    out.size = int(h["size"].integer());
    for (const Json& l : h["layers"].array)
        out.layers.push_back(l.str());
    const ChunkView c = find_chunk(data, n, LW_PLACEMENTS);
    if (out.size < 1 || out.size > 65535 || c.size != std::size_t(out.size) * std::size_t(out.size) * 4)
        return false;
    out.weights.assign(c.data, c.data + c.size);
    return true;
}

// ---------------------------------------------------------------------------------------------- манифест
struct CellRef
{
    int level, ix, iy;
    std::string tag;
};

struct Layer
{
    std::string name, kind, axes = "xz", replaces; // kind: content | foliage | terrain | grass | far
    double cell = 0, origin[2] = {}, radius = 0;
    std::vector<CellRef> cells;

    // Угол ячейки уровня level: сторона cell * 2^level; axes "zx" - первый номер считается вдоль z.
    void corner(int level, int ix, int iy, double& x, double& z) const
    {
        const double side = cell * double(std::uint64_t(1) << level);
        const bool zx = axes == "zx";
        x = origin[0] + double(zx ? iy : ix) * side;
        z = origin[1] + double(zx ? ix : iy) * side;
    }

    double side(int level) const
    {
        return cell * double(std::uint64_t(1) << level);
    }
};

struct Manifest
{
    std::string name, title;
    double bounds[4] = {}; // x0, z0, x1, z1
    std::vector<Layer> layers;

    const Layer* layer(std::string_view n) const
    {
        for (const Layer& l : layers)
            if (l.name == n)
                return &l;
        return nullptr;
    }
};

namespace detail
{
inline std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}

inline double number(std::string_view s)
{
    return std::strtod(std::string(trim(s)).c_str(), nullptr);
}

inline void numbers(std::string_view s, double* out, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::size_t c = s.find(',');
        out[i] = number(s.substr(0, c));
        s = c == std::string_view::npos ? std::string_view() : s.substr(c + 1);
    }
}
} // namespace detail

// world.ltx (слои) и cells.json (номера ячеек слоёв: {слой: {уровень: [[ix, iy, tag], ...]}}).
inline bool read_manifest(std::string_view ltx, std::string_view cells_json, Manifest& out)
{
    out = Manifest();
    std::string section;
    bool world = false;
    Layer* cur = nullptr;
    while (!ltx.empty())
    {
        const std::size_t nl = ltx.find('\n');
        std::string_view line = detail::trim(ltx.substr(0, nl));
        ltx = nl == std::string_view::npos ? std::string_view() : ltx.substr(nl + 1);
        if (line.empty() || line.front() == ';')
            continue;
        if (line.front() == '[')
        {
            section = std::string(line.substr(1, line.find(']') - 1));
            world = section == "world";
            cur = nullptr;
            if (section.compare(0, 6, "layer_") == 0)
            {
                out.layers.emplace_back();
                cur = &out.layers.back();
            }
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos)
            continue;
        const std::string_view key = detail::trim(line.substr(0, eq)), val = detail::trim(line.substr(eq + 1));
        if (world)
        {
            if (key == "format" && detail::number(val) > double(world_version))
                return false; // записан более новой версией
            else if (key == "name")
                out.name = std::string(val);
            else if (key == "title")
                out.title = std::string(val);
            else if (key == "bounds")
                detail::numbers(val, out.bounds, 4);
        }
        else if (cur)
        {
            if (key == "name")
                cur->name = std::string(val);
            else if (key == "kind")
                cur->kind = std::string(val);
            else if (key == "axes")
                cur->axes = std::string(val);
            else if (key == "replaces")
                cur->replaces = std::string(val);
            else if (key == "cell")
                cur->cell = detail::number(val);
            else if (key == "radius")
                cur->radius = detail::number(val);
            else if (key == "origin")
                detail::numbers(val, cur->origin, 2);
        }
    }
    if (out.name.empty())
        return false;
    Json cells;
    if (!cells_json.empty() && !parse_json(cells_json, cells))
        return false;
    for (Layer& l : out.layers)
    {
        const Json& levels = cells[l.name]; // {"уровень": [[ix, iy, tag], ...]}
        for (std::size_t i = 0; i < levels.keys.size(); ++i)
        {
            const int level = int(std::strtol(levels.keys[i].c_str(), nullptr, 10));
            if (level < 0 || level > 30)
                return false;
            for (const Json& c : levels.values[i].array)
                l.cells.push_back({ level, int(c[std::size_t(0)].integer()), int(c[std::size_t(1)].integer()), c[std::size_t(2)].str() });
        }
    }
    return true;
}
} // namespace xray::library

#if defined(_MSC_VER)
#    pragma float_control(pop)
#endif
