// mm5 (doc/library_plan.md LW3c): мир библиотеки в рендере (Engine/Render/xrRender/dg/dg_library.cpp) - команды
// консоли lw_*, кадр, строки состояния. Модуль не знает о движке, поэтому собирается и в тесты: камера - числами,
// лог - в список строк. Мир - архив теста потока в проекте мувимейкера во временной папке.
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryArchive.hpp"
#include "Engine/Render/xrRender/dg/dg_library.h"

#include "library_stream_test_data.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace lib = xray::library;
namespace lw = xray::render::lw;
namespace sd = library_stream_test_data;

namespace
{
std::vector<std::string> g_lines; // что модуль сказал бы в лог движка

void take_line(const char* text)
{
    g_lines.emplace_back(text);
}

// Есть ли строка с такими словами (первая - откуда искать).
bool said(const char* what, std::size_t from = 0)
{
    for (std::size_t k = from; k < g_lines.size(); ++k)
        if (g_lines[k].find(what) != std::string::npos)
            return true;
    return false;
}

struct Project
{
    std::string root;

    explicit Project(const char* name)
    {
        const auto path = std::filesystem::temp_directory_path() / name;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path / "moviedata_ab12cd34", ec);
        root = lib::fs_utf8(path);
        std::ofstream f(lib::fs_path(root + "/moviedata_ab12cd34/rawdata7.zstd"), std::ios::binary);
        f.write(reinterpret_cast<const char*>(sd::archive), static_cast<std::streamsize>(sizeof(sd::archive)));
    }

    ~Project()
    {
        lw::shutdown(); // закрыть архив до удаления папки
        std::error_code ec;
        std::filesystem::remove_all(lib::fs_path(root), ec);
    }
};

// Кадры с камерой в точке мира движка, пока модуль не скажет "settled". -> успокоился ли
bool frames_until_settled(float x, float y, float z, unsigned& frame, int max_frames = 4000)
{
    const std::size_t from = g_lines.size();
    for (int k = 0; k < max_frames; ++k)
    {
        lw::Camera cam;
        cam.pos[0] = x;
        cam.pos[1] = y;
        cam.pos[2] = z;
        cam.frame = ++frame;
        lw::frame(cam);
        if (said("[LW] settled", from))
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
} // namespace

TEST_CASE("library render: console commands open a world, frames load it, the log says what lies where (mm5)")
{
    Project p("xr_library_render_flight");
    g_lines.clear();
    lw::set_log(take_line);
    unsigned frame = 0;

    lw::frame(lw::Camera()); // без мира кадр ничего не делает и ничего не говорит
    CHECK(g_lines.empty());
    lw::command("stat", "");
    CHECK(said("no world is open"));
    lw::command("open", "");
    CHECK(said("! [LW] open: no path"));
    lw::command("open", (p.root + "/nothing").c_str());
    CHECK(said("! [LW] open: no library"));
    lw::command("open", ("\"" + p.root + "\" elsewhere").c_str());
    CHECK(said("! [LW] open: no world 'elsewhere'"));

    // путь в кавычках, название мира - в любом регистре
    std::size_t from = g_lines.size();
    lw::command("threads", "3");
    lw::command("queue", "16");
    CHECK(said("queue: up to 16 models and levels in work for each thread"));
    lw::command("open", ("\"" + p.root + "\" ZONE").c_str());
    CHECK(said("world 'zone' in part 'extra/s2'", from));
    CHECK(said("11 cells", from));
    CHECK(said("3 threads, in work at once up to 48 models, 48 levels, 24 cells", from));

    // начало координат движка стоит в точке (20, 0, 20) мира библиотеки: камера движка в (0, 6, 0) - это (20, 6, 20)
    lw::command("anchor", "20 0 20");
    CHECK(said("anchor: the engine's origin stands at (20.00, 0.00, 20.00)"));
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    from = g_lines.size();
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(said("settled 1; cells 8 of 11", from));
    CHECK(said("no room 0", from));
    CHECK(said("settled: files read", from));
    CHECK(said("thread-s; selections", from));
    CHECK(said("(unpacked from archives", from));
    CHECK(said("camera in the library (20.0, 6.0, 20.0), range 150", from));
    CHECK_FALSE(said("view commands 0,", from)); // что-то в кадре есть

    // дальше покой: строк нет, пока не спросят
    from = g_lines.size();
    for (int k = 0; k < 5; ++k)
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
    }
    CHECK(g_lines.size() == from);
    lw::command("stat", nullptr);
    CHECK(said("[LW] stat:", from));
    lw::command("log", "2");
    from = g_lines.size();
    for (int k = 0; k < 4; ++k)
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
    }
    CHECK(said("[LW] frame:", from));
    lw::command("log", "0");

    // камера ушла: мир читает заново и снова говорит, когда успокоился
    from = g_lines.size();
    REQUIRE(frames_until_settled(340.f, 20.f, 390.f, frame));
    CHECK_FALSE(said("cells 8 of 11", from));

    // трава выключена - её ячеек нет
    lw::command("grass", "0");
    from = g_lines.size();
    lw::command("anchor", "20 0 20"); // тот же якорь: повод сказать ещё раз, когда успокоится
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(said("cells 7 of 11", from));
    lw::command("grass", "1");

    lw::command("nonsense", "1 2 3");
    CHECK(said("! [LW] unknown command 'nonsense'"));
    from = g_lines.size();
    lw::command("close", "");
    CHECK(said("close: closed", from));
    lw::command("close", "");
    CHECK(said("no world was open", from));
    lw::set_log(nullptr);
}

TEST_CASE("library render: shutting down with reading in flight is clean, and the module works again after it (mm5)")
{
    Project p("xr_library_render_shutdown");
    g_lines.clear();
    lw::set_log(take_line);
    unsigned frame = 0;
    for (int k = 0; k < 12; ++k)
    {
        lw::command("open", p.root.c_str());
        for (int s = 0; s < k % 3; ++s)
        {
            lw::Camera cam;
            cam.pos[0] = 20.f;
            cam.pos[2] = 20.f;
            cam.frame = ++frame;
            lw::frame(cam);
        }
        lw::shutdown();
    }
    lw::command("open", p.root.c_str());
    lw::command("anchor", "0 0 0");
    CHECK(frames_until_settled(20.f, 6.f, 20.f, frame));
    lw::set_log(nullptr);
}
