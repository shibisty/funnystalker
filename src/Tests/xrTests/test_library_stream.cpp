// mm3 (doc/library_plan.md LW2): поток мира библиотеки (xrCore/common/LibraryStream.hpp) - какие ячейки нужны
// камере, группы расстановок, уровень модели по экранной ошибке, запросы на чтение и команды кадра.
//
// Главная проверка - сверка с редактором: library_stream_test_data.h несёт архив с маленьким миром и записью того,
// что поток мувимейкера отвечал владельцу из шести положений камеры (scripts/engine_fixtures.py). Тот же владелец
// (library_stream_replay.h) проигрывает запись с потоком движка: читать и отпускать ячейки, запросы, каждая команда
// кадра, её запись и прогоны должны совпасть. Заголовки от xrCore не зависят - doctest напрямую, не tests.h.
#include "doctest/doctest.h"

#include "Core/xrCore/common/ExrFile.hpp"
#include "Core/xrCore/common/LibraryArchive.hpp"
#include "Core/xrCore/common/LibraryStream.hpp"

#include "library_stream_replay.h"
#include "library_stream_test_data.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace lib = xray::library;
namespace sd = library_stream_test_data;

namespace
{
// Архив теста во временной папке, открытый как часть библиотеки.
struct World
{
    std::string dir;
    lib::Library library;

    explicit World(const char* name)
    {
        const auto path = std::filesystem::temp_directory_path() / name;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
        dir = lib::fs_utf8(path);
        std::ofstream f(lib::fs_path(dir + "/rawdata7.zstd"), std::ios::binary);
        f.write(reinterpret_cast<const char*>(sd::archive), static_cast<std::streamsize>(sizeof(sd::archive)));
        f.close();
        library.open(dir, "extra/s2");
    }

    ~World()
    {
        library = lib::Library(); // закрыть файл архива до удаления папки
        std::error_code ec;
        std::filesystem::remove_all(lib::fs_path(dir), ec);
    }

    std::vector<std::uint8_t> file(const std::string& rel) const
    {
        std::vector<std::uint8_t> data;
        library.read(rel, data);
        return data;
    }

    lib::Manifest manifest() const
    {
        const std::vector<std::uint8_t> ltx = file("worlds/zone/world.ltx"), cells = file("worlds/zone/cells.json");
        lib::Manifest m;
        lib::read_manifest(std::string_view(reinterpret_cast<const char*>(ltx.data()), ltx.size()),
            std::string_view(reinterpret_cast<const char*>(cells.data()), cells.size()), m);
        return m;
    }
};
} // namespace

TEST_CASE("library stream: where a part is cut out - a baked picture at the game's own clip value (mm22)")
{
    CHECK(lib::cut_of(0, "mat:/m/a@1") == 0.f);
    CHECK(lib::cut_of(2, "/t/a") == 0.f);
    CHECK(lib::cut_of(1, "/t/a") == 0.35f);
    CHECK(lib::cut_of(1, "") == 0.35f);
    CHECK(lib::cut_of(1, "mat:/m/a@1") > 97.f / 255.f); // пустота дальней кроны
    CHECK(lib::cut_of(1, "mat:/m/a@1") <= 128.f / 255.f);
}

TEST_CASE("library stream: a material with no texture is drawn by its name (mm3)")
{
    CHECK(lib::tint_of("/game/m/MI_Water_Lake") == lib::TINT_WATER);
    CHECK(lib::tint_of("/m/cable_long") == lib::TINT_WIRE);
    CHECK(lib::tint_of("/m/Glass_Pane") == lib::TINT_GLASS);
    CHECK(lib::tint_of("/m/ground_mud") == lib::TINT_GROUND);
    CHECK(lib::tint_of("/fx/VFX_smoke") == lib::TINT_HIDDEN); // не поверхность: не рисуется
    CHECK(lib::tint_of("/water/m/plain") == lib::TINT_NONE);  // судит по имени, а не по папке
    CHECK(lib::tint_of("") == lib::TINT_NONE);
}

TEST_CASE("library stream: grass is put in no order by a number of its own (mm3)")
{
    // те же числа даёт редактор (world_stream.scatter): по ним трава ячейки редеет одинаково у обоих
    CHECK(lib::scatter(0, 0) == 0ull);
    CHECK(lib::scatter(1, 0) == 0xE220A8397B1DCDAFull);
    CHECK(lib::scatter(0, 7919) == lib::scatter(7919, 0));
    CHECK(lib::scatter(12345, 0xFFFFFFFFull) == 0x0684806278E548D6ull);
}

