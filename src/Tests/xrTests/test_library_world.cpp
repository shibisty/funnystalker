// mm1 (doc/library_plan.md LW1): чтение библиотеки мувимейкера - архивы rawdata<N>.zstd с папкой rawdata поверх них
// (xrCore/common/LibraryArchive.hpp) и файлы мира версии 0: ячейка, ячейка травы, модель с уровнями детализации,
// плитка земли и её слои, манифест (LibraryWorld.hpp).
//
// Данные - library_test_data.h: их пишет сам мувимейкер своими писателями форматов (scripts/engine_fixtures.py),
// так что читатель движка сверяется с тем, что редактор пишет на самом деле. Заголовки библиотеки не зависят от
// xrCore, поэтому тест подключает doctest напрямую, а не tests.h (как test_game_graph_extend.cpp).
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryArchive.hpp"
#include "Core/xrCore/common/LibraryWorld.hpp"

#include "library_test_data.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace lib = xray::library;
namespace td = library_test_data;

namespace
{
std::string temp_dir(const char* name)
{
    const auto dir = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / "rawdata" / "extra" / "s2" / "worlds" / "zone", ec);
    return lib::fs_utf8(dir); // пути библиотеки - UTF-8 (папка пользователя может быть с кириллицей)
}

void put(const std::string& path, const unsigned char* data, std::size_t n)
{
    std::ofstream f(lib::fs_path(path), std::ios::binary);
    f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(n));
}

std::string text_of(const std::vector<std::uint8_t>& v)
{
    return std::string(v.begin(), v.end());
}

// Копия файла с заменой куска заголовка на кусок той же длины (длины чанков не меняются).
std::vector<std::uint8_t> changed(const unsigned char* data, std::size_t n, const std::string& from, const std::string& to)
{
    std::string text(reinterpret_cast<const char*>(data), n);
    const std::size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    REQUIRE(from.size() == to.size());
    text.replace(at, from.size(), to);
    return std::vector<std::uint8_t>(text.begin(), text.end());
}
} // namespace

TEST_CASE("library: JSON of the heads (mm1)")
{
    lib::Json j;
    // текст - вне макроса проверки: препроцессор MSVC не умеет превращать в строку сырой литерал с кавычками
    const char* text = R"( {"a": [1, -2.5e1, true, null], "s": "x\n\u0417\"y", "o": {"k": false}} )";
    REQUIRE(lib::parse_json(text, j));
    CHECK(j["a"].size() == 4);
    CHECK(j["a"][std::size_t(1)].num() == doctest::Approx(-25.0));
    CHECK(j["a"][std::size_t(2)].flag());
    CHECK(j["a"][std::size_t(3)].is_null());
    CHECK(j["s"].str() == "x\n\xD0\x97\"y");
    CHECK_FALSE(j["o"]["k"].flag(true));
    CHECK(j["no"]["such"]["key"].num(7.0) == doctest::Approx(7.0)); // цепочка по отсутствующему не падает
    CHECK_FALSE(lib::parse_json("{\"a\": [1, 2}", j));
    CHECK_FALSE(lib::parse_json("{} x", j));
}

TEST_CASE("library: crc32 is zlib's (mm1)")
{
    CHECK(lib::crc32_ieee("123456789", 9) == 0xCBF43926u);
    CHECK(lib::crc32_ieee("", 0) == 0u);
}

