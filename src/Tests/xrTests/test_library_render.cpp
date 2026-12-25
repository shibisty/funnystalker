// mm5 (doc/library_plan.md LW3c): мир библиотеки в рендере (Engine/Render/xrRender/dg/dg_library.cpp) - команды
// консоли lw_*, кадр, строки состояния. Модуль не знает о движке, поэтому собирается и в тесты: камера - числами,
// лог - в список строк. Мир - архив теста потока в проекте мувимейкера во временной папке.
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryArchive.hpp"
#include "Core/xrCore/common/LibraryRuntime.hpp"
#include "Engine/Render/xrRender/dg/dg_daylight.h"
#include "Engine/Render/xrRender/dg/dg_library.h"

#include "library_stream_test_data.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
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

namespace
{
// mm8: видеокарта в памяти - три буфера (вершины 24 байта, индексы 4, матрицы 48), как их держит dg_library_gpu.cpp
struct MemoryCard
{
    static constexpr std::uint32_t stride[3] = { 24, 4, 48 };
    std::vector<std::uint8_t> data[3];
    std::vector<bool> written[3];
    int resizes = 0, releases = 0, flushes = 0;

    struct Array // mm9: массив текстур
    {
        int format = 0;
        std::uint32_t width = 0, height = 0, mips = 0, layers = 0;
        std::vector<int> written; // сколько уровней записано в слой
    };

    std::vector<Array> arrays;
    std::uint64_t tex_outside = 0; // записей мимо массива или не того размера
    std::uint64_t outside = 0;     // записей мимо буфера
    bool refuse = false;           // буферы не создаются
};

MemoryCard g_card;

bool card_resize(int pool, std::uint32_t units)
{
    if (g_card.refuse)
        return false;
    ++g_card.resizes;
    g_card.data[pool].resize(static_cast<std::size_t>(units) * MemoryCard::stride[pool]); // прежнее остаётся на местах
    g_card.written[pool].resize(units, false);
    return true;
}

void card_write(int pool, std::uint32_t at, const void* data, std::uint32_t count)
{
    if (static_cast<std::size_t>(at) + count > g_card.written[pool].size())
    {
        ++g_card.outside;
        return;
    }
    std::memcpy(g_card.data[pool].data() + static_cast<std::size_t>(at) * MemoryCard::stride[pool], data,
        static_cast<std::size_t>(count) * MemoryCard::stride[pool]);
    for (std::uint32_t k = 0; k < count; ++k)
        g_card.written[pool][at + k] = true;
}

bool card_tex_array(int array, int format, std::uint32_t width, std::uint32_t height, std::uint32_t mips, std::uint32_t layers)
{
    if (g_card.refuse || array != static_cast<int>(g_card.arrays.size())) // номера идут подряд
        return false;
    MemoryCard::Array a;
    a.format = format;
    a.width = width;
    a.height = height;
    a.mips = mips;
    a.layers = layers;
    a.written.assign(layers, 0);
    g_card.arrays.push_back(a);
    return true;
}

void card_tex_write(int array, std::uint32_t layer, std::uint32_t mip, std::uint32_t width, std::uint32_t height, const void* data, std::uint32_t bytes)
{
    if (array < 0 || static_cast<std::size_t>(array) >= g_card.arrays.size())
    {
        ++g_card.tex_outside;
        return;
    }
    MemoryCard::Array& a = g_card.arrays[static_cast<std::size_t>(array)];
    const bool ok = data &&
        layer < a.layers &&
        mip < a.mips &&
        width == (a.width >> mip) &&
        height == (a.height >> mip) &&
        bytes == lib::bc_bytes(a.format, width, height) &&
        static_cast<int>(mip) == a.written[layer]; // уровни - по порядку
    if (!ok)
    {
        ++g_card.tex_outside;
        return;
    }
    ++a.written[layer];
}

void card_flush()
{
    ++g_card.flushes;
}

void card_release()
{
    ++g_card.releases;
    for (int pool = 0; pool < 3; ++pool)
    {
        g_card.data[pool].clear();
        g_card.written[pool].clear();
    }
    g_card.arrays.clear();
}

lw::Gpu card()
{
    lw::Gpu gpu;
    gpu.resize = card_resize;
    gpu.write = card_write;
    gpu.tex_array = card_tex_array;
    gpu.tex_write = card_tex_write;
    gpu.flush = card_flush;
    gpu.release = card_release;
    return gpu;
}

// Сколько вызовов читают то, чего в буферах видеокарты нет (индексы, вершины по ним, матрицы).
std::uint64_t broken_items(const lw::DrawFrame& f, std::uint64_t& triangles)
{
    std::uint64_t bad = 0;
    triangles = 0;
    for (const lw::DrawItem& it : f.items)
    {
        bool ok = it.count &&
            it.count % 3 == 0 &&
            it.instances &&
            it.base_vertex >= 0 &&
            static_cast<std::size_t>(it.first) + it.count <= g_card.written[1].size() &&
            static_cast<std::size_t>(it.base_instance) + it.instances <= g_card.written[2].size();
        for (std::uint32_t k = 0; ok && k < it.instances; ++k)
            ok = g_card.written[2][it.base_instance + k];
        for (std::uint32_t k = 0; ok && k < it.count; ++k)
        {
            std::uint32_t index = 0;
            ok = g_card.written[1][it.first + k];
            std::memcpy(&index, g_card.data[1].data() + static_cast<std::size_t>(it.first + k) * 4, 4);
            const std::size_t vertex = static_cast<std::size_t>(it.base_vertex) + index;
            ok = ok && vertex < g_card.written[0].size() && g_card.written[0][vertex];
        }
        bad += ok ? 0 : 1;
        triangles += static_cast<std::uint64_t>(it.count / 3) * it.instances;
    }
    return bad;
}
} // namespace