TEST_CASE("library stream: which cells a camera needs (mm3)")
{
    World w("xr_library_stream_cells");
    const lib::Manifest manifest = w.manifest();
    REQUIRE(manifest.layers.size() == 5);
    lib::CellIndex index;
    index.build(manifest);
    REQUIRE(index.layers.size() == 4); // дальний слой (far) потоку не нужен
    CHECK(index.size() == 14);
    CHECK(index.rel(0) == "worlds/zone/cells/props/L0/X0Y0.cell");
    CHECK(index.share[0] == doctest::Approx(0.5)); // радиус слоя 100 против наибольшего 200
    CHECK(index.share[1] == doctest::Approx(1.0));
    // расстояние до коробки ячейки: внутри - ноль
    CHECK(index.distance(0, 20.0, 20.0) == 0.0);
    CHECK(index.distance(0, 67.0, 68.0) == doctest::Approx(5.0));
    // крупная ячейка берётся дальше: вдвое на уровень, но не больше чем в восемь раз
    std::size_t big = 0;
    for (std::size_t i = 0; i < index.size(); ++i)
        if (index.cells[i].level == 2)
            big = i;
    CHECK(index.cells[big].box[2] - index.cells[big].box[0] == 256.0);
    CHECK(index.reach(big, 100.0) == doctest::Approx(400.0));
    CHECK(index.reach(0, 100.0) == doctest::Approx(50.0));
    // ближайшая первой; выключенный слой не берётся вовсе
    std::vector<double> distances;
    const std::vector<int> all = index.nearby(20.0, 20.0, 150.0, 1.0, &distances);
    REQUIRE(all.size() == 10);
    for (std::size_t i = 1; i < distances.size(); ++i)
        CHECK(distances[i - 1] <= distances[i]);
    index.hidden[2] = 1; // трава
    CHECK(index.nearby(20.0, 20.0, 150.0).size() == 9);
    index.hidden[3] = 1; // дальняя трава (mm17)
    CHECK(index.nearby(20.0, 20.0, 150.0).size() == 7);
}

TEST_CASE("library stream: a cell in groups - model by square of 32 m (mm3)")
{
    World w("xr_library_stream_groups");
    const std::vector<std::uint8_t> data = w.file("worlds/zone/cells/props/L0/X0Y0.cell");
    lib::LoadedCell cell;
    REQUIRE(lib::load_cell(data.data(), data.size(), cell));
    CHECK(cell.n == 40);
    CHECK_FALSE(cell.grass);
    CHECK(cell.mats.size() == 40 * 12);
    REQUIRE(cell.groups() > 7); // семь записей моделей на четырёх квадратах
    std::int32_t total = 0;
    for (std::size_t g = 0; g < cell.groups(); ++g)
    {
        CHECK(cell.g_start[g] == total); // группы лежат подряд
        total += cell.g_count[g];
        if (g)
            CHECK(cell.g_entry[g] >= cell.g_entry[g - 1]); // сначала по модели
        CHECK(cell.g_spread[g] < 46.0f);                   // не шире диагонали квадрата
        CHECK(cell.g_scale[g] >= 0.5f);
        CHECK(cell.g_scale[g] <= 2.0001f);
    }
    CHECK(total == 40);
    // трава: по 8 байт, внутри группы - без порядка
    const std::vector<std::uint8_t> grass = w.file("worlds/zone/cells/grass/L0/X0Y0.cell");
    lib::LoadedCell gc;
    REQUIRE(lib::load_cell(grass.data(), grass.size(), gc));
    CHECK(gc.grass);
    CHECK(gc.n == 600);
    CHECK(gc.groups() == 16); // одна модель, квадраты 4 x 4
    // пустая ячейка и не ячейка
    const std::vector<std::uint8_t> empty = w.file("worlds/zone/cells/props/L0/X1Y1.cell");
    REQUIRE(lib::load_cell(empty.data(), empty.size(), cell));
    CHECK(cell.groups() == 0);
    CHECK_FALSE(lib::load_cell(data.data(), data.size() / 2, cell));
}

