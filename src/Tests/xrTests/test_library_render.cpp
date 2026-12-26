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
#include <map>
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
    CHECK(said("14 cells", from));
    CHECK(said("3 threads, in work at once up to 48 models, 48 levels, 24 cells", from));

    // начало координат движка стоит в точке (20, 0, 20) мира библиотеки: камера движка в (0, 6, 0) - это (20, 6, 20)
    lw::command("anchor", "20 0 20");
    CHECK(said("anchor: the engine's origin stands at (20.00, 0.00, 20.00)"));
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    from = g_lines.size();
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(said("settled 1; cells 10 of 14", from));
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
    CHECK_FALSE(said("cells 10 of 14", from));

    // трава выключена - её ячеек нет
    lw::command("grass", "0");
    from = g_lines.size();
    lw::command("anchor", "20 0 20"); // тот же якорь: повод сказать ещё раз, когда успокоится
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(said("cells 7 of 14", from));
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

    // mm16: структуры ускорения сеток
    struct Blas
    {
        std::uint32_t v0 = 0, nv = 0;
        std::vector<std::uint32_t> parts; // тройки: первый индекс, индексов, непрозрачная ли
        std::uint64_t triangles = 0;
    };

    std::map<std::uint64_t, Blas> blas;
    unsigned rt_caps = 3;                                  // трассировка и лучи из любого шейдера
    std::uint64_t rt_builds = 0, rt_drops = 0, rt_bad = 0; // rt_bad - построений из того, чего в буферах нет, и лишних вызовов
    std::uint64_t step_triangles = 0, step_builds = 0;     // с прошлого flush
    std::uint64_t step_most = 0;                           // наибольшее число треугольников шага, в котором сеток больше одной
    std::uint32_t step_room = 0xFFFFFFFFu;                 // сколько построений берёт шаг (дальше - "в следующем шаге")
    std::uint64_t rt_later = 0;                            // сколько раз так ответили
    bool rt_fail = false;                                  // построение не удаётся

    // mm19: общая сцена для лучей
    bool scene = false, scene_fail = false;
    std::vector<lw::RtGroup> groups;
    std::vector<lw::RtRow> rows;
    std::vector<lw::RtGround> grounds;
    std::vector<lw::MaterialRow> looks; // mm21
    std::uint32_t instances = 0;
    std::uint64_t scene_builds = 0, scene_asked = 0, scene_drops = 0, scene_bad = 0; // scene_bad - сцен из того, чего на видеокарте нет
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
    if (g_card.step_builds > 1 && g_card.step_triangles > g_card.step_most)
        g_card.step_most = g_card.step_triangles;
    g_card.step_triangles = g_card.step_builds = 0;
}

// mm16: трассировка лучей
unsigned card_rt_caps(std::uint32_t* limits)
{
    if (limits)
    {
        limits[0] = 1u << 24;
        limits[1] = 1u << 29;
        limits[2] = 1u << 24;
    }
    return g_card.rt_caps;
}

int card_blas_build(std::uint64_t id, std::uint32_t v0, std::uint32_t nv, const std::uint32_t* parts, std::uint32_t count, std::uint64_t* bytes)
{
    bytes[0] = bytes[1] = 0;
    if (!(g_card.rt_caps & 1u) || !parts || !count || !nv || g_card.blas.count(id))
    {
        ++g_card.rt_bad; // без трассировки, пустая или уже построенная сетка
        return 0;
    }
    if (g_card.rt_fail)
        return 0;
    if (g_card.step_builds >= g_card.step_room)
    {
        ++g_card.rt_later;
        return -1;
    }
    MemoryCard::Blas b;
    b.v0 = v0;
    b.nv = nv;
    bool ok = static_cast<std::size_t>(v0) + nv <= g_card.written[0].size();
    for (std::uint32_t k = 0; ok && k < nv; ++k)
        ok = g_card.written[0][v0 + k];
    for (std::uint32_t p = 0; ok && p < count; ++p)
    {
        const std::uint32_t first = parts[p * 3], n = parts[p * 3 + 1];
        ok = n >= 3 && n % 3 == 0 && parts[p * 3 + 2] <= 2 && static_cast<std::size_t>(first) + n <= g_card.written[1].size();
        for (std::uint32_t k = 0; ok && k < n; ++k)
        {
            std::uint32_t index = 0;
            ok = g_card.written[1][first + k];
            std::memcpy(&index, g_card.data[1].data() + static_cast<std::size_t>(first + k) * 4, 4);
            ok = ok && index < nv; // индексы считают вершины от v0
        }
        b.triangles += n / 3;
    }
    if (!ok)
    {
        ++g_card.rt_bad;
        return 0;
    }
    b.parts.assign(parts, parts + static_cast<std::size_t>(count) * 3);
    bytes[0] = b.triangles * 64 + 1024;            // как будто столько занимает структура
    bytes[1] = (bytes[0] + 65535) / 65536 * 65536; // а держит видеокарта под неё целыми страницами по 64 КБ
    g_card.step_triangles += b.triangles;
    ++g_card.step_builds;
    ++g_card.rt_builds;
    g_card.blas[id] = b;
    return 1;
}

void card_blas_drop(std::uint64_t id)
{
    if (g_card.blas.erase(id))
        ++g_card.rt_drops;
    else
        ++g_card.rt_bad; // отпускают то, чего не строили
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
    g_card.blas.clear();
    g_card.scene = false;
}

