#pragma once
// mm12 (doc/library_plan.md LW5): земля мира библиотеки мувимейкера - чистая часть, без потоков, файлов и видеокарты.
//
// Земля мира - плитки высот worlds/<мир>/terrain/X<bx>Y<by>.hf на одной общей сетке (doc/formats/world_format.md):
// у всех плиток одни quads, ax, ay, up, scale и bias, а угол плитки - origin0 + bx ax + by ay. Поэтому чтобы знать,
// где лежит каждая плитка, достаточно списка имён и одной прочитанной плитки-образца.
//
// Здесь: сетка плиток (GroundGrid), шаг сетки по расстоянию (ground_step), сетка плитки для буферов мира
// (build_ground_mesh: вершины того же вида, что у моделей, по 24 байта - плитки лежат в тех же буферах), кусок карты
// цвета над плиткой (terrain/colour/L0_X<tx>Y<ty>.dds) и слои земли (mm13): веса слоёв из маски плитки (.wm) лежат в
// её вершинах, текстуры слоёв (terrain/layers.json) - в своём массиве рендера; смешивает их шейдер земли lw_ground.
// Владелец (LibraryOwner.hpp) держит плитки в тех же буферах, что и модели.
//
// Только стандартная библиотека.

#include "LibraryJson.hpp"
#include "LibraryWorld.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#if defined(_MSC_VER)
#    pragma float_control(precise, on, push)
#endif

namespace xray::library
{
inline constexpr int ground_pieces = 8;             // кусков карты цвета уровня 0 вдоль стороны мира (8128 м S.T.A.L.K.E.R. 2 - 1016 м кусок)
inline constexpr int ground_texture_base = 1 << 28; // номера текстур земли у рендера: дальше любых номеров потока
inline constexpr int ground_detail_base = ground_texture_base + (1 << 16); // mm13: с этого номера - текстуры слоёв земли
inline constexpr int ground_detail_group = 1;                              // их группа массивов рендера (TextureArrays::place): один свой массив
inline constexpr int ground_detail_layers = 32;                            // на столько слоёв: у слоя земли их два (mm18)

// Имя файла плитки "X<bx>Y<by>.hf" (регистр любой) -> номера; false - не плитка.
inline bool parse_tile_name(std::string_view name, int& bx, int& by)
{
    const auto lower = [](char c)
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    };
    if (name.size() < 7 || lower(name[0]) != 'x')
        return false;
    const auto number = [&](std::size_t& p, int& out)
    {
        bool neg = false;
        if (p < name.size() && name[p] == '-')
        {
            neg = true;
            ++p;
        }
        const std::size_t first = p;
        std::int64_t v = 0;
        while (p < name.size() && name[p] >= '0' && name[p] <= '9' && v < (std::int64_t(1) << 40))
            v = v * 10 + (name[p++] - '0');
        if (p == first || v > 0x7fffffff)
            return false;
        out = static_cast<int>(neg ? -v : v);
        return true;
    };
    std::size_t p = 1;
    if (!number(p, bx) || p >= name.size() || lower(name[p]) != 'y')
        return false;
    ++p;
    if (!number(p, by) || name.size() - p != 3)
        return false;
    return name[p] == '.' && lower(name[p + 1]) == 'h' && lower(name[p + 2]) == 'f';
}

// Общая сетка плиток: всё, что у плиток одинаково, и угол плитки (0, 0).
struct GroundGrid
{
    int quads = 0;
    double origin[3] = {}, ax[3] = {}, ay[3] = {}, up[3] = {};
    double scale = 1.0 / 128.0, bias = -256.0;

    bool valid() const
    {
        return quads > 0;
    }