TEST_CASE("library stream: grass is shown where the game shows it (mm17)")
{
    World w("xr_library_stream_shown");
    // ячейка низкой травы: одна модель с двумя расстояниями, вторая - без них; квадраты групп по 16 м
    std::vector<std::uint8_t> data = w.file("worlds/zone/cells/grass/L0/X1Y0.cell");
    lib::LoadedCell cell, wide;
    REQUIRE(lib::load_cell(data.data(), data.size(), cell));
    REQUIRE(cell.entries.size() == 3);
    CHECK(cell.entries[0].key == cell.entries[2].key);
    CHECK(cell.entries[0].show[2] == 19.8);
    CHECK(cell.entries[0].show[3] == 33.0);
    CHECK_FALSE(cell.entries[0].shadow);
    CHECK(cell.entries[1].show[3] == 0.0); // не сказано
    CHECK(cell.entries[1].shadow);
    CHECK(cell.entries[2].show[3] == 45.0);
    REQUIRE(lib::load_cell(data.data(), data.size(), wide, 32.0));
    CHECK(cell.groups() > wide.groups());

    // дальняя трава: карточек у камеры нет, потом видны все, дальше своего расстояния нет ничего
    lib::CellIndex index;
    index.build(w.manifest());
    lib::Stream stream(index, lib::StreamMaterials());
    const std::string far_cell = "worlds/zone/cells/grass_far/L0/X1Y1.cell";
    data = w.file(far_cell);
    REQUIRE(lib::load_cell(data.data(), data.size(), cell));
    std::int64_t planted = 0;
    for (std::int32_t n : cell.g_count)
        planted += n;
    CHECK(planted == 200);
    const double middle[3] = { cell.corner[0] + cell.g_center[0], cell.corner[1] + cell.g_center[1], cell.corner[2] + cell.g_center[2] };
    const std::int64_t first_group = cell.g_count[0];
    const std::string card = cell.entries[0].key;
    int number = -1;
    for (std::size_t i = 0; i < index.size(); ++i)
        if (index.rel(i) == far_cell)
            number = static_cast<int>(i);
    REQUIRE(number >= 0);
    stream.add_cell(number, cell, 0);
    data = w.file(lib::mesh_path(card));
    lib::MeshHead head;
    REQUIRE(lib::read_mesh_head(data.data(), data.size(), head));
    const int m = stream.model_head(card, &head);
    stream.mesh_loaded(m, 0, 0, 0, { { 0, 0, head.lods[0].triangles * 3 } });
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    // сколько расстановок первой группы рисуется, когда камера стоит прямо над её серединой на высоте up
    const auto drawn = [&](double up, double range, double share)
    {
        const double cam[3] = { middle[0], middle[1] + up, middle[2] };
        stream.select(cam, 0.001, 1.0, 2.0, 64, range, share);
        stream.frame(cam, nullptr, 0, cam, commands, records, runs);
        std::int64_t n = 0;
        for (std::size_t k = 0; k < commands.size(); ++k)
        {
            CHECK(records[k].no_shadow == 0.0f); // карточки тень отбрасывают
            if (commands[k].base_instance == 0)
                n += commands[k].instances;
        }
        return n;
    };
    CHECK(drawn(1.0, 70.0, 1.0) == 0);
    CHECK(drawn(23.0, 70.0, 1.0) == 0);
    const std::int64_t some = drawn(39.25, 70.0, 1.0); // на полпути от 23.5 до 55
    CHECK(some >= first_group / 2);
    CHECK(some <= first_group / 2 + 2);
    CHECK(drawn(60.0, 70.0, 1.0) == first_group);
    CHECK(drawn(60.0, 70.0, 0.5) <= first_group / 2 + 1);
    CHECK(drawn(161.0, 70.0, 1.0) == 0);
    CHECK(drawn(161.0, 140.0, 1.0) == first_group); // вдвое дальше, чем в игре
    CHECK(drawn(46.0, 140.0, 1.0) == 0);
}

TEST_CASE("library stream: the same answers as the editor's stream (mm3)")
{
    World w("xr_library_stream_replay");
    const std::vector<std::uint8_t> trace = w.file("trace.bin");
    REQUIRE(!trace.empty());
    const auto read = [&w](const std::string& rel, std::vector<std::uint8_t>& out)
    {
        return w.library.read(rel, out);
    };
    const library_stream_replay::Result res = library_stream_replay::replay(read, "zone", trace.data(), trace.size());
    CHECK_MESSAGE(res.ok(), res.error);
    CHECK(res.rounds == sd::trace_rounds);
    CHECK(res.selects == sd::trace_selects);
    CHECK(res.commands == sd::trace_commands);
    CHECK(res.requests > 20); // модели, уровни и текстуры просились, и повторно - после того как их отпустили
    WARN(res.inexact == 0);   // расстояния в запросах - до бита (иначе - в пределах 1e-12)
    // сверка кусается: одно изменённое число записи - расхождение
    std::vector<std::uint8_t> other = trace;
    other[other.size() / 2] ^= 0x10;
    CHECK_FALSE(library_stream_replay::replay(read, "zone", other.data(), other.size()).ok());
    other = trace;
    other.resize(other.size() - 9);
    CHECK_FALSE(library_stream_replay::replay(read, "zone", other.data(), other.size()).ok());
}