TEST_CASE("library world: a lamp's colour is its own times its temperature's; white lamps glow like a filament (mm24)")
{
    double k[3];
    lib::kelvin_colour(6500.0, k); // дневной - почти белый
    for (int a = 0; a < 3; ++a)
        CHECK(k[a] == doctest::Approx(1.0).epsilon(0.05));
    lib::kelvin_colour(2700.0, k);
    CHECK(k[0] == doctest::Approx(1.933).epsilon(0.002)); // те же числа у мувимейкера (tests/test_unreal5_lamps.py)
    CHECK(k[1] == doctest::Approx(0.804).epsilon(0.002));
    CHECK(k[2] == doctest::Approx(0.190).epsilon(0.005));
    CHECK(0.2126 * k[0] + 0.7152 * k[1] + 0.0722 * k[2] == doctest::Approx(1.0).epsilon(0.001)); // яркость та же
    const auto colour = [](float r, float g, float b, float kelvin, const char* of, double warm)
    {
        lib::CellLight l;
        l.color[0] = r;
        l.color[1] = g;
        l.color[2] = b;
        l.temperature = kelvin;
        l.of = of;
        std::vector<double> out(3);
        lib::lamp_colour(l, warm, out.data());
        return out;
    };
    const std::vector<double> bulb(k, k + 3);
    CHECK(colour(1.f, 0.97f, 0.93f, 5000.f, "BP_L_ind_lamp_02", 2700.0) == bulb); // белая - ламповая
    CHECK(colour(1.f, 1.f, 1.f, 0.f, "BP_L_ele_wall_LAMP", 2700.0) == bulb);
    CHECK(colour(1.f, 0.97f, 0.93f, 5000.f, "BP_L_ind_lamp_02", 0.0) != bulb);   // как в игре
    CHECK(colour(1.f, 1.f, 1.f, 5000.f, "", 2700.0) != bulb);                    // не светильник
    CHECK(colour(1.f, 1.f, 1.f, 8000.f, "BP_L_ele_lamp", 2700.0) != bulb);       // холодная нарочно
    CHECK(colour(1.f, 0.6f, 0.58f, 5000.f, "BP_L_ele_lamp", 2700.0) != bulb);    // цветная
    const std::vector<double> warm = colour(1.f, 1.f, 1.f, 3500.f, "BP_L_gen_kerosene_lamp", 2700.0);
    CHECK(warm != bulb); // тёплая уже
    CHECK(warm[0] > warm[1]);
    CHECK(warm[1] > warm[2]);
    const std::vector<double> plain = colour(1.f, 0.5f, 0.f, 0.f, "", 2700.0); // температуры нет - свой цвет, линейный
    CHECK(plain[0] == doctest::Approx(1.0));
    CHECK(plain[1] == doctest::Approx(std::pow(0.5, 2.2)));
    CHECK(plain[2] == 0.0);
}

TEST_CASE("library: a cell - placements, models with overrides, a lamp (mm1)")
{
    lib::Cell c;
    REQUIRE(lib::read_cell(td::cell, sizeof(td::cell), c));
    CHECK(c.layer == "props");
    CHECK(c.tag == "dl7f");
    CHECK(c.source == "pkg/props_l0_x100y90_dl7f");
    CHECK((c.level == 0 && c.ix == 100 && c.iy == 90));
    for (int k = 0; k < 3; ++k)
        CHECK(c.corner[k] == td::cell_corner[k]); // угол - double, без потерь
    REQUIRE(c.models.size() == 2);
    CHECK(c.models[0].key == "00112233aabbccdd");
    CHECK(c.models[0].ovr.empty());
    REQUIRE(c.models[1].ovr.size() == 2); // та же геометрия под другим материалом: слот 0 свой, слот 1 заменён
    CHECK(c.models[1].ovr[0].empty());
    CHECK(c.models[1].ovr[1] == "/m/red");
    REQUIRE(c.placements.size() == 5);
    CHECK_FALSE(c.compact);
    for (std::size_t i = 0; i < 5; ++i)
        CHECK(c.placements[i].id == td::cell_ids[i]);
    CHECK(c.placements[1].model == 1u);
    CHECK((c.placements[1].flags & 0xFF) == lib::PLACE_TREE);
    CHECK((c.placements[4].flags & lib::placement_spline) != 0u);
    CHECK(c.placements[1].m[0][0] == doctest::Approx(2.0f));
    CHECK(c.placements[1].m[3][2] == doctest::Approx(6.004f));
    // миллиметр в десяти километрах от нуля: место в мире = угол (double) + место от угла (float)
    CHECK(c.corner[2] + double(c.placements[1].m[3][2]) == doctest::Approx(td::cell_corner[2] + 6.004).epsilon(1e-9));
    REQUIRE(c.lights.size() == 1);
    CHECK(c.lights[0].kind == "spot");
    CHECK(c.lights[0].range == doctest::Approx(15.0f));
    CHECK(c.lights[0].color[1] == doctest::Approx(0.5f));
    CHECK(c.lights[0].cone[1] == doctest::Approx(30.0f));
    CHECK(c.lights[0].shadows);
    CHECK(c.lights[0].pos[0] == doctest::Approx(td::cell_corner[0] + 1.0));
    CHECK(c.lights[0].temperature == 5000.f); // mm24
    CHECK(c.lights[0].of == "BP_L_ind_lamp_02");
    CHECK_FALSE(c.lights[0].indirect);
    // обрезанный файл и чужой файл - отказ, а не мусор
    CHECK_FALSE(lib::read_cell(td::cell, sizeof(td::cell) - 10, c));
    CHECK_FALSE(lib::read_cell(td::mesh, sizeof(td::mesh), c));
    CHECK(lib::cell_path("zone", "props", 0, -9, 35, "dl7f") == "worlds/zone/cells/props/L0/X-9Y35_dl7f.cell");
    CHECK(lib::cell_path("zone", "grass", 0, 3, 4) == "worlds/zone/cells/grass/L0/X3Y4.cell");
}