// mm19: сцена собирается только из того, что есть: структуры сеток построены, матрицы записаны, строка материала - на
// каждую часть структуры и о той же части, номера расстановок - подряд. И свойства экземпляра не спорят с его строками.
bool scene_is_right(const lw::RtScene& s)
{
    std::uint32_t next = 0;
    for (std::uint32_t n = 0; n < s.group_count; ++n)
    {
        const lw::RtGroup& g = s.groups[n];
        const auto it = g_card.blas.find(g.geometry);
        if (it == g_card.blas.end() || !g.instances || g.first != next)
            return false;
        next += g.instances;
        for (std::uint32_t k = 0; k < g.instances; ++k)
            if (static_cast<std::size_t>(g.matrix) + k >= g_card.written[2].size() || !g_card.written[2][g.matrix + k])
                return false;
        const MemoryCard::Blas& b = it->second;
        const std::size_t parts = b.parts.size() / 3;
        if (!parts || g.row + parts > s.row_count)
            return false;
        bool all_solid = true, asks = false, one = false, two = false;
        for (std::size_t p = 0; p < parts; ++p)
        {
            const lw::RtRow& r = s.rows[g.row + p];
            if (r.first != b.parts[p * 3] || r.vertex != b.v0)
                return false;
            if (r.array >= 0 && (static_cast<std::size_t>(r.array) >= g_card.arrays.size() || r.layer >= static_cast<float>(g_card.arrays[static_cast<std::size_t>(r.array)].layers)))
                return false;
            if ((r.flags & lw::RT_ROW_GROUND) && r.ground >= s.ground_count)
                return false;
            if (!(r.flags & lw::RT_ROW_GROUND) && r.ground >= s.material_count) // mm21
                return false;
            const int maps[2] = { r.normal_array, r.mask_array };
            const float layers[2] = { r.normal_layer, r.mask_layer };
            for (int k = 0; k < 2; ++k)
                if (maps[k] >= 0 && (static_cast<std::size_t>(maps[k]) >= g_card.arrays.size() || layers[k] >= static_cast<float>(g_card.arrays[static_cast<std::size_t>(maps[k])].layers)))
                    return false;
            const bool solid = (r.flags & lw::RT_ROW_DRAWN) && !(r.alpha > 0.f);
            all_solid = all_solid && solid;
            asks = asks || (!solid && b.parts[p * 3 + 2] == 1u);
            if (r.flags)
                ((r.flags & lw::RT_ROW_TWO_SIDED) ? two : one) = true;
        }
        const bool ask = (g.flags & lw::RT_GROUP_ASK) != 0, plain = (g.flags & lw::RT_GROUP_PLAIN) != 0;
        if ((asks || (one && two)) && !ask) // непрозрачная часть, что здесь не сплошная, или разные стороны граней
            return false;
        if (plain && (!all_solid || (one && two) || ask))
            return false;
        if (two != ((g.flags & lw::RT_GROUP_NO_CULL) != 0))
            return false;
    }
    return next == s.instances;
}

bool card_scene_build(const lw::RtScene& s, std::uint64_t* bytes)
{
    ++g_card.scene_asked;
    *bytes = 0;
    g_card.scene = false;
    if (g_card.scene_fail)
        return false;
    if (g_card.step_triangles || g_card.step_builds || !scene_is_right(s)) // структуры этого шага ещё не сданы (flush) - рано
    {
        ++g_card.scene_bad;
        return false;
    }
    g_card.groups.assign(s.groups, s.groups + s.group_count);
    g_card.rows.assign(s.rows, s.rows + s.row_count);
    g_card.grounds.assign(s.grounds, s.grounds + s.ground_count);
    g_card.looks.assign(s.materials, s.materials + s.material_count);
    g_card.instances = s.instances;
    ++g_card.scene_builds;
    g_card.scene = true;
    *bytes = s.instances * 128ull;
    return true;
}