TEST_CASE("library stream: nothing is drawn until it is given, then by distance (mm3)")
{
    World w("xr_library_stream_steps");
    lib::CellIndex index;
    index.build(w.manifest());
    lib::StreamMaterials materials;
    const std::vector<std::uint8_t> mj = w.file("worlds/zone/materials.json");
    REQUIRE(lib::read_materials(std::string_view(reinterpret_cast<const char*>(mj.data()), mj.size()), materials));
    CHECK(materials.size() == 6); // пустая запись материалом не считается
    CHECK(materials.at("/m/gone").hidden);
    // mm21: картинки и числа материала; чего в записи нет - по умолчанию
    const lib::StreamMaterial& wall = materials.at("/m/wall");
    CHECK(wall.normal == "/t/wall_n");
    CHECK(wall.mask == "/t/wall_mask");
    CHECK(wall.numbers.tile[1] == 4.f);
    CHECK(wall.numbers.tile_normal[0] == 8.f);
    CHECK(wall.numbers.tint[2] == 1.25f);
    CHECK(wall.numbers.relief == 1.5f);
    CHECK(wall.numbers.rough[1] == 0.25f);
    CHECK(wall.numbers.rough[3] == 0.125f);
    CHECK(wall.numbers.metal[1] == 0.5f);
    CHECK(wall.numbers.ao[0] == 0.75f);
    CHECK(wall.numbers.height == 1.f);
    CHECK(wall.numbers.shade == static_cast<float>(lib::SHADE_PLAIN));
    CHECK(materials.at("/m/leaf").numbers.tile_normal[0] == 3.f); // не сказано - как у цвета
    CHECK(materials.at("/m/leaf").numbers.shade == static_cast<float>(lib::SHADE_LEAF));
    CHECK(materials.at("/m/wood").numbers.shade == static_cast<float>(lib::SHADE_PLAIN)); // слово из будущего
    CHECK(materials.at("/m/water_x").numbers.shade == static_cast<float>(lib::SHADE_WATER));
    CHECK(materials.at("/m/red").numbers.rough[3] == 0.85f);
    CHECK(materials.at("/m/red").numbers.relief == 1.f);
    // mm23: полупрозрачное - стекло и наклейки. Библиотека до 26.12.2026 о стекле молчит: решает имя, числа - самого
    // простого стекла; наклейке без маски чужой гладкости не достаётся
    {
        lib::StreamMaterials m;
        REQUIRE(lib::read_materials(R"({
            "/m/MI_window": {"texture": "mat:/m/MI_window", "kind": 2, "rough": [0, 0, 0, 0.1], "tile": [0.5, 0.5], "shade": "glass", "scatter": 1.0, "opacity": 1.0},
            "/m/MI_lamp_b": {"texture": "", "kind": 2, "rough": [0, 0, 0, 0.1], "shade": "glass", "opacity": -0.25},
            "/m/MI_old_glass": {"texture": "", "kind": 2, "rough": [0, 0, 0, 0.1]},
            "/m/MI_old_glass_d": {"texture": "/t/g_d", "kind": 2, "mask": "/t/g_rma", "rough": [1, 0, 0, 0]},
            "/m/MI_crack": {"texture": "/t/crack", "kind": 2, "rough": [0, 0, 0, 0.1]},
            "/m/MI_crack_new": {"texture": "/t/crack", "kind": 2, "rough": [0, 0, 0, 0.1], "opacity": 1.0},
            "/m/MI_glass_block": {"texture": "", "kind": 0, "rough": [0, 0, 0, 0.8]},
            "/m/MI_gar_glass_broken_01": {"texture": "/t/black", "kind": 0, "mask": "/t/rma", "rough": [0.05, 0, 0, 0], "tint": [0.7, 0.7, 0.7]}})", m));
        const auto shade = [&m](const char* name) { return static_cast<int>(m.at(name).numbers.shade); };
        CHECK(shade("/m/MI_window") == lib::SHADE_GLASS);
        CHECK(m.at("/m/MI_window").numbers.scatter == 1.f);
        CHECK(m.at("/m/MI_window").numbers.opacity == 1.f);
        CHECK(m.at("/m/MI_window").numbers.tint[0] == 1.f);
        CHECK(m.at("/m/MI_lamp_b").numbers.opacity == -0.25f);
        CHECK(shade("/m/MI_old_glass") == lib::SHADE_GLASS);
        CHECK(m.at("/m/MI_old_glass").numbers.opacity < 0.f); // картинки нет - доля одна на всё стекло
        CHECK(m.at("/m/MI_old_glass").numbers.scatter == 0.f);
        CHECK(shade("/m/MI_old_glass_d") == lib::SHADE_GLASS);
        CHECK(m.at("/m/MI_old_glass_d").numbers.opacity > 0.f); // от прозрачности картинки
        CHECK(shade("/m/MI_crack") == lib::SHADE_PLAIN);
        CHECK(m.at("/m/MI_crack").numbers.rough[3] == 0.8f);
        CHECK(m.at("/m/MI_crack_new").numbers.rough[3] == 0.1f); // новой библиотеке верят на слово
        const lib::StreamMaterial& shard = m.at("/m/MI_gar_glass_broken_01"); // чёрная картинка, что изображает стекло
        CHECK(static_cast<int>(shard.numbers.shade) == lib::SHADE_GLASS);
        CHECK(shard.kind == 0); // в обычном кадре осколок остаётся непрозрачным
        CHECK(shard.numbers.opacity == -0.1f);
        CHECK(shard.numbers.rough[0] == 0.05f);
        CHECK(shade("/m/MI_glass_block") == lib::SHADE_PLAIN);   // непрозрачное стекло игры так и рисуется
    }
    lib::Stream stream(index, materials);

    const double cam[3] = { 20.0, 6.0, 20.0 }, origin[3] = { 0.0, 0.0, 0.0 };
    const double forward[3] = { 1.0, 0.0, 0.0 }, right[3] = { 0.0, 0.0, -1.0 }, up[3] = { 0.0, 1.0, 0.0 };
    const auto planes = lib::frustum_planes(forward, right, up, 100.0, 100.0, 1000.0); // вид во все стороны вперёд
    std::vector<int> want, drop;
    stream.want_cells(cam[0], cam[2], 150.0, want, drop);
    CHECK(want.size() == 10);
    CHECK(drop.empty());
    const std::vector<std::uint8_t> data = w.file(index.rel(0));
    lib::LoadedCell cell;
    REQUIRE(lib::load_cell(data.data(), data.size(), cell));
    stream.add_cell(0, cell, 1000);
    stream.want_cells(cam[0], cam[2], 150.0, want, drop);
    CHECK(want.size() == 9); // прочитанную больше не просит

    // 1: модели неизвестны - просит их заголовки, рисовать нечего
    lib::StreamRequests req = stream.select(cam, 0.001);
    CHECK(req.models.size() == 4);
    CHECK(req.meshes.empty());
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    CHECK(stream.frame(cam, planes.data(), 5, origin, commands, records, runs).commands == 0);
    for (std::size_t i = 1; i < req.models.size(); ++i)
        CHECK(req.models[i - 1].second <= req.models[i].second); // ближайшая первой
    std::vector<lib::MeshHead> heads(stream.models());
    for (const auto& m : req.models)
    {
        const std::vector<std::uint8_t> mesh = w.file(lib::mesh_path(m.first));
        lib::MeshHead head;
        const bool there = !mesh.empty() && lib::read_mesh_head(mesh.data(), mesh.size(), head);
        const int id = stream.model_head(m.first, there ? &head : nullptr);
        if (there)
            heads[static_cast<std::size_t>(id)] = head;
        CHECK(stream.model_state(id) == (there ? 1 : 2)); // у одной модели файла нет - поток это терпит
    }
    // 2: заголовки есть - просит уровни; рисовать всё ещё нечего
    req = stream.select(cam, 0.001);
    CHECK(req.models.empty());
    REQUIRE(req.meshes.size() == 3);
    CHECK(stream.frame(cam, planes.data(), 5, origin, commands, records, runs).commands == 0);
    std::int64_t vertex = 0, first = 0;
    for (const lib::MeshRequest& q : req.meshes)
    {
        const lib::MeshLodInfo& level = heads[static_cast<std::size_t>(q.model)].lods[static_cast<std::size_t>(q.lod)];
        std::vector<lib::IndexRange> ranges;
        for (const lib::MeshRange& r : level.ranges)
            ranges.push_back({ r.part, r.first * 3, r.count * 3 });
        stream.mesh_loaded(q.model, q.lod, vertex, first, ranges);
        CHECK(stream.mesh_is_loaded(q.model, q.lod));
        vertex += level.points;
        first += std::int64_t(level.triangles) * 3;
    }
    // 3: уровни лежат - команды есть, текстуры просит; без текстур рисует заглушкой (массив -1)
    req = stream.select(cam, 0.001);
    CHECK(req.meshes.empty());
    CHECK(req.textures.size() == 4);
    const lib::FrameStats fs = stream.frame(cam, planes.data(), 5, origin, commands, records, runs);
    REQUIRE(fs.commands > 10);
    CHECK(commands.size() == records.size());
    std::uint32_t in_runs = 0;
    for (const lib::DrawRun& r : runs)
    {
        CHECK(r.texture_array == -1);
        CHECK(r.first == in_runs); // прогоны покрывают команды подряд
        in_runs += r.count;
    }
    CHECK(in_runs == commands.size());
    for (const lib::DrawCommand& c : commands)
    {
        CHECK(c.count % 3 == 0);
        CHECK(c.instances >= 1);
        CHECK(c.base_instance >= 1000); // матрицы ячейки лежат с того места, которое назвал владелец
        CHECK(c.base_instance < 1040);
    }
    CHECK(stream.material_table().size() > 1); // mm21: родные материалы - тоже в таблице
    for (const lib::DrawRecord& r : records)
    {
        CHECK(r.offset[1] == 0.0f); // угол ячейки минус начало координат кадра
        CHECK(r.normal[0] == -1.f); // текстур ещё нет
        CHECK(r.mask[0] == -1.f);
        CHECK(r.material >= 0.f);
        CHECK(r.material < static_cast<float>(stream.material_table().size()));
    }
    // камера за спиной у всего - команд нет, отбор тот же
    const double back[3] = { -1.0, 0.0, 0.0 }, back_right[3] = { 0.0, 0.0, 1.0 };
    const auto behind = lib::frustum_planes(back, back_right, up, 0.5, 0.5, 1000.0);
    const double outside[3] = { -500.0, 6.0, 20.0 };
    CHECK(stream.frame(outside, behind.data(), 5, origin, commands, records, runs).commands == 0);
    // ячейку отпустили - рисовать нечего, и её снова просят
    CHECK(stream.drop_cell(0));
    stream.select(cam, 0.001);
    CHECK(stream.frame(cam, planes.data(), 5, origin, commands, records, runs).commands == 0);
    stream.want_cells(cam[0], cam[2], 150.0, want, drop);
    CHECK(want.size() == 10);
}