TEST_CASE("library render: with a video card connected the frame's calls read only what was put into its buffers (mm8)")
{
    Project p("xr_library_render_card");
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card());
    unsigned frame = 0;
    lw::DrawFrame f;
    CHECK_FALSE(lw::draw_frame(0, f)); // мира нет

    lw::command("open", p.root.c_str());
    CHECK(said("open: video card connected"));
    CHECK(g_card.resizes >= 3);
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(g_card.outside == 0);
    CHECK(g_card.flushes == static_cast<int>(frame)); // раз в кадр, после записей

    REQUIRE(lw::draw_frame(frame, f));
    CHECK_FALSE(f.items.empty());
    CHECK(f.cull == 0);
    std::uint64_t triangles = 0;
    CHECK(broken_items(f, triangles) == 0);
    CHECK(triangles > 0);
    bool solid = false, open_faces = false;
    for (const lw::DrawItem& it : f.items)
    {
        solid = solid || !it.two_sided;
        open_faces = open_faces || it.two_sided;
        CHECK(it.tint >= 0.f);
    }
    CHECK(solid);
    CHECK(open_faces); // в мире теста есть двустороннее (трава)
    // места - в координатах движка: якорь (20, 0, 20) вычтен из углов ячеек
    lw::DrawFrame moved;
    lw::command("anchor", "120 0 20");
    lw::Camera cam;
    cam.pos[0] = -100.f; // та же точка мира библиотеки
    cam.pos[1] = 6.f;
    cam.frame = ++frame;
    lw::frame(cam);
    REQUIRE(lw::draw_frame(frame, moved));
    REQUIRE(moved.items.size() == f.items.size());
    for (std::size_t k = 0; k < f.items.size(); ++k)
    {
        CHECK(moved.items[k].offset[0] == doctest::Approx(f.items[k].offset[0] - 100.f));
        CHECK(moved.items[k].offset[2] == doctest::Approx(f.items[k].offset[2]));
        CHECK(moved.items[k].base_instance == f.items[k].base_instance);
    }

    CHECK_FALSE(lw::draw_frame(frame + 1, f)); // кадра с таким номером не было
    lw::draw_done(frame, 7, 1234);
    std::size_t from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("draw 1, video card connected", from));
    CHECK(said("drawn in frame", from));
    CHECK(said("7 calls, 1234 triangles", from));

    lw::command("cull", "none");
    CHECK(said("cull: none"));
    lw::command("draw", "0");
    cam.frame = ++frame;
    lw::frame(cam);
    CHECK_FALSE(lw::draw_frame(frame, f));
    lw::command("draw", "1");
    cam.frame = ++frame;
    lw::frame(cam);
    REQUIRE(lw::draw_frame(frame, f));
    CHECK(f.cull == 2);
    lw::command("cull", "ccw");

    const int releases = g_card.releases;
    lw::command("close", "");
    CHECK(g_card.releases == releases + 1);
    CHECK_FALSE(lw::draw_frame(frame, f));

    // видеокарта не дала буферы: мир читается, как без неё, и говорит об этом; рисовать нечего
    g_card = MemoryCard();
    g_card.refuse = true;
    from = g_lines.size();
    lw::command("open", p.root.c_str());
    CHECK(said("its buffers were not made", from));
    REQUIRE(frames_until_settled(-100.f, 6.f, 0.f, frame));
    CHECK_FALSE(lw::draw_frame(frame, f));
    lw::command("stat", "");
    CHECK(said("video card buffers failed", from));

    lw::shutdown();
    lw::set_gpu(lw::Gpu()); // прочим тестам видеокарта не нужна
    lw::set_log(nullptr);
}

