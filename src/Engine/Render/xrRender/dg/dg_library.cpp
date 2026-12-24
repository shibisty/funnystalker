// mm5 (doc/library_plan.md LW3c): мир библиотеки мувимейкера в рендере - команды консоли, кадр, строка состояния.
// Только стандартная библиотека и заголовки библиотеки (xrCore/common/Library*.hpp): файл собирается без PCH и без
// заголовков движка, поэтому тот же код проверяется вне движка (src/Tests/xrTests/test_library_render.cpp).
#include "Engine/Render/xrRender/dg/dg_library.h"

#include "Core/xrCore/common/LibraryRuntime.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace xray::render::lw
{
namespace
{
namespace lib = xray::library;

// Пока рисования нет, место видеокарты занимает счёт: сколько владелец положил бы в буферы. Текстуры не читаются.
struct CountingSink : lib::OwnerSink
{
    std::uint32_t size[3] = { 0, 0, 0 };
    std::uint64_t resizes = 0, writes = 0, units[3] = { 0, 0, 0 };

    void resize(lib::OwnerPool pool, std::uint32_t count) override
    {
        size[static_cast<int>(pool)] = count;
        ++resizes;
    }

    void write_vertices(std::uint32_t, const lib::MeshVertex*, std::uint32_t count) override
    {
        units[0] += count;
        ++writes;
    }

    void write_indices(std::uint32_t, const std::uint32_t*, std::uint32_t count) override
    {
        units[1] += count;
        ++writes;
    }

    void write_instances(std::uint32_t, const float*, std::uint32_t count) override
    {
        units[2] += count;
        ++writes;
    }

    bool put_texture(int, const std::string&, const std::vector<std::uint8_t>&, int&, int&) override
    {
        return false;
    }
};

struct State
{
    CountingSink sink;
    lib::WorldRuntime world;
    lib::RuntimeOptions options;
    lib::OwnerView view;                  // дальность, пороги отбора, трава
    double anchor[3] = { 0.0, 0.0, 0.0 }; // точка мира библиотеки в начале координат мира движка
    std::uint64_t budget = 6000000;       // треугольников в кадре
    unsigned log_every = 0;
    unsigned queue = 32; // заданий «в работе» на рабочий поток (модели и уровни)
    unsigned frame = 0;
    bool was_settled = false;
    double since_open_ms = 0.0;
    std::chrono::steady_clock::time_point opened;
};

// Живёт от первой команды до shutdown. Не статический объект: у него потоки, а статические деструкторы DLL идут под
// замком загрузчика - ждать в них поток нельзя.
State* g_state = nullptr;
std::mutex g_guard; // команды консоли и кадр могут прийти из разных потоков
void (*g_log)(const char*) = nullptr;

void say(const char* format, ...)
{
    if (!g_log)
        return;
    char text[1536];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    g_log(text);
}

State& state()
{
    if (!g_state)
    {
        g_state = new State();
        // рабочих потоков - половина логических ядер (у движка свои потоки), от двух до восьми
        const unsigned cores = std::thread::hardware_concurrency();
        g_state->options.threads = (std::min)((std::max)(cores / 2, 2u), 8u);
        g_state->options.limits.textures = 0; // текстуры без рендера не нужны - их файлы не читаются
    }
    return *g_state;
}

// Слова аргументов; слово в кавычках - целиком (путь с пробелами).
std::vector<std::string> words(const char* args)
{
    std::vector<std::string> out;
    const char* p = args ? args : "";
    while (*p)
    {
        while (*p == ' ' || *p == '\t')
            ++p;
        if (!*p)
            break;
        std::string w;
        if (*p == '"')
        {
            for (++p; *p && *p != '"'; ++p)
                w += *p;
            if (*p)
                ++p;
        }
        else
            for (; *p && *p != ' ' && *p != '\t'; ++p)
                w += *p;
        out.push_back(std::move(w));
    }
    return out;
}

// Переменная окружения в UTF-8 (в Windows - из широкой строки: путь может быть не латиницей).
std::string environment(const char* name)
{
#if defined(_WIN32)
    std::wstring wide;
    for (const char* p = name; *p; ++p)
        wide += static_cast<wchar_t>(*p);
#    pragma warning(suppress : 4996) // _wgetenv: строка копируется сразу
    const wchar_t* value = _wgetenv(wide.c_str());
    return value ? lib::fs_utf8(std::filesystem::path(value)) : std::string();
#else
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
#endif
}

// Названия миров сравниваются без регистра латиницы: консоль и файловая система Windows его не держат.
bool same_name(const std::string& a, const std::string& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t k = 0; k < a.size(); ++k)
    {
        const char x = (a[k] >= 'A' && a[k] <= 'Z') ? static_cast<char>(a[k] + 32) : a[k];
        const char y = (b[k] >= 'A' && b[k] <= 'Z') ? static_cast<char>(b[k] + 32) : b[k];
        if (x != y)
            return false;
    }
    return true;
}

bool number(const std::string& word, double& out)
{
    char* end = nullptr;
    const double v = std::strtod(word.c_str(), &end);
    if (end == word.c_str() || *end != 0)
        return false;
    out = v;
    return true;
}

void stat_line(State& s, const char* why)
{
    if (!s.world.is_open())
    {
        say("* [LW] %s: no world is open (lw_open <project> [world])", why);
        return;
    }
    const lib::RuntimeStats& st = s.world.stats();
    const lib::WorldOwner& owner = s.world.owner();
    const lib::RangePool& pv = owner.pool(lib::OwnerPool::Vertices);
    const lib::RangePool& pi = owner.pool(lib::OwnerPool::Indices);
    const lib::RangePool& pm = owner.pool(lib::OwnerPool::Instances);
    say("* [LW] %s: frame %u, %.1f s since open, settled %d; cells %zu of %zu, models %zu (+%zu not asked), levels %zu; in work %zu (queue %zu, ready %zu); "
        "jobs %llu, accepted %llu, no room %llu, no file %llu, %.1f MB",
        why, s.frame, s.since_open_ms / 1000.0, st.settled ? 1 : 0, st.cells, st.cells_total, st.models, st.unknown, st.levels, st.in_work, st.waiting,
        st.ready, static_cast<unsigned long long>(st.jobs), static_cast<unsigned long long>(st.accepted), static_cast<unsigned long long>(st.refused),
        static_cast<unsigned long long>(st.missing), static_cast<double>(st.bytes) / 1048576.0);
    say("* [LW] %s: files read %.1f MB (unpacked from archives %.1f MB) in %.2f thread-s; selections %lld in %llu frames", why,
        static_cast<double>(st.read_bytes) / 1048576.0, static_cast<double>(st.unpacked_bytes) / 1048576.0, st.job_ms / 1000.0,
        static_cast<long long>(st.selects), static_cast<unsigned long long>(st.steps));
    say("* [LW] %s: view commands %llu, instances %llu, triangles %llu; ms ask %.2f, accept %.2f, commands %.2f, worst step %.1f; "
        "buffers: vertices %u of %u, indices %u of %u, matrices %u of %u; budget %llu: grass %.2f, min size x%.2f; "
        "camera in the library (%.1f, %.1f, %.1f), range %.0f",
        why, static_cast<unsigned long long>(st.frame.commands), static_cast<unsigned long long>(st.frame.instances),
        static_cast<unsigned long long>(st.frame.triangles), st.ask_ms, st.accept_ms, st.frame_ms, st.worst_ms, pv.used(), pv.size(), pi.used(), pi.size(),
        pm.used(), pm.size(), static_cast<unsigned long long>(owner.budget.triangles), owner.budget.grass, owner.budget.min_scale, s.view.cam[0], s.view.cam[1],
        s.view.cam[2], s.view.range);
}

void open_world(State& s, const std::vector<std::string>& w)
{
    std::string given = w.empty() ? std::string() : w[0];
    if (given.empty())
        given = environment("XR_LW_PROJECT");
    if (given.empty())
    {
        say("! [LW] open: no path - lw_open <project file | project folder | moviedata folder> [world], or set XR_LW_PROJECT");
        return;
    }
    const std::string dir = lib::library_dir(given);
    if (dir.empty())
    {
        say("! [LW] open: no library (moviedata_<id> with rawdata) at '%s'", given.c_str());
        return;
    }
    const std::vector<lib::WorldPlace> worlds = lib::find_worlds(dir);
    if (worlds.empty())
    {
        say("! [LW] open: the library '%s' has no worlds (worlds/<name>/world.ltx)", dir.c_str());
        return;
    }
    std::size_t pick = 0;
    bool named = w.size() < 2;
    for (std::size_t k = 0; k < worlds.size(); ++k)
    {
        say("* [LW] open: world '%s' in part '%s'", worlds[k].world.c_str(), worlds[k].prefix.c_str());
        if (w.size() > 1 && same_name(worlds[k].world, w[1]))
        {
            pick = k;
            named = true;
        }
    }
    if (!named)
    {
        say("! [LW] open: no world '%s' in '%s'", w[1].c_str(), dir.c_str());
        return;
    }
    std::string error;
    s.sink = CountingSink();
    s.options.limits.queue_for(s.options.threads, s.queue);
    s.options.limits.textures = 0; // текстуры без рендера не нужны - их файлы не читаются
    const auto t0 = std::chrono::steady_clock::now();
    if (!s.world.open(worlds[pick], s.sink, error, s.options))
    {
        say("! [LW] open: %s", error.c_str());
        return;
    }
    s.world.owner().budget.triangles = s.budget;
    s.opened = std::chrono::steady_clock::now();
    s.was_settled = false;
    say("* [LW] open: '%s' part '%s' world '%s': %zu cells, %zu layers, %u threads, in work at once up to %zu models, %zu levels, %zu cells, opened in %.0f ms",
        dir.c_str(), worlds[pick].prefix.c_str(), worlds[pick].world.c_str(), s.world.stats().cells_total, s.world.index().layers.size(), s.options.threads,
        s.options.limits.models, s.options.limits.meshes, s.options.limits.cells, std::chrono::duration<double, std::milli>(s.opened - t0).count());
}
} // namespace