TEST_CASE("library: a cell of grass - 8 bytes a placement opened into the same records (mm1)")
{
    lib::Cell c;
    REQUIRE(lib::read_cell(td::cell_grass, sizeof(td::cell_grass), c));
    CHECK(c.compact);
    CHECK(c.layer == "grass");
    REQUIRE(c.placements.size() == 40);
    REQUIRE(c.models.size() == 2);
    for (std::size_t i = 0; i < 40; ++i)
    {
        CHECK(c.placements[i].model == (i < 20 ? 0u : 1u)); // по моделям подряд
        CHECK((c.placements[i].flags & 0xFF) == lib::PLACE_GRASS);
        CHECK(c.placements[i].id == i + 1);
    }

    const struct
    {
        std::size_t i;
        const float* m;
    } rows[] = {
        {  0,  td::grass_0 },
        {  7,  td::grass_7 },
        { 39, td::grass_39 }
    };

    for (const auto& r : rows) // то же, во что эти байты раскрывает редактор
        for (int a = 0; a < 4; ++a)
            for (int k = 0; k < 3; ++k)
                CHECK(c.placements[r.i].m[a][k] == doctest::Approx(r.m[a * 3 + k]).epsilon(1e-5));
    CHECK_FALSE(lib::read_cell(td::cell_grass, sizeof(td::cell_grass) - 8, c));
}

TEST_CASE("library: a model - parts, levels of detail read one at a time (mm1)")
{
    lib::MeshHead h;
    REQUIRE(lib::read_mesh_head(td::mesh, sizeof(td::mesh), h));
    CHECK(h.key == "00112233aabbccdd");
    CHECK(h.name == "SM_wall");
    CHECK(lib::mesh_path(h.key) == "assets/mesh/00/00112233aabbccdd.mesh");
    REQUIRE(h.parts.size() == 2);
    CHECK((h.parts[0].slot == 1 && h.parts[1].slot == 0)); // слот - не порядок частей
    CHECK(h.parts[0].texture == "/t/wall#1f");
    CHECK((h.parts[1].kind == 1 && h.parts[1].two_sided && h.parts[1].texture.empty()));
    REQUIRE(h.lods.size() == 3);
    CHECK((h.lods[0].triangles == 128 && h.lods[1].triangles == 32 && h.lods[2].triangles == 8));
    CHECK(h.lods[1].error == doctest::Approx(0.04f));
    CHECK(h.box[1][0] == doctest::Approx(4.0f));
    lib::MeshLod l;
    REQUIRE(lib::read_mesh_lod(td::mesh, sizeof(td::mesh), h, 0, l));
    CHECK((l.vertices.size() == 81 && l.indices.size() == 128 * 3));
    CHECK(l.vertices[80].pos[0] == doctest::Approx(4.0f));
    CHECK(l.vertices[80].uv[1] == doctest::Approx(1.0f));
    CHECK(l.vertices[5].nor[1] == 127);
    REQUIRE(h.lods[0].ranges.size() == 2);
    CHECK((h.lods[0].ranges[1].part == 1 && h.lods[0].ranges[1].first == 64 && h.lods[0].ranges[1].count == 64));
    REQUIRE(lib::read_mesh_lod(td::mesh, sizeof(td::mesh), h, 9, l)); // дальше последнего - самый грубый
    CHECK(l.indices.size() == 8 * 3);
    // уровень по расстоянию при пикселе в 1 мрад: ошибка 1 см видна до 10 м, 4 см - до 40 м
    CHECK(lib::pick_lod(h, 5.0f, 0.001f) == 0);
    CHECK(lib::pick_lod(h, 39.0f, 0.001f) == 0);
    CHECK(lib::pick_lod(h, 41.0f, 0.001f) == 1);
    CHECK(lib::pick_lod(h, 161.0f, 0.001f) == 2);
    CHECK(lib::pick_lod(h, 5000.0f, 0.001f) == 2);
    CHECK_FALSE(lib::read_mesh_head(td::cell, sizeof(td::cell), h));
}

