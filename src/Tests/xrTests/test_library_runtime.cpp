// mm5 (doc/library_plan.md LW3b): мир библиотеки в работе (xrCore/common/LibraryRuntime.hpp) - где лежит библиотека и
// её миры, рабочие потоки чтения, приём готового по времени кадра, команды кадра.
//
// Рендер - память (library_owner_test_sink.h), мир - архив теста потока. Заголовки от xrCore не зависят - doctest
// напрямую, не tests.h.
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryRuntime.hpp"

#include "library_owner_test_sink.h"
#include "library_stream_test_data.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace lib = xray::library;
namespace sd = library_stream_test_data;
using library_owner_test::broken_commands;
using library_owner_test::MemorySink;
using library_owner_test::view_at;

namespace
{
// Проект мувимейкера во временной папке: <имя>/<имя>.smm и moviedata_<id> с архивом теста (мир "zone" в "extra/s2").
struct Project
{
    std::string root, file, data;

    explicit Project(const char* name)
    {
        const auto path = std::filesystem::temp_directory_path() / name;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path / "moviedata_ab12cd34", ec);
        root = lib::fs_utf8(path);
        file = root + "/film.smm";
        data = root + "/moviedata_ab12cd34";
        std::ofstream(lib::fs_path(file), std::ios::binary) << "{}";
        std::ofstream f(lib::fs_path(data + "/rawdata7.zstd"), std::ios::binary);
        f.write(reinterpret_cast<const char*>(sd::archive), static_cast<std::streamsize>(sizeof(sd::archive)));
    }

    ~Project()
    {
        std::error_code ec;
        std::filesystem::remove_all(lib::fs_path(root), ec);
    }

    lib::WorldPlace place() const
    {
        return { data, "extra/s2", "zone" };
    }
};

// Кадры идут, пока мир не успокоится (читать больше нечего). -> сколько кадров ушло; -1 - не успокоился
int run(lib::WorldRuntime& world, const lib::OwnerView& view, int max_steps = 4000)
{
    const double origin[3] = { 0.0, 0.0, 0.0 };
    for (int k = 0; k < max_steps; ++k)
    {
        world.step(view, nullptr, 0, origin);
        if (world.stats().settled)
            return k + 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return -1;
}
} // namespace

TEST_CASE("library runtime: the library and its worlds are found from what the user gave (mm5)")
{
    Project p("xr_library_runtime_find");
    // файл проекта, папка проекта, сама папка библиотеки - одно и то же место (разделители пути могут отличаться)
    const auto same = [&](const std::string& found)
    {
        std::error_code e;
        return !found.empty() && std::filesystem::equivalent(lib::fs_path(found), lib::fs_path(p.data), e);
    };
    CHECK(same(lib::library_dir(p.file)));
    CHECK(same(lib::library_dir(p.root)));
    CHECK(same(lib::library_dir(p.data)));
    CHECK(lib::library_dir(p.root + "/nothing").empty());
    std::vector<lib::WorldPlace> worlds = lib::find_worlds(p.data);
    REQUIRE(worlds.size() == 1);
    CHECK(worlds[0].dir == p.data);
    CHECK(worlds[0].prefix == "extra/s2");
    CHECK(worlds[0].world == "zone");
    // миры россыпью - в корне библиотеки и в наборе
    std::error_code ec;
    for (const char* rel : { "/rawdata/worlds/loose", "/rawdata/extra/pack/worlds/other", "/rawdata/extra/pack/worlds/empty" })
        std::filesystem::create_directories(lib::fs_path(p.data + rel), ec);
    std::ofstream(lib::fs_path(p.data + "/rawdata/worlds/loose/world.ltx")) << "[world]\n";
    std::ofstream(lib::fs_path(p.data + "/rawdata/extra/pack/worlds/other/world.ltx")) << "[world]\n";
    worlds = lib::find_worlds(p.data);
    REQUIRE(worlds.size() == 3); // папка без world.ltx - не мир
    CHECK(worlds[0].prefix.empty());
    CHECK(worlds[0].world == "loose");
    CHECK(worlds[1].prefix == "extra/pack");
    CHECK(worlds[1].world == "other");
    CHECK(worlds[2].prefix == "extra/s2");
    CHECK(lib::find_worlds(p.root + "/nothing").empty());
}