TEST_CASE("library stream: a texture is as big as its distance asks for (mm24)")
{
    World w("xr_library_stream_sizes");
    lib::CellIndex index;
    index.build(w.manifest());
    const std::vector<std::uint8_t> json = w.file("worlds/zone/materials.json"), data = w.file(index.rel(0));
    lib::StreamMaterials materials;
    REQUIRE(lib::read_materials(std::string_view(reinterpret_cast<const char*>(json.data()), json.size()), materials));
    CHECK(materials.at("/m/red").numbers.world == 3.5f);
    CHECK(materials.at("/m/wood").detail == "/t/wall");
    CHECK(materials.at("/m/wood").shape == "/t/wall_n");
    CHECK(materials.at("/m/wood").numbers.shape_relief == 0.5f);
    CHECK(materials.at("/m/wall").shape.empty());
    CHECK(materials.at("/m/wall").numbers.shape_relief == 1.f);
    CHECK(materials.at("/m/wall").numbers.world == 0.f);
    lib::Stream stream(index, materials);
    lib::LoadedCell cell;
    REQUIRE(lib::load_cell(data.data(), data.size(), cell));
    for (std::size_t k = 0; k < cell.n; ++k)
        for (std::size_t c = 0; c < 3; ++c)
            cell.places.push_back(cell.mats[k * 12 + c * 4 + 3]);
    // над самой первой вещью
    double at[3];
    for (int k = 0; k < 3; ++k)
        at[k] = cell.corner[k] + static_cast<double>(cell.places[static_cast<std::size_t>(k)]);
    const std::vector<lib::CellModel> entries = cell.entries;
    stream.add_cell(0, std::move(cell), 0);
    for (const lib::CellModel& e : entries)
    {
        const std::vector<std::uint8_t> mesh = w.file(lib::mesh_path(e.key));
        lib::MeshHead head;
        const bool there = !mesh.empty() && lib::read_mesh_head(mesh.data(), mesh.size(), head);
        const int m = stream.model_head(e.key, there ? &head : nullptr);
        for (std::size_t j = 0; there && j < head.lods.size(); ++j)
        {
            std::vector<lib::IndexRange> ranges;
            for (const lib::MeshRange& r : head.lods[j].ranges)
                ranges.push_back({ r.part, r.first * 3, r.count * 3, 0.25f }); // картинка на четыре метра
            stream.mesh_loaded(m, static_cast<int>(j), 0, 0, ranges);
        }
    }
    lib::TextureSizes sizes;
    sizes.most = 4096;
    sizes.least = 16;
    sizes.texels = 2.0;
    stream.texture_sizes(sizes);
    const auto sides = [&](double up)
    {
        const double cam[3] = { at[0], at[1] + up, at[2] };
        std::map<std::string, std::uint32_t> out;
        for (const lib::TextureRequest& t : stream.select(cam, 0.001, 1.0, 0.0).textures)
            out[stream.texture_ref(t.first)] = t.side;
        return out;
    };
    const auto lay = [&](const std::map<std::string, std::uint32_t>& want, std::uint32_t full)
    {
        for (const auto& [ref, side] : want)
            for (int t = 0; t < static_cast<int>(stream.textures()); ++t)
                if (stream.texture_ref(t) == ref)
                    stream.tex_loaded(t, 0, t, side, full, std::uint64_t((std::min)(side, full)) * (std::min)(side, full) * 4 / 3);
    };
    // издалека - мелкие, рядом - крупнее; повторов на картинке больше - нужна мельче
    const std::map<std::string, std::uint32_t> far_away = sides(400.0);
    REQUIRE(far_away.count("/t/wall") == 1);
    CHECK(far_away.count("/t/wall_n") == 0); // сперва цвет
    CHECK(far_away.at("/t/wall") <= 64);
    lay(far_away, 2048);
    const std::map<std::string, std::uint32_t> maps = sides(400.0);
    CHECK(maps.count("/t/wall") == 0);
    CHECK(maps.count("/t/wall_n") == 1);
    lay(maps, 2048);
    CHECK(sides(400.0).empty()); // всё есть, и того размера
    CHECK(sides(395.0).empty());
    const std::map<std::string, std::uint32_t> close_by = sides(4.0);
    REQUIRE(close_by.count("/t/wall") == 1);
    CHECK(close_by.at("/t/wall") > far_away.at("/t/wall"));
    CHECK(close_by.at("/t/wall") <= 2048); // крупнее, чем в файле, не просит
    lay(close_by, 2048);
    CHECK(sides(4.0).empty());
    CHECK(sides(400.0).empty()); // места хватает - крупную держат
    // места не нашлось: какое-то время не просит, а что крупнее нужного, просит уменьшить
    int wall = -1;
    for (int t = 0; t < static_cast<int>(stream.textures()); ++t)
        wall = stream.texture_ref(t) == "/t/wall" ? t : wall;
    REQUIRE(wall >= 0);
    stream.tex_refused(wall);
    const std::map<std::string, std::uint32_t> less = sides(400.0);
    CHECK(less.count("/t/wall") == 0);
    CHECK_FALSE(less.empty());
    for (const auto& [ref, side] : less)
        CHECK(side < close_by.at(ref));
    // бюджет: нужды уменьшаются поровну, пока не поместятся
    CHECK(stream.texture_share() == 1.0);
    sides(4.0);
    sizes.budget = stream.texture_wish() / 4;
    stream.texture_sizes(sizes);
    sides(4.0);
    CHECK(stream.texture_share() < 1.0);
    CHECK(stream.texture_wish() <= sizes.budget);
    CHECK(stream.tex_idle(wall) == -1); // нужна
}

