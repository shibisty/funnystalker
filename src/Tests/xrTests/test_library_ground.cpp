// mm12 (doc/library_plan.md LW5): земля мира библиотеки мувимейкера - сетка плиток, сетка плитки для буферов мира
// (xrCore/common/LibraryGround.hpp), плитки у владельца потока (LibraryOwner.hpp) и в работе с потоками
// (LibraryRuntime.hpp).
//
// Плитки теста делаются здесь же: файл .hf - два чанка (заголовок JSON и высоты u16). Рендер - память: каждая
// команда земли проверяется по тому, что в ней лежит. Заголовки от xrCore не зависят - doctest напрямую, не tests.h.
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryGround.hpp"
#include "Core/xrCore/common/LibraryOwner.hpp"
#include "Core/xrCore/common/LibraryRuntime.hpp"

#include "library_owner_test_sink.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace lib = xray::library;
using library_owner_test::MemorySink;
using library_owner_test::view_at;

namespace
{
constexpr int quads = 10;     // клеток в плитке теста (не делится на 4 и 8: последняя полоса уже)
constexpr int tiles_side = 8; // плиток вдоль стороны мира: мир 80 x 80 м

// Высота земли теста в точке мира (в единицах файла): гладкие волны, одни и те же у соседних плиток на общем краю.
std::uint16_t raw_height(double x, double z)
{
    const double h = 6.0 + 3.0 * std::sin(x * 0.11) + 2.0 * std::cos(z * 0.07) + 0.02 * x; // метров
    return static_cast<std::uint16_t>(std::lround((h + 256.0) * 128.0));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    for (int k = 0; k < 4; ++k)
        out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
}

// Файл плитки (bx, by), как его пишет мувимейкер: оси - как у S.T.A.L.K.E.R. 2 (i вдоль z, j вдоль x).
std::vector<std::uint8_t> tile_file(int bx, int by, int q = quads)
{
    const std::string head = "{\"magic\":\"SMWT\",\"version\":0,\"bx\":" +
        std::to_string(bx) +
        ",\"by\":" +
        std::to_string(by) +
        ",\"quads\":" +
        std::to_string(q) +
        ",\"origin\":[" +
        std::to_string(by) +
        ".0,0.0," +
        std::to_string(bx) +
        ".0],\"ax\":[0.0,0.0,1.0],\"ay\":[1.0,0.0,0.0],\"up\":[0.0,1.0,0.0]," +
        "\"scale\":0.0078125,\"bias\":-256.0}";
    std::vector<std::uint8_t> out;
    put32(out, lib::LW_HEAD);
    put32(out, static_cast<std::uint32_t>(head.size()));
    out.insert(out.end(), head.begin(), head.end());
    put32(out, lib::LW_PLACEMENTS);
    put32(out, static_cast<std::uint32_t>((q + 1) * (q + 1) * 2));
    for (int j = 0; j <= q; ++j)
        for (int i = 0; i <= q; ++i)
        {
            const std::uint16_t v = raw_height(double(by + j), double(bx + i));
            out.push_back(static_cast<std::uint8_t>(v));
            out.push_back(static_cast<std::uint8_t>(v >> 8));
        }
    return out;
}

// Картинка 16 x 16 в DXT1 одним уровнем - кусок карты цвета.
std::vector<std::uint8_t> colour_file()
{
    std::vector<std::uint8_t> out(128, 0);
    std::memcpy(out.data(), "DDS ", 4);
    const auto set32 = [&](std::size_t at, std::uint32_t v)
    {
        for (int k = 0; k < 4; ++k)
            out[at + std::size_t(k)] = static_cast<std::uint8_t>(v >> (8 * k));
    };
    set32(4, 124);
    set32(12, 16);
    set32(16, 16);
    set32(28, 1);
    set32(76, 32);
    set32(80, 4);
    std::memcpy(out.data() + 84, "DXT1", 4);
    for (int b = 0; b < 16; ++b) // блок: два цвета и номера точек
    {
        const std::uint8_t block[8] = { 0xE0, 0x07, 0x1F, 0x00, 0x1B, 0x1B, 0x1B, 0x1B };
        out.insert(out.end(), block, block + 8);
    }
    return out;
}

// Веса четырёх слоёв в узле (i, j) маски теста: в сумме 255.
void mask_weights(int i, int j, std::uint8_t w[4])
{
    const int a = (i * 13 + j * 7) % 200, b = (i + 2 * j) % 56, c = (std::min)((i * j) % 30, 255 - a - b);
    w[0] = static_cast<std::uint8_t>(a);
    w[1] = static_cast<std::uint8_t>(b);
    w[2] = static_cast<std::uint8_t>(c);
    w[3] = static_cast<std::uint8_t>(255 - a - b - c);
}

// Файл маски плитки (.wm): веса слоёв names в каждом узле сетки высот.
std::vector<std::uint8_t> mask_file(int bx, int by, const std::vector<std::string>& names, int size = quads + 1)
{
    std::string head =
        "{\"magic\":\"SMWW\",\"version\":0,\"bx\":" + std::to_string(bx) + ",\"by\":" + std::to_string(by) + ",\"size\":" + std::to_string(size) + ",\"layers\":[";
    for (std::size_t k = 0; k < names.size(); ++k)
        head += (k ? ",\"" : "\"") + names[k] + "\"";
    head += "]}";
    std::vector<std::uint8_t> out;
    put32(out, lib::LW_HEAD);
    put32(out, static_cast<std::uint32_t>(head.size()));
    out.insert(out.end(), head.begin(), head.end());
    put32(out, lib::LW_PLACEMENTS);
    put32(out, static_cast<std::uint32_t>(size * size * 4));
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i)
        {
            std::uint8_t w[4];
            mask_weights(i, j, w);
            out.insert(out.end(), w, w + 4);
        }
    return out;
}

// Слои земли мира теста: у четырёх обе картинки, у пятого файла нормали нет.
const char* const layers_json =
    "{\"Sand\":{\"texture\":\"/Game/_Stalker_2/ground/T_sand_DP\",\"tile\":4.0,\"colour\":\"/Game/_Stalker_2/ground/T_sand_DP@colour\","
    "\"normal\":\"/Game/_Stalker_2/ground/T_sand_DP@normal\"},"
    "\"Clay\":{\"texture\":\"/Game/_Stalker_2/ground/T_clay_DP\",\"tile\":4.0,\"colour\":\"/Game/_Stalker_2/ground/T_clay_DP@colour\","
    "\"normal\":\"/Game/_Stalker_2/ground/T_clay_DP@normal\"},"
    "\"Moss\":{\"texture\":\"/Game/_Stalker_2/ground/T_moss_DP\",\"tile\":4.0,\"colour\":\"/Game/_Stalker_2/ground/T_moss_DP@colour\","
    "\"normal\":\"/Game/_Stalker_2/ground/T_moss_DP@normal\"},"
    "\"Ash\":{\"texture\":\"/Game/_Stalker_2/ground/T_ash_DP\",\"tile\":4.0,\"colour\":\"/Game/_Stalker_2/ground/T_ash_DP@colour\","
    "\"normal\":\"/Game/_Stalker_2/ground/T_ash_DP@normal\"},"
    "\"Lost\":{\"texture\":\"/Game/_Stalker_2/ground/T_lost_DP\",\"tile\":2.0,\"colour\":\"/Game/_Stalker_2/ground/T_lost_DP@colour\","
    "\"normal\":\"/Game/_Stalker_2/ground/T_lost_DP@normal\"}}";