TEST_CASE("library runtime: a world opens, loads in its threads and settles to the picture of the stream fed directly (mm5)")
{
    Project p("xr_library_runtime_flight");
    MemorySink sink;
    lib::WorldRuntime world;
    std::string error;
    CHECK_FALSE(world.is_open());
    const double origin[3] = { 0.0, 0.0, 0.0 };
    const lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    CHECK(world.step(view, nullptr, 0, origin).commands == 0); // закрытый мир - пустой кадр
    REQUIRE(world.open(p.place(), sink, error));
    CHECK(error.empty());
    CHECK(world.is_open());
    world.owner().budget.triangles = 1000000000;
    CHECK(world.stats().cells_total == 14);
    const int steps = run(world, view);
    CHECK(steps > 2);
    const lib::RuntimeStats st = world.stats();
    CHECK(st.settled);
    CHECK(st.cells == 10);
    CHECK(st.in_work == 0);
    CHECK(st.waiting == 0);
    CHECK(st.ready == 0);
    CHECK(st.jobs == st.accepted);
    CHECK(st.refused == 0);
    CHECK(st.missing > 0); // у мира теста есть модель и текстуры без файлов
    CHECK(st.bytes > 10000);
    CHECK(st.read_bytes >= st.bytes / 2); // файлы читаются целиком
    CHECK(st.unpacked_bytes > 0);         // мир теста лежит в архиве
    CHECK(st.job_ms >= 0.0);
    CHECK(st.selects > 2);
    {
        // покой: камера стоит, кадры идут - отбор больше не делается
        const double still[3] = { 0.0, 0.0, 0.0 };
        for (int k = 0; k < 8; ++k)
            world.step(view, nullptr, 0, still);
        CHECK(world.stats().selects == st.selects);
        CHECK(world.stats().settled);
        CHECK(world.stats().frame.triangles == st.frame.triangles);
    }
    CHECK(st.levels > 3);
    CHECK_FALSE(sink.overrun);
    CHECK(st.frame.commands > 50);
    CHECK(world.commands().size() == st.frame.commands);
    CHECK(world.records().size() == st.frame.commands);
    CHECK_FALSE(world.runs().empty());
    CHECK(broken_commands(world.owner(), sink, world.commands()) == 0);

    // тот же мир без потоков: владелец, которому задания выполняют на месте
    {
        lib::Library library;
        REQUIRE(library.open(p.data, "extra/s2"));
        const lib::ReadFile read = [&](const std::string& rel, std::vector<std::uint8_t>& out)
        {
            return library.read(rel, out);
        };
        std::vector<std::uint8_t> ltx, cells, mats;
        REQUIRE(read("worlds/zone/world.ltx", ltx));
        REQUIRE(read("worlds/zone/cells.json", cells));
        REQUIRE(read("worlds/zone/materials.json", mats));
        const auto text = [](const std::vector<std::uint8_t>& d)
        {
            return std::string_view(reinterpret_cast<const char*>(d.data()), d.size());
        };
        lib::Manifest manifest;
        REQUIRE(lib::read_manifest(text(ltx), text(cells), manifest));
        lib::CellIndex index;
        index.build(manifest);
        lib::StreamMaterials materials;
        lib::read_materials(text(mats), materials);
        MemorySink plain_sink;
        lib::WorldOwner direct(index, materials, plain_sink);
        direct.budget.triangles = 1000000000;
        for (int round = 0; round < 60; ++round)
        {
            const std::vector<lib::LoadJob> jobs = direct.ask(view);
            if (jobs.empty())
                break;
            for (const lib::LoadJob& j : jobs)
                direct.accept(lib::run_job(j, read));
        }
        std::vector<lib::DrawCommand> commands;
        std::vector<lib::DrawRecord> records;
        std::vector<lib::DrawRun> runs;
        const lib::FrameStats fs = direct.frame(view.cam, nullptr, 0, origin, commands, records, runs);
        CHECK(fs.commands == st.frame.commands);
        CHECK(fs.instances == st.frame.instances);
        CHECK(fs.triangles == st.frame.triangles);
    }

    // камера ушла далеко и вернулась: ячейки отпущены и прочитаны заново
    const std::uint64_t jobs_before = world.stats().jobs;
    CHECK(run(world, view_at(360.0, 20.0, 410.0, 100.0)) > 0);
    CHECK(world.stats().cells < 8);
    CHECK(broken_commands(world.owner(), sink, world.commands()) == 0);
    CHECK(run(world, view) > 0);
    CHECK(world.stats().cells == 10);
    CHECK(world.stats().jobs > jobs_before);
    CHECK(world.stats().frame.commands == st.frame.commands);
    CHECK(world.stats().frame.triangles == st.frame.triangles);
    CHECK(broken_commands(world.owner(), sink, world.commands()) == 0);

    world.close();
    CHECK_FALSE(world.is_open());
    CHECK(world.commands().empty());
}

