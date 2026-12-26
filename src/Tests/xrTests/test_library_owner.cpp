// mm4 (doc/library_plan.md LW3a): владелец потока без видеокарты (xrCore/common/LibraryOwner.hpp) - задания на
// чтение, место в буферах кусками, вытеснение простаивающего, бюджет треугольников.
//
// Рендер в тесте - память: буферы вершин, индексов и матриц лежат векторами, и каждая команда кадра проверяется по
// ним: её матрицы - матрицы ячейки, её индексы и вершины - уровень модели из файла. Мир - тот же архив, что у теста
// потока (library_stream_test_data.h). Заголовки от xrCore не зависят - doctest напрямую, не tests.h.
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryArchive.hpp"
#include "Core/xrCore/common/LibraryOwner.hpp"

#include "library_owner_test_sink.h"
#include "library_stream_test_data.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace lib = xray::library;
namespace sd = library_stream_test_data;
using library_owner_test::broken_commands;
using library_owner_test::Frame;
using library_owner_test::MemorySink;
using library_owner_test::view_at;

namespace
{
// Архив теста во временной папке, открытый как часть библиотеки.
struct World
{
    std::string dir;
    lib::Library library;
    lib::CellIndex index;
    lib::StreamMaterials materials;
    lib::ReadFile read;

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
        read = [this](const std::string& rel, std::vector<std::uint8_t>& out)
        {
            return library.read(rel, out);
        };
        std::vector<std::uint8_t> ltx, cells, mats;
        read("worlds/zone/world.ltx", ltx);
        read("worlds/zone/cells.json", cells);
        read("worlds/zone/materials.json", mats);
        lib::Manifest manifest;
        lib::read_manifest(std::string_view(reinterpret_cast<const char*>(ltx.data()), ltx.size()),
            std::string_view(reinterpret_cast<const char*>(cells.data()), cells.size()), manifest);
        index.build(manifest);
        lib::read_materials(std::string_view(reinterpret_cast<const char*>(mats.data()), mats.size()), materials);
    }

    ~World()
    {
        library = lib::Library(); // закрыть файл архива до удаления папки
        std::error_code ec;
        std::filesystem::remove_all(lib::fs_path(dir), ec);
    }
};

struct Settled
{
    int rounds = 0;
    std::size_t jobs = 0, refused = 0, most_at_once = 0;
    bool done = false;
};

// Спрашивать, выполнять, принимать - пока поток не перестанет просить. threads: задания раунда - каждое в своём потоке.
Settled settle(lib::WorldOwner& owner, const lib::OwnerView& view, const lib::ReadFile& read, int max_rounds = 60, bool threads = false)
{
    Settled s;
    for (; s.rounds < max_rounds; ++s.rounds)
    {
        const std::vector<lib::LoadJob> jobs = owner.ask(view);
        s.most_at_once = (std::max)(s.most_at_once, owner.in_work());
        if (jobs.empty() && owner.in_work() == 0)
        {
            s.done = owner.requests().models.empty() && owner.requests().meshes.empty() && owner.requests().textures.empty();
            if (s.done)
                break;
        }
        std::vector<lib::LoadResult> results(jobs.size());
        if (threads)
        {
            std::vector<std::thread> workers;
            for (std::size_t k = 0; k < jobs.size(); ++k)
                workers.emplace_back(
                    [&, k]
                    {
                        results[k] = lib::run_job(jobs[k], read);
                    });
            for (std::thread& t : workers)
                t.join();
        }
        else
            for (std::size_t k = 0; k < jobs.size(); ++k)
                results[k] = lib::run_job(jobs[k], read);
        for (lib::LoadResult& r : results)
            s.refused += owner.accept(std::move(r)) ? 0u : 1u;
        s.jobs += jobs.size();
    }
    return s;
}

// Кадр во все стороны (плоскости вида никого не отсекают).
Frame frame_of(lib::WorldOwner& owner, const lib::OwnerView& view)
{
    const double forward[3] = { 1.0, 0.0, 0.0 }, right[3] = { 0.0, 0.0, -1.0 }, up[3] = { 0.0, 1.0, 0.0 }, origin[3] = { 0.0, 0.0, 0.0 };
    const auto planes = lib::frustum_planes(forward, right, up, 1e6, 1e6, 1e9);
    Frame f;
    f.stats = owner.frame(view.cam, planes.data(), 0, origin, f.commands, f.records, f.runs);
    return f;
}
} // namespace