std::vector<lib::GroundLayer> layers_of_test()
{
    std::vector<lib::GroundLayer> l;
    REQUIRE(lib::read_ground_layers(layers_json, l));
    return l;
}

// Мир теста в памяти: все плитки сетки tiles_side x tiles_side, кроме названных отсутствующими.
struct Files
{
    std::map<std::string, std::vector<std::uint8_t>> files;
    lib::ReadFile read;
    int reads = 0;

    explicit Files(const std::set<std::pair<int, int>>& missing = {})
    {
        for (int a = 0; a < tiles_side; ++a)
            for (int b = 0; b < tiles_side; ++b)
                if (!missing.count({ a * quads, b * quads }))
                    files[lib::path_key(lib::tile_path("w", a * quads, b * quads))] = tile_file(a * quads, b * quads);
        lib::GroundColour c;
        for (int p = 0; p < c.pieces * c.pieces; ++p)
            files[lib::path_key(c.path("w", p))] = colour_file();
        for (const char* name : { "sand", "clay", "moss", "ash", "lost" }) // картинки слоёв: у «Lost» нет нормали
            for (const char* what : { "colour", "normal" })
                if (std::string(name) != "lost" || std::string(what) != "normal")
                    files["textures/s2/ground/t_" + std::string(name) + "_dp_" + what + ".dds"] = colour_file();
        read = [this](const std::string& rel, std::vector<std::uint8_t>& out)
        {
            ++reads;
            const auto it = files.find(lib::path_key(rel));
            if (it == files.end())
                return false;
            out = it->second;
            return true;
        };
    }

    // Маска плитке (bx, by): её слои.
    void mask(int bx, int by, const std::vector<std::string>& names)
    {
        files[lib::path_key(lib::tile_path("w", bx, by, true))] = mask_file(bx, by, names);
    }

    std::vector<std::pair<int, int>> tiles() const
    {
        std::vector<std::pair<int, int>> t;
        for (int a = 0; a < tiles_side; ++a)
            for (int b = 0; b < tiles_side; ++b)
                t.emplace_back(a * quads, b * quads);
        return t;
    }
};

lib::GroundGrid grid_of_test()
{
    lib::Tile t;
    const std::vector<std::uint8_t> f = tile_file(30, 50);
    REQUIRE(lib::read_tile(f.data(), f.size(), t));
    lib::GroundGrid g;
    g.from(t);
    return g;
}

// Рендер с текстурами-картинками (кусок карты цвета приходит через put_image).
struct GroundSink : MemorySink
{
    std::map<int, std::pair<int, int>> images;
    std::uint32_t image_side = 0;

    std::map<int, int> details; // текстура слоя земли -> слой её массива
    int detail_format = 0;

    bool put_image(int texture, const std::string&, const lib::TextureImage& image, int& array, int& layer) override
    {
        if (image.mips.empty())
            return false;
        if (texture >= lib::ground_detail_base) // слои земли - в свой массив
        {
            detail_format = image.format;
            array = 5;
            layer = static_cast<int>(details.size());
            details[texture] = layer;
            return true;
        }
        image_side = image.width;
        array = 3;
        layer = static_cast<int>(images.size());
        images[texture] = { array, layer };
        return true;
    }

    void drop_texture(int texture) override
    {
        details.erase(texture);
        MemorySink::drop_texture(texture);
    }
};

struct GroundFrame
{
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    lib::FrameStats stats;
};

// Камера смотрит вниз-вперёд с высоты: всё, что в дальности, перед ней (плоскостей нет - отсечения нет).
GroundFrame frame_of(lib::WorldOwner& owner, const lib::OwnerView& view, const double origin[3])
{
    GroundFrame f;
    f.stats = owner.frame(view.cam, nullptr, 0, origin, f.commands, f.records, f.runs);
    return f;
}

// Крутит владельца до покоя: задания исполняются тут же.
int settle(lib::WorldOwner& owner, const lib::OwnerView& view, const lib::ReadFile& read, int most = 400)
{
    int rounds = 0;
    for (; rounds < most; ++rounds)
    {
        std::vector<lib::LoadJob> jobs = owner.ask(view);
        if (jobs.empty() && owner.in_work() == 0)
            break;
        for (const lib::LoadJob& j : jobs)
            owner.accept(lib::run_job(j, read));
    }
    return rounds;
}

// Каждая команда земли читает только записанное, а её точки лежат на земле теста. -> число проверенных вершин.
std::size_t check_ground(const GroundSink& sink, const GroundFrame& f, const double origin[3], double skirt_most)
{
    std::size_t checked = 0, outside = 0, off = 0;
    static const float one[12] = { 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f };
    for (const lib::DrawRun& run : f.runs)
        for (std::uint32_t k = run.first; k < run.first + run.count; ++k)
        {
            const lib::DrawCommand& c = f.commands[k];
            const lib::DrawRecord& r = f.records[k];
            if (static_cast<int>(r.tint) != lib::TINT_GROUND)
                continue;
            if (c.instances != 1 ||
                c.count % 3 != 0 ||
                std::size_t(c.base_instance) * 12 + 12 > sink.instances.size() ||
                std::size_t(c.first) + c.count > sink.indices.size() ||
                std::memcmp(sink.instances.data() + std::size_t(c.base_instance) * 12, one, sizeof(one)) != 0)
            {
                ++outside;
                continue;
            }
            for (std::uint32_t i = 0; i < c.count; ++i)
            {
                const std::size_t vi = std::size_t(c.base_vertex) + sink.indices[c.first + i];
                if (vi >= sink.vertices.size())
                {
                    ++outside;
                    continue;
                }
                const lib::MeshVertex& v = sink.vertices[vi];
                const double x = double(v.pos[0]) + double(r.offset[0]) + origin[0], y = double(v.pos[1]) + double(r.offset[1]) + origin[1],
                             z = double(v.pos[2]) + double(r.offset[2]) + origin[2];
                const double h = double(raw_height(x, z)) / 128.0 - 256.0;
                // узел сетки лежит на земле или под ней на глубину юбки (у узла высота точная до единицы файла)
                const bool on = std::fabs(y - h) < 0.02, under = y < h && h - y <= skirt_most + 0.02;
                off += (on || under) ? 0u : 1u;
                ++checked;
            }
        }
    CHECK(outside == 0); // команда читает матрицу, индексы или вершины, которых в буферах нет
    CHECK(off == 0);     // вершина не на земле теста
    return checked;
}
} // namespace