    // По плитке-образцу: её угол минус bx ax + by ay.
    void from(const Tile& t)
    {
        quads = t.quads;
        scale = t.scale;
        bias = t.bias;
        for (int k = 0; k < 3; ++k)
        {
            ax[k] = t.ax[k];
            ay[k] = t.ay[k];
            up[k] = t.up[k];
            origin[k] = t.origin[k] - double(t.bx) * t.ax[k] - double(t.by) * t.ay[k];
        }
    }

    void tile_origin(int bx, int by, double out[3]) const
    {
        for (int k = 0; k < 3; ++k)
            out[k] = origin[k] + double(bx) * ax[k] + double(by) * ay[k];
    }

    // Прямоугольник плитки на плоскости мира: x0, z0, x1, z1.
    void tile_box(int bx, int by, double box[4]) const
    {
        double o[3];
        tile_origin(bx, by, o);
        const double n = double(quads);
        const double xs[4] = { o[0], o[0] + n * ax[0], o[0] + n * ay[0], o[0] + n * (ax[0] + ay[0]) };
        const double zs[4] = { o[2], o[2] + n * ax[2], o[2] + n * ay[2], o[2] + n * (ax[2] + ay[2]) };
        box[0] = (std::min)((std::min)(xs[0], xs[1]), (std::min)(xs[2], xs[3]));
        box[2] = (std::max)((std::max)(xs[0], xs[1]), (std::max)(xs[2], xs[3]));
        box[1] = (std::min)((std::min)(zs[0], zs[1]), (std::min)(zs[2], zs[3]));
        box[3] = (std::max)((std::max)(zs[0], zs[1]), (std::max)(zs[2], zs[3]));
    }

    // Плитка той же сетки? (её угол - там, где его ждут по номерам)
    bool same(const Tile& t) const
    {
        if (t.quads != quads || t.scale != scale || t.bias != bias)
            return false;
        double o[3];
        tile_origin(t.bx, t.by, o);
        for (int k = 0; k < 3; ++k)
            if (std::fabs(o[k] - t.origin[k]) > 1e-3 || std::fabs(t.ax[k] - ax[k]) > 1e-9 || std::fabs(t.ay[k] - ay[k]) > 1e-9 || std::fabs(t.up[k] - up[k]) > 1e-9)
                return false;
        return true;
    }
};

// Расстояние по земле от точки до прямоугольника (0 - точка над ним).
inline double ground_distance(const double box[4], double x, double z)
{
    const double dx = (std::max)((std::max)(box[0] - x, x - box[2]), 0.0);
    const double dz = (std::max)((std::max)(box[1] - z, z - box[3]), 0.0);
    return std::sqrt(dx * dx + dz * dz);
}

// Шаг сетки плитки по расстоянию до неё: 1, 2, 4, 8, 16 клеток. Пороги - как у просмотрщика мувимейкера.
inline int ground_step(double distance)
{
    return distance < 250.0 ? 1 : (distance < 600.0 ? 2 : (distance < 1300.0 ? 4 : (distance < 2600.0 ? 8 : 16)));
}

// То же с запасом: шаг `have`, с которым плитка уже лежит, остаётся, пока расстояние не ушло за порог на 15 % -
// у порога плитка не перечитывается туда-сюда.
inline int ground_step(double distance, int have)
{
    const int want = ground_step(distance);
    if (have <= 0 || want == have)
        return want;
    return (ground_step(distance * 1.15) == have || ground_step(distance / 1.15) == have) ? have : want;
}

// Куда на карту цвета попадает точка мира: вдоль столбцов картинки идёт z, вдоль строк - x (так её пишет
// декомпилятор). bounds - границы мира (x0, z0, x1, z1). u, v - в кусках уровня 0: целая часть - номер куска.
struct GroundColour
{
    double bounds[4] = { 0.0, 0.0, 1.0, 1.0 };
    int pieces = ground_pieces;

    void uv(double x, double z, double& u, double& v) const
    {
        const double sz = bounds[3] - bounds[1], sx = bounds[2] - bounds[0];
        u = sz > 0.0 ? (z - bounds[1]) / sz * double(pieces) : 0.0;
        v = sx > 0.0 ? (x - bounds[0]) / sx * double(pieces) : 0.0;
    }