TEST_CASE("library owner: a buffer given out in pieces (mm4)")
{
    lib::RangePool pool(100, 400);
    CHECK(pool.alloc(40) == 0u);
    CHECK(pool.alloc(40) == 40u);
    CHECK(pool.fits(20));
    CHECK(pool.fits(120)); // ростом буфера: 20 в хвосте и ещё 100
    CHECK(pool.fits(320)); // до предела
    CHECK_FALSE(pool.fits(321));
    CHECK(pool.alloc(30) == lib::RangePool::none); // осталось 20
    CHECK(pool.alloc(20) == 80u);
    CHECK(pool.used() == 100u);
    pool.release(40, 40);
    CHECK(pool.alloc(50) == lib::RangePool::none); // дыра 40
    CHECK(pool.alloc(10) == 40u);                  // первый подходящий
    pool.release(0, 40);
    pool.release(40, 10); // соседние свободные сливаются: 0..80 одним куском
    REQUIRE(pool.free_ranges().size() == 1);
    CHECK(pool.free_ranges()[0].first == 0u);
    CHECK(pool.free_ranges()[0].second == 80u);
    CHECK(pool.used() == 20u);
    // рост: вдвое или сколько нужно, но не больше предела
    CHECK(pool.grow(10));
    CHECK(pool.size() == 200u);
    CHECK(pool.used() == 20u);
    CHECK(pool.alloc(80) == 0u);
    CHECK(pool.alloc(100) == 100u); // новое место - одним куском после занятого хвоста
    CHECK(pool.grow(250));
    CHECK(pool.size() == 400u); // 200 + 250 упёрлось в предел
    CHECK_FALSE(pool.grow(1));
    CHECK(pool.fits(200));
    CHECK_FALSE(pool.fits(201));
    CHECK(pool.alloc(201) == lib::RangePool::none);
    CHECK(pool.alloc(200) == 200u);
    pool.release(200, 200);
    pool.release(100, 100);
    pool.release(80, 20);
    pool.release(0, 80);
    CHECK(pool.used() == 0u);
    REQUIRE(pool.free_ranges().size() == 1);
    CHECK(pool.free_ranges()[0].second == 400u);
}

TEST_CASE("library owner: the triangle budget - grass gives way first, then small things (mm4)")
{
    lib::TriangleBudget b;
    b.triangles = 1000;
    b.update(800); // между 60 % и бюджетом - ничего не меняется
    CHECK(b.grass == 1.0);
    CHECK(b.min_scale == 1.0);
    b.update(1001);
    CHECK(b.grass == doctest::Approx(0.85));
    for (int k = 0; k < 18; ++k)
        b.update(5000);
    CHECK(b.grass == 0.05); // трава не уходит совсем
    CHECK(b.min_scale == 1.0);
    b.update(5000);
    CHECK(b.min_scale == doctest::Approx(1.15)); // теперь уступает мелкое
    for (int k = 0; k < 40; ++k)
        b.update(5000);
    CHECK(b.min_scale == 40.0);
    // картинка полегчала: возвращается в обратном порядке
    b.update(100);
    CHECK(b.min_scale == doctest::Approx(40.0 / 1.1));
    for (int k = 0; k < 60; ++k)
        b.update(100);
    CHECK(b.min_scale == 1.0);
    CHECK(b.grass > 0.05);
    for (int k = 0; k < 60; ++k)
        b.update(100);
    CHECK(b.grass == 1.0);
}

TEST_CASE("library owner: where a texture's file lies (mm4)")
{
    // те же пути даёт редактор (world_stream.texture_rel)
    CHECK(lib::texture_path("/Game/_Stalker_2/props/general/books/Textures/T_gar_book_pack_01_D#395cdb6c8d56b6b2") ==
        "textures/s2/props/general/books/textures/t_gar_book_pack_01_d.dds");
    CHECK(lib::texture_path("mat:/Game/_Stalker_2/Mats/MI Wall-01.red@512") == "textures/s2/mat/mats/mi_wall_01_red.dds");
    CHECK(lib::texture_path("mask:/Game/_Stalker_2/Mats/MI Wall-01.red@512") == "textures/s2/mask/mats/mi_wall_01_red.dds"); // mm21
    CHECK(lib::texture_path("/t/wall") == "textures/s2/t/wall.dds");
    CHECK(lib::texture_path("/Game/Other/A  B--C.png#x") == "textures/s2/other/a_b_c_png.dds");
    CHECK(lib::texture_path("T_Plain") == "textures/s2/t_plain.dds");
    CHECK(lib::texture_path("").empty());
}