void card_scene_drop()
{
    if (!g_card.scene)
        ++g_card.scene_bad;
    g_card.scene = false;
    ++g_card.scene_drops;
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

lw::Gpu card_rt()
{
    lw::Gpu gpu = card();
    gpu.rt_caps = card_rt_caps;
    gpu.blas_build = card_blas_build;
    gpu.blas_drop = card_blas_drop;
    return gpu;
}

lw::Gpu card_scene()
{
    lw::Gpu gpu = card_rt();
    gpu.scene_build = card_scene_build;
    gpu.scene_drop = card_scene_drop;
    return gpu;
}

// Сколько вызовов кадра в сцене для лучей не те же: нет такой группы расстановок, их число, угол ячейки или материал
// части другие.
std::uint64_t unlike_scene(const lw::DrawFrame& f)
{
    std::map<std::pair<std::uint32_t, std::uint32_t>, const lw::RtGroup*> at;
    for (const lw::RtGroup& g : g_card.groups)
        at[{ g.matrix, g_card.rows[g.row].vertex }] = &g;
    std::uint64_t bad = 0;
    for (const lw::DrawItem& it : f.items)
    {
        const auto found = at.find({ it.base_instance, static_cast<std::uint32_t>(it.base_vertex) });
        if (found == at.end())
        {
            ++bad;
            continue;
        }
        const lw::RtGroup& g = *found->second;
        bool ok = g.instances == it.instances && g.offset[0] == it.offset[0] && g.offset[1] == it.offset[1] && g.offset[2] == it.offset[2];
        const lw::RtRow* row = nullptr;
        for (std::size_t p = 0; p < g_card.blas[g.geometry].parts.size() / 3; ++p)
            if (g_card.rows[g.row + p].first == it.first)
                row = &g_card.rows[g.row + p];
        ok = ok &&
            row &&
            (row->flags & lw::RT_ROW_DRAWN) &&
            row->array == it.array &&
            row->layer == it.layer &&
            row->alpha == it.alpha &&
            row->tint == it.tint &&
            row->normal_array == it.normal_array &&
            row->normal_layer == it.normal_layer &&
            row->mask_array == it.mask_array &&
            row->mask_layer == it.mask_layer &&
            (it.ground ||
                (row->ground == it.material &&
                    it.material < f.materials->size() &&
                    std::memcmp(&g_card.looks[row->ground], &(*f.materials)[it.material], sizeof(lw::MaterialRow)) == 0)) &&
            ((row->flags & lw::RT_ROW_TWO_SIDED) != 0) == it.two_sided &&
            ((row->flags & lw::RT_ROW_GROUND) != 0) == it.ground;
        if (ok && it.ground)
        {
            const lw::RtGround& t = g_card.grounds[row->ground];
            ok = static_cast<int>(t.world[2]) == it.gdetail_array && (t.detail[3] > 0.5f) == (it.gdetail_array >= 0) && t.detail[2] == it.gdetail[2];
            for (int k = 0; ok && k < 4; ++k)
                ok = t.uv[k] == it.guv[k] && t.layers[k] == it.glayers[k] && t.normals[k] == it.gnormals[k];
            for (int k = 0; ok && k < 2; ++k)
                ok = t.world[k] == it.gworld[k] && t.detail[k] == it.gdetail[k];
        }
        bad += ok ? 0 : 1;
    }
    return bad;
}

// Числа из последней строки состояния о трассировке: "acceleration structures A of B meshes ... waiting W, not built N"
bool rt_stat(std::uint64_t& built, std::uint64_t& meshes, std::uint64_t& waiting, std::uint64_t& failed)
{
    for (std::size_t k = g_lines.size(); k-- > 0;)
    {
        const std::string& line = g_lines[k];
        const std::size_t a = line.find("acceleration structures ");
        const std::size_t w = line.find("; waiting ");
        const std::size_t n = line.find(", not built ");
        if (a == std::string::npos || w == std::string::npos || n == std::string::npos || line.find(": rt ") == std::string::npos)
            continue;
        const std::size_t of = line.find(" of ", a);
        built = std::stoull(line.substr(a + 24));
        meshes = std::stoull(line.substr(of + 4));
        waiting = std::stoull(line.substr(w + 10));
        failed = std::stoull(line.substr(n + 12));
        return true;
    }
    return false;
}

// Сколько вызовов кадра рисуют то, чего в структурах ускорения нет: та же часть (первый индекс, число индексов) от той
// же первой вершины. Непрозрачность части тут не сверяется: у расстановки с заменой материала она своя.
std::uint64_t untraced_items(const lw::DrawFrame& f)
{
    std::uint64_t bad = 0;
    for (const lw::DrawItem& it : f.items)
    {
        bool found = false;
        for (const auto& [id, b] : g_card.blas)
        {
            if (static_cast<std::int64_t>(b.v0) != it.base_vertex)
                continue;
            for (std::size_t p = 0; !found && p + 2 < b.parts.size(); p += 3)
                found = b.parts[p] == it.first && b.parts[p + 1] == it.count;
            if (found)
                break;
        }
        bad += found ? 0 : 1;
    }
    return bad;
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
// DDS 16 x 16 в BC5 (рельеф, mm21), один уровень.
std::vector<std::uint8_t> small_relief()
{
    std::vector<std::uint8_t> blocks, file(128, 0);
    lib::encode_level(lib::TEX_BC5, std::vector<lib::Rgba>(16 * 16, lib::Rgba{ 160, 100, 0, 255 }), 16, 16, blocks);
    std::memcpy(file.data(), "DDS ", 4);
    file[4] = 124;
    file[12] = file[16] = 16;
    file[28] = 1;
    file[76] = 32;
    file[80] = 4;
    std::memcpy(file.data() + 84, "ATI2", 4);
    file.insert(file.end(), blocks.begin(), blocks.end());
    return file;
}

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
    CHECK(said("tex: side 8 at most, up to 64 MB of video memory, each as big as its distance asks for"));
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
        CHECK(a.layers == 64); // mm24: мелкие - помногу сразу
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

TEST_CASE("library render: a ray's row tells glass from a sticker, and neither is drawn into the frame (mm23)")
{
    Project p("xr_library_render_glass");
    const std::vector<lib::WorldPlace> worlds = lib::find_worlds(lib::library_dir(p.root));
    REQUIRE_FALSE(worlds.empty());
    const std::string prefix = worlds[0].prefix.empty() ? std::string() : worlds[0].prefix + "/";
    const std::string looks = R"({
        "/m/wall": {"texture": "/t/wall", "kind": 2, "tile": [0.5, 0.5], "tint": [0.5, 1, 1], "rough": [0, 0, 0, 0.1], "shade": "glass", "scatter": 1, "opacity": 0.5},
        "/m/leaf": {"texture": "/t/wall", "kind": 2, "rough": [0, 0, 0, 0.8], "opacity": 1.0}})";
    put_loose(p, prefix, "worlds/zone/materials.json", std::vector<std::uint8_t>(looks.begin(), looks.end()));
    put_loose(p, prefix, lib::texture_path("/t/wall"), small_dds(true));
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card_scene());
    unsigned frame = 0;
    lw::command("tex", "8 64");
    lw::command("rt", "1 1000000000");
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    lw::DrawFrame f;
    const auto count = [&](int& glass, int& sticker)
    {
        for (int k = 0; k < 20; ++k)
        {
            lw::Camera cam;
            cam.pos[1] = 6.f;
            cam.frame = ++frame;
            lw::frame(cam);
        }
        if (lw::draw_frame(frame, f))
            CHECK(unlike_scene(f) == 0);
        REQUIRE(g_card.scene);
        CHECK(g_card.scene_bad == 0);
        glass = sticker = 0;
        for (const lw::RtRow& r : g_card.rows)
        {
            if (!(r.flags & lw::RT_ROW_BLEND))
            {
                CHECK_FALSE((r.flags & (lw::RT_ROW_GLASS | lw::RT_ROW_CLOSED)) != 0);
                continue;
            }
            CHECK_FALSE((r.flags & lw::RT_ROW_DRAWN) != 0);
            const lw::MaterialRow& m = g_card.looks[r.ground];
            if (!(r.flags & lw::RT_ROW_GLASS))
            {
                CHECK(m.v[16] != static_cast<float>(lib::SHADE_GLASS));
                ++sticker;
            }
            else if (m.v[4] == 0.5f) // стекло из таблицы материалов
            {
                CHECK(r.array >= 0);
                CHECK(m.v[0] == 0.5f);
                CHECK(m.v[11] == 0.1f);
                CHECK(m.v[16] == static_cast<float>(lib::SHADE_GLASS));
                CHECK(m.v[18] == 3.f); // картинка - лист из четырёх видов
                CHECK(m.v[19] == 0.5f);
                ++glass;
            }
        }
    };
    int glass = 0, sticker = 0;
    count(glass, sticker);
    CHECK(glass > 0);
    CHECK(sticker > 0);
    lw::command("mat", "0"); // без карт материала стекло остаётся стеклом
    int glass0 = 0, sticker0 = 0;
    count(glass0, sticker0);
    CHECK(glass0 == glass);
    CHECK(sticker0 == sticker);
    lw::command("mat", "1 1");
    lw::command("rt", "0 400000 1048576");
    lw::command("tex", "512 1024");
    lw::shutdown();
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: shards are solid for the frame and glass for a ray (mm23)")
{
    Project p("xr_library_render_shards");
    const std::vector<lib::WorldPlace> worlds = lib::find_worlds(lib::library_dir(p.root));
    REQUIRE_FALSE(worlds.empty());
    const std::string prefix = worlds[0].prefix.empty() ? std::string() : worlds[0].prefix + "/";
    const std::string looks = R"({"/m/wall": {"texture": "/t/wall", "kind": 0, "rough": [0.05, 0, 0, 0], "shade": "glass", "opacity": -0.1}})";
    put_loose(p, prefix, "worlds/zone/materials.json", std::vector<std::uint8_t>(looks.begin(), looks.end()));
    put_loose(p, prefix, lib::texture_path("/t/wall"), small_dds(false));
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card_scene());
    unsigned frame = 0;
    lw::command("tex", "8 64");
    lw::command("rt", "1 1000000000");
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    lw::DrawFrame f;
    REQUIRE(lw::draw_frame(frame, f));
    CHECK(unlike_scene(f) == 0); // в кадре и у луча - одно и то же
    REQUIRE(g_card.scene);
    CHECK(g_card.scene_bad == 0);
    int shards = 0;
    for (const lw::RtRow& r : g_card.rows)
        if (g_card.looks[r.ground].v[19] == -0.1f && !(r.flags & lw::RT_ROW_GROUND))
        {
            CHECK((r.flags & lw::RT_ROW_GLASS) != 0);
            CHECK((r.flags & lw::RT_ROW_BLEND) != 0);
            CHECK((r.flags & lw::RT_ROW_DRAWN) != 0);
            ++shards;
        }
        else // окно той же модели - стекло и для кадра
            CHECK((r.flags & (lw::RT_ROW_GLASS | lw::RT_ROW_DRAWN)) != (lw::RT_ROW_GLASS | lw::RT_ROW_DRAWN));
    CHECK(shards > 0);
    lw::command("rt", "0 400000 1048576");
    lw::command("tex", "512 1024");
    lw::shutdown();
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: a call and a ray's row carry the material whole - relief, mask, numbers; lw_mat 0 leaves the colour (mm21)")
{
    Project p("xr_library_render_materials");
    const std::vector<lib::WorldPlace> worlds = lib::find_worlds(lib::library_dir(p.root));
    REQUIRE_FALSE(worlds.empty());
    const std::string prefix = worlds[0].prefix.empty() ? std::string() : worlds[0].prefix + "/";
    put_loose(p, prefix, lib::texture_path("/t/wall"), small_dds(false));
    put_loose(p, prefix, lib::texture_path("/Game/_Stalker_2/T/Leaf#1f"), small_dds(true));
    put_loose(p, prefix, lib::texture_path("/t/wall_n"), small_relief());
    put_loose(p, prefix, lib::texture_path("/t/leaf_norm"), small_relief());
    put_loose(p, prefix, lib::texture_path("/t/wall_mask"), small_dds(false));
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card_scene());
    unsigned frame = 0;
    lw::command("tex", "8 64");
    lw::command("rt", "1 1000000000");
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(g_card.tex_outside == 0);
    int reliefs = 0;
    for (const MemoryCard::Array& a : g_card.arrays)
        reliefs += a.format == lib::TEX_BC5 ? 1 : 0;
    CHECK(reliefs == 1); // оба рельефа - слои одного массива

    lw::DrawFrame f;
    const auto step = [&]
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
        REQUIRE(lw::draw_frame(frame, f));
    };
    for (int k = 0; k < 20; ++k)
        step();
    REQUIRE(f.materials);
    // стена: повтор 2 x 4, рельеф 1.5, гладкость и затенение - из маски; лист: метка листвы, изнанка не поворачивается
    const lw::DrawItem *wall = nullptr, *leaf = nullptr;
    for (const lw::DrawItem& it : f.items)
    {
        REQUIRE(it.material < f.materials->size());
        const lw::MaterialRow& m = (*f.materials)[it.material];
        if (m.v[1] == 4.f)
            wall = &it;
        else if (m.v[16] == static_cast<float>(lib::SHADE_LEAF))
            leaf = &it;
    }
    REQUIRE(wall);
    REQUIRE(leaf);
    REQUIRE(wall->normal_array >= 0);
    REQUIRE(wall->mask_array >= 0);
    CHECK(g_card.arrays[static_cast<std::size_t>(wall->normal_array)].format == lib::TEX_BC5);
    CHECK(g_card.arrays[static_cast<std::size_t>(wall->normal_array)].written[static_cast<std::size_t>(wall->normal_layer)] == 2);
    CHECK(g_card.arrays[static_cast<std::size_t>(wall->mask_array)].format == lib::TEX_BC1);
    const lw::MaterialRow stone = (*f.materials)[wall->material];
    CHECK(stone.v[7] == 1.5f);
    CHECK(stone.v[9] == 0.25f);
    CHECK(stone.v[14] == 0.75f);
    CHECK(stone.v[18] == 1.f);
    CHECK(leaf->normal_array == wall->normal_array);
    CHECK(leaf->normal_layer != wall->normal_layer);
    CHECK(leaf->mask_array == -1);
    CHECK((*f.materials)[leaf->material].v[18] == 2.f);
    REQUIRE(g_card.scene);
    CHECK(g_card.scene_bad == 0);
    CHECK(unlike_scene(f) == 0);
    std::size_t from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("materials 1, relief 1.00", from));

    // сила рельефа - сразу и кадру, и лучам; 0 - только цвет, его повтор и множитель
    const std::uint64_t builds = g_card.scene_builds;
    lw::command("mat", "1 2");
    CHECK(said("mat: 1 - relief maps, gloss, metal and occlusion of the materials, relief 2.00"));
    const std::shared_ptr<const std::vector<lw::MaterialRow>> before = f.materials;
    const std::uint32_t at = wall->material;
    step();
    CHECK((*f.materials)[at].v[7] == 3.f);
    CHECK((*before)[at].v[7] == 1.5f); // у кого прежний список, у того и прежние числа
    CHECK(g_card.scene_builds == builds + 1);
    CHECK(unlike_scene(f) == 0);
    step();
    CHECK(g_card.scene_builds == builds + 1);
    lw::command("mat", "0");
    CHECK(said("mat: 0 - colour only"));
    step();
    const lw::MaterialRow plain = (*f.materials)[at];
    for (int k = 0; k < 7; ++k)
        CHECK(plain.v[k] == stone.v[k]);
    CHECK(plain.v[7] == 0.f);
    CHECK(plain.v[8] == 0.f);
    CHECK(plain.v[11] == 0.85f);
    CHECK(plain.v[14] == 0.f);
    CHECK(plain.v[18] == 0.f);
    CHECK(unlike_scene(f) == 0);

    lw::command("mat", "1 1"); // как было - прочим тестам
    lw::command("rt", "0 400000");
    lw::command("tex", "512 1024");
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