TEST_CASE("library: the ground - a tile of heights and its layers (mm1)")
{
    lib::Tile t;
    REQUIRE(lib::read_tile(td::tile, sizeof(td::tile), t));
    CHECK((t.bx == 3048 && t.by == 6096 && t.quads == 8));
    CHECK(t.heights.size() == 81);
    CHECK(t.height(0, 0) == doctest::Approx(0.0));
    CHECK(t.height(3, 0) == doctest::Approx(3.0)); // +1 м на столбец
    CHECK(t.height(0, 2) == doctest::Approx(4.0)); // +2 м на строку
    CHECK((t.ax[2] == 1.0 && t.ay[0] == 1.0 && t.up[1] == 1.0 && t.origin[1] == 5.0));
    lib::Mask m;
    REQUIRE(lib::read_mask(td::mask, sizeof(td::mask), m));
    CHECK(m.size == 9);
    REQUIRE(m.layers.size() == 2);
    CHECK((m.layers[0] == "Burned" && m.layers[1] == "Pine"));
    CHECK((m.weights[0] == 255 && m.weights[1] == 0));
    CHECK((m.weights[4 * 4 + 0] == 175 && m.weights[4 * 4 + 1] == 80)); // столбец 4: 255 - 80 и 80
    CHECK(lib::tile_path("zone", 3048, 6096) == "worlds/zone/terrain/X3048Y6096.hf");
    CHECK(lib::tile_path("zone", 3048, 6096, true) == "worlds/zone/terrain/X3048Y6096.wm");
    CHECK_FALSE(lib::read_tile(td::mask, sizeof(td::mask), t));
}

TEST_CASE("library: a head that disagrees with its arrays is refused (mm1)")
{
    lib::Cell c;
    // расстановок в чанке пять: заголовок с другим числом - испорченный файл
    auto d = changed(td::cell, sizeof(td::cell), "\"instances\":5", "\"instances\":6");
    CHECK_FALSE(lib::read_cell(d.data(), d.size(), c));
    d = changed(td::cell, sizeof(td::cell), "\"instances\":5", "\"instances\":4");
    CHECK_FALSE(lib::read_cell(d.data(), d.size(), c));
    // у травы записей сорок, по двадцать на модель
    d = changed(td::cell_grass, sizeof(td::cell_grass), "\"counts\":[20,20]", "\"counts\":[20,21]");
    CHECK_FALSE(lib::read_cell(d.data(), d.size(), c));
    // диапазон части выходит за треугольники уровня (их 128) или называет часть, которой нет
    lib::MeshHead h;
    d = changed(td::mesh, sizeof(td::mesh), "[[0,0,64],[1,64,64]]", "[[0,0,64],[1,64,65]]");
    CHECK_FALSE(lib::read_mesh_head(d.data(), d.size(), h));
    d = changed(td::mesh, sizeof(td::mesh), "[[0,0,64],[1,64,64]]", "[[0,0,64],[7,64,64]]");
    CHECK_FALSE(lib::read_mesh_head(d.data(), d.size(), h));
    // точек в заголовке больше, чем в чанке: уровень не читается, заголовок - да
    d = changed(td::mesh, sizeof(td::mesh), "\"points\":81", "\"points\":82");
    REQUIRE(lib::read_mesh_head(d.data(), d.size(), h));
    lib::MeshLod l;
    CHECK_FALSE(lib::read_mesh_lod(d.data(), d.size(), h, 0, l));
    CHECK(lib::read_mesh_lod(d.data(), d.size(), h, 1, l)); // остальные уровни целы
    // версия файла новее читателя
    d = changed(td::tile, sizeof(td::tile), "\"version\":0", "\"version\":7");
    lib::Tile t;
    CHECK_FALSE(lib::read_tile(d.data(), d.size(), t));
}