TEST_CASE("library owner: a job is read and parsed anywhere (mm4)")
{
    World w("xr_library_owner_jobs");
    lib::LoadJob job;
    job.kind = lib::LoadKind::Cell;
    job.cell = 0;
    job.rel = w.index.rel(0);
    lib::LoadResult res = lib::run_job(job, w.read);
    REQUIRE(res.ok);
    CHECK(res.cell.n == 40);
    // модель, о которой ничего не известно: заголовок и самый грубый уровень
    job = lib::LoadJob();
    job.kind = lib::LoadKind::Model;
    job.key = "aaaa000011112222";
    job.rel = lib::mesh_path(job.key);
    res = lib::run_job(job, w.read);
    REQUIRE(res.ok);
    CHECK(res.lod == 2);
    CHECK(res.level.vertices.size() == 9);
    CHECK(res.level.indices.size() == 8 * 3);
    REQUIRE(res.ranges.size() == 2);
    CHECK(res.ranges[1].first == 4u * 3u); // диапазоны частей - в индексах
    job.kind = lib::LoadKind::Mesh;
    job.lod = 0;
    res = lib::run_job(job, w.read);
    REQUIRE(res.ok);
    CHECK(res.lod == 0);
    CHECK(res.level.vertices.size() == 81);
    // файла нет - задание не удалось, и только
    job.key = "dddd000011112222";
    job.rel = lib::mesh_path(job.key);
    CHECK_FALSE(lib::run_job(job, w.read).ok);
    job = lib::LoadJob();
    job.kind = lib::LoadKind::Texture;
    job.rel = lib::texture_path("/t/wall");
    res = lib::run_job(job, w.read);
    REQUIRE(res.ok);
    CHECK(res.file.size() > 4);
    // mm9: со стороной текстуры задание делает из файла картинку рендеру там же, в своём потоке
    std::vector<std::uint8_t> dds(128, 0); // 16 x 16, DXT1, один уровень
    std::memcpy(dds.data(), "DDS ", 4);
    dds[4] = 124;
    dds[12] = dds[16] = 16;
    dds[28] = 1;
    dds[76] = 32;
    dds[80] = 4;
    std::memcpy(dds.data() + 84, "DXT1", 4);
    dds.resize(128 + 16 * 8, 0x5A);
    const lib::ReadFile real = [&dds](const std::string&, std::vector<std::uint8_t>& out)
    {
        out = dds;
        return true;
    };
    job.texture_side = 8;
    res = lib::run_job(job, real);
    REQUIRE(res.ok);
    CHECK(res.file.empty());
    CHECK(res.image.format == lib::TEX_BC1);
    CHECK(res.image.width == 8);
    CHECK(res.image.mips.size() == 2);
    CHECK(res.read_bytes == dds.size());
    // а файл, который текстурой не является, - не удался: рендер получит заглушку
    res = lib::run_job(job, w.read);
    CHECK_FALSE(res.ok);
    CHECK(res.image.mips.empty());
}