TEST_CASE("library ground: tile names and the common grid of tiles")
{
    int bx = 0, by = 0;
    CHECK(lib::parse_tile_name("X3302Y6096.hf", bx, by));
    CHECK(bx == 3302);
    CHECK(by == 6096);
    CHECK(lib::parse_tile_name("x0y254.HF", bx, by));
    CHECK(bx == 0);
    CHECK(by == 254);
    CHECK(lib::parse_tile_name("X-254Y-508.hf", bx, by));
    CHECK(bx == -254);
    CHECK(by == -508);
    CHECK_FALSE(lib::parse_tile_name("X12Y34.wm", bx, by));
    CHECK_FALSE(lib::parse_tile_name("X12.hf", bx, by));
    CHECK_FALSE(lib::parse_tile_name("layers.json", bx, by));
    CHECK_FALSE(lib::parse_tile_name("X1Y2.hff", bx, by));
    CHECK_FALSE(lib::parse_tile_name("XY.hf", bx, by));
    CHECK_FALSE(lib::parse_tile_name("X99999999999Y1.hf", bx, by));

    const lib::GroundGrid g = grid_of_test();
    CHECK(g.valid());
    CHECK(g.quads == quads);
    CHECK(g.origin[0] == doctest::Approx(0.0));
    CHECK(g.origin[2] == doctest::Approx(0.0));
    double box[4];
    g.tile_box(30, 50, box); // i вдоль z с 30, j вдоль x с 50
    CHECK(box[0] == doctest::Approx(50.0));
    CHECK(box[1] == doctest::Approx(30.0));
    CHECK(box[2] == doctest::Approx(60.0));
    CHECK(box[3] == doctest::Approx(40.0));
    lib::Tile other;
    const std::vector<std::uint8_t> f = tile_file(70, 0);
    REQUIRE(lib::read_tile(f.data(), f.size(), other));
    CHECK(g.same(other));
    const std::vector<std::uint8_t> f2 = tile_file(70, 0, 12);
    REQUIRE(lib::read_tile(f2.data(), f2.size(), other));
    CHECK_FALSE(g.same(other)); // другое число клеток - не та сетка

    CHECK(lib::ground_distance(box, 55.0, 35.0) == doctest::Approx(0.0));
    CHECK(lib::ground_distance(box, 63.0, 44.0) == doctest::Approx(5.0));
    CHECK(lib::ground_step(0.0) == 1);
    CHECK(lib::ground_step(300.0) == 2);
    CHECK(lib::ground_step(700.0) == 4);
    CHECK(lib::ground_step(2000.0) == 8);
    CHECK(lib::ground_step(9000.0) == 16);
    CHECK(lib::ground_step(260.0, 1) == 1); // у порога лежащий шаг остаётся
    CHECK(lib::ground_step(240.0, 2) == 2);
    CHECK(lib::ground_step(300.0, 1) == 2);
    CHECK(lib::ground_step(200.0, 2) == 1);
    CHECK(lib::ground_step(260.0, 0) == 2);

    lib::GroundColour c;
    c.bounds[0] = 0.0;
    c.bounds[1] = 0.0;
    c.bounds[2] = 80.0;
    c.bounds[3] = 80.0;
    double u = 0, v = 0;
    c.uv(20.0, 50.0, u, v); // столбцы картинки - вдоль z, строки - вдоль x
    CHECK(u == doctest::Approx(5.0));
    CHECK(v == doctest::Approx(2.0));
    CHECK(c.piece(25.0, 55.0) == 2 * 8 + 5);
    CHECK(c.piece(-1.0, 5.0) == -1);
    CHECK(c.piece(5.0, 80.5) == -1);
    CHECK(c.path("zone", 2 * 8 + 5) == "worlds/zone/terrain/colour/L0_X5Y2.dds");
}