void set_log(void (*line)(const char* text))
{
    std::lock_guard<std::mutex> lock(g_guard);
    g_log = line;
}

void command(const char* name, const char* args)
{
    std::lock_guard<std::mutex> lock(g_guard);
    const std::string what = name ? name : "";
    const std::vector<std::string> w = words(args);
    State& s = state();
    double v[3] = { 0.0, 0.0, 0.0 };
    const bool one = w.size() >= 1 && number(w[0], v[0]);
    if (what == "open")
        open_world(s, w);
    else if (what == "close")
    {
        const bool was = s.world.is_open();
        s.world.close();
        say("* [LW] close: %s", was ? "closed" : "no world was open");
    }
    else if (what == "anchor")
    {
        if (w.size() >= 3 && one && number(w[1], v[1]) && number(w[2], v[2]))
        {
            for (int k = 0; k < 3; ++k)
                s.anchor[k] = v[k];
            s.was_settled = false;
        }
        say("* [LW] anchor: the engine's origin stands at (%.2f, %.2f, %.2f) of the library's world", s.anchor[0], s.anchor[1], s.anchor[2]);
    }
    else if (what == "range")
    {
        if (one && v[0] >= 10.0 && v[0] <= 20000.0)
            s.view.range = v[0];
        say("* [LW] range: %.0f m", s.view.range);
    }
    else if (what == "budget")
    {
        if (one && v[0] >= 1000.0)
        {
            s.budget = static_cast<std::uint64_t>(v[0]);
            if (s.world.is_open())
                s.world.owner().budget.triangles = s.budget;
        }
        say("* [LW] budget: %llu triangles a frame", static_cast<unsigned long long>(s.budget));
    }
    else if (what == "grass")
    {
        if (one)
            s.view.grass = v[0] != 0.0;
        say("* [LW] grass: %d", s.view.grass ? 1 : 0);
    }
    else if (what == "threads")
    {
        if (one && v[0] >= 1.0 && v[0] <= 32.0)
            s.options.threads = static_cast<unsigned>(v[0]);
        say("* [LW] threads: %u (from the next lw_open)", s.options.threads);
    }
    else if (what == "queue")
    {
        if (one && v[0] >= 1.0 && v[0] <= 1024.0)
            s.queue = static_cast<unsigned>(v[0]);
        say("* [LW] queue: up to %u models and levels in work for each thread (from the next lw_open)", s.queue);
    }
    else if (what == "log")
    {
        if (one && v[0] >= 0.0)
            s.log_every = static_cast<unsigned>(v[0]);
        say("* [LW] log: every %u frames", s.log_every);
    }
    else if (what == "stat")
        stat_line(s, "stat");
    else
        say("! [LW] unknown command '%s'", what.c_str());
}