TEST_CASE("library owner: everything around a camera arrives and every command points at what lies in the buffers (mm4)")
{
    World w("xr_library_owner_flight");
    MemorySink sink;
    lib::WorldOwner owner(w.index, w.materials, sink);
    owner.budget.triangles = 1000000000; // бюджет в этом тесте не вмешивается
    CHECK(sink.resizes == 3);            // рендер узнал размеры буферов
    const lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    const Settled s = settle(owner, view, w.read);
    CHECK(s.done);
    CHECK(s.refused == 0);
    CHECK(s.jobs > 20);
    CHECK(owner.in_work() == 0);
    CHECK(owner.cells() == 10);
    CHECK_FALSE(sink.overrun);
    CHECK(sink.textures.size() == 2); // у двух текстур из пяти есть файлы; остальные рисуются заглушкой
    const Frame f = frame_of(owner, view);
    REQUIRE(f.stats.commands > 50);
    CHECK(broken_commands(owner, sink, f) == 0);
    bool own_array = false;
    for (const lib::DrawRun& r : f.runs)
        own_array = own_array || r.texture_array == 0;
    CHECK(own_array);

    // то, что лежит в буферах, - то, что в файлах: матрицы ячейки и уровень модели
    lib::LoadJob job;
    job.kind = lib::LoadKind::Cell;
    job.cell = 0;
    job.rel = w.index.rel(0);
    const lib::LoadResult cell = lib::run_job(job, w.read);
    const auto* cp = owner.cell_place(0);
    REQUIRE(cp);
    REQUIRE(cp->second == 40);
    CHECK(std::memcmp(sink.instances.data() + std::size_t(cp->first) * 12, cell.cell.mats.data(), 40 * 12 * sizeof(float)) == 0);
    const int model = owner.stream().model_of("aaaa000011112222");
    REQUIRE(model >= 0);
    int checked = 0;
    for (int lod = 0; lod < 3; ++lod)
        if (const auto* mp = owner.mesh_place(model, lod))
        {
            job = lib::LoadJob();
            job.kind = lib::LoadKind::Mesh;
            job.key = "aaaa000011112222";
            job.lod = lod;
            job.rel = lib::mesh_path(job.key);
            const lib::LoadResult mesh = lib::run_job(job, w.read);
            REQUIRE(mesh.level.vertices.size() == (*mp)[1]);
            REQUIRE(mesh.level.indices.size() == (*mp)[3]);
            CHECK(std::memcmp(sink.vertices.data() + (*mp)[0], mesh.level.vertices.data(), mesh.level.vertices.size() * sizeof(lib::MeshVertex)) == 0);
            CHECK(std::memcmp(sink.indices.data() + (*mp)[2], mesh.level.indices.data(), mesh.level.indices.size() * 4) == 0);
            ++checked;
        }
    CHECK(checked >= 2);

    // сверка с потоком напрямую: владелец, который выдаёт всё подряд, приходит к тем же командам кадра
    lib::Stream plain(w.index, w.materials);
    std::vector<int> want, drop;
    plain.want_cells(view.cam[0], view.cam[2], view.range, want, drop);
    std::uint32_t base = 0;
    std::vector<std::uint8_t> data;
    for (int i : want)
    {
        lib::LoadedCell c;
        if (!w.read(w.index.rel(static_cast<std::size_t>(i)), data) || !lib::load_cell(data.data(), data.size(), c))
            continue;
        const std::uint32_t n = static_cast<std::uint32_t>(c.n);
        plain.add_cell(i, std::move(c), base);
        base += n;
    }
    std::map<std::string, lib::MeshHead> heads;
    std::int64_t vertex = 0, first = 0;
    for (int round = 0; round < 8; ++round)
    {
        const lib::StreamRequests req = plain.select(view.cam, view.tan_pixel, view.err_px, view.min_px, 1000, view.grass_range, 1.0);
        for (const auto& m : req.models)
        {
            lib::MeshHead head;
            const bool there = w.read(lib::mesh_path(m.first), data) && lib::read_mesh_head(data.data(), data.size(), head);
            if (there)
                heads[m.first] = head;
            plain.model_head(m.first, there ? &head : nullptr);
        }
        for (const lib::MeshRequest& q : req.meshes)
        {
            const lib::MeshLodInfo& level = heads[plain.model_key(q.model)].lods[static_cast<std::size_t>(q.lod)];
            std::vector<lib::IndexRange> ranges;
            for (const lib::MeshRange& r : level.ranges)
                ranges.push_back({ r.part, r.first * 3, r.count * 3 });
            plain.mesh_loaded(q.model, q.lod, vertex, first, ranges);
            vertex += level.points;
            first += std::int64_t(level.triangles) * 3;
        }
        for (const auto& t : req.textures)
            plain.tex_loaded(t.first, -1, 0);
    }
    plain.select(view.cam, view.tan_pixel, view.err_px, view.min_px, 1000, view.grass_range, 1.0);
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    const double origin[3] = { 0.0, 0.0, 0.0 };
    const lib::FrameStats ps = plain.frame(view.cam, nullptr, 0, origin, commands, records, runs);
    CHECK(ps.commands == f.stats.commands);
    CHECK(ps.instances == f.stats.instances);
    CHECK(ps.triangles == f.stats.triangles);
}