namespace
{
// DDS 16 x 16 в DXT1 или DXT5, один уровень: сплошной цвет, у DXT5 левая половина прозрачна.
std::vector<std::uint8_t> small_dds(bool alpha)
{
    std::vector<lib::Rgba> px(16 * 16);
    for (std::size_t i = 0; i < px.size(); ++i)
        px[i] = lib::Rgba{ 200, 120, 40, static_cast<std::uint8_t>(alpha && i % 16 < 8 ? 0 : 255) };
    std::vector<std::uint8_t> blocks, file(128, 0);
    lib::encode_level(alpha ? lib::TEX_BC3 : lib::TEX_BC1, px, 16, 16, blocks);
    std::memcpy(file.data(), "DDS ", 4);
    file[4] = 124;
    file[12] = file[16] = 16;
    file[28] = 1;
    file[76] = 32;
    file[80] = 4;
    std::memcpy(file.data() + 84, alpha ? "DXT5" : "DXT1", 4);
    file.insert(file.end(), blocks.begin(), blocks.end());
    return file;
}

// Положить файл россыпью поверх архива библиотеки (папка rawdata читается первой).
void put_loose(const Project& p, const std::string& prefix, const std::string& rel, const std::vector<std::uint8_t>& data)
{
    const std::string path = p.root + "/moviedata_ab12cd34/rawdata/" + prefix + rel;
    std::error_code ec;
    std::filesystem::create_directories(lib::fs_path(path).parent_path(), ec);
    std::ofstream f(lib::fs_path(path), std::ios::binary);
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}
} // namespace