TEST_CASE("library ground: a tile's mesh lies on its heights, is wound upwards and has a skirt")
{
    lib::Tile t;
    const std::vector<std::uint8_t> f = tile_file(30, 50);
    REQUIRE(lib::read_tile(f.data(), f.size(), t));
    lib::GroundColour colour;
    colour.bounds[2] = colour.bounds[3] = 80.0;
    for (const int step : { 1, 2, 4, 7, 16 })
    {
        CAPTURE(step);
        lib::GroundMesh m;
        lib::build_ground_mesh(t, step, colour, m);
        const int s = (std::min)(step, quads);
        const std::uint32_t n = static_cast<std::uint32_t>((quads + s - 1) / s + 1); // узлов вдоль стороны: 0, s, 2s, ... и край
        REQUIRE(m.vertices.size() == std::size_t(n) * n + std::size_t(n) * 4);
        CHECK(m.triangles == (n - 1) * (n - 1) * 2);
        REQUIRE(m.indices.size() == std::size_t(m.triangles) * 3 + std::size_t(n - 1) * 4 * 12);
        CHECK(m.origin[0] == doctest::Approx(50.0));
        CHECK(m.origin[2] == doctest::Approx(30.0));
        const double skirt = (std::max)(4.0, 1.5 * double(s));
        // узлы: место, высота, нормаль вверх, место на карте цвета
        std::size_t wrong = 0;
        for (std::size_t k = 0; k < m.vertices.size(); ++k)
        {
            const lib::MeshVertex& v = m.vertices[k];
            const double x = m.origin[0] + double(v.pos[0]), z = m.origin[2] + double(v.pos[2]);
            const double h = double(raw_height(x, z)) / 128.0 - 256.0;
            const bool top = k < std::size_t(n) * n;
            const double len = std::sqrt(double(v.nor[0]) * v.nor[0] + double(v.nor[1]) * v.nor[1] + double(v.nor[2]) * v.nor[2]);
            const bool ok = std::fabs(double(v.pos[1]) - (top ? h : h - skirt)) < 1e-4 &&
                int(v.nor[1]) > 100 // пологая земля: нормаль почти вверх
                &&
                std::fabs(len - 127.0) < 2.5 &&
                v.uv[0] == 0.f &&
                v.uv[1] == 0.f // без маски весов нет
                // место на карте цвета - по месту вершины: uv в углу плитки и прирост на метр вдоль z и вдоль x
                &&
                std::fabs(m.uv0[0] + double(v.pos[2]) * m.duv[0] - z / 80.0 * 8.0) < 1e-9 &&
                std::fabs(m.uv0[1] + double(v.pos[0]) * m.duv[1] - x / 80.0 * 8.0) < 1e-9;
            wrong += ok ? 0u : 1u;
        }
        CHECK(wrong == 0);
        // треугольники самой земли: все индексы на месте, обход - нормалью вверх, площадь в плане - вся плитка
        double area = 0.0;
        std::size_t turned = 0, stray = 0;
        for (std::uint32_t k = 0; k < m.triangles; ++k)
        {
            const std::uint32_t a = m.indices[k * 3], b = m.indices[k * 3 + 1], c = m.indices[k * 3 + 2];
            if (a >= n * n || b >= n * n || c >= n * n)
            {
                ++stray;
                continue;
            }
            const float *p0 = m.vertices[a].pos, *p1 = m.vertices[b].pos, *p2 = m.vertices[c].pos;
            const double e1[3] = { double(p1[0]) - p0[0], double(p1[1]) - p0[1], double(p1[2]) - p0[2] };
            const double e2[3] = { double(p2[0]) - p0[0], double(p2[1]) - p0[1], double(p2[2]) - p0[2] };
            const double ny = e1[2] * e2[0] - e1[0] * e2[2]; // (e1 x e2).y
            turned += ny > 0.0 ? 0u : 1u;
            area += 0.5 * ny;
        }
        CHECK(stray == 0);
        CHECK(turned == 0);
        CHECK(area == doctest::Approx(double(quads) * quads));
        // юбка: все индексы на месте, каждая полоса есть с обеих сторон (ориентированные площади в сумме - ноль)
        double skirt_sum[3] = { 0.0, 0.0, 0.0 };
        for (std::size_t k = std::size_t(m.triangles) * 3; k + 2 < m.indices.size(); k += 3)
        {
            const std::uint32_t a = m.indices[k], b = m.indices[k + 1], c = m.indices[k + 2];
            if (a >= m.vertices.size() || b >= m.vertices.size() || c >= m.vertices.size())
            {
                ++stray;
                continue;
            }
            const float *p0 = m.vertices[a].pos, *p1 = m.vertices[b].pos, *p2 = m.vertices[c].pos;
            const double e1[3] = { double(p1[0]) - p0[0], double(p1[1]) - p0[1], double(p1[2]) - p0[2] };
            const double e2[3] = { double(p2[0]) - p0[0], double(p2[1]) - p0[1], double(p2[2]) - p0[2] };
            skirt_sum[0] += e1[1] * e2[2] - e1[2] * e2[1];
            skirt_sum[1] += e1[2] * e2[0] - e1[0] * e2[2];
            skirt_sum[2] += e1[0] * e2[1] - e1[1] * e2[0];
        }
        CHECK(stray == 0);
        CHECK(std::fabs(skirt_sum[0]) + std::fabs(skirt_sum[1]) + std::fabs(skirt_sum[2]) < 1e-3);
        // шар вокруг плитки накрывает все её вершины
        std::size_t out_of_ball = 0;
        for (const lib::MeshVertex& v : m.vertices)
        {
            const double dx = m.origin[0] + double(v.pos[0]) - m.centre[0], dy = m.origin[1] + double(v.pos[1]) - m.centre[1],
                         dz = m.origin[2] + double(v.pos[2]) - m.centre[2];
            out_of_ball += std::sqrt(dx * dx + dy * dy + dz * dz) <= m.radius + 1e-6 ? 0u : 1u;
        }
        CHECK(out_of_ball == 0);
    }
    // на общем краю соседние плитки дают одни и те же точки - щели между плитками одного шага нет
    lib::Tile next;
    const std::vector<std::uint8_t> f2 = tile_file(40, 50); // сосед вдоль z
    REQUIRE(lib::read_tile(f2.data(), f2.size(), next));
    lib::GroundMesh a, b;
    lib::build_ground_mesh(t, 1, colour, a);
    lib::build_ground_mesh(next, 1, colour, b);
    const std::uint32_t n = quads + 1;
    for (std::uint32_t j = 0; j < n; ++j)
    {
        const lib::MeshVertex& va = a.vertices[j * n + (n - 1)]; // i = quads у первой
        const lib::MeshVertex& vb = b.vertices[j * n];           // i = 0 у второй
        CHECK(a.origin[0] + double(va.pos[0]) == doctest::Approx(b.origin[0] + double(vb.pos[0])));
        CHECK(a.origin[2] + double(va.pos[2]) == doctest::Approx(b.origin[2] + double(vb.pos[2])));
        CHECK(double(va.pos[1]) == doctest::Approx(double(vb.pos[1])));
    }
}

TEST_CASE("library ground: the owner keeps the tiles around the camera in the world's buffers and draws them")
{
    const std::set<std::pair<int, int>> missing = {
        { 30, 40 }
    }; // одной плитки в библиотеке нет
    Files files(missing);
    GroundSink sink;
    lib::Manifest manifest;
    manifest.bounds[2] = manifest.bounds[3] = 80.0;
    lib::CellIndex index;
    index.build(manifest);
    lib::OwnerLimits limits;
    limits.texture_side = 64; // рендер с текстурами
    limits.ground_texture_side = 16;
    lib::WorldOwner owner(index, lib::StreamMaterials(), sink, limits);
    owner.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds);
    lib::OwnerView view = view_at(35.0, 30.0, 35.0);
    view.ground_range = 18.0;
    const double origin[3] = { 30.0, 0.0, 30.0 };

    CHECK(settle(owner, view, files.read) < 100);
    lib::WorldOwner::GroundStats gs = owner.ground_stats();
    CHECK(gs.tiles == 64);
    // в 18 м от точки (35, 35): плитки с углами 10..50 по обеим осям без дальних углов; одной нет в библиотеке
    std::size_t expect = 0;
    const lib::GroundGrid grid = grid_of_test();
    for (const auto& t : files.tiles())
    {
        double box[4];
        grid.tile_box(t.first, t.second, box);
        expect += lib::ground_distance(box, 35.0, 35.0) <= 18.0 ? 1u : 0u;
    }
    REQUIRE(expect > 12);
    CHECK(gs.loaded == expect - 1);
    CHECK(gs.pieces >= 1);
    CHECK(sink.image_side == 16);
    CHECK_FALSE(sink.overrun);

    GroundFrame f = frame_of(owner, view, origin);
    gs = owner.ground_stats();
    CHECK(gs.drawn == expect - 1);
    CHECK(f.commands.size() == expect - 1);
    CHECK(f.stats.triangles == gs.triangles);
    CHECK(gs.triangles == (expect - 1) * (std::uint64_t(quads) * quads * 2 + std::uint64_t(quads) * 4 * 4)); // шаг 1: клетки и юбка
    for (const lib::DrawRun& run : f.runs)
    {
        CHECK(run.pass == lib::PASS_SOLID);
        CHECK(run.texture_array == 3); // кусок карты цвета лежит: земля с текстурой
    }
    for (const lib::DrawRecord& r : f.records)
        CHECK(r.layer >= 0.f);
    CHECK(check_ground(sink, f, origin, 4.0) > 1000);

    // камера ушла: дальние плитки отпущены, место вернулось в буферы, новые легли
    view = view_at(65.0, 30.0, 65.0);
    view.ground_range = 18.0;
    CHECK(settle(owner, view, files.read) < 100);
    f = frame_of(owner, view, origin);
    gs = owner.ground_stats();
    CHECK(gs.drawn >= 9);
    CHECK(gs.loaded <= 25);
    CHECK(check_ground(sink, f, origin, 4.0) > 1000);
    CHECK_FALSE(sink.overrun);
    for (const lib::DrawRecord& r : f.records) // все нарисованные - у новой камеры
    {
        const double x = double(r.offset[0]) + origin[0], z = double(r.offset[2]) + origin[2];
        CHECK(std::fabs(x + 5.0 - 65.0) <= 18.0 + 5.0 + 1e-3);
        CHECK(std::fabs(z + 5.0 - 65.0) <= 18.0 + 5.0 + 1e-3);
    }

    // земля выключена: команд нет, плитки отпущены
    view.ground = false;
    settle(owner, view, files.read);
    f = frame_of(owner, view, origin);
    CHECK(f.commands.empty());
    CHECK(owner.ground_stats().loaded == 0);
    // и включена снова
    view.ground = true;
    CHECK(settle(owner, view, files.read) < 100);
    f = frame_of(owner, view, origin);
    CHECK(owner.ground_stats().drawn >= 9);
    CHECK(check_ground(sink, f, origin, 4.0) > 1000);
}