TEST_CASE("library owner: jobs done in other threads give the same picture (mm4)")
{
    World w("xr_library_owner_threads");
    const lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    lib::FrameStats stats[2];
    for (int pass = 0; pass < 2; ++pass)
    {
        MemorySink sink;
        lib::WorldOwner owner(w.index, w.materials, sink);
        owner.budget.triangles = 1000000000;
        const Settled s = settle(owner, view, w.read, 60, pass == 1);
        CHECK(s.done);
        CHECK_FALSE(sink.overrun);
        const Frame f = frame_of(owner, view);
        CHECK(broken_commands(owner, sink, f) == 0);
        stats[pass] = f.stats;
    }
    CHECK(stats[0].commands == stats[1].commands);
    CHECK(stats[0].instances == stats[1].instances);
    CHECK(stats[0].triangles == stats[1].triangles);
}

TEST_CASE("library owner: not more in work at once than allowed (mm4)")
{
    World w("xr_library_owner_limits");
    MemorySink sink;
    lib::OwnerLimits limits;
    limits.cells = 2;
    limits.models = 1;
    limits.meshes = 2;
    limits.textures = 1;
    lib::WorldOwner owner(w.index, w.materials, sink, limits);
    const lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    std::size_t rounds = 0;
    for (; rounds < 200; ++rounds)
    {
        const std::vector<lib::LoadJob> jobs = owner.ask(view);
        std::size_t kinds[4] = { 0, 0, 0, 0 };
        for (const lib::LoadJob& j : jobs)
            ++kinds[static_cast<std::size_t>(j.kind)];
        CHECK(kinds[0] <= 2);
        CHECK(kinds[1] <= 1);
        CHECK(kinds[2] <= 2);
        CHECK(kinds[3] <= 1);
        // то, что уже в работе, второй раз не выдаётся
        CHECK(owner.ask(view).empty());
        if (jobs.empty())
            break;
        for (const lib::LoadJob& j : jobs)
            owner.accept(lib::run_job(j, w.read));
    }
    CHECK(rounds > 4); // по малу за раз - много раундов (одних ячеек десять, по две за раз)
    CHECK(rounds < 200);
    CHECK(owner.cells() == 10);
    const Frame f = frame_of(owner, view);
    CHECK(f.stats.commands > 50);
    CHECK(broken_commands(owner, sink, f) == 0);
}

TEST_CASE("library owner: buffers grow, far cells are let go, idle levels make room (mm4)")
{
    World w("xr_library_owner_room");
    MemorySink sink;
    lib::OwnerLimits limits;
    limits.vertices = 16; // с малого: буферы растут вдвое
    limits.vertices_most = 200;
    limits.indices = 16;
    limits.indices_most = 100000;
    limits.instances = 8;
    limits.instances_most = 100000;
    limits.idle_age = 0; // уровень, не нарисованный в последнем отборе, уступает место сразу
    limits.retry = 5;
    lib::WorldOwner owner(w.index, w.materials, sink, limits);
    owner.budget.triangles = 1000000000;
    const lib::OwnerView here = view_at(20.0, 6.0, 20.0, 100.0);
    Settled s = settle(owner, here, w.read, 80);
    CHECK(sink.resizes > 8);
    CHECK_FALSE(sink.overrun);
    CHECK(owner.pool(lib::OwnerPool::Vertices).size() == 200u); // упёрлись в предел: всем уровням места не хватило
    CHECK(s.refused > 0);
    // то, чему места не нашлось, не читается с диска заново, пока месту неоткуда взяться
    std::size_t asked = 0;
    for (int k = 0; k < 20; ++k)
        asked += owner.ask(here).size();
    CHECK(asked == 0);
    CHECK_FALSE(owner.requests().meshes.empty()); // а поток просит по-прежнему
    Frame f = frame_of(owner, here);
    CHECK(f.stats.commands > 20); // что поместилось - рисуется (грубым уровнем вместо точного)
    CHECK(broken_commands(owner, sink, f) == 0);
    const std::uint32_t instances_here = owner.pool(lib::OwnerPool::Instances).used();
    const std::size_t cells_here = owner.cells();
    CHECK(instances_here > 100u);

    // далеко отсюда: прежние ячейки отпущены, их матрицы вернулись в буфер; уровни прежних моделей уступают место
    const lib::OwnerView there = view_at(360.0, 20.0, 410.0, 100.0);
    s = settle(owner, there, w.read, 80);
    CHECK(owner.cells() < cells_here);
    CHECK(owner.pool(lib::OwnerPool::Instances).used() < instances_here);
    f = frame_of(owner, there);
    CHECK(f.stats.commands > 0);
    CHECK(broken_commands(owner, sink, f) == 0);
    CHECK(owner.pool(lib::OwnerPool::Vertices).used() <= 200u);

    // и обратно: всё читается заново на освободившиеся места
    s = settle(owner, here, w.read, 80);
    CHECK(owner.cells() == cells_here);
    CHECK(owner.pool(lib::OwnerPool::Instances).used() == instances_here);
    f = frame_of(owner, here);
    CHECK(f.stats.commands > 20);
    CHECK(broken_commands(owner, sink, f) == 0);
    CHECK_FALSE(sink.overrun);
}