TEST_CASE("library stream: how many times a picture repeats on a metre (mm24)")
{
    lib::MeshVertex v[4] = {};
    const float corner[4][2] = { { 0.f, 0.f }, { 2.f, 0.f }, { 0.f, 2.f }, { 2.f, 2.f } };
    for (int k = 0; k < 4; ++k)
    {
        v[k].pos[0] = corner[k][0];
        v[k].pos[1] = corner[k][1];
        v[k].uv[0] = corner[k][0] * 3.f;
        v[k].uv[1] = corner[k][1] * 3.f;
    }
    const std::uint32_t quad[6] = { 0, 1, 2, 2, 1, 3 };
    CHECK(lib::part_density(v, quad, 6) == doctest::Approx(3.f));
    CHECK(lib::part_density(v, quad, 0) == 0.f);
}

TEST_CASE("library stream: the lamps that reach the camera, the nearest first (mm22)")
{
    lib::CellIndex index;
    lib::Stream stream(index, lib::StreamMaterials());
    const auto lamp = [](double x, float range, float intensity)
    {
        lib::CellLight l;
        l.kind = "point";
        l.pos[0] = x;
        l.range = range;
        l.intensity = intensity;
        return l;
    };
    lib::LoadedCell first, second;
    first.lights = { lamp(50.0, 5.f, 1.f), lamp(-10.0, 5.f, 2.f), lamp(8.0, 5.f, 0.f) }; // последняя не светит
    second.lights = { lamp(120.0, 100.f, 3.f), lamp(300.0, 5.f, 4.f) };
    stream.add_cell(0, first, 0);
    stream.add_cell(1, second, 0);
    const double cam[3] = { 0.0, 0.0, 0.0 };
    const auto powers = [&](double range, std::size_t most)
    {
        std::vector<float> out;
        for (const lib::CellLight* l : stream.lights_near(cam, range, most))
            out.push_back(l->intensity);
        return out;
    };
    CHECK(powers(1000.0, 10) == std::vector<float>{ 2.f, 3.f, 1.f, 4.f }); // дальняя, но широкая - раньше ближней: её свет ближе
    CHECK(powers(30.0, 10) == std::vector<float>{ 2.f, 3.f });
    CHECK(powers(1000.0, 1) == std::vector<float>{ 2.f });
    CHECK(powers(1.0, 10).empty());
    stream.drop_cell(1);
    CHECK(powers(1000.0, 10) == std::vector<float>{ 2.f, 1.f });
}