void frame(const Camera& camera)
{
    std::lock_guard<std::mutex> lock(g_guard);
    if (!g_state || !g_state->world.is_open())
        return;
    State& s = *g_state;
    lib::RuntimeCamera cam;
    for (int k = 0; k < 3; ++k)
    {
        cam.pos[k] = static_cast<double>(camera.pos[k]) + s.anchor[k];
        cam.forward[k] = static_cast<double>(camera.dir[k]);
        cam.right[k] = static_cast<double>(camera.right[k]);
        cam.up[k] = static_cast<double>(camera.top[k]);
        s.view.cam[k] = cam.pos[k];
    }
    const double half = static_cast<double>(camera.fov_y) * 0.5 * 3.14159265358979323846 / 180.0;
    cam.tan_y = std::tan((std::min)((std::max)(half, 0.01), 1.5));
    cam.tan_x = cam.tan_y / (std::max)(static_cast<double>(camera.aspect), 0.05);
    cam.height = static_cast<double>((std::max)(camera.height, 1u));
    s.view.tan_pixel = lib::tan_pixel_of(cam);
    const std::array<double, 20> planes = lib::planes_of(cam);
    // начало координат кадра - начало координат мира движка: записи команд несут места в его координатах
    s.world.step(s.view, planes.data(), 5, s.anchor);
    s.frame = camera.frame;
    s.since_open_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s.opened).count();
    const bool settled = s.world.stats().settled;
    if (settled && !s.was_settled)
        stat_line(s, "settled");
    else if (s.log_every && s.world.stats().steps % s.log_every == 0)
        stat_line(s, "frame");
    s.was_settled = settled;
}

void shutdown()
{
    std::lock_guard<std::mutex> lock(g_guard);
    if (!g_state)
        return;
    g_state->world.close();
    delete g_state;
    g_state = nullptr;
}
} // namespace xray::render::lw