namespace
{
// Плитки земли россыпью в библиотеке проекта: 4 x 4 плитки по 10 м под миром теста, ровные, на высоте 5 м
void ground_tiles(const std::string& root)
{
    const auto put32 = [](std::string& out, std::uint32_t v)
    {
        for (int k = 0; k < 4; ++k)
            out.push_back(static_cast<char>(static_cast<std::uint8_t>(v >> (8 * k))));
    };
    const std::string folder = root + "/moviedata_ab12cd34/rawdata/extra/s2/worlds/zone/terrain";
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
}
} // namespace

TEST_CASE("library render: the world's ground goes into the frame's calls with the models and lw_ground switches it (mm12)")
{
    Project p("xr_library_render_ground");
    ground_tiles(p.root);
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
    CHECK(f.ground_blend == doctest::Approx(12.0)); // mm18
    CHECK(f.ground_relief == doctest::Approx(1.0));
    lw::command("gdetail", "0 2.5 0.5");
    CHECK(said("gdetail: 0, blending 2.5, relief 0.50"));
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
    }
    REQUIRE(lw::draw_frame(frame, f));
    CHECK(f.ground_blend == doctest::Approx(2.5));
    CHECK(f.ground_relief == doctest::Approx(0.5));
    from = g_lines.size();
    lw::command("stat", "");
    CHECK(said("layers 0: tiles with a mask 0, layer textures 0 of 0", from));
    lw::command("gdetail", "1 12 1"); // как было
    CHECK(said("gdetail: 1, blending 12.0, relief 1.00"));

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
    // список без пирамиды камеры не меньше кадра камеры, из которого убрано полупрозрачное (в мире теста - вода) и
    // низкая трава, которая в игре тени не отбрасывает (mm17; в мире теста 18 треугольников только у неё)
    const auto low_grass = [](const lw::DrawItem& it)
    {
        return it.count == 18u * 3u;
    };
    std::size_t solid_in_frame = 0, low_in_frame = 0;
    for (const lw::DrawItem& it : f.items)
    {
        low_in_frame += low_grass(it) ? 1u : 0u;
        solid_in_frame += static_cast<int>(it.tint) == lib::TINT_WATER || low_grass(it) ? 0u : 1u;
    }
    CHECK(low_in_frame > 0);
    CHECK(all.items.size() >= solid_in_frame);
    for (const lw::DrawItem& it : all.items)
    {
        CHECK(static_cast<int>(it.tint) != lib::TINT_WATER);
        CHECK_FALSE(low_grass(it));
    }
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