TEST_CASE("library: a picture in linear light is written as OpenEXR (mm22)")
{
    CHECK(lib::half_number(0x3C00) == 1.f);
    CHECK(lib::half_number(0xC000) == -2.f);
    CHECK(lib::half_number(0x0001) == doctest::Approx(5.9604645e-8f));
    CHECK(lib::half_number(0x7BFF) == 65504.f);
    CHECK(std::isinf(lib::half_number(0x7C00)));
    // две точки в ширину, три в высоту; число точки говорит, где она и какой это канал
    std::vector<std::uint16_t> pixels;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 2; ++x)
            for (int c = 0; c < 4; ++c)
                pixels.push_back(static_cast<std::uint16_t>(0x100 * y + 0x10 * x + c));
    const std::vector<std::uint8_t> file = lib::exr_file(pixels.data(), 2, 3);
    const auto number = [&](std::size_t at, int bytes)
    {
        std::uint64_t v = 0;
        for (int k = 0; k < bytes; ++k)
            v |= static_cast<std::uint64_t>(file[at + k]) << (8 * k);
        return v;
    };
    CHECK(number(0, 4) == 20000630);
    CHECK(number(4, 4) == 2);
    // заголовок: имя, вид, величина, данные - до пустого имени
    std::size_t at = 8;
    std::vector<std::string> names;
    while (file[at])
    {
        const std::string name(reinterpret_cast<const char*>(&file[at]));
        at += name.size() + 1;
        const std::string kind(reinterpret_cast<const char*>(&file[at]));
        at += kind.size() + 1;
        const std::size_t size = static_cast<std::size_t>(number(at, 4));
        at += 4;
        if (name == "dataWindow")
        {
            CHECK(number(at + 8, 4) == 1);
            CHECK(number(at + 12, 4) == 2);
        }
        names.push_back(name);
        at += size;
    }
    ++at;
    for (const char* needed : { "channels", "compression", "dataWindow", "displayWindow", "lineOrder", "pixelAspectRatio", "screenWindowCenter", "screenWindowWidth" })
        CHECK(std::find(names.begin(), names.end(), needed) != names.end());
    for (int y = 0; y < 3; ++y)
    {
        const std::size_t line = static_cast<std::size_t>(number(at + y * 8, 8));
        CHECK(number(line, 4) == static_cast<std::uint64_t>(y));
        CHECK(number(line + 4, 4) == 12);
        for (int c = 0; c < 3; ++c) // в файле каналы B, G, R
            for (int x = 0; x < 2; ++x)
                CHECK(number(line + 8 + (c * 2 + x) * 2, 2) == static_cast<std::uint64_t>(0x100 * y + 0x10 * x + (2 - c)));
    }
    CHECK(file.size() == at + 3 * 8 + 3 * (8 + 12));
}