TEST_CASE("library: the manifest - layers as grids, every cell's number (mm1)")
{
    lib::Manifest w;
    const std::string_view ltx(reinterpret_cast<const char*>(td::world_ltx), sizeof(td::world_ltx));
    const std::string_view cells(reinterpret_cast<const char*>(td::cells_json), sizeof(td::cells_json));
    REQUIRE(lib::read_manifest(ltx, cells, w));
    CHECK(w.name == "zone");
    CHECK(w.title == "\xD0\x97\xD0\xBE\xD0\xBD\xD0\xB0");
    CHECK((w.bounds[0] == 0.0 && w.bounds[2] == 8128.0 && w.bounds[3] == 8128.0));
    REQUIRE(w.layers.size() == 3);
    const lib::Layer* props = w.layer("props");
    REQUIRE(props);
    CHECK((props->kind == "content" && props->axes == "zx" && props->cell == 63.5 && props->radius == 120.0));
    REQUIRE(props->cells.size() == 4);
    CHECK((props->cells[1].ix == 100 && props->cells[1].iy == 90 && props->cells[1].tag == "dl7f"));
    CHECK((props->cells[2].ix == -3 && props->cells[2].iy == 4));
    CHECK((props->cells[3].level == 3 && props->cells[3].iy == -1));
    double x, z;
    props->corner(0, 100, 90, x, z); // сетка Unreal: первый номер - вдоль z
    CHECK(x == td::cell_corner[0]);
    CHECK(z == td::cell_corner[2]);
    CHECK(props->side(3) == 508.0);
    CHECK(w.layer("grass")->kind == "grass");
    CHECK(w.layer("hlod_props")->replaces == "props");
    CHECK(w.layer("none") == nullptr);
    CHECK_FALSE(lib::read_manifest("[world]\nformat = 99\nname = x\n", "", w)); // записан более новой версией
}

TEST_CASE("library: an archive - the three ways a file is kept (mm1)")
{
    const std::string dir = temp_dir("xr_library_archive_test");
    put(dir + "/rawdata3.zstd", td::archive3, sizeof(td::archive3));
    lib::Archive a;
    REQUIRE_MESSAGE(a.open(dir + "/rawdata3.zstd"), a.error());
    CHECK(a.group() == "extra/s2/worlds/zone");
    CHECK(a.entries().size() == 5);
    std::vector<std::uint8_t> data;
    const lib::ArchiveEntry* big = a.find("extra/s2/big.bin");
    REQUIRE(big);
    CHECK(int(big->method) == td::method_big); // свой zstd-кадр
    REQUIRE(a.read(*big, data, true));
    CHECK(data.size() == 300000);
    CHECK(lib::crc32_ieee(data.data(), data.size()) == td::big_crc);
    CHECK(data[12345] == std::uint8_t((12345u * 7u) % 251u));
    const lib::ArchiveEntry* noise = a.find("EXTRA\\S2\\sounds\\noise.OGG"); // без учёта регистра, любые косые
    REQUIRE(noise);
    CHECK(int(noise->method) == td::method_noise); // не сжимается - лежит как есть
    CHECK(noise->path == "extra/s2/Sounds/Noise.ogg");
    REQUIRE(a.read(*noise, data, true));
    CHECK(lib::crc32_ieee(data.data(), data.size()) == td::noise_crc);
    const lib::ArchiveEntry* cell = a.find("extra/s2/" + lib::cell_path("zone", "props", 0, 100, 90, "dl7f"));
    REQUIRE(cell);
    CHECK(int(cell->method) == td::method_small); // мелкие - в общем кадре
    REQUIRE(a.read(*cell, data, true));
    REQUIRE(data.size() == sizeof(td::cell));
    CHECK(std::memcmp(data.data(), td::cell, data.size()) == 0);
    lib::Cell c;
    CHECK(lib::read_cell(data.data(), data.size(), c));
    CHECK(a.find("extra/s2/nothing") == nullptr);
    // не архив и недописанный архив - отказ с причиной
    put(dir + "/broken.zstd", td::archive3, sizeof(td::archive3) - 20);
    lib::Archive b;
    CHECK_FALSE(b.open(dir + "/broken.zstd"));
    CHECK_FALSE(b.error().empty());
    CHECK_FALSE(b.open(dir + "/absent.zstd"));
    std::error_code ec;
    std::filesystem::remove_all(lib::fs_path(dir), ec);
}