TEST_CASE(
    "library render: ray tracing - each mesh in the buffers gets its acceleration structure once, within the step's budget, and loses it on leaving (mm16)")
{
    Project p("xr_library_render_rt");
    ground_tiles(p.root);
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card_rt());
    unsigned frame = 0;
    std::uint64_t built = 0, meshes = 0, waiting = 0, failed = 0;
    // Кадры, пока структур ждут сетки (не больше стольких); -> сколько кадров ушло
    const auto frames_until_built = [&](int most)
    {
        for (int k = 0; k < most; ++k)
        {
            lw::Camera cam;
            cam.pos[1] = 6.f;
            cam.frame = ++frame;
            lw::frame(cam);
            lw::command("stat", "");
            if (!rt_stat(built, meshes, waiting, failed))
                return most + 2; // строки о трассировке нет вовсе
            if (!waiting)
                return k + 1;
        }
        return most + 1;
    };
    const auto ground_structures = []
    {
        std::size_t n = 0;
        for (const auto& [id, b] : g_card.blas)
            n += (id >> 62) == 1u ? 1u : 0u;
        return n;
    };

    lw::command("ground", "1 300");
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));

    // пока не включено - ничего не строится, но сетки сосчитаны и устройство спрошено
    lw::command("stat", "");
    REQUIRE(rt_stat(built, meshes, waiting, failed));
    CHECK(said(": rt 0: device ray tracing with ray query;"));
    CHECK(built == 0);
    CHECK(meshes > 16); // шестнадцать плиток земли и уровни моделей
    CHECK(waiting == meshes);
    CHECK(g_card.blas.empty());
    CHECK(g_card.rt_builds == 0);
    const std::uint64_t all = meshes;

    // включено: за шаг - не больше 400 треугольников (плитка земли - 360: по одной), пока не построено всё
    lw::command("rt", "1 400");
    CHECK(said("[LW] rt: 1 - acceleration structures of the meshes in the buffers are built, up to 400 triangles a step"));
    const int steps = frames_until_built(2000);
    CHECK(steps > 16); // не всё одним шагом
    CHECK(steps < 2000);
    CHECK(built == all);
    CHECK(failed == 0);
    CHECK(g_card.blas.size() == all);
    CHECK(said("[LW] rt: device - ray tracing with ray query (rays from any shader); a mesh's acceleration structure takes up to 536870912 triangles"));
    CHECK(said(("[LW] rt: built - " + std::to_string(all) + " acceleration structures for " + std::to_string(all) + " meshes in the buffers").c_str()));
    CHECK(g_card.rt_builds == all); // каждая - один раз
    CHECK(g_card.rt_bad == 0);      // и только из того, что лежит в буферах
    CHECK(g_card.step_most > 0);
    CHECK(g_card.step_most <= 400);
    CHECK(ground_structures() == 16);
    for (const auto& [id, b] : g_card.blas)
        if ((id >> 62) == 1u)
        {
            REQUIRE(b.parts.size() == 3); // плитка - одна непрозрачная часть
            CHECK(b.parts[1] == 360u * 3u);
            CHECK(b.parts[2] == 1u);
        }
    // всё, что рисуется, есть и в структурах
    lw::DrawFrame f;
    REQUIRE(lw::draw_frame(frame, f));
    REQUIRE(f.items.size() > 16);
    CHECK(untraced_items(f) == 0);
    CHECK(said(("acceleration structures " + std::to_string(all) + " of " + std::to_string(all) + " meshes in the buffers").c_str()));

    // построенное не строится заново
    for (int k = 0; k < 20; ++k)
    {
        lw::Camera cam;
        cam.pos[1] = 6.f;
        cam.frame = ++frame;
        lw::frame(cam);
    }
    CHECK(g_card.rt_builds == all);

    // земля выключена: плитки ушли из буферов - и их структуры с ними
    lw::command("ground", "0");
    for (int k = 0; k < 3; ++k)
        frames_until_built(1);
    CHECK(ground_structures() == 0);
    CHECK(g_card.rt_drops == 16);
    CHECK(built == all - 16);
    CHECK(meshes == all - 16);
    CHECK(g_card.rt_bad == 0);
    // и включена: плитки прочитаны и легли снова (ждём покоя мира - читают их рабочие потоки), им строятся новые
    lw::command("ground", "1");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    CHECK(frames_until_built(2000) <= 2000);
    CHECK(ground_structures() == 16);
    CHECK(built == all);
    CHECK(g_card.rt_builds == all + 16);

    // выключено: всё построенное отпущено ближайшим шагом; включено - строится заново
    lw::command("rt", "0");
    CHECK(said("[LW] rt: 0 - acceleration structures of the meshes in the buffers are not built"));
    frames_until_built(1);
    CHECK(g_card.blas.empty());
    CHECK(built == 0);
    CHECK(waiting == all);
    CHECK(g_card.rt_drops == 16 + all);
    lw::command("rt", "1 1000000");
    CHECK(frames_until_built(200) <= 3); // большой бюджет - за шаг-другой
    CHECK(g_card.blas.size() == all);
    CHECK(g_card.rt_bad == 0);

    // закрытие мира отпускает всё разом
    lw::command("close", "");
    CHECK(g_card.blas.empty());
    CHECK(g_card.rt_bad == 0);
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: ray tracing - a device without it builds nothing, a full step is retried, a failed mesh is not asked again (mm16)")
{
    Project p("xr_library_render_rt_limits");
    g_lines.clear();
    g_card = MemoryCard();
    g_card.rt_caps = 0; // устройство без трассировки
    lw::set_log(take_line);
    lw::set_gpu(card_rt());
    unsigned frame = 0;
    std::uint64_t built = 0, meshes = 0, waiting = 0, failed = 0;
    const auto frames = [&](int count)
    {
        for (int k = 0; k < count; ++k)
        {
            lw::Camera cam;
            cam.pos[0] = 20.f;
            cam.pos[1] = 6.f;
            cam.pos[2] = 20.f;
            cam.frame = ++frame;
            lw::frame(cam);
        }
        lw::command("stat", "");
        built = meshes = waiting = failed = ~std::uint64_t(0); // строки о трассировке нет - числа не сойдутся ни с чем
        rt_stat(built, meshes, waiting, failed);
    };
    lw::command("rt", "1 1000000");
    lw::command("open", p.root.c_str());
    lw::command("anchor", "0 0 0");
    REQUIRE(frames_until_settled(20.f, 6.f, 20.f, frame));
    frames(10);
    CHECK(said(": rt 1: device has no ray tracing;"));
    CHECK(said("[LW] rt: device has no ray tracing (or it was started with -no_rt)"));
    CHECK_FALSE(said("[LW] rt: built"));
    CHECK(meshes > 3);
    CHECK(built == 0);
    CHECK(g_card.rt_builds == 0);
    CHECK(g_card.rt_bad == 0); // его и не просили
    const std::uint64_t all = meshes;
    lw::command("close", "");

    // устройство с трассировкой, но за шаг его рабочей памяти хватает на две сетки: остальные - следующими шагами
    g_card = MemoryCard();
    g_card.step_room = 2;
    lw::command("open", p.root.c_str());
    lw::command("anchor", "0 0 0");
    REQUIRE(frames_until_settled(20.f, 6.f, 20.f, frame));
    for (int k = 0; k < 400 && (k == 0 || waiting); ++k)
        frames(1);
    CHECK(meshes == all);
    CHECK(built == all);
    CHECK(failed == 0);
    CHECK(g_card.rt_later > 0);
    CHECK(g_card.rt_builds == all);
    CHECK(g_card.rt_bad == 0);
    lw::command("close", "");

    // построение не удаётся: сетка считается непостроенной и больше не спрашивается; после lw_rt 0 / 1 - новая попытка
    g_card = MemoryCard();
    g_card.rt_fail = true;
    lw::command("open", p.root.c_str());
    lw::command("anchor", "0 0 0");
    REQUIRE(frames_until_settled(20.f, 6.f, 20.f, frame));
    frames(20);
    CHECK(built == 0);
    CHECK(failed == all);
    CHECK(waiting == 0);
    CHECK(g_card.rt_builds == 0);
    g_card.rt_fail = false;
    frames(20);
    CHECK(built == 0); // сама по себе не повторяется
    lw::command("rt", "0");
    frames(1);
    lw::command("rt", "1");
    for (int k = 0; k < 50 && (k == 0 || waiting); ++k)
        frames(1);
    CHECK(built == all);
    CHECK(failed == 0);
    CHECK(g_card.rt_bad == 0);

    // видеокарта без функций трассировки вовсе (как до mm16): мир живёт как жил
    lw::command("close", "");
    g_card = MemoryCard();
    lw::set_gpu(card());
    lw::command("open", p.root.c_str());
    lw::command("anchor", "0 0 0");
    REQUIRE(frames_until_settled(20.f, 6.f, 20.f, frame));
    frames(5);
    CHECK(said(": rt 1: device not asked yet;"));
    CHECK(built == 0);
    CHECK(meshes == all);
    lw::command("rt", "0"); // как было - прочим тестам
    lw::command("rt", "0 400000");
    lw::command("close", "");
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}