TEST_CASE("library runtime: no more is accepted in a frame than its time allows, and nothing is lost (mm5)")
{
    Project p("xr_library_runtime_budget");
    MemorySink sink;
    lib::WorldRuntime world;
    std::string error;
    lib::RuntimeOptions options;
    options.threads = 3;
    options.accept_ms = 0.0; // один результат за кадр
    REQUIRE(world.open(p.place(), sink, error, options));
    world.owner().budget.triangles = 1000000000;
    const lib::OwnerView view = view_at(20.0, 6.0, 20.0);
    const double origin[3] = { 0.0, 0.0, 0.0 };
    std::uint64_t before = 0;
    std::size_t most_ready = 0;
    int steps = 0;
    for (; steps < 4000 && !world.stats().settled; ++steps)
    {
        world.step(view, nullptr, 0, origin);
        CHECK(world.stats().accepted - before <= 1);
        before = world.stats().accepted;
        most_ready = (std::max)(most_ready, world.stats().ready);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(world.stats().settled);
    CHECK(most_ready > 0);                                              // готовое ждало своей очереди
    CHECK(static_cast<std::uint64_t>(steps) >= world.stats().accepted); // по одному за кадр
    CHECK(world.stats().jobs == world.stats().accepted);
    CHECK(world.stats().cells == 10);
    CHECK(broken_commands(world.owner(), sink, world.commands()) == 0);
}

TEST_CASE("library runtime: a world that is not there says so, and closing with work in flight is clean (mm5)")
{
    Project p("xr_library_runtime_close");
    MemorySink sink;
    lib::WorldRuntime world;
    std::string error;
    CHECK_FALSE(world.open({ p.root + "/nothing", "", "zone" }, sink, error));
    CHECK(error.find("no library folder") != std::string::npos);
    CHECK_FALSE(world.open({ p.data, "extra/s2", "elsewhere" }, sink, error));
    CHECK(error.find("no world 'elsewhere'") != std::string::npos);
    CHECK_FALSE(world.is_open());
    // закрытие, пока потоки читают: ни зависания, ни обращения к отпущенному
    const double origin[3] = { 0.0, 0.0, 0.0 };
    for (int k = 0; k < 20; ++k)
    {
        REQUIRE(world.open(p.place(), sink, error));
        for (int s = 0; s < k % 4; ++s)
            world.step(view_at(20.0, 6.0, 20.0), nullptr, 0, origin);
        world.close();
    }
    // и снова в работу после всего этого
    REQUIRE(world.open(p.place(), sink, error));
    CHECK(run(world, view_at(20.0, 6.0, 20.0)) > 0);
    CHECK(world.stats().cells == 10);
}

TEST_CASE("library runtime: the camera of the renderer gives the stream its pixel and its planes (mm5)")
{
    lib::RuntimeCamera cam;
    cam.tan_y = 0.5;
    cam.height = 1000.0;
    CHECK(lib::tan_pixel_of(cam) == doctest::Approx(0.001));
    cam.tan_x = 1.0;
    const auto planes = lib::planes_of(cam);
    // точка прямо перед камерой - внутри всех пяти, точка позади - нет
    const double ahead[3] = { 0.0, 0.0, 10.0 }, behind[3] = { 0.0, 0.0, -10.0 }, aside[3] = { 30.0, 0.0, 10.0 };
    const auto inside = [&](const double* p)
    {
        for (std::size_t k = 0; k < 5; ++k)
            if (planes[k * 4] * p[0] + planes[k * 4 + 1] * p[1] + planes[k * 4 + 2] * p[2] + planes[k * 4 + 3] < 0.0)
                return false;
        return true;
    };
    CHECK(inside(ahead));
    CHECK_FALSE(inside(behind));
    CHECK_FALSE(inside(aside));
}