TEST_CASE("library: a shared frame of small files is unpacked once - kept, and waited for by other threads (mm7)")
{
    const std::string dir = temp_dir("xr_library_frame_test");
    put(dir + "/rawdata3.zstd", td::archive3, sizeof(td::archive3));
    std::uint64_t frame = 0;
    {
        lib::Archive a;
        REQUIRE_MESSAGE(a.open(dir + "/rawdata3.zstd"), a.error());
        std::vector<const lib::ArchiveEntry*> small;
        std::uint64_t sizes = 0;
        for (const lib::ArchiveEntry& e : a.entries())
            if (e.method == lib::ARCHIVE_BLOCK)
            {
                small.push_back(&e);
                sizes += e.size;
            }
        REQUIRE(small.size() >= 2);
        CHECK(a.unpacked_bytes() == 0);
        std::vector<std::uint8_t> data;
        REQUIRE(a.read(*small[0], data, true));
        frame = a.unpacked_bytes();
        CHECK(frame >= sizes); // ради одного мелкого файла распакован весь кадр
        // соседи по кадру и тот же файл снова - без новой распаковки
        for (int round = 0; round < 3; ++round)
            for (const lib::ArchiveEntry* e : small)
                REQUIRE(a.read(*e, data, true));
        CHECK(a.unpacked_bytes() == frame);
        a.set_block_cache(0); // последний кадр держится всегда
        REQUIRE(a.read(*small[1], data, true));
        CHECK(a.unpacked_bytes() == frame);
        // файл в своём кадре стоит своего размера
        const lib::ArchiveEntry* big = a.find("extra/s2/big.bin");
        REQUIRE(big);
        REQUIRE(a.read(*big, data, true));
        CHECK(a.unpacked_bytes() == frame + 300000);
    }
    {
        // восемь потоков разом за файлами одного кадра: распаковывает один, остальные ждут
        lib::Archive b;
        REQUIRE(b.open(dir + "/rawdata3.zstd"));
        std::atomic<int> wrong{ 0 };
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t)
            threads.emplace_back(
                [&]
                {
                    std::vector<std::uint8_t> data;
                    for (int round = 0; round < 20; ++round)
                        for (const lib::ArchiveEntry& e : b.entries())
                            if (e.method == lib::ARCHIVE_BLOCK && !b.read(e, data, true))
                                ++wrong;
                });
        for (std::thread& t : threads)
            t.join();
        CHECK(wrong.load() == 0);
        CHECK(b.unpacked_bytes() == frame);
        lib::Library library;
        REQUIRE(library.open(dir));
        CHECK(library.unpacked_bytes() == 0);
        std::vector<std::uint8_t> data;
        REQUIRE(library.read("extra/s2/big.bin", data));
        CHECK(library.unpacked_bytes() == 300000);
    }
    std::error_code ec;
    std::filesystem::remove_all(lib::fs_path(dir), ec);
}

TEST_CASE("library: the folder first, then the archives, the greater number first (mm1)")
{
    const std::string dir = temp_dir("xr_library_order_test");
    put(dir + "/rawdata3.zstd", td::archive3, sizeof(td::archive3));
    put(dir + "/rawdata12.zstd", td::archive12, sizeof(td::archive12));
    put(dir + "/rawdata3.zstd.tmp", td::archive12, sizeof(td::archive12)); // недописанный: не архив
    put(dir + "/notes.zstd", td::archive12, sizeof(td::archive12));
    lib::Library library;
    REQUIRE(library.open(dir, "extra/s2"));
    REQUIRE(library.archives().size() == 2);
    CHECK(library.archives()[0]->file().find("rawdata12.zstd") != std::string::npos); // 12 раньше 3: номер - число
    std::vector<std::uint8_t> data;
    REQUIRE(library.read("worlds/zone/world.ltx", data));
    CHECK(text_of(data) == "[world]\nname = newer\n"); // из архива с большим номером
    REQUIRE(library.read(lib::mesh_path("00112233aabbccdd"), data));
    CHECK(data.size() == sizeof(td::mesh)); // есть только в третьем
    CHECK(library.has("big.bin"));
    CHECK_FALSE(library.has("worlds/zone/absent.cell"));
    CHECK_FALSE(library.read("worlds/zone/absent.cell", data));
    // файл россыпью лежит поверх архивов
    const char loose[] = "[world]\nname = loose\n";
    put(dir + "/rawdata/extra/s2/worlds/zone/world.ltx", reinterpret_cast<const unsigned char*>(loose), sizeof(loose) - 1);
    REQUIRE(library.read("worlds/zone/world.ltx", data));
    CHECK(text_of(data) == loose);
    lib::Library none;
    CHECK_FALSE(none.open(dir + "/no_such_folder"));
    std::error_code ec;
    std::filesystem::remove_all(lib::fs_path(dir), ec);
}