TEST_CASE("library render: the scene for rays holds everything the frame draws, wherever the camera looks, with the same materials (mm19)")
{
    Project p("xr_library_render_scene");
    ground_tiles(p.root);
    g_lines.clear();
    g_card = MemoryCard();
    lw::set_log(take_line);
    lw::set_gpu(card_scene());
    unsigned frame = 0;
    const auto look = [&](float x, float z, int count = 1) // камера в середине мира смотрит в эту сторону
    {
        for (int k = 0; k < count; ++k)
        {
            lw::Camera cam;
            cam.pos[1] = 6.f;
            cam.dir[0] = x;
            cam.dir[2] = z;
            cam.right[0] = z;
            cam.right[2] = -x;
            cam.frame = ++frame;
            lw::frame(cam);
        }
    };
    lw::command("ground", "1 300");
    lw::command("tex", "64");
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    lw::command("range", "150");
    lw::command("budget", "1000000000");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    look(0.f, 1.f, 3);
    CHECK(g_card.scene_asked == 0); // лучей не просили - сцены нет
    CHECK(lw::rt_view() == 0);

    // вид лучами включает и построение; сам он - только когда сцена есть
    lw::command("rt_view", "4");
    CHECK(said("[LW] rt_view: 4 - difference from the G-buffer by rays"));
    CHECK(lw::rt_view() == 0);
    look(0.f, 1.f, 200);
    REQUIRE(g_card.scene);
    CHECK(lw::rt_view() == 4);
    CHECK(g_card.scene_bad == 0);
    CHECK(said("[LW] rt scene: "));

    // mm20: тень от солнца лучами - по той же сцене; пока не просили - от карт, и карты мир рисует как раньше
    CHECK(lw::rt_sun().rays == 0);
    lw::command("rt_sun", "1 4 2.5");
    CHECK(said("[LW] rt_sun: 1 - the sun's shadow by rays, 4 rays a pixel, the sun 2.50 times its real size, low grass casts it too"));
    look(0.f, 1.f);
    CHECK(lw::rt_sun().rays == 4);
    CHECK(lw::rt_sun().size == doctest::Approx(2.5f));
    CHECK(lw::shadow_wanted());
    lw::command("stat", "");
    CHECK(said("sun's shadow by rays"));
    CHECK(lw::rt_sun().all);
    lw::command("rt_sun", "1 4 2.5 0");
    look(0.f, 1.f);
    CHECK_FALSE(lw::rt_sun().all);
    lw::command("rt_sun", "1 65 21 1"); // чужие числа - прежние остаются
    look(0.f, 1.f);
    CHECK(lw::rt_sun().all);
    CHECK(lw::rt_sun().rays == 4);
    CHECK(lw::rt_sun().size == doctest::Approx(2.5f));
    lw::command("level", "1"); // уровень игры рисуется, а в сцене его нет: тень - от карт
    look(0.f, 1.f);
    CHECK(lw::rt_sun().rays == 0);
    lw::command("rt_sun", "1");
    CHECK(said("rays do not see it - the shadow maps stay"));
    lw::command("level", "0");
    look(0.f, 1.f);
    CHECK(lw::rt_sun().rays == 4);
    lw::command("rt_sun", "0");
    look(0.f, 1.f);
    CHECK(lw::rt_sun().rays == 0);
    lw::command("rt_sun", "1 1 1");
    look(0.f, 1.f);
    CHECK(lw::rt_sun().rays == 1);

    // mm22: кадр лучами - пока не просили, обычный; числа вне границ не берутся; снимок сам включает кадр и сам его отпускает
    CHECK_FALSE(lw::rt_path().on);
    lw::command("path", "1 4 50 32");
    CHECK(said("[LW] path: 1 - the frame by rays"));
    CHECK(lw::rt_path().on);
    CHECK(lw::rt_path().bounces == 4);
    CHECK(lw::rt_path().ms == doctest::Approx(50.f));
    CHECK(lw::rt_path().samples == 32);
    CHECK(lw::rt_path().sun == doctest::Approx(1.6f));
    lw::command("path", "1 33 0 70000");
    CHECK(lw::rt_path().bounces == 4);
    CHECK(lw::rt_path().ms == doctest::Approx(50.f));
    CHECK(lw::rt_path().samples == 32);
    lw::command("path_light", "2 0.5 4 0 0.25 3");
    CHECK(said("[LW] path_light: the sun x3.000, the sky x2.000, lamps x0.50000, one reflected contribution up to 4.00 of the sun, cut-outs by the pixel's size, a texture takes 0.25"));
    lw::command("lamps", "0"); // mm24
    CHECK(said("[LW] lamps: all as in the game"));
    lw::command("lamps", "300");
    lw::command("lamps", "2850");
    CHECK(said("[LW] lamps: the white ones shine at 2850 K, the rest as in the game"));
    lw::command("lamps", "2700");
    lw::command("path_light", "-1 -1 0 2 5 -1");
    CHECK(lw::rt_path().sky == doctest::Approx(2.f));
    CHECK(lw::rt_path().lamps == doctest::Approx(0.5f));
    CHECK(lw::rt_path().limit == doctest::Approx(4.f));
    CHECK_FALSE(lw::rt_path().sharp);
    CHECK(lw::rt_path().spot == doctest::Approx(0.25f));
    CHECK(lw::rt_path().sun == doctest::Approx(3.f));
    CHECK(lw::rt_path().shot == 0);
    lw::command("path", "0");
    CHECK_FALSE(lw::rt_path().on);
    lw::command("shot", "one.exr 77 2");
    look(0.f, 1.f, 200);
    lw::RtPath photo = lw::rt_path();
    CHECK(photo.on);
    CHECK(photo.shot != 0);
    CHECK(photo.file == "one.exr");
    CHECK(photo.samples == 77);
    CHECK(photo.scale == 2);
    CHECK(photo.ms >= 400.f);
    lw::shot_done(photo.shot + 1, "* somebody else's"); // чужой номер снимок не отпускает
    CHECK(lw::rt_path().shot == photo.shot);
    lw::shot_done(photo.shot, "* [LW] shot: done");
    CHECK(said("[LW] shot: done"));
    CHECK(lw::rt_path().shot == 0);
    CHECK_FALSE(lw::rt_path().on);
    CHECK(g_card.instances > 20);
    CHECK(g_card.rows.size() < g_card.groups.size() * 4);

    // куда бы камера ни смотрела, всё нарисованное есть в сцене с тем же материалом - и сцена ради этого не меняется
    std::uint64_t seen = 0;
    std::size_t most = 0;
    for (const auto& to : { std::pair<float, float>{ 0.f, 1.f }, { 1.f, 0.f }, { 0.f, -1.f }, { -1.f, 0.f } })
    {
        look(to.first, to.second);
        lw::DrawFrame f;
        if (!lw::draw_frame(frame, f))
            continue;
        CHECK(unlike_scene(f) == 0);
        seen += f.items.size();
        most = (std::max)(most, f.items.size());
    }
    CHECK(seen > 16);
    std::size_t rows_drawn = 0, ground = 0, blend = 0, cut = 0;
    for (const lw::RtGroup& g : g_card.groups)
        for (std::size_t k = 0; k < g_card.blas[g.geometry].parts.size() / 3; ++k)
        {
            const lw::RtRow& r = g_card.rows[g.row + k];
            rows_drawn += (r.flags & lw::RT_ROW_DRAWN) ? 1u : 0u;
            ground += (r.flags & lw::RT_ROW_GROUND) ? 1u : 0u;
            blend += (r.flags & lw::RT_ROW_BLEND) ? 1u : 0u;
            cut += r.alpha > 0.f ? 1u : 0u;
        }
    CHECK(ground == 16);       // вся земля вокруг, не только перед камерой
    CHECK(rows_drawn >= most); // и не меньше, чем рисует кадр в самую населённую сторону
    MESSAGE("drawn " << rows_drawn << ", translucent " << blend << ", cut out " << cut << ", groups " << g_card.groups.size() << ", rows " << g_card.rows.size());

    // стоим на месте: отбор повторяется, но сцена та же - видеокарту не трогают
    const std::uint64_t builds = g_card.scene_builds;
    look(0.f, 1.f, 100);
    CHECK(g_card.scene_builds == builds);

    // плитки земли ушли вместе со своими структурами: сцена собрана без них в том же шаге
    lw::command("ground", "0");
    look(0.f, 1.f, 3);
    CHECK(g_card.scene);
    CHECK(g_card.scene_bad == 0);
    CHECK(g_card.scene_builds > builds);
    for (const lw::RtGroup& g : g_card.groups)
        CHECK(g_card.blas.count(g.geometry) == 1);
    CHECK(g_card.grounds.empty());

    // предел числа расстановок: лишние не вошли, о них сказано
    const std::uint32_t full = g_card.instances;
    lw::command("rt", "1 400000 5");
    look(0.f, 1.f, 3);
    CHECK(g_card.instances <= 5);
    CHECK(g_card.scene_bad == 0);
    lw::command("stat", "");
    CHECK_FALSE(said("left out 0, groups waiting", g_lines.size() - 12));
    lw::command("rt", "1 400000 1048576");
    look(0.f, 1.f, 3);
    CHECK(g_card.instances == full);

    // грани без отбрасывания (lw_cull none): всё двустороннее, и сцена об этом знает
    lw::command("cull", "none");
    look(0.f, 1.f, 3);
    for (const lw::RtGroup& g : g_card.groups)
        CHECK((g.flags & lw::RT_GROUP_NO_CULL) != 0);
    CHECK(g_card.scene_bad == 0);
    lw::command("cull", "ccw");
    look(0.f, 1.f, 3);

    // выключено - сцены нет, вида нет; не вышло собрать - сказано раз и не спрашивается каждый кадр
    lw::command("rt", "0");
    look(0.f, 1.f, 2);
    CHECK_FALSE(g_card.scene);
    CHECK(lw::rt_view() == 0);
    CHECK(lw::rt_sun().rays == 0); // mm20
    CHECK(g_card.scene_bad == 0);
    g_card.scene_fail = true;
    const std::uint64_t asked = g_card.scene_asked;
    lw::command("rt", "1");
    look(0.f, 1.f, 200);
    CHECK(g_card.scene_asked == asked + 1);
    CHECK(said("[LW] rt scene: not built"));
    CHECK(lw::rt_view() == 0);
    g_card.scene_fail = false;
    lw::command("rt", "0");
    lw::command("rt", "1");
    look(0.f, 1.f, 200);
    CHECK(g_card.scene);
    CHECK(lw::rt_view() == 4);

    // мир закрыт - сцены нет
    CHECK(lw::rt_sun().rays == 1); // mm20: сцена вернулась - вернулась и тень лучами
    lw::command("close", "");
    CHECK_FALSE(g_card.scene);
    CHECK(lw::rt_view() == 0);
    CHECK(lw::rt_sun().rays == 0);
    CHECK(g_card.scene_bad == 0);
    lw::command("rt_sun", "0");

    // лучи только из своих шейдеров (без ray query): структуры сеток строятся, сцена - нет
    g_card = MemoryCard();
    g_card.rt_caps = 1;
    lw::command("open", p.root.c_str());
    lw::command("anchor", "20 0 20");
    REQUIRE(frames_until_settled(0.f, 6.f, 0.f, frame));
    look(0.f, 1.f, 100);
    CHECK(g_card.rt_builds > 0);
    CHECK(g_card.scene_asked == 0);
    lw::command("rt_view", "0");
    lw::command("rt", "0 400000");
    lw::command("ground", "1 640");
    lw::command("close", "");
    lw::set_gpu(lw::Gpu());
    lw::set_log(nullptr);
}