TEST_CASE("library ground: without textures the ground is drawn in its flat colour, and the frustum cuts tiles")
{
    Files files;
    GroundSink sink;
    lib::Manifest manifest;
    manifest.bounds[2] = manifest.bounds[3] = 80.0;
    lib::CellIndex index;
    index.build(manifest);
    lib::WorldOwner owner(index, lib::StreamMaterials(), sink); // texture_side 0: рендер без текстур
    owner.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds);
    lib::OwnerView view = view_at(40.0, 20.0, 40.0);
    view.ground_range = 200.0;
    const double origin[3] = { 0.0, 0.0, 0.0 };
    CHECK(settle(owner, view, files.read) < 200);
    CHECK(owner.ground_stats().loaded == 64);
    CHECK(owner.ground_stats().pieces == 0);
    CHECK(sink.images.empty());
    GroundFrame f = frame_of(owner, view, origin);
    CHECK(f.commands.size() == 64);
    REQUIRE(f.runs.size() == 1);
    CHECK(f.runs[0].texture_array == -1);
    CHECK(f.runs[0].count == 64);

    // пирамида вида вдоль +z: плитки за спиной камеры в кадр не идут
    const double forward[3] = { 0.0, 0.0, 1.0 }, right[3] = { 1.0, 0.0, 0.0 }, up[3] = { 0.0, 1.0, 0.0 };
    const std::array<double, 20> planes = lib::frustum_planes(forward, right, up, 0.5, 0.5, 500.0);
    GroundFrame g;
    g.stats = owner.frame(view.cam, planes.data(), 5, origin, g.commands, g.records, g.runs);
    CHECK(g.commands.size() < 64);
    CHECK(g.commands.size() >= 8);
    for (const lib::DrawRecord& r : g.records)
        CHECK(double(r.offset[2]) + quads >= 40.0 - 20.0); // плитка не целиком далеко за спиной (с запасом на шар)
    CHECK(check_ground(sink, g, origin, 4.0) > 1000);
}

TEST_CASE("library ground: no room in the buffers - nothing is written outside them and the tile is asked again later")
{
    Files files;
    GroundSink sink;
    lib::Manifest manifest;
    manifest.bounds[2] = manifest.bounds[3] = 80.0;
    lib::CellIndex index;
    index.build(manifest);
    lib::OwnerLimits limits;
    limits.vertices = limits.vertices_most = 700; // плитка шага 1 - 121 + 44 вершин: места на четыре
    limits.indices = limits.indices_most = 1u << 16;
    limits.retry = 3;
    lib::WorldOwner owner(index, lib::StreamMaterials(), sink, limits);
    owner.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds);
    lib::OwnerView view = view_at(40.0, 20.0, 40.0);
    view.ground_range = 30.0;
    const double origin[3] = { 0.0, 0.0, 0.0 };
    int refused = 0;
    for (int round = 0; round < 40; ++round)
        for (const lib::LoadJob& j : owner.ask(view))
            refused += owner.accept(lib::run_job(j, files.read)) ? 0 : 1;
    CHECK(refused > 0);
    CHECK(owner.ground_stats().loaded == 4);
    CHECK_FALSE(sink.overrun);
    GroundFrame f = frame_of(owner, view, origin);
    CHECK(f.commands.size() == 4);
    CHECK(check_ground(sink, f, origin, 4.0) > 100);
}

TEST_CASE("library ground: a world on disk - the runtime finds the tiles by the folder's listing and draws the ground")
{
    const auto path = std::filesystem::temp_directory_path() / "xr_library_ground_test";
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    const std::string dir = lib::fs_utf8(path);
    const auto put = [&](const std::string& rel, const std::vector<std::uint8_t>& data)
    {
        const std::filesystem::path p = lib::fs_path(dir + "/rawdata/extra/pack/" + rel);
        std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary);
        f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    };
    const auto text = [](const std::string& s)
    {
        return std::vector<std::uint8_t>(s.begin(), s.end());
    };
    put("worlds/w/world.ltx", text("[world]\n\tformat = 0\n\tname = w\n\tbounds = 0, 0, 80, 80\n\tlayers = 0\n"));
    put("worlds/w/cells.json", text("{}"));
    put("worlds/w/terrain/layers.json", text("{}"));
    for (int a = 0; a < tiles_side; ++a)
        for (int b = 0; b < tiles_side; ++b)
            put(lib::tile_path("w", a * quads, b * quads), tile_file(a * quads, b * quads));
    put("worlds/w/terrain/X0Y0.wm", text("not a mask - and not a tile")); // чужие файлы папки в список плиток не идут

    lib::Library library;
    REQUIRE(library.open(dir, "extra/pack"));
    const std::vector<std::string> names = library.list("worlds/w/terrain", ".hf");
    CHECK(names.size() == 64);
    CHECK(names.front() == "x0y0.hf");
    CHECK(library.list("worlds/w/terrain", ".json").size() == 1);
    CHECK(library.list("worlds/w/nothing", ".hf").empty());

    GroundSink sink;
    lib::WorldRuntime world;
    std::string error;
    lib::WorldPlace place;
    place.dir = dir;
    place.prefix = "extra/pack";
    place.world = "w";
    lib::RuntimeOptions options;
    options.threads = 2;
    REQUIRE_MESSAGE(world.open(place, sink, error, options), error);
    lib::OwnerView view = view_at(40.0, 20.0, 40.0);
    view.ground_range = 25.0;
    const double origin[3] = { 40.0, 0.0, 40.0 };
    bool settled = false;
    for (int k = 0; k < 2000 && !settled; ++k)
    {
        world.step(view, nullptr, 0, origin);
        settled = world.stats().settled && world.stats().ground.loaded > 0;
        if (!settled)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(settled);
    CHECK(world.stats().ground.tiles == 64);
    CHECK(world.stats().ground.loaded >= 16);
    CHECK(world.stats().ground.drawn == world.stats().ground.loaded);
    CHECK(world.stats().frame.triangles == world.stats().ground.triangles);
    GroundFrame f;
    f.commands = world.commands();
    f.records = world.records();
    f.runs = world.runs();
    CHECK(check_ground(sink, f, origin, 4.0) > 1000);
    CHECK_FALSE(sink.overrun);
    world.close();
    std::filesystem::remove_all(path, ec);
}