TEST_CASE("library render: textures are made no bigger than asked and laid into arrays of the video card; calls name the array and the layer (mm9)")
{
    Project p("xr_library_render_textures");
    const std::vector<lib::WorldPlace> worlds = lib::find_worlds(lib::library_dir(p.root));
    REQUIRE_FALSE(worlds.empty());
    const std::string prefix = worlds[0].prefix.empty() ? std::string() : worlds[0].prefix + "/";
    // настоящие текстуры вместо файлов-пустышек мира теста: две без альфы, две с ней; пятая остаётся пустышкой
    put_loose(p, prefix, lib::texture_path("/t/wall"), small_dds(false));
    put_loose(p, prefix, lib::texture_path("/t/wood_ab"), small_dds(false));
    put_loose(p, prefix, lib::texture_path("/Game/_Stalker_2/T/Leaf#1f"), small_dds(true));
    put_loose(p, prefix, lib::texture_path("/t/grass_a"), small_dds(true));
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card());
    unsigned frame = 0;
    lw::command("tex", "8 64");
    CHECK(said("tex: side 8, up to 64 MB"));
    lw::command("accept", "4");
    CHECK(said("accept: up to 4.0 ms"));
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(g_card.outside == 0);
    CHECK(g_card.tex_outside == 0);

    // два вида массивов: BC1 и BC3, 8 x 8 с двумя уровнями; у каждого занятого слоя записаны оба уровня
    REQUIRE(g_card.arrays.size() == 2);
    int formats = 0, layers_written = 0;
    for (const MemoryCard::Array& a : g_card.arrays)
    {
        formats |= a.format == lib::TEX_BC1 ? 1 : a.format == lib::TEX_BC3 ? 2 : 4;
        CHECK(a.width == 8);
        CHECK(a.height == 8);
        CHECK(a.mips == 2);
        CHECK(a.layers == 8);
        for (int n : a.written)
        {
            CHECK((n == 0 || n == 2));
            layers_written += n == 2 ? 1 : 0;
        }
    }
    CHECK(formats == 3);
    CHECK(layers_written == 4);

    lw::DrawFrame f;
    REQUIRE(lw::draw_frame(frame, f));
    std::size_t textured = 0, cut = 0;
    for (const lw::DrawItem& it : f.items)
    {
        if (it.array < 0)
            continue;
        ++textured;
        REQUIRE(static_cast<std::size_t>(it.array) < g_card.arrays.size());
        const MemoryCard::Array& a = g_card.arrays[static_cast<std::size_t>(it.array)];
        REQUIRE(it.layer >= 0.f);
        REQUIRE(static_cast<std::size_t>(it.layer) < a.written.size());
        CHECK(a.written[static_cast<std::size_t>(it.layer)] == 2); // вызов смотрит в записанный слой
        if (it.alpha > 0.f)
        {
            ++cut;
            CHECK(a.format == lib::TEX_BC3); // вырезаемое по альфе - из массива с альфой
            CHECK(it.two_sided);
        }
    }
    CHECK(textured > 0);
    CHECK(cut > 0);
    CHECK(textured < f.items.size());      // у части материалов текстуры нет: цвет по виду материала
    for (const lw::DrawItem& it : f.items) // mm10: вырезаемое рисуется только со своей текстурой
        CHECK((it.alpha == 0.f || it.array >= 0));
    std::size_t from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("textures side 8: 4 in 2 arrays", from));
    CHECK(said("accept share 4.0 ms", from));

    // без текстур: их файлы не читаются, массивов нет
    const int releases = g_card.releases;
    lw::command("tex", "0");
    lw::command("open", p.root.c_str());
    CHECK(g_card.releases == releases + 1);
    CHECK(g_card.arrays.empty());
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(g_card.arrays.empty());
    REQUIRE(lw::draw_frame(frame, f));
    for (const lw::DrawItem& it : f.items)
    {
        CHECK(it.array < 0);
        CHECK(it.alpha == 0.f); // и вырезаемого без текстур в кадре нет
    }
    from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("textures side 0: 0 in 0 arrays", from));

    lw::command("tex", "512 1024"); // как было - прочим тестам
    lw::command("accept", "2");
    lw::shutdown();
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: an open, drawn world is the location - the game level under it is not to be drawn (mm11)")
{
    Project p("xr_library_render_level");
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    CHECK_FALSE(lw::level_hidden()); // мира нет

    // без видеокарты мир только считается: уровень игры остаётся в кадре
    lw::command("open", p.root.c_str());
    CHECK_FALSE(lw::level_hidden());
    lw::command("close", "");

    lw::set_gpu(card());
    lw::command("level", "");
    CHECK(said("level: 0"));
    CHECK_FALSE(lw::level_hidden()); // мир закрыт
    lw::command("open", p.root.c_str());
    CHECK(lw::level_hidden());
    std::size_t from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("game level not drawn", from));

    lw::command("level", "1"); // уровень игры и мир вместе
    CHECK(said("level: 1"));
    CHECK_FALSE(lw::level_hidden());
    from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("game level drawn", from));
    lw::command("level", "0");
    CHECK(lw::level_hidden());

    lw::command("draw", "0"); // мир не рисуется - не прятать и уровень
    CHECK_FALSE(lw::level_hidden());
    lw::command("draw", "1");
    CHECK(lw::level_hidden());

    unsigned frame = 0;
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(lw::level_hidden());

    lw::command("close", "");
    CHECK_FALSE(lw::level_hidden());
    lw::command("open", p.root.c_str());
    CHECK(lw::level_hidden());
    lw::shutdown();
    CHECK_FALSE(lw::level_hidden());
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: the world's ground goes into the frame's calls with the models and lw_ground switches it (mm12)")
{
    Project p("xr_library_render_ground");
    // плитки земли россыпью в библиотеке проекта: 4 x 4 плитки по 10 м под миром теста, ровные, на высоте 5 м
    const auto put32 = [](std::string& out, std::uint32_t v)
    {
        for (int k = 0; k < 4; ++k)
            out.push_back(static_cast<char>(static_cast<std::uint8_t>(v >> (8 * k))));
    };
    const std::string folder = p.root + "/moviedata_ab12cd34/rawdata/extra/s2/worlds/zone/terrain";
    std::error_code ec;
    std::filesystem::create_directories(lib::fs_path(folder), ec);
    for (int bx = 0; bx < 40; bx += 10)
        for (int by = 0; by < 40; by += 10)
        {
            const std::string head = "{\"magic\":\"SMWT\",\"version\":0,\"bx\":" +
                std::to_string(bx) +
                ",\"by\":" +
                std::to_string(by) +
                ",\"quads\":10,\"origin\":[" +
                std::to_string(by) +
                ".0,0.0," +
                std::to_string(bx) +
                ".0],\"ax\":[0.0,0.0,1.0],\"ay\":[1.0,0.0,0.0],\"up\":[0.0,1.0,0.0],\"scale\":0.0078125,\"bias\":-256.0}";
            std::string file;
            put32(file, lib::LW_HEAD);
            put32(file, static_cast<std::uint32_t>(head.size()));
            file += head;
            put32(file, lib::LW_PLACEMENTS);
            put32(file, 11 * 11 * 2);
            const std::uint32_t raw = (5 + 256) * 128; // высота 5 м в единицах файла
            for (int k = 0; k < 11 * 11; ++k)
                for (int b = 0; b < 2; ++b)
                    file.push_back(static_cast<char>(static_cast<std::uint8_t>(raw >> (8 * b))));
            std::ofstream f(lib::fs_path(folder + "/X" + std::to_string(bx) + "Y" + std::to_string(by) + ".hf"), std::ios::binary);
            f.write(file.data(), static_cast<std::streamsize>(file.size()));
        }
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card());
    unsigned frame = 0;
    lw::command("ground", "1 300");
    CHECK(said("ground: 1, within 300 m"));
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(g_card.outside == 0);

    // плитка шага 1: 10 x 10 клеток по два треугольника и юбка (4 края x 10 полос x 4) - 360 треугольников
    const auto tiles_in = [](const lw::DrawFrame& f)
    {
        std::size_t n = 0;
        for (const lw::DrawItem& it : f.items)
            n += (it.count == 360u * 3u && it.instances == 1 && static_cast<int>(it.tint) == lib::TINT_GROUND && !it.two_sided) ? 1u : 0u;
        return n;
    };
    lw::DrawFrame f;
    REQUIRE(lw::draw_frame(frame, f));
    const std::size_t seen = tiles_in(f); // те из шестнадцати, что перед камерой
    CHECK(seen >= 4);
    CHECK(seen <= 16);
    CHECK(f.items.size() > seen); // и модели мира тут же
    std::uint64_t triangles = 0;
    CHECK(broken_items(f, triangles) == 0);
    for (const lw::DrawItem& it : f.items)
        if (it.count == 360u * 3u && it.instances == 1)
        {
            CHECK(it.array == -1);        // карты цвета в мире теста нет: земля ровным цветом
            CHECK(it.offset[0] >= -20.f); // углы плиток 0..30 минус якорь 20
            CHECK(it.offset[0] <= 10.f);
        }
    std::size_t from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("ground 1 within 300 m: tiles 16 of 16 in the buffers", from));
    CHECK(said(("in the frame " + std::to_string(seen) + " tiles, " + std::to_string(seen * 360) + " triangles").c_str(), from));

    // mm13: плитка в кадре помечена как земля и несёт то, что нужно её шейдеру; масок в мире теста нет - без слоёв
    std::size_t marked = 0;
    for (const lw::DrawItem& it : f.items)
    {
        if (!it.ground)
            continue;
        ++marked;
        CHECK(it.count == 360u * 3u);
        CHECK(it.guv[2] > 0.f); // прирост места на карте цвета на метр
        CHECK(it.guv[3] > 0.f);
        CHECK(it.gdetail_array == -1);
    }
    CHECK(marked == seen);
    CHECK(f.ground_contrast == doctest::Approx(3.0));
    CHECK(f.ground_bump == doctest::Approx(0.035));
    lw::command("gdetail", "0 2.5 0.05");
    CHECK(said("gdetail: 0, contrast 2.50, relief 0.050"));
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
    }
    REQUIRE(lw::draw_frame(frame, f));
    CHECK(f.ground_contrast == doctest::Approx(2.5));
    CHECK(f.ground_bump == doctest::Approx(0.05));
    from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("layers 0: tiles with a mask 0, layer textures 0 of 0", from));
    lw::command("gdetail", "1 3 0.035"); // как было
    CHECK(said("gdetail: 1, contrast 3.00, relief 0.035"));

    lw::command("ground", "0");
    CHECK(said("ground: 0, within 300 m"));
    for (int k = 0; k < 3; ++k)
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
    }
    REQUIRE(lw::draw_frame(frame, f));
    CHECK(tiles_in(f) == 0);
    CHECK_FALSE(f.items.empty());
    CHECK(broken_items(f, triangles) == 0);
    from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("ground 0 within 300 m: tiles 0 of 16 in the buffers", from));

    lw::command("ground", "1");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    REQUIRE(lw::draw_frame(frame, f));
    CHECK(tiles_in(f) == seen);
    CHECK(broken_items(f, triangles) == 0);
    CHECK(g_card.outside == 0);
    lw::command("ground", "1 640"); // как было
    lw::shutdown();
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: the list for a sun shadow cascade is the same selection cut by the cascade's planes, without the translucent (mm14)")
{
    Project p("xr_library_render_shadow");
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    CHECK_FALSE(lw::shadow_wanted()); // мира нет
    lw::set_gpu(card());
    unsigned frame = 0;
    lw::command("open", p.root.c_str());
    CHECK(lw::shadow_wanted());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    lw::DrawFrame f, all, none, half;
    REQUIRE(lw::draw_frame(frame, f));

    // плоскости - как у пирамиды движка: нормаль наружу, внутри n . x + d <= 0
    const float everything[4] = { 0.f, 1.f, 0.f, -1000000.f }; // всё, что ниже миллиона метров
    REQUIRE(lw::shadow_frame(frame, everything, 1, all));
    std::uint64_t triangles = 0;
    CHECK(broken_items(all, triangles) == 0);
    CHECK(triangles > 0);
    // список без пирамиды камеры не меньше кадра камеры, из которого убрано полупрозрачное (в мире теста - вода)
    std::size_t solid_in_frame = 0;
    for (const lw::DrawItem& it : f.items)
        solid_in_frame += static_cast<int>(it.tint) == lib::TINT_WATER ? 0u : 1u;
    CHECK(all.items.size() >= solid_in_frame);
    for (const lw::DrawItem& it : all.items)
        CHECK(static_cast<int>(it.tint) != lib::TINT_WATER);
    const float nothing[4] = { 0.f, 1.f, 0.f, 1000000.f }; // ниже минус миллиона метров ничего нет
    CHECK_FALSE(lw::shadow_frame(frame, nothing, 1, none));
    CHECK(none.items.empty());
    // половина мира: x движка <= 0 - углы ячеек нарисованного не правее шара группы
    const float left[4] = { 1.f, 0.f, 0.f, 0.f };
    REQUIRE(lw::shadow_frame(frame, left, 1, half));
    CHECK(half.items.size() < all.items.size());
    CHECK(broken_items(half, triangles) == 0);
    CHECK_FALSE(lw::shadow_frame(frame + 1, everything, 1, none)); // не тот кадр
    CHECK_FALSE(lw::shadow_frame(frame, nullptr, 0, none));

    // кадр камеры от списков теней не меняется
    lw::DrawFrame again;
    REQUIRE(lw::draw_frame(frame, again));
    CHECK(again.items.size() == f.items.size());

    // сколько ушло в карты тени - в строке состояния, по спискам кадра
    lw::shadow_done(frame, 5, 20);
    lw::shadow_done(frame, 2, 10);
    std::size_t from = g_lines.size();
    lw::command("stat", "");
    CHECK(said(("shadow 1: in frame " + std::to_string(frame) + " - 2 lists, 7 calls, 30 triangles").c_str(), from));

    lw::command("shadow", "0");
    CHECK(said("shadow: 0"));
    CHECK_FALSE(lw::shadow_wanted());
    CHECK_FALSE(lw::shadow_frame(frame, everything, 1, none));
    lw::command("shadow", "1");
    CHECK(lw::shadow_wanted());
    lw::command("draw", "0"); // мир не рисуется - и теней от него нет
    CHECK_FALSE(lw::shadow_wanted());
    lw::command("draw", "1");
    CHECK(lw::shadow_wanted());
    lw::command("close", "");
    CHECK_FALSE(lw::shadow_wanted());
    lw::shutdown();
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: one step a frame number; cascade lists asked from other threads while frames load the world (mm14)")
{
    // Так рисует движок: задачи каскадов солнца идут рабочими потоками, пока главный поток ведёт кадр. Список каскада
    // отдаётся только для кадра, чей шаг уже прошёл, и называет только то, что к этому шагу лежит в буферах.
    Project p("xr_library_render_threads");
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card());
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    const float everything[4] = { 0.f, 1.f, 0.f, -1000000.f };

    std::atomic<unsigned> now{ 0 }; // номер кадра, чей шаг закончен
    std::atomic<bool> stop{ false };
    std::atomic<std::uint64_t> asked{ 0 }, given{ 0 }, early_given{ 0 };
    std::mutex kept_guard;
    std::vector<lw::DrawFrame> kept; // списки, взятые посреди загрузки, - проверяются после неё
    const auto cascade = [&]()
    {
        std::uint64_t mine = 0;
        while (!stop.load(std::memory_order_acquire))
        {
            const unsigned n = now.load(std::memory_order_acquire);
            lw::DrawFrame list;
            ++asked;
            if (lw::shadow_frame(n, everything, 1, list))
            {
                ++given;
                lw::shadow_done(n, static_cast<std::uint32_t>(list.items.size()), 0);
                if (++mine % 8 == 1)
                {
                    std::lock_guard<std::mutex> lock(kept_guard);
                    if (kept.size() < 64)
                        kept.push_back(std::move(list));
                }
            }
            // список кадра, шага которого ещё не было, не отдаётся никогда
            lw::DrawFrame early;
            if (lw::shadow_frame(n + 1000000u, everything, 1, early))
                ++early_given;
        }
    };
    std::thread first(cascade), second(cascade);

    unsigned frame = 0;
    bool settled = false;
    lw::DrawFrame f;
    for (int k = 0; k < 4000 && !settled; ++k)
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
        now.store(frame, std::memory_order_release);
        if (lw::draw_frame(frame, f))
            lw::draw_done(frame, static_cast<std::uint32_t>(f.items.size()), 0);
        settled = said("[LW] settled");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // ещё немного кадров уже загруженного мира - потоки берут списки и после загрузки
    for (int k = 0; k < 20; ++k)
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
        now.store(frame, std::memory_order_release);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    stop.store(true, std::memory_order_release);
    first.join();
    second.join();
    REQUIRE(settled);
    CHECK(asked.load() > 0);
    CHECK(given.load() > 0);
    CHECK(early_given.load() == 0);
    CHECK(g_card.outside == 0);
    REQUIRE_FALSE(kept.empty());
    // камера стояла на месте - ничего не выгружалось: всё, что называли списки посреди загрузки, лежит в буферах
    std::uint64_t triangles = 0, bad = 0;
    for (const lw::DrawFrame& list : kept)
        bad += broken_items(list, triangles);
    CHECK(bad == 0);

    // шаг - один на номер кадра: движок зовёт кадр дважды (до задач каскадов и в начале рисования)
    const int flushes = g_card.flushes;
    lw::Camera cam;
    cam.pos[1] = 6.f;
    cam.frame = frame;
    lw::frame(cam);
    CHECK(g_card.flushes == flushes);
    cam.frame = ++frame;
    lw::frame(cam);
    CHECK(g_card.flushes == flushes + 1);
    lw::frame(cam);
    lw::frame(cam);
    CHECK(g_card.flushes == flushes + 1);
    lw::DrawFrame list;
    CHECK(lw::shadow_frame(frame, everything, 1, list));
    CHECK_FALSE(lw::shadow_frame(frame + 1, everything, 1, list)); // шага этого кадра ещё не было

    lw::shutdown();
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

// mm15: свет дня под облачностью (dg/dg_daylight.h) - только арифметика, без мира библиотеки. Имя начинается с
// library, чтобы случай шёл в обычном прогоне stand_build.bat tests -run "library*"
TEST_CASE("library render: daylight - under solid cloud the sky is lit by the sun of the hour, not by the sun of the weather key (mm15)")
{
    namespace dl = xray::render::daylight;
    const float noon = 0.53f; // синус высоты солнца: 32 градуса, утро стенда
    // ясный ключ погоды игры при этой высоте - 0,84: кривая подобрана по нему
    CHECK(dl::sun_clear(noon) == doctest::Approx(0.84f).epsilon(0.02));
    CHECK(dl::sun_clear(0.9f) > dl::sun_clear(noon));
    CHECK(dl::sun_clear(0.1f) < 0.5f * dl::sun_clear(noon));
    CHECK(dl::sun_clear(0.f) < 0.01f);
    CHECK(dl::sun_clear(-0.5f) < 0.01f);

    // ясная погода (покрытие ниже порога): ничего не меняется, каким бы ни было солнце ключа
    for (const float key : { 0.f, 0.3f, 0.84f, 1.5f })
    {
        const dl::Light l = dl::solve(1.f, 0.3f, key, noon, 0.25f, 0.f);
        CHECK(l.over == 0.f);
        CHECK(l.air == 1.f);
        CHECK(l.gain == 1.f);
    }

    // дождь днём: солнце ключа 0. Облака освещены солнцем ясного дня, воздух под слоем - его долей
    const dl::Light rain = dl::solve(1.f, 0.3f, 0.f, noon, 0.85f, 0.8f);
    CHECK(rain.over == 1.f);
    CHECK(rain.sun_cloud == doctest::Approx(dl::sun_clear(noon)));
    CHECK(rain.sun_air == doctest::Approx(0.3f * dl::sun_clear(noon)));
    CHECK(rain.air == doctest::Approx(rain.sun_air / 0.05f)); // было: нижний предел 0,05
    CHECK(rain.gain == doctest::Approx(1.f / 0.3f));
    CHECK(rain.air * rain.gain * 0.05f == doctest::Approx(dl::sun_clear(noon))); // вместе - солнце ясного дня
    // вполовину облачно - оба множителя посередине по степени: вместе корень из полного
    const dl::Light half = dl::solve(1.f, 0.3f, 0.f, noon, 0.55f, 0.f);
    CHECK(half.over == doctest::Approx(0.5f));
    CHECK(half.air * half.gain == doctest::Approx(std::sqrt(rain.air * rain.gain)));
    CHECK(half.gain == doctest::Approx(std::sqrt(rain.gain)));
    // доля света дня работает как облачность: половина доли при сплошной облачности - то же
    const dl::Light part = dl::solve(0.5f, 0.3f, 0.f, noon, 0.85f, 0.8f);
    CHECK(part.gain == doctest::Approx(half.gain));
    CHECK(part.air == doctest::Approx(half.air));

    // настройка 0 - как было: всё от солнца ключа
    const dl::Light off = dl::solve(0.f, 0.3f, 0.f, noon, 0.85f, 0.8f);
    CHECK(off.air == 1.f);
    CHECK(off.gain == 1.f);

    // ночь и сумерки: солнце под горизонтом - ничего не добавляется (свет луны остаётся за ключом)
    for (const float h : { -0.9f, -0.2f, -0.02f })
    {
        const dl::Light night = dl::solve(1.f, 0.3f, 0.f, h, 0.85f, 0.8f);
        CHECK(night.air == 1.f);
        CHECK(night.gain == 1.f);
    }

    // только вверх: ключ ярче ясного дня не гасится; ключ ярче доли воздуха - воздух прежний, облака ярче
    const dl::Light bright = dl::solve(1.f, 0.3f, 1.5f, noon, 0.85f, 0.f);
    CHECK(bright.air == 1.f);
    CHECK(bright.gain == 1.f);
    const dl::Light cloudy = dl::solve(1.f, 0.3f, 0.4f, noon, 0.85f, 0.f);
    CHECK(cloudy.air == 1.f);
    CHECK(cloudy.gain == doctest::Approx(dl::sun_clear(noon) / 0.4f));

    // по мере облачности - плавно и не убывая; свет облаков не меньше воздуха и не больше предела
    float air = 1.f, gain = 1.f;
    for (int k = 0; k <= 100; ++k)
    {
        const float cover = float(k) * 0.01f;
        const dl::Light l = dl::solve(1.f, 0.3f, 0.f, noon, cover, 0.f);
        CHECK(l.air >= air);
        CHECK(l.gain >= gain);
        CHECK(l.air <= air * 1.08f); // без скачков: шаг покрытия 0,01 - не больше нескольких процентов
        CHECK(l.gain <= gain * 1.08f);
        CHECK(l.gain <= 32.f);
        air = l.air, gain = l.gain;
    }
    // доля воздуха 0: воздух остаётся на нижнем пределе, весь свет дня - облакам; предел множителя держится
    const dl::Light none = dl::solve(1.f, 0.f, 0.f, 1.f, 1.f, 1.f);
    CHECK(none.air == 1.f);
    CHECK(none.gain == doctest::Approx(dl::sun_clear(1.f) / 0.05f));
    CHECK(none.gain <= 32.f);

    // кадр: смена настроек и прыжок света облаков сбрасывают кеш неба, плавный ход - нет
    CHECK(dl::frame(1.f, 0.3f, 0.f, noon, 0.25f, 0.f, 0.15f, 1.f).reset); // первый кадр: настройки новые
    CHECK_FALSE(dl::frame(1.f, 0.3f, 0.f, noon, 0.25f, 0.f, 0.15f, 1.f).reset);
    CHECK(dl::frame(1.f, 0.3f, 0.f, noon, 0.25f, 0.f, 0.3f, 1.f).reset); // dg_clouds_floor
    CHECK_FALSE(dl::frame(1.f, 0.3f, 0.f, noon, 0.25f, 0.f, 0.3f, 1.f).reset);
    CHECK(dl::frame(1.f, 0.3f, 0.f, noon, 0.25f, 0.f, 0.3f, 0.f).reset);  // dg_clouds_tone
    CHECK(dl::frame(1.f, 0.5f, 0.f, noon, 0.25f, 0.f, 0.3f, 0.f).reset);  // dg_clouds_under
    CHECK(dl::frame(0.5f, 0.5f, 0.f, noon, 0.25f, 0.f, 0.3f, 0.f).reset); // dg_clouds_day
    CHECK_FALSE(dl::frame(0.5f, 0.5f, 0.f, noon, 0.25f, 0.f, 0.3f, 0.f).reset);
    CHECK(dl::frame(1.f, 0.3f, 0.f, noon, 0.25f, 0.f, 0.15f, 1.f).reset);
    // погода сменилась разом (стенд: set_weather) - свет облаков прыгнул
    CHECK(dl::frame(1.f, 0.3f, 0.f, noon, 0.85f, 0.8f, 0.15f, 1.f).reset);
    CHECK(dl::last().gain == doctest::Approx(1.f / 0.3f));
    CHECK_FALSE(dl::frame(1.f, 0.3f, 0.f, noon, 0.85f, 0.8f, 0.15f, 1.f).reset);
    // погода расходится (покрытие по сотой за кадр - в игре в сотни раз медленнее) - кеш живёт
    int resets = 0;
    for (int k = 85; k >= 25; --k)
        resets += dl::frame(1.f, 0.3f, 0.f, noon, float(k) * 0.01f, 0.f, 0.15f, 1.f).reset ? 1 : 0;
    CHECK(resets == 0);
    CHECK(dl::last().gain == 1.f);
}