    // Кусок над точкой: номер (ty * pieces + tx) или -1 - точка вне мира.
    int piece(double x, double z) const
    {
        double u, v;
        uv(x, z, u, v);
        const int tx = static_cast<int>(std::floor(u)), ty = static_cast<int>(std::floor(v));
        return (tx < 0 || ty < 0 || tx >= pieces || ty >= pieces) ? -1 : ty * pieces + tx;
    }

    std::string path(std::string_view world, int piece) const
    {
        return "worlds/" + std::string(world) + "/terrain/colour/L0_X" + std::to_string(piece % pieces) + "Y" + std::to_string(piece / pieces) + ".dds";
    }
};

// mm13: слои земли мира (terrain/layers.json) и сколько метров занимает один повтор их текстур. Порядок - по именам:
// номер слоя в этом списке и есть его номер у рендера.
// mm18: у слоя две картинки: colour - цвет (в RGB, вдвое ярче) и высота (в альфе, 128 - середина), normal - наклон
// нормали (вдоль x в альфе, вдоль z в RGB, 128 - ровно). texture - откуда они взяты в игре; самой её в наборе может не
// быть. Слой без картинок (набор до mm18) не рисуется: плитка остаётся с картой цвета и зерном.
struct GroundLayer
{
    std::string name, texture, colour, normal;
    double tile = 4.0;
};

inline bool read_ground_layers(std::string_view json, std::vector<GroundLayer>& out)
{
    out.clear();
    Json j;
    if (!parse_json(json, j) || j.type != Json::Type::Object)
        return false;
    for (std::size_t k = 0; k < j.keys.size() && k < j.values.size(); ++k)
    {
        GroundLayer l;
        l.name = j.keys[k];
        l.texture = j.values[k]["texture"].str();
        l.colour = j.values[k]["colour"].str();
        l.normal = j.values[k]["normal"].str();
        l.tile = j.values[k]["tile"].num(4.0);
        if (!(l.tile > 0.0))
            l.tile = 4.0;
        out.push_back(std::move(l));
    }
    std::sort(out.begin(), out.end(),
        [](const GroundLayer& a, const GroundLayer& b)
        {
            return a.name < b.name;
        });
    return true;
}

// Веса четырёх слоёв в узле - одним числом в первой координате текстуры вершины (целое до 2^24 float хранит точно):
// w0 * 65536 + w1 * 256 + w2; четвёртый вес - во второй координате. Шейдер земли раскрывает их в вершине.
inline float ground_pack_weights(std::uint32_t w0, std::uint32_t w1, std::uint32_t w2)
{
    return static_cast<float>((w0 & 255u) * 65536u + (w1 & 255u) * 256u + (w2 & 255u));
}

struct GroundMesh
{
    // места - от угла плитки; нормаль; в координатах текстуры - веса слоёв земли в узле (ground_pack_weights), нули -
    // маски нет. Место на карте цвета шейдер считает сам: uv0 + (z, x вершины) * duv.
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    double uv0[2] = {}, duv[2] = {}; // карта цвета: в углу плитки и на метр вдоль z и вдоль x (GroundColour::uv)
    std::vector<std::string> layers; // слои маски - до четырёх имён, в порядке весов; пусто - маски нет
    double origin[3] = {};           // угол плитки в мире
    double centre[3] = {};           // середина плитки в мире и радиус шара вокруг неё - для отсечения по пирамиде вида
    double radius = 0.0;
    std::uint32_t triangles = 0; // без юбки
};