TEST_CASE("library ground: a tile's mask goes into its vertices as layer weights (mm13)")
{
    lib::Tile t;
    const std::vector<std::uint8_t> f = tile_file(30, 50);
    REQUIRE(lib::read_tile(f.data(), f.size(), t));
    lib::Mask mask;
    const std::vector<std::uint8_t> mf = mask_file(30, 50, { "Sand", "Clay", "Moss", "Ash" });
    REQUIRE(lib::read_mask(mf.data(), mf.size(), mask));
    lib::GroundColour colour;
    colour.bounds[2] = colour.bounds[3] = 80.0;
    for (const int step : { 1, 2, 4 })
    {
        CAPTURE(step);
        lib::GroundMesh m;
        lib::build_ground_mesh(t, step, colour, m, &mask);
        REQUIRE(m.layers.size() == 4);
        CHECK(m.layers[0] == "Sand");
        CHECK(m.layers[3] == "Ash");
        std::size_t wrong = 0;
        for (const lib::MeshVertex& v : m.vertices)
        {
            const int i = static_cast<int>(std::lround(double(v.pos[2]))), j = static_cast<int>(std::lround(double(v.pos[0]))); // i вдоль z, j вдоль x
            std::uint8_t w[4];
            mask_weights(i, j, w);
            // так веса раскрывает шейдер земли (lw_ground.vs)
            double pk = double(v.uv[0]) + 0.5;
            const double w0 = std::floor(pk / 65536.0);
            pk -= w0 * 65536.0;
            const double w1 = std::floor(pk / 256.0), w2 = std::floor(pk - w1 * 256.0);
            wrong += (w0 == double(w[0]) && w1 == double(w[1]) && w2 == double(w[2]) && double(v.uv[1]) == double(w[3])) ? 0u : 1u;
        }
        CHECK(wrong == 0);
    }
    // маска не того размера или без слоёв - как нет маски
    lib::Mask other;
    const std::vector<std::uint8_t> small = mask_file(30, 50, { "Sand" }, quads);
    REQUIRE(lib::read_mask(small.data(), small.size(), other));
    lib::GroundMesh m;
    lib::build_ground_mesh(t, 1, colour, m, &other);
    CHECK(m.layers.empty());
    CHECK(m.vertices.front().uv[0] == 0.f);
    CHECK(lib::ground_pack_weights(255, 255, 255) == 16777215.f);
    CHECK(lib::ground_pack_weights(1, 2, 3) == 66051.f);

    const std::vector<lib::GroundLayer> layers = layers_of_test();
    REQUIRE(layers.size() == 5);
    CHECK(layers[0].name == "Ash"); // по именам
    CHECK(layers[1].name == "Clay");
    CHECK(layers[2].name == "Lost");
    CHECK(layers[2].tile == doctest::Approx(2.0));
    CHECK(layers[4].name == "Sand");
    CHECK(layers[4].texture == "/Game/_Stalker_2/ground/T_sand_DP");
    CHECK(layers[4].colour == "/Game/_Stalker_2/ground/T_sand_DP@colour"); // mm18
    CHECK(layers[4].normal == "/Game/_Stalker_2/ground/T_sand_DP@normal");
    std::vector<lib::GroundLayer> before; // набор до mm18: картинок у слоя нет
    REQUIRE(lib::read_ground_layers("{\"Sand\":{\"texture\":\"/a/b\",\"tile\":4.0}}", before));
    REQUIRE(before.size() == 1);
    CHECK(before[0].colour.empty());
    CHECK(before[0].normal.empty());
    std::vector<lib::GroundLayer> none;
    CHECK_FALSE(lib::read_ground_layers("[1, 2]", none));
    CHECK(lib::read_ground_layers("{}", none));
    CHECK(none.empty());
}

TEST_CASE("library ground: layer textures are pictures with height in alpha and lie in an array of their own (mm13)")
{
    const std::vector<std::uint8_t> file = colour_file(); // DXT1, непрозрачная
    lib::TextureImage plain, height;
    std::string error;
    REQUIRE(lib::make_texture(file.data(), file.size(), 16, plain, error));
    REQUIRE(lib::make_texture(file.data(), file.size(), 16, height, error, 90, true));
    CHECK(plain.format == lib::TEX_BC1);
    CHECK(height.format == lib::TEX_BC3); // высота в альфе: всегда BC3
    CHECK(height.width == 16);
    CHECK(height.mips.size() == plain.mips.size());

    // mm18: картинки слоёв лежат в BC3 со своими уровнями - они берутся как есть, без раскрытия и сжатия
    std::vector<std::uint8_t> ready(file.begin(), file.begin() + 128);
    ready[84 + 3] = '5'; // DXT5
    ready[12] = ready[16] = 32;
    ready[28] = 4;
    for (std::uint32_t side = 32; side >= 4; side /= 2)
        for (std::uint32_t k = 0; k < side * side; ++k)
            ready.push_back(static_cast<std::uint8_t>(side + k * 7));
    lib::TextureImage kept;
    REQUIRE(lib::make_texture(ready.data(), ready.size(), 16, kept, error, 90, true));
    CHECK(kept.format == lib::TEX_BC3);
    CHECK(kept.width == 16);
    REQUIRE(kept.mips.size() == 3); // 16, 8, 4
    CHECK(kept.mips[0].size() == 256);
    CHECK(std::memcmp(kept.mips[0].data(), ready.data() + 128 + 32 * 32, 256) == 0);
    CHECK(std::memcmp(kept.mips[2].data(), ready.data() + ready.size() - 16, 16) == 0);

    lib::TextureArrays arrays;
    int array = -1, layer = -1;
    bool created = false;
    REQUIRE(arrays.place(1, height, array, layer, created)); // обычная текстура того же вида
    CHECK(created);
    const int common = array;
    REQUIRE(arrays.place(lib::ground_detail_base, height, array, layer, created, lib::ground_detail_group, 3));
    CHECK(created);
    CHECK(array != common); // свой массив, не общий
    CHECK(layer == 0);
    const int own = array;
    CHECK(arrays.arrays()[static_cast<std::size_t>(own)].layers == 3);
    REQUIRE(arrays.place(lib::ground_detail_base + 1, height, array, layer, created, lib::ground_detail_group, 3));
    CHECK_FALSE(created);
    CHECK(array == own);
    CHECK(layer == 1);
    CHECK_FALSE(arrays.place(lib::ground_detail_base + 2, plain, array, layer, created, lib::ground_detail_group, 3)); // другой вид - не в этот массив
    REQUIRE(arrays.place(lib::ground_detail_base + 3, height, array, layer, created, lib::ground_detail_group, 3));
    CHECK(layer == 2);
    CHECK_FALSE(arrays.place(lib::ground_detail_base + 4, height, array, layer, created, lib::ground_detail_group, 3)); // массив группы полон
    REQUIRE(arrays.place(2, height, array, layer, created));                                                            // обычные в массив группы не идут
    CHECK(array == common);
    CHECK(arrays.release(lib::ground_detail_base + 1));
    REQUIRE(arrays.place(lib::ground_detail_base + 4, height, array, layer, created, lib::ground_detail_group, 3));
    CHECK(array == own);
    CHECK(layer == 1);
}