TEST_CASE("library owner: the budget thins the picture and a switched-off grass is not read (mm4)")
{
    World w("xr_library_owner_budget");
    MemorySink sink;
    lib::WorldOwner owner(w.index, w.materials, sink);
    lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    owner.budget.triangles = 1000000000;
    settle(owner, view, w.read);
    const lib::FrameStats full = frame_of(owner, view).stats;
    view.grass = false;
    settle(owner, view, w.read);
    const lib::FrameStats bare = frame_of(owner, view).stats; // без травы
    view.grass = true;
    settle(owner, view, w.read);
    CHECK(frame_of(owner, view).stats.triangles == full.triangles);
    // бюджет чуть меньше картинки: редеет трава, и этого хватает - мелкое остаётся на месте
    owner.budget.triangles = full.triangles - 200;
    lib::FrameStats fs = full;
    for (int k = 0; k < 80 && fs.triangles > owner.budget.triangles; ++k)
    {
        owner.ask(view);
        fs = frame_of(owner, view).stats;
    }
    CHECK(fs.triangles <= owner.budget.triangles);
    CHECK(owner.budget.grass < 1.0);
    CHECK(owner.budget.min_scale == 1.0);
    // бюджет меньше картинки без травы: трава ушла до своей наименьшей доли, дальше уступает мелкое
    owner.budget.triangles = bare.triangles - 200;
    for (int k = 0; k < 120 && fs.triangles > owner.budget.triangles; ++k)
    {
        owner.ask(view);
        fs = frame_of(owner, view).stats;
    }
    CHECK(fs.triangles <= owner.budget.triangles);
    CHECK(owner.budget.grass == 0.05);
    CHECK(owner.budget.min_scale > 1.0);
    // бюджет снят - картинка возвращается
    owner.budget.triangles = 1000000000;
    for (int k = 0; k < 200; ++k)
    {
        owner.ask(view);
        fs = frame_of(owner, view).stats;
    }
    CHECK(owner.budget.grass == 1.0);
    CHECK(owner.budget.min_scale == 1.0);
    CHECK(fs.triangles == full.triangles);
    // трава выключена: её ячейки отпускаются и больше не просятся
    const std::size_t with_grass = owner.cells();
    view.grass = false;
    settle(owner, view, w.read);
    CHECK(owner.cells() == with_grass - 3); // трава и две ячейки дальней (mm17)
    CHECK(frame_of(owner, view).stats.instances < full.instances);
}