// Сетка плитки с шагом step клеток. Вершина: место от угла плитки, нормаль по соседним высотам (на краю плитки -
// по одной стороне), в координатах текстуры - веса слоёв маски в узле (mask того же размера, что сетка высот; нет -
// нули). Треугольники обходятся так, что
// (p1 - p0) x (p2 - p0) смотрит вдоль up, - как у моделей мира. По краям плитки - юбка вниз на skirt метров (с обеих
// сторон; по умолчанию 4 м и не меньше полутора шагов): между плитками с разным шагом нет щелей, и закрыты стыки, где
// у соседних плиток высоты на общем краю расходятся (в паке S.T.A.L.K.E.R. 2 таких 25 из 1984, обычно меньше метра).
// Если quads не делится на step, последняя полоса уже.
inline void build_ground_mesh(const Tile& t, int step, const GroundColour& colour, GroundMesh& out, const Mask* mask = nullptr, double skirt = -1.0)
{
    out = GroundMesh();
    const int q = t.quads;
    if (mask && (mask->size != q + 1 || mask->layers.empty() || mask->weights.size() != std::size_t(q + 1) * std::size_t(q + 1) * 4))
        mask = nullptr;
    if (mask)
        out.layers.assign(mask->layers.begin(), mask->layers.begin() + static_cast<std::ptrdiff_t>((std::min)(mask->layers.size(), std::size_t(4))));
    {
        // карта цвета: u зависит только от z мира, v - только от x
        double u1 = 0.0, v1 = 0.0, u2 = 0.0, v2 = 0.0;
        colour.uv(t.origin[0], t.origin[2], out.uv0[0], out.uv0[1]);
        colour.uv(t.origin[0], t.origin[2] + 1.0, u1, v1);
        colour.uv(t.origin[0] + 1.0, t.origin[2], u2, v2);
        out.duv[0] = u1 - out.uv0[0];
        out.duv[1] = v2 - out.uv0[1];
    }
    step = (std::max)(1, (std::min)(step, q));
    if (skirt < 0.0)
        skirt = (std::max)(4.0, 1.5 * double(step));
    std::vector<int> line; // номера узлов вдоль стороны
    for (int i = 0; i < q; i += step)
        line.push_back(i);
    line.push_back(q);
    const std::uint32_t n = static_cast<std::uint32_t>(line.size());
    for (int k = 0; k < 3; ++k)
        out.origin[k] = t.origin[k];
    const double cr[3] = { t.ax[1] * t.ay[2] - t.ax[2] * t.ay[1], t.ax[2] * t.ay[0] - t.ax[0] * t.ay[2], t.ax[0] * t.ay[1] - t.ax[1] * t.ay[0] };
    const bool flip = cr[0] * t.up[0] + cr[1] * t.up[1] + cr[2] * t.up[2] < 0.0; // ax x ay против up: обход наоборот
    out.vertices.reserve(std::size_t(n) * n + std::size_t(n) * 4);
    double lo = 1e300, hi = -1e300;
    const auto vertex = [&](int i, int j, double drop)
    {
        const double h = t.height(i, j);
        MeshVertex v;
        double p[3];
        for (int k = 0; k < 3; ++k)
        {
            p[k] = double(i) * t.ax[k] + double(j) * t.ay[k] + (h - drop) * t.up[k];
            v.pos[k] = static_cast<float>(p[k]);
        }
        // наклон: разность высот соседних узлов (на шаг сетки - так нормаль не шумит на грубых шагах)
        const int i0 = (std::max)(i - step, 0), i1 = (std::min)(i + step, q), j0 = (std::max)(j - step, 0), j1 = (std::min)(j + step, q);
        const double dhi = t.height(i1, j) - t.height(i0, j), dhj = t.height(i, j1) - t.height(i, j0);
        double ti[3], tj[3];
        for (int k = 0; k < 3; ++k)
        {
            ti[k] = double(i1 - i0) * t.ax[k] + dhi * t.up[k];
            tj[k] = double(j1 - j0) * t.ay[k] + dhj * t.up[k];
        }
        double nr[3] = { ti[1] * tj[2] - ti[2] * tj[1], ti[2] * tj[0] - ti[0] * tj[2], ti[0] * tj[1] - ti[1] * tj[0] };
        if (nr[0] * t.up[0] + nr[1] * t.up[1] + nr[2] * t.up[2] < 0.0)
            for (double& c : nr)
                c = -c;
        const double len = std::sqrt(nr[0] * nr[0] + nr[1] * nr[1] + nr[2] * nr[2]);
        for (int k = 0; k < 3; ++k)
            v.nor[k] = static_cast<std::int8_t>(std::lround((len > 0.0 ? nr[k] / len : t.up[k]) * 127.0));
        v.nor[3] = 0;
        v.uv[0] = v.uv[1] = 0.0f;
        if (mask)
        {
            const std::uint8_t* w = mask->weights.data() + (std::size_t(j) * std::size_t(q + 1) + std::size_t(i)) * 4;
            v.uv[0] = ground_pack_weights(w[0], w[1], w[2]);
            v.uv[1] = static_cast<float>(w[3]);
        }
        if (drop == 0.0)
        {
            const double y = h; // вдоль up
            lo = (std::min)(lo, y);
            hi = (std::max)(hi, y);
        }
        out.vertices.push_back(v);
    };
    for (std::uint32_t b = 0; b < n; ++b)
        for (std::uint32_t a = 0; a < n; ++a)
            vertex(line[a], line[b], 0.0);
    const auto tri = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        out.indices.push_back(a);
        out.indices.push_back(flip ? c : b);
        out.indices.push_back(flip ? b : c);
    };
    out.indices.reserve(std::size_t(n - 1) * (n - 1) * 6 + std::size_t(n - 1) * 4 * 12);
    for (std::uint32_t b = 0; b + 1 < n; ++b)
        for (std::uint32_t a = 0; a + 1 < n; ++a)
        {
            const std::uint32_t p00 = b * n + a, p10 = p00 + 1, p01 = p00 + n, p11 = p01 + 1;
            tri(p00, p10, p01);
            tri(p10, p11, p01);
        }
    out.triangles = static_cast<std::uint32_t>(out.indices.size() / 3);
    // юбка: четыре края, под каждым узлом края - его копия ниже; полоса рисуется с обеих сторон
    const auto edge = [&](bool along_i, int fixed)
    {
        const std::uint32_t first = static_cast<std::uint32_t>(out.vertices.size());
        for (std::uint32_t a = 0; a < n; ++a)
            along_i ? vertex(line[a], fixed, skirt) : vertex(fixed, line[a], skirt);
        const std::uint32_t row = fixed == 0 ? 0u : n - 1;
        for (std::uint32_t a = 0; a + 1 < n; ++a)
        {
            const std::uint32_t t0 = along_i ? row * n + a : a * n + row, t1 = along_i ? t0 + 1 : t0 + n;
            const std::uint32_t s0 = first + a, s1 = s0 + 1;
            tri(t0, t1, s0);
            tri(t1, s1, s0);
            tri(t0, s0, t1);
            tri(t1, s0, s1);
        }
    };
    edge(true, 0);
    edge(true, q);
    edge(false, 0);
    edge(false, q);
    // шар вокруг плитки (с юбкой)
    const double mid = 0.5 * (lo + hi - skirt), half = 0.5 * double(q);
    double r2 = 0.0;
    for (int k = 0; k < 3; ++k)
    {
        out.centre[k] = t.origin[k] + half * (t.ax[k] + t.ay[k]) + mid * t.up[k];
        const double e = half * (std::fabs(t.ax[k]) + std::fabs(t.ay[k])) + 0.5 * (hi - lo + skirt) * std::fabs(t.up[k]);
        r2 += e * e;
    }
    out.radius = std::sqrt(r2);
}
} // namespace xray::library

#if defined(_MSC_VER)
#    pragma float_control(pop)
#endif