TEST_CASE("library ground: tiles with masks are drawn with their layers once the layers' textures lie on the card (mm13)")
{
    Files files;
    files.mask(30, 30, { "Sand", "Clay", "Moss", "Ash" });
    files.mask(30, 40, { "Moss" });
    files.mask(40, 30, { "Sand", "Lost" });    // у слоя «Lost» нет нормали
    files.mask(40, 40, { "Sand", "Nowhere" }); // а такого слоя нет в мире
    GroundSink sink;
    lib::Manifest manifest;
    manifest.bounds[2] = manifest.bounds[3] = 80.0;
    lib::CellIndex index;
    index.build(manifest);
    lib::OwnerLimits limits;
    limits.texture_side = 64;
    limits.ground_texture_side = 16;
    limits.ground_detail_side = 16;
    lib::WorldOwner owner(index, lib::StreamMaterials(), sink, limits);
    owner.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds, layers_of_test());
    lib::OwnerView view = view_at(40.0, 20.0, 40.0);
    view.ground_range = 12.0;
    const double origin[3] = { 40.0, 0.0, 40.0 };
    CHECK(settle(owner, view, files.read) < 100);
    GroundFrame f = frame_of(owner, view, origin);
    lib::WorldOwner::GroundStats gs = owner.ground_stats();
    CHECK(gs.layers == 5);
    CHECK(gs.masked == 4);
    CHECK(gs.details == 4); // Sand, Clay, Moss, Ash; у Lost лежит только цвет
    CHECK(gs.sharp == 2);   // плитки (30, 30) и (30, 40): все их слои лежат
    CHECK(sink.details.size() == 9); // по две картинки у четырёх слоёв и цвет пятого
    CHECK(sink.detail_format == lib::TEX_BC3);
    CHECK(check_ground(sink, f, origin, 4.0) > 1000);
    const std::vector<lib::WorldOwner::GroundDraw>& draws = owner.ground_draws();
    REQUIRE(draws.size() == f.commands.size()); // в кадре только земля
    const std::vector<lib::GroundLayer> layers = layers_of_test();
    const auto id_of = [&](const char* name)
    {
        for (std::size_t k = 0; k < layers.size(); ++k)
            if (layers[k].name == name)
                return static_cast<int>(k);
        return -1;
    };
    const auto layer_of = [&](const char* name) // слой массива, в который рендер положил текстуру слоя земли
    {
        return float(sink.details.at(lib::ground_detail_base + id_of(name)));
    };
    const auto normal_of = [&](const char* name) // и слой с его нормалью (mm18)
    {
        return float(sink.details.at(lib::ground_detail_base + int(layers.size()) + id_of(name)));
    };
    int seen = 0;
    for (std::size_t k = 0; k < draws.size(); ++k)
    {
        const lib::WorldOwner::GroundDraw& g = draws[k];
        REQUIRE(g.command == k);
        const double x = double(f.records[k].offset[0]) + origin[0], z = double(f.records[k].offset[2]) + origin[2]; // угол плитки
        CHECK(double(g.uv0[0]) == doctest::Approx(z / 80.0 * 8.0));
        CHECK(double(g.uv0[1]) == doctest::Approx(x / 80.0 * 8.0));
        CHECK(double(g.duv[0]) == doctest::Approx(0.1));
        CHECK(double(g.duv[1]) == doctest::Approx(0.1));
        CHECK(double(g.world[0]) == doctest::Approx(x));
        CHECK(double(g.world[1]) == doctest::Approx(z));
        if (x == 30.0 && z == 30.0) // плитка bx 30 (z), by 30 (x): четыре слоя
        {
            ++seen;
            CHECK(g.detail_array == 5);
            CHECK(g.layers[0] == layer_of("Sand"));
            CHECK(g.layers[1] == layer_of("Clay"));
            CHECK(g.layers[2] == layer_of("Moss"));
            CHECK(g.layers[3] == layer_of("Ash"));
            CHECK(g.normals[0] == normal_of("Sand"));
            CHECK(g.normals[1] == normal_of("Clay"));
            CHECK(g.normals[2] == normal_of("Moss"));
            CHECK(g.normals[3] == normal_of("Ash"));
            CHECK(g.normals[0] != g.layers[0]);
            CHECK(double(g.inv_repeat) == doctest::Approx(0.25));
            CHECK(double(g.detail0[0]) == doctest::Approx(0.5)); // 30 м при повторе 4 м
            CHECK(double(g.detail0[1]) == doctest::Approx(0.5));
        }
        else if (x == 40.0 && z == 30.0) // by 40 (x), bx 30 (z): один слой - остальным весам слой первого
        {
            ++seen;
            CHECK(g.detail_array == 5);
            for (int a = 0; a < 4; ++a)
            {
                CHECK(g.layers[a] == layer_of("Moss"));
                CHECK(g.normals[a] == normal_of("Moss"));
            }
        }
        else
            CHECK(g.detail_array == -1); // без маски; со слоем без нормали; со слоем, которого нет
    }
    CHECK(seen == 2);

    // слои выключены: плитки рисуются без них
    view.ground_detail = false;
    settle(owner, view, files.read);
    f = frame_of(owner, view, origin);
    CHECK(owner.ground_stats().sharp == 0);
    for (const lib::WorldOwner::GroundDraw& g : owner.ground_draws())
        CHECK(g.detail_array == -1);

    // рендер без текстур: текстуры слоёв не просят
    GroundSink bare;
    lib::WorldOwner plain(index, lib::StreamMaterials(), bare);
    plain.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds, layers_of_test());
    view.ground_detail = true;
    CHECK(settle(plain, view, files.read) < 100);
    frame_of(plain, view, origin);
    CHECK(plain.ground_stats().masked == 4);
    CHECK(plain.ground_stats().details == 0);
    CHECK(plain.ground_stats().sharp == 0);
    CHECK(bare.details.empty());
}