TEST_CASE("library owner: the selection is repeated only when there is a reason (mm6)")
{
    World w("xr_library_owner_reselect");
    MemorySink sink;
    lib::OwnerLimits limits;
    limits.reselect_asks = 12;
    lib::WorldOwner owner(w.index, w.materials, sink, limits);
    owner.budget.triangles = 1000000000;
    lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    REQUIRE(settle(owner, view, w.read).done);
    const lib::FrameStats still = frame_of(owner, view).stats;
    // камера стоит, ничего не пришло - отбора нет, заданий нет, картинка та же
    std::int64_t tick = owner.stream().tick();
    for (int k = 0; k < 5; ++k)
        CHECK(owner.ask(view).empty());
    CHECK(owner.stream().tick() == tick);
    CHECK(frame_of(owner, view).stats.triangles == still.triangles);
    // камера сдвинулась на шаг меньше порога - тоже нет; на метр - есть
    view.cam[0] += 0.2;
    owner.ask(view);
    CHECK(owner.stream().tick() == tick);
    view.cam[0] += 1.0;
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 1);
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 1);
    // сменилась настройка вида или ручка бюджета - отбор
    view.range = 140.0;
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 2);
    owner.budget.grass = 0.5;
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 3);
    owner.budget.grass = 1.0;
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 4);
    // и не реже раза в reselect_asks вызовов
    tick = owner.stream().tick();
    for (int k = 0; k < 11; ++k)
        owner.ask(view);
    CHECK(owner.stream().tick() == tick);
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 1);
    // что-то принято - следующий ask отбирает заново: камера далеко, приходят новые ячейки
    view = view_at(360.0, 20.0, 410.0, 100.0);
    std::vector<lib::LoadJob> jobs = owner.ask(view);
    REQUIRE_FALSE(jobs.empty());
    tick = owner.stream().tick();
    CHECK(owner.ask(view).empty()); // всё выдано, ничего не изменилось
    CHECK(owner.stream().tick() == tick);
    for (const lib::LoadJob& j : jobs)
        owner.accept(lib::run_job(j, w.read));
    owner.ask(view);
    CHECK(owner.stream().tick() == tick + 1);
}

TEST_CASE("library owner: how much may be in work follows the number of threads; a job says what it cost (mm6)")
{
    lib::OwnerLimits limits;
    limits.queue_for(6);
    CHECK(limits.models == 192);
    CHECK(limits.meshes == 192);
    CHECK(limits.cells == 96);
    CHECK(limits.textures == 48);
    CHECK(limits.max_requests == 192);
    limits.queue_for(1, 8); // меньше прежних пределов не становится
    CHECK(limits.models == 24);
    CHECK(limits.cells == 8);
    CHECK(limits.textures == 16);
    CHECK(limits.max_requests == 64);
    limits.queue_for(0);
    CHECK(limits.models == 32);

    World w("xr_library_owner_cost");
    lib::LoadJob job;
    job.kind = lib::LoadKind::Model;
    job.key = "aaaa000011112222";
    job.rel = lib::mesh_path(job.key);
    lib::LoadResult res = lib::run_job(job, w.read);
    REQUIRE(res.ok);
    CHECK(res.read_bytes > 1000); // файл модели читается целиком
    CHECK(res.ms >= 0.0);
    job.key = "dddd000011112222"; // файла нет - читать было нечего
    job.rel = lib::mesh_path(job.key);
    res = lib::run_job(job, w.read);
    CHECK_FALSE(res.ok);
    CHECK(res.read_bytes == 0);
}

TEST_CASE("library owner: every mesh level in the buffers is announced for ray tracing with its parts, and so is its leaving (mm16)")
{
    // вид части - по собственным материалам модели: у части без текстуры его решает имя материала
    lib::MeshPart part;
    part.texture = "t/wall_d";
    part.material = "m/MI_Water_Lake"; // текстура есть - имя материала ничего не решает
    part.kind = 1;
    CHECK(lib::part_kind(part) == 1);
    part.texture.clear();
    part.kind = 0;
    CHECK(lib::part_kind(part) == 2);
    part.material = "m/MI_Glass_Dirty";
    CHECK(lib::part_kind(part) == 2);
    part.material = "m/VFX_Fog_Card"; // такое не рисуется - и луч его не видит
    CHECK(lib::part_kind(part) == -1);
    part.material = "m/MI_Concrete";
    CHECK(lib::part_kind(part) == 0);
    // mm23: у пластины стекла две грани, у листа - одна; лампа без дна ближе к листу
    const float at[8][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 }, { 0, 0, 0.005f }, { 1, 0, 0.005f }, { 1, 1, 0.005f }, { 0, 1, 0.005f } };
    lib::MeshVertex v[8] = {};
    for (int k = 0; k < 8; ++k)
        std::copy(at[k], at[k] + 3, v[k].pos);
    const std::uint32_t plate[12] = { 0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6 };
    CHECK(lib::part_closed(v, plate, 12));
    CHECK_FALSE(lib::part_closed(v, plate, 6));
    CHECK_FALSE(lib::part_closed(v, plate, 9));
    CHECK_FALSE(lib::part_closed(v, plate, 0));
    CHECK(lib::geometry_id_mesh(3, 2) != lib::geometry_id_mesh(2, 3));
    CHECK(lib::geometry_id_mesh(0, 0) != lib::geometry_id_ground(0));
    CHECK(lib::geometry_id_mesh(0x7FFFFFFF, 7) != lib::geometry_id_ground(0x7FFFFFFF));

    World w("xr_library_owner_rt");
    MemorySink sink;
    lib::OwnerLimits limits;
    limits.vertices = 16;
    limits.vertices_most = 200; // всем уровням места не хватит: простаивающие будут уступать
    limits.indices = 16;
    limits.indices_most = 100000;
    limits.instances = 8;
    limits.instances_most = 100000;
    limits.idle_age = 0;
    limits.retry = 5;
    lib::WorldOwner owner(w.index, w.materials, sink, limits);
    owner.budget.triangles = 1000000000;

    // Всё, о чём сообщено и что не ушло, - ровно уровни моделей в буферах, на своих местах; всё нарисованное -
    // целая часть одной из этих сеток.
    const auto agree = [&](const Frame& f)
    {
        CHECK(sink.geometry_errors == 0);
        CHECK(sink.placed.size() == owner.meshes());
        std::size_t parts = 0;
        for (const auto& [id, p] : sink.placed)
        {
            const auto* mp = owner.mesh_place(static_cast<int>(id >> 8), static_cast<int>(id & 0xFFu));
            REQUIRE(mp);
            CHECK((*mp)[0] == p.v0);
            CHECK((*mp)[1] == p.nv);
            CHECK((*mp)[2] == p.i0);
            CHECK((*mp)[3] == p.ni);
            const std::vector<lib::MeshPart>& own = owner.stream().model_parts(static_cast<int>(id >> 8));
            for (const lib::GeometryPart& g : p.parts)
            {
                REQUIRE(g.part < own.size());
                CHECK(g.kind == lib::part_kind(own[g.part]));
            }
            parts += p.parts.size();
        }
        std::size_t untraced = 0;
        for (const lib::DrawCommand& c : f.commands)
        {
            bool found = false;
            for (const auto& [id, p] : sink.placed)
            {
                if (static_cast<std::int64_t>(p.v0) != c.base_vertex)
                    continue;
                for (const lib::GeometryPart& g : p.parts)
                    found = found || (p.i0 + g.first == c.first && g.count == c.count);
            }
            untraced += found ? 0u : 1u;
        }
        CHECK(untraced == 0);
        return parts;
    };
    // в данных теста есть модель с частью, которая в собственных материалах не рисуется (VFX), а с заменой материала
    // ячейки - рисуется: в структуре она есть, но непрозрачной не считается
    const auto hidden_own = [&]
    {
        std::size_t n = 0;
        for (const auto& [id, p] : sink.placed)
            for (const lib::GeometryPart& g : p.parts)
                n += g.kind < 0 ? 1u : 0u;
        return n;
    };

    const lib::OwnerView here = view_at(20.0, 6.0, 20.0, 100.0);
    settle(owner, here, w.read, 80);
    Frame f = frame_of(owner, here);
    REQUIRE(f.stats.commands > 20);
    CHECK(agree(f) >= owner.meshes()); // у каждой сетки хотя бы одна часть
    CHECK(hidden_own() > 0);
    CHECK(owner.meshes() > 3);
    const int placed_here = sink.placements;
    CHECK(placed_here >= static_cast<int>(owner.meshes()));

    // далеко отсюда: уровни прежних моделей уступают место - о каждом ушедшем сказано
    const lib::OwnerView there = view_at(360.0, 20.0, 410.0, 100.0);
    settle(owner, there, w.read, 80);
    f = frame_of(owner, there);
    CHECK(f.stats.commands > 0);
    agree(f);
    CHECK(sink.leavings > 0);
    CHECK(sink.placements > placed_here);
    CHECK(sink.placements - sink.leavings == static_cast<int>(owner.meshes()));

    // и обратно
    settle(owner, here, w.read, 80);
    f = frame_of(owner, here);
    agree(f);
    CHECK(sink.placements - sink.leavings == static_cast<int>(owner.meshes()));
    CHECK_FALSE(sink.overrun);
}