TEST_CASE("library ground: the ground of another frustum (a shadow cascade) is listed without touching the camera's frame (mm14)")
{
    Files files;
    files.mask(30, 30, { "Sand", "Clay", "Moss", "Ash" });
    GroundSink sink;
    lib::Manifest manifest;
    manifest.bounds[2] = manifest.bounds[3] = 80.0;
    lib::CellIndex index;
    index.build(manifest);
    lib::OwnerLimits limits;
    limits.texture_side = 64;
    limits.ground_texture_side = 16;
    limits.ground_detail_side = 16;
    lib::WorldOwner owner(index, lib::StreamMaterials(), sink, limits);
    owner.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds, layers_of_test());
    lib::OwnerView view = view_at(40.0, 20.0, 40.0);
    view.ground_range = 200.0;
    const double origin[3] = { 0.0, 0.0, 0.0 };
    CHECK(settle(owner, view, files.read) < 200);
    // кадр камеры: пирамида вдоль +z
    const double forward[3] = { 0.0, 0.0, 1.0 }, right[3] = { 1.0, 0.0, 0.0 }, up[3] = { 0.0, 1.0, 0.0 };
    const std::array<double, 20> planes = lib::frustum_planes(forward, right, up, 0.5, 0.5, 500.0);
    GroundFrame f;
    f.stats = owner.frame(view.cam, planes.data(), 5, origin, f.commands, f.records, f.runs);
    const lib::WorldOwner::GroundStats before = owner.ground_stats();
    const std::size_t extra_before = owner.ground_draws().size();
    CHECK(before.drawn < 64);

    // другой отбор: без плоскостей - все плитки
    GroundFrame all;
    std::vector<lib::WorldOwner::GroundDraw> extra;
    all.stats = owner.frame_for(view.cam, nullptr, 0, origin, all.commands, all.records, all.runs, extra);
    CHECK(all.commands.size() == 64);
    CHECK(extra.size() == 64);
    CHECK(all.stats.triangles > f.stats.triangles);
    CHECK(check_ground(sink, all, origin, 4.0) > 1000);
    // и тот же, что у камеры, - те же команды
    GroundFrame same;
    same.stats = owner.frame_for(view.cam, planes.data(), 5, origin, same.commands, same.records, same.runs, extra);
    REQUIRE(same.commands.size() == f.commands.size());
    CHECK(std::memcmp(same.commands.data(), f.commands.data(), f.commands.size() * sizeof(lib::DrawCommand)) == 0);
    CHECK(std::memcmp(same.records.data(), f.records.data(), f.records.size() * sizeof(lib::DrawRecord)) == 0);
    CHECK(extra.size() == f.commands.size());
    // кадр камеры остался как был
    const lib::WorldOwner::GroundStats after = owner.ground_stats();
    CHECK(after.drawn == before.drawn);
    CHECK(after.triangles == before.triangles);
    CHECK(after.sharp == before.sharp);
    CHECK(owner.ground_draws().size() == extra_before);
}

TEST_CASE("library ground: every tile in the buffers is announced for ray tracing as one opaque part, and so is its leaving (mm16)")
{
    Files files;
    GroundSink sink;
    lib::Manifest manifest;
    manifest.bounds[2] = manifest.bounds[3] = 80.0;
    lib::CellIndex index;
    index.build(manifest);
    lib::WorldOwner owner(index, lib::StreamMaterials(), sink);
    owner.set_ground("w", grid_of_test(), files.tiles(), manifest.bounds);
    lib::OwnerView view = view_at(35.0, 30.0, 35.0);
    view.ground_range = 18.0;
    const auto agree = [&]
    {
        CHECK(sink.geometry_errors == 0);
        CHECK(sink.placed.size() == owner.ground_stats().loaded);
        CHECK(sink.placements - sink.leavings == static_cast<int>(sink.placed.size()));
        for (const auto& [id, p] : sink.placed)
        {
            CHECK((id >> 62) == 1u); // имя плитки - не имя уровня модели
            REQUIRE(p.parts.size() == 1);
            CHECK(p.parts[0].first == 0u);
            CHECK(p.parts[0].count == p.ni);
            CHECK(p.parts[0].kind == 0);
        }
    };
    CHECK(settle(owner, view, files.read) < 100);
    REQUIRE(owner.ground_stats().loaded > 12);
    agree();
    const int placed_here = sink.placements;

    // камера ушла: дальние плитки отпущены, новые легли
    view = view_at(65.0, 30.0, 65.0);
    view.ground_range = 18.0;
    CHECK(settle(owner, view, files.read) < 100);
    agree();
    CHECK(sink.leavings > 0);
    CHECK(sink.placements > placed_here);

    // камера далеко в стороне, а дальность земли большая: те же плитки нужны более грубым шагом - прежняя сетка
    // плитки ушла, новая легла под тем же именем
    view = view_at(35.0, 30.0, 35.0);
    view.ground_range = 2000.0;
    CHECK(settle(owner, view, files.read) < 400);
    agree();
    const std::size_t all = sink.placed.size();
    CHECK(all == owner.ground_stats().tiles);
    std::uint32_t fine = 0;
    for (const auto& [id, p] : sink.placed)
        fine += p.ni;
    const int before = sink.placements, left = sink.leavings;
    view = view_at(435.0, 30.0, 35.0);
    view.ground_range = 2000.0;
    CHECK(settle(owner, view, files.read) < 400);
    agree();
    CHECK(sink.placed.size() == all);
    CHECK(sink.placements - before == static_cast<int>(all)); // каждая плитка заменена
    CHECK(sink.leavings - left == static_cast<int>(all));
    std::uint32_t coarse = 0;
    for (const auto& [id, p] : sink.placed)
        coarse += p.ni;
    CHECK(coarse < fine);

    // земля выключена: все плитки ушли
    view.ground = false;
    settle(owner, view, files.read);
    CHECK(owner.ground_stats().loaded == 0);
    CHECK(sink.placed.empty());
    CHECK(sink.geometry_errors == 0);
    CHECK(sink.placements == sink.leavings);
}
