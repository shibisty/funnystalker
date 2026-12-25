// mm5 (doc/library_plan.md LW3c): мир библиотеки мувимейкера в рендере - команды консоли, кадр, строка состояния.
// Только стандартная библиотека и заголовки библиотеки (xrCore/common/Library*.hpp): файл собирается без PCH и без
// заголовков движка, поэтому тот же код проверяется вне движка (src/Tests/xrTests/test_library_render.cpp).
#include "Engine/Render/xrRender/dg/dg_library.h"

#include "Core/xrCore/common/LibraryRuntime.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace xray::render::lw
{
namespace
{
namespace lib = xray::library;

// Счёт того, что владелец кладёт в буферы, и (mm8) передача на видеокарту, если она подключена (set_gpu).
// Текстуры пока не читаются.
struct CountingSink : lib::OwnerSink
{
    std::uint32_t size[3] = { 0, 0, 0 };
    std::uint64_t resizes = 0, writes = 0, units[3] = { 0, 0, 0 };
    const Gpu* gpu = nullptr;
    bool gpu_failed = false; // буфер не создался: дальше только счёт

    void resize(lib::OwnerPool pool, std::uint32_t count) override
    {
        size[static_cast<int>(pool)] = count;
        ++resizes;
        if (gpu && gpu->resize && !gpu_failed && !gpu->resize(static_cast<int>(pool), count))
            gpu_failed = true;
    }

    void put(int pool, std::uint32_t at, const void* data, std::uint32_t count)
    {
        units[pool] += count;
        ++writes;
        if (gpu && gpu->write && !gpu_failed && count)
            gpu->write(pool, at, data, count);
    }

    void write_vertices(std::uint32_t at, const lib::MeshVertex* data, std::uint32_t count) override
    {
        put(0, at, data, count);
    }

    void write_indices(std::uint32_t at, const std::uint32_t* data, std::uint32_t count) override
    {
        put(1, at, data, count);
    }

    void write_instances(std::uint32_t at, const float* data, std::uint32_t count) override
    {
        put(2, at, data, count);
    }

    bool put_texture(int, const std::string&, const std::vector<std::uint8_t>&, int&, int&) override
    {
        return false;
    }

    // mm9: текстуры приходят готовыми картинками (OwnerLimits::texture_side) и ложатся слоями массивов видеокарты
    lib::TextureArrays arrays;
    std::uint64_t tex_put = 0, tex_refused = 0, tex_bytes = 0;
    bool tex_failed = false; // массив на видеокарте не создался: дальше без текстур

    bool put_image(int texture, const std::string&, const lib::TextureImage& image, int& array, int& layer) override
    {
        if (!gpu || !gpu->tex_array || !gpu->tex_write || gpu_failed || tex_failed)
            return false;
        bool created = false;
        const bool detail = texture >= lib::ground_detail_base; // mm13: текстуры слоёв земли - в свой массив
        if (!arrays.place(texture, image, array, layer, created, detail ? lib::ground_detail_group : 0, detail ? lib::ground_detail_layers : 0))
        {
            ++tex_refused; // бюджет видеопамяти исчерпан
            return false;
        }
        const lib::TextureArrays::Array& a = arrays.arrays()[static_cast<std::size_t>(array)];
        if (created && !gpu->tex_array(array, a.format, a.width, a.height, a.mips, a.layers))
        {
            arrays.release(texture);
            tex_failed = true;
            return false;
        }
        std::uint32_t w = a.width, h = a.height;
        for (std::uint32_t m = 0; m < a.mips; ++m, w /= 2, h /= 2)
            gpu->tex_write(array, static_cast<std::uint32_t>(layer), m, w, h, image.mips[m].data(), static_cast<std::uint32_t>(image.mips[m].size()));
        ++tex_put;
        tex_bytes += image.bytes();
        return true;
    }

    void drop_texture(int texture) override
    {
        arrays.release(texture);
    }

    // mm16: сетки, лежащие в буферах (уровни моделей, плитки земли), - что нужно структурам ускорения лучей. Счёт
    // ведётся всегда; строятся структуры шагом мира (rt_step), когда трассировка включена (lw_rt 1)
    struct Geometry
    {
        std::uint32_t v0 = 0, nv = 0, i0 = 0, ni = 0;
        std::vector<lib::GeometryPart> parts;
        std::uint64_t triangles = 0;
        int state = 0;                     // 0 - структуры нет, 1 - построена, 2 - построить не удалось
        std::uint64_t bytes = 0, kept = 0; // сколько занимает структура и сколько видеокарта держит под неё
    };

    std::unordered_map<std::uint64_t, Geometry> geometry;
    std::deque<std::uint64_t> rt_wait; // очередь на построение; ушедшие и уже построенные пропускаются
    std::uint64_t rt_built = 0, rt_triangles = 0, rt_bytes = 0, rt_kept = 0, rt_failed = 0, rt_builds = 0, rt_drops = 0;
    std::uint64_t rt_small = 0; // построенных структур меньше 64 КБ (страницы, которыми видеокарта их держит)

    void rt_forget(Geometry& g, std::uint64_t id)
    {
        if (g.state != 1)
            return;
        if (gpu && gpu->blas_drop)
            gpu->blas_drop(id);
        --rt_built;
        rt_triangles -= g.triangles;
        rt_bytes -= g.bytes;
        rt_kept -= g.kept;
        rt_small -= g.bytes && g.bytes < 65536 ? 1u : 0u;
        ++rt_drops;
        g.state = 0;
        g.bytes = g.kept = 0;
    }

    void geometry_placed(std::uint64_t id, std::uint32_t v0, std::uint32_t nv, std::uint32_t i0, std::uint32_t ni, const lib::GeometryPart* parts,
        std::uint32_t count) override
    {
        Geometry& g = geometry[id];
        rt_forget(g, id); // имя занято прежней сеткой: её структура больше не годится
        g = Geometry();
        g.v0 = v0;
        g.nv = nv;
        g.i0 = i0;
        g.ni = ni;
        g.parts.assign(parts, parts + count);
        for (const lib::GeometryPart& part : g.parts)
            g.triangles += part.count / 3;
        if (g.triangles)
            rt_wait.push_back(id);
    }

    void geometry_dropped(std::uint64_t id) override
    {
        const auto it = geometry.find(id);
        if (it == geometry.end())
            return;
        rt_forget(it->second, id);
        geometry.erase(it);
    }

    // Мир закрыт: буферы и все структуры видеокарта отпускает разом (Gpu::release) - счёт начинается заново
    void rt_closed()
    {
        geometry.clear();
        rt_wait.clear();
        rt_built = rt_triangles = rt_bytes = rt_kept = rt_failed = rt_small = 0;
    }
};

struct State
{
    CountingSink sink;
    lib::WorldRuntime world;
    lib::RuntimeOptions options;
    lib::OwnerView view;                   // дальность, пороги отбора, трава
    double anchor[3] = { 0.0, 0.0, 0.0 };  // точка мира библиотеки в начале координат мира движка
    std::uint64_t budget = 6000000;        // треугольников в кадре
    float gblend = 12.f, grelief = 1.f; // mm18: смешивание слоёв земли по высоте и сила их нормалей
    unsigned log_every = 0;
    unsigned queue = 32; // заданий «в работе» на рабочий поток (модели и уровни)
    unsigned frame = 0;
    bool stepped = false; // mm14: шаг кадра frame уже сделан - второй вызов frame() с тем же номером ничего не делает
    bool was_settled = false;
    double since_open_ms = 0.0;
    std::chrono::steady_clock::time_point opened;
    // mm9: текстуры и приём
    std::uint32_t tex_side = 512;       // наибольшая сторона текстуры (0 - без текстур)
    std::uint64_t tex_budget_mb = 1024; // сколько видеопамяти можно занять массивами текстур
    double accept_ms = 2.0;             // доля кадра на приём
    // mm8: рисование
    bool draw = true;
    int cull = 0;                // 0 - ccw, 1 - cw, 2 - не отбрасывать
    std::vector<DrawItem> items; // вызовы кадра frame
    std::uint64_t skipped = 0;   // команд кадра, которые пока не рисуются (полупрозрачное)
    unsigned drawn_frame = 0;    // что сообщил рендер о последнем нарисованном кадре
    std::uint32_t drawn = 0;
    std::uint64_t drawn_triangles = 0;
    bool told_failed = false;
    bool shadows = true;       // mm14: рисовать ли мир в карты тени солнца
    unsigned shadow_frame = 0; // что сообщил рендер о тенях последнего кадра: списков (каскадов), вызовов, треугольников
    std::uint32_t shadow_lists = 0, shadow_draws = 0;
    std::uint64_t shadow_triangles = 0;
    bool level = false; // mm11: рисовать ли уровень игры, пока мир открыт и рисуется (нет - мир и есть локация)
    // mm16: трассировка лучей
    bool rt = false;                  // строить ли структуры ускорения сеток
    bool rt_reset = false;            // lw_rt 0: построенные отпустить ближайшим шагом (в потоке рендера)
    std::uint64_t rt_budget = 400000; // треугольников за шаг мира
    unsigned rt_caps = 0;             // что умеет устройство (Gpu::rt_caps); спрашивается шагом мира
    std::uint32_t rt_limits[3] = { 0, 0, 0 };
    bool rt_asked = false;
    std::uint32_t rt_step_built = 0; // сколько структур построил последний шаг
    std::vector<std::uint32_t> rt_parts;
    bool rt_busy = false; // структуры строятся: когда очередь опустеет - строка о том, сколько их и сколько это заняло
    std::chrono::steady_clock::time_point rt_since;
    std::uint64_t rt_steps = 0; // шагов с построениями с начала этой очереди
};

// Живёт от первой команды до shutdown. Не статический объект: у него потоки, а статические деструкторы DLL идут под
// замком загрузчика - ждать в них поток нельзя.
State* g_state = nullptr;
std::mutex g_guard; // команды консоли и кадр могут прийти из разных потоков
void (*g_log)(const char*) = nullptr;
Gpu g_gpu; // mm8: сторона видеокарты (пусто - только счёт)
// mm11: уровень игры под миром не рисуется. Читают потоки рендера каждый кадр, поэтому без замка; пишет sync_level.
std::atomic<bool> g_level_hidden{ false };
std::atomic<bool> g_shadow_wanted{ false }; // mm14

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

// mm11: мир открыт, рисуется на видеокарте и уровень игры не просили - рендер его не собирает и не рисует.
void sync_level(const State& s)
{
    const bool drawn = s.world.is_open() && s.draw && s.sink.gpu && !s.sink.gpu_failed;
    g_level_hidden.store(drawn && !s.level, std::memory_order_relaxed);
    g_shadow_wanted.store(drawn && s.shadows, std::memory_order_relaxed);
}

// mm16: шаг трассировки - структуры ускорения сеток, которые ждут очереди, в пределах бюджета шага. Зовётся из
// frame() после шага мира (вершины и индексы сеток уже записаны) и до Gpu::flush.
void rt_step(State& s)
{
    CountingSink& k = s.sink;
    s.rt_step_built = 0;
    if (!k.gpu || k.gpu_failed)
        return;
    if (!s.rt_asked && k.gpu->rt_caps)
    {
        s.rt_asked = true;
        s.rt_caps = k.gpu->rt_caps(s.rt_limits);
        if (s.rt_caps & 1u)
            say("* [LW] rt: device - ray tracing %s; a mesh's acceleration structure takes up to %u triangles in up to %u parts, the scene's - up to %u meshes",
                (s.rt_caps & 2u) ? "with ray query (rays from any shader)" : "without ray query (ray shaders only)", s.rt_limits[1], s.rt_limits[2],
                s.rt_limits[0]);
        else
            say("* [LW] rt: device has no ray tracing (or it was started with -no_rt)");
    }
    if (s.rt_reset)
    {
        s.rt_reset = false;
        for (auto& [id, g] : k.geometry)
        {
            const bool had = g.state == 1;
            k.rt_forget(g, id);
            if (had || g.state == 2)
            {
                g.state = 0;
                k.rt_wait.push_back(id); // включат снова - построится заново
            }
        }
        k.rt_failed = 0;
    }
    if (!s.rt || !(s.rt_caps & 1u) || !k.gpu->blas_build)
        return;
    std::uint64_t left = s.rt_budget;
    while (!k.rt_wait.empty())
    {
        const std::uint64_t id = k.rt_wait.front();
        const auto it = k.geometry.find(id);
        if (it == k.geometry.end() || it->second.state != 0)
        {
            k.rt_wait.pop_front(); // сетка ушла или её структура уже есть
            continue;
        }
        CountingSink::Geometry& g = it->second;
        if (s.rt_step_built && g.triangles > left)
            break; // бюджет шага; первая сетка шага строится любой величины
        s.rt_parts.clear();
        for (const lib::GeometryPart& part : g.parts)
        {
            if (part.count < 3 || part.first + part.count > g.ni)
                continue;
            s.rt_parts.push_back(g.i0 + part.first);
            s.rt_parts.push_back(part.count - part.count % 3);
            s.rt_parts.push_back(part.kind == 0 ? 1u : 0u); // вырезанное и полупрозрачное луч проверяет сам
        }
        std::uint64_t bytes[2] = { 0, 0 };
        const int done = s.rt_parts.empty() ? 0 : k.gpu->blas_build(id, g.v0, g.nv, s.rt_parts.data(), static_cast<std::uint32_t>(s.rt_parts.size() / 3), bytes);
        if (done < 0)
            break; // рабочей памяти построения в этом шаге больше нет
        k.rt_wait.pop_front();
        if (done == 0)
        {
            g.state = 2;
            ++k.rt_failed;
            continue;
        }
        g.state = 1;
        g.bytes = bytes[0];
        g.kept = (std::max)(bytes[0], bytes[1]);
        ++k.rt_built;
        ++k.rt_builds;
        k.rt_triangles += g.triangles;
        k.rt_bytes += g.bytes;
        k.rt_kept += g.kept;
        k.rt_small += g.bytes && g.bytes < 65536 ? 1u : 0u;
        left -= (std::min)(left, g.triangles);
        ++s.rt_step_built;
    }
    if (s.rt_step_built)
    {
        if (!s.rt_busy)
        {
            s.rt_busy = true;
            s.rt_since = std::chrono::steady_clock::now();
            s.rt_steps = 0;
        }
        ++s.rt_steps;
    }
    if (s.rt_busy && k.rt_wait.empty())
    {
        s.rt_busy = false;
        say("* [LW] rt: built - %llu acceleration structures for %zu meshes in the buffers: %llu triangles, %.1f MB (the video card keeps %.1f MB; %llu "
            "are smaller than 64 KB), not built %llu; the last %llu steps with building took %.2f s",
            static_cast<unsigned long long>(k.rt_built), k.geometry.size(), static_cast<unsigned long long>(k.rt_triangles),
            static_cast<double>(k.rt_bytes) / 1048576.0, static_cast<double>(k.rt_kept) / 1048576.0, static_cast<unsigned long long>(k.rt_small),
            static_cast<unsigned long long>(k.rt_failed), static_cast<unsigned long long>(s.rt_steps),
            std::chrono::duration<double>(std::chrono::steady_clock::now() - s.rt_since).count());
    }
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
    const char* card = !s.sink.gpu ? "not connected" : s.sink.gpu_failed ? "buffers failed" : "connected";
    say("* [LW] %s: draw %d, video card %s, game level %s; to draw %zu calls (not drawn yet %llu), drawn in frame %u: %u calls, %llu triangles; "
        "written to buffers: vertices %llu, indices %llu, matrices %llu, resized %llu times",
        why, s.draw ? 1 : 0, card, g_level_hidden.load(std::memory_order_relaxed) ? "not drawn" : "drawn", s.items.size(),
        static_cast<unsigned long long>(s.skipped), s.drawn_frame, s.drawn, static_cast<unsigned long long>(s.drawn_triangles),
        static_cast<unsigned long long>(s.sink.units[0]), static_cast<unsigned long long>(s.sink.units[1]), static_cast<unsigned long long>(s.sink.units[2]),
        static_cast<unsigned long long>(s.sink.resizes));
    std::size_t textured = 0;
    for (const DrawItem& it : s.items)
        textured += it.array >= 0 ? 1u : 0u;
    say("* [LW] %s: textures side %u: %zu in %zu arrays, %.1f MB of %llu MB (put %llu, %.1f MB of blocks; no room %llu%s); calls with a texture %zu of %zu; "
        "accept share %.1f ms",
        why, s.options.limits.texture_side, s.sink.arrays.textures(), s.sink.arrays.arrays().size(), static_cast<double>(s.sink.arrays.bytes()) / 1048576.0,
        static_cast<unsigned long long>(s.sink.arrays.budget >> 20), static_cast<unsigned long long>(s.sink.tex_put),
        static_cast<double>(s.sink.tex_bytes) / 1048576.0, static_cast<unsigned long long>(s.sink.tex_refused),
        s.sink.tex_failed ? "; ARRAY NOT MADE - textures are off" : "", textured, s.items.size(), s.options.accept_ms);
    // mm14: тени
    say("* [LW] %s: shadow %d: in frame %u - %u lists, %u calls, %llu triangles", why, s.shadows ? 1 : 0, s.shadow_frame, s.shadow_lists, s.shadow_draws,
        static_cast<unsigned long long>(s.shadow_triangles));
    // mm16: трассировка лучей
    std::uint64_t rt_waiting = 0;
    for (const auto& [id, g] : s.sink.geometry)
        rt_waiting += g.state == 0 && g.triangles ? 1u : 0u;
    say("* [LW] %s: rt %d: device %s; acceleration structures %llu of %zu meshes in the buffers - %llu triangles, %.1f MB (the video card keeps %.1f MB for "
        "them; %llu are smaller than 64 KB); waiting %llu, not built %llu; built %llu and dropped %llu since open, in the last step %u (budget %llu "
        "triangles a step)",
        why, s.rt ? 1 : 0,
        !s.rt_asked           ? "not asked yet" :
            !(s.rt_caps & 1u) ? "has no ray tracing" :
            (s.rt_caps & 2u)  ? "ray tracing with ray query" :
                                "ray tracing without ray query",
        static_cast<unsigned long long>(s.sink.rt_built), s.sink.geometry.size(), static_cast<unsigned long long>(s.sink.rt_triangles),
        static_cast<double>(s.sink.rt_bytes) / 1048576.0, static_cast<double>(s.sink.rt_kept) / 1048576.0, static_cast<unsigned long long>(s.sink.rt_small),
        static_cast<unsigned long long>(rt_waiting), static_cast<unsigned long long>(s.sink.rt_failed), static_cast<unsigned long long>(s.sink.rt_builds),
        static_cast<unsigned long long>(s.sink.rt_drops), s.rt_step_built, static_cast<unsigned long long>(s.rt_budget));
    // mm12: земля
    say("* [LW] %s: ground %d within %.0f m: tiles %zu of %zu in the buffers, colour pieces %zu; in the frame %llu tiles, %llu triangles; "
        "layers %d: tiles with a mask %zu, layer textures %zu of %zu, in the frame with layers %llu tiles",
        why, s.view.ground ? 1 : 0, s.view.ground_range, st.ground.loaded, st.ground.tiles, st.ground.pieces, static_cast<unsigned long long>(st.ground.drawn),
        static_cast<unsigned long long>(st.ground.triangles), s.view.ground_detail ? 1 : 0, st.ground.masked, st.ground.details, st.ground.layers,
        static_cast<unsigned long long>(st.ground.sharp));
}

// mm8: команды кадра - в вызовы рисования. Полупрозрачное в G-буфер не идёт (кроме воды - её видно как поверхность);
// двустороннее и вырезаемое рисуется без отбрасывания граней; вырезаемое ждёт свою текстуру (mm10).
// shadow (mm14) - список для карты тени: без полупрозрачного и без того, что в игре тени не отбрасывает (mm17).
void items_of(const std::vector<lib::DrawCommand>& commands, const std::vector<lib::DrawRecord>& records, const std::vector<lib::DrawRun>& runs,
    const std::vector<lib::WorldOwner::GroundDraw>& ground, bool shadow, std::vector<DrawItem>& items, std::uint64_t& skipped)
{
    items.clear();
    skipped = 0;
    const std::size_t ground_first = ground.empty() ? commands.size() : ground.front().command; // mm13: команды земли - в конце кадра подряд
    items.reserve(commands.size());
    for (const lib::DrawRun& run : runs)
        for (std::uint32_t k = run.first; k < run.first + run.count && k < commands.size() && k < records.size(); ++k)
        {
            const lib::DrawCommand& c = commands[k];
            const lib::DrawRecord& r = records[k];
            if (!c.count || !c.instances || r.tint < 0.f)
                continue;
            if (shadow && r.no_shadow > 0.f) // mm17: низкая трава в игре тени не отбрасывает
                continue;
            // в карту тени полупрозрачное не идёт вовсе (и вода тоже)
            if (run.pass == lib::PASS_BLEND && (shadow || static_cast<int>(r.tint) != lib::TINT_WATER))
            {
                ++skipped;
                continue;
            }
            if (r.alpha > 0.f && run.texture_array < 0) // mm10: вырезаемое без своей текстуры - сплошная плоскость; не рисуем
            {
                ++skipped;
                continue;
            }
            DrawItem it;
            it.count = c.count;
            it.instances = c.instances;
            it.first = c.first;
            it.base_vertex = c.base_vertex;
            it.base_instance = c.base_instance;
            for (int a = 0; a < 3; ++a)
                it.offset[a] = r.offset[a];
            it.tint = r.tint;
            it.array = run.texture_array;
            it.layer = r.layer;
            it.alpha = r.alpha;
            it.lod = r.lod;
            it.two_sided = run.pass != lib::PASS_SOLID;
            if (k >= ground_first && k - ground_first < ground.size() && ground[k - ground_first].command == k)
            {
                const lib::WorldOwner::GroundDraw& g = ground[k - ground_first];
                it.ground = true;
                it.guv[0] = g.uv0[0];
                it.guv[1] = g.uv0[1];
                it.guv[2] = g.duv[0];
                it.guv[3] = g.duv[1];
                it.gworld[0] = g.world[0];
                it.gworld[1] = g.world[1];
                it.gdetail[0] = g.detail0[0];
                it.gdetail[1] = g.detail0[1];
                it.gdetail[2] = g.inv_repeat;
                for (int a = 0; a < 4; ++a)
                {
                    it.glayers[a] = g.layers[a];
                    it.gnormals[a] = g.normals[a];
                }
                it.gdetail_array = g.detail_array;
            }
            items.push_back(it);
        }
}

void build_items(State& s)
{
    s.items.clear();
    s.skipped = 0;
    if (!s.draw || !s.sink.gpu || s.sink.gpu_failed)
        return;
    items_of(s.world.commands(), s.world.records(), s.world.runs(), s.world.ground_draws(), false, s.items, s.skipped);
}

void close_world(State& s)
{
    s.world.close();
    s.items.clear();
    if (s.sink.gpu && s.sink.gpu->release)
        s.sink.gpu->release();
    s.sink.rt_closed(); // mm16
    s.rt_busy = false;
    s.rt_step_built = 0;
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
    close_world(s); // прежний мир и его буферы
    s.sink = CountingSink();
    s.sink.gpu = g_gpu.resize && g_gpu.write ? &g_gpu : nullptr;
    s.told_failed = false;
    s.rt_asked = false; // mm16: возможности устройства спросит первый шаг мира
    s.rt_reset = false;
    s.rt_step_built = 0;
    s.rt_busy = false;
    s.options.limits.queue_for(s.options.threads, s.queue);
    const bool textures = s.sink.gpu && s.sink.gpu->tex_array && s.sink.gpu->tex_write && s.tex_side > 0;
    if (!textures)
        s.options.limits.textures = 0; // текстуры без рендера не нужны - их файлы не читаются
    s.options.limits.texture_side = textures ? s.tex_side : 0;
    s.sink.arrays.budget = s.tex_budget_mb << 20;
    s.options.accept_ms = s.accept_ms;
    const lib::OwnerLimits fresh;
    s.options.limits.vertices = fresh.vertices;
    s.options.limits.indices = fresh.indices;
    if (s.sink.gpu) // с видеокартой буферы сразу большие: рост - это копия буфера и пауза в кадре (mm8: 11 раз до покоя)
    {
        s.options.limits.vertices = (std::min)(fresh.vertices_most, 8u << 20);
        s.options.limits.indices = (std::min)(fresh.indices_most, 24u << 20);
    }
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
    say("* [LW] open: video card %s",
        !s.sink.gpu           ? "not connected - the world is only counted" :
            s.sink.gpu_failed ? "connected, but its buffers were not made - the world is only counted" :
                                "connected");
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
        close_world(s);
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
    else if (what == "ground")
    {
        if (one)
            s.view.ground = v[0] != 0.0;
        if (w.size() >= 2 && number(w[1], v[1]) && v[1] >= 50.0 && v[1] <= 20000.0)
            s.view.ground_range = v[1];
        say("* [LW] ground: %d, within %.0f m", s.view.ground ? 1 : 0, s.view.ground_range);
    }
    else if (what == "shadow")
    {
        if (one)
            s.shadows = v[0] != 0.0;
        say("* [LW] shadow: %d - the world %s drawn into the sun's shadow maps", s.shadows ? 1 : 0, s.shadows ? "is" : "is not");
    }
    else if (what == "rt")
    {
        if (one)
        {
            const bool on = v[0] != 0.0;
            if (s.rt && !on)
                s.rt_reset = true; // построенное отпустит ближайший шаг мира
            s.rt = on;
        }
        if (w.size() >= 2 && number(w[1], v[1]) && v[1] >= 1.0 && v[1] <= 1e9)
            s.rt_budget = static_cast<std::uint64_t>(v[1]);
        say("* [LW] rt: %d - acceleration structures of the meshes in the buffers %s built, up to %llu triangles a step", s.rt ? 1 : 0,
            s.rt ? "are" : "are not", static_cast<unsigned long long>(s.rt_budget));
    }
    else if (what == "gdetail")
    {
        if (one)
            s.view.ground_detail = v[0] != 0.0;
        if (w.size() >= 2 && number(w[1], v[1]) && v[1] >= 0.0 && v[1] <= 40.0)
            s.gblend = static_cast<float>(v[1]);
        if (w.size() >= 3 && number(w[2], v[2]) && v[2] >= 0.0 && v[2] <= 4.0)
            s.grelief = static_cast<float>(v[2]);
        say("* [LW] gdetail: %d, blending %.1f, relief %.2f", s.view.ground_detail ? 1 : 0, static_cast<double>(s.gblend), static_cast<double>(s.grelief));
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
    else if (what == "draw")
    {
        if (one)
            s.draw = v[0] != 0.0;
        say("* [LW] draw: %d", s.draw ? 1 : 0);
    }
    else if (what == "cull")
    {
        static const char* const names[3] = { "ccw", "cw", "none" };
        for (int k = 0; k < 3; ++k)
            if (!w.empty() && w[0] == names[k])
                s.cull = k;
        say("* [LW] cull: %s", names[s.cull]);
    }
    else if (what == "tex")
    {
        if (one && v[0] >= 0.0 && v[0] <= 4096.0)
            s.tex_side = static_cast<std::uint32_t>(v[0]);
        if (one && w.size() >= 2 && number(w[1], v[1]) && v[1] >= 16.0 && v[1] <= 65536.0)
            s.tex_budget_mb = static_cast<std::uint64_t>(v[1]);
        say("* [LW] tex: side %u%s, up to %llu MB of video memory (from the next lw_open)", s.tex_side, s.tex_side ? "" : " - no textures",
            static_cast<unsigned long long>(s.tex_budget_mb));
    }
    else if (what == "accept")
    {
        if (one && v[0] >= 0.1 && v[0] <= 100.0)
            s.accept_ms = v[0];
        say("* [LW] accept: up to %.1f ms of a frame (from the next lw_open)", s.accept_ms);
    }
    else if (what == "level")
    {
        if (one)
            s.level = v[0] != 0.0;
        say("* [LW] level: %d - while a world is open and drawn, the game level is %s", s.level ? 1 : 0,
            s.level ? "drawn too" : "not drawn (the world is the location; sky and weather stay)");
    }
    else if (what == "stat")
    {
        sync_level(s);
        stat_line(s, "stat");
    }
    else
        say("! [LW] unknown command '%s'", what.c_str());
    sync_level(s);
}

void frame(const Camera& camera)
{
    std::lock_guard<std::mutex> lock(g_guard);
    if (!g_state || !g_state->world.is_open())
        return;
    State& s = *g_state;
    if (s.stepped && s.frame == camera.frame)
        return; // mm14: движок зовёт кадр дважды (до задач каскадов солнца и в начале рисования) - шаг один
    s.stepped = true;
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
    build_items(s);
    rt_step(s); // mm16: структуры ускорения сеток, пришедших в буферы
    if (s.sink.gpu && s.sink.gpu->flush && !s.sink.gpu_failed)
        s.sink.gpu->flush();
    if (s.sink.gpu_failed && !s.told_failed)
    {
        s.told_failed = true;
        say("! [LW] video card: a buffer was not made - the world goes on being read, but is not drawn");
    }
    sync_level(s); // mm11: буфера не стало - уровень игры снова виден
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
    close_world(*g_state);
    delete g_state;
    g_state = nullptr;
    g_level_hidden.store(false, std::memory_order_relaxed);
    g_shadow_wanted.store(false, std::memory_order_relaxed);
}

void set_gpu(const Gpu& gpu)
{
    std::lock_guard<std::mutex> lock(g_guard);
    g_gpu = gpu;
}

bool draw_frame(unsigned frame, DrawFrame& out)
{
    std::lock_guard<std::mutex> lock(g_guard);
    out.items.clear();
    if (!g_state || !g_state->world.is_open() || g_state->frame != frame || g_state->items.empty())
        return false;
    out.items = g_state->items;
    out.cull = g_state->cull;
    out.ground_blend = g_state->gblend;
    out.ground_relief = g_state->grelief;
    return true;
}

bool level_hidden()
{
    return g_level_hidden.load(std::memory_order_relaxed);
}

bool shadow_wanted()
{
    return g_shadow_wanted.load(std::memory_order_relaxed);
}

bool shadow_frame(unsigned frame, const float* planes, unsigned plane_count, DrawFrame& out)
{
    std::lock_guard<std::mutex> lock(g_guard);
    out.items.clear();
    if (!g_state ||
        !g_state->world.is_open() ||
        g_state->frame != frame ||
        !g_state->draw ||
        !g_state->shadows ||
        !g_state->sink.gpu ||
        g_state->sink.gpu_failed ||
        !planes)
        return false;
    State& s = *g_state;
    // плоскости движка смотрят наружу и заданы в его мире; потоку - внутрь и от точки, что стоит в начале мира движка
    std::vector<double> pl(static_cast<std::size_t>(plane_count) * 4);
    for (std::size_t k = 0; k < pl.size(); ++k)
        pl[k] = -static_cast<double>(planes[k]);
    std::vector<lib::DrawCommand> commands;
    std::vector<lib::DrawRecord> records;
    std::vector<lib::DrawRun> runs;
    std::vector<lib::WorldOwner::GroundDraw> ground;
    s.world.frame_for(s.anchor, pl.data(), plane_count, s.anchor, commands, records, runs, ground);
    std::uint64_t skipped = 0;
    items_of(commands, records, runs, ground, true, out.items, skipped);
    out.cull = s.cull;
    out.ground_blend = s.gblend;
    out.ground_relief = s.grelief;
    return !out.items.empty();
}

void shadow_done(unsigned frame, std::uint32_t draws, std::uint64_t triangles)
{
    std::lock_guard<std::mutex> lock(g_guard);
    if (!g_state)
        return;
    State& s = *g_state;
    if (s.shadow_frame != frame)
    {
        s.shadow_frame = frame;
        s.shadow_lists = s.shadow_draws = 0;
        s.shadow_triangles = 0;
    }
    ++s.shadow_lists;
    s.shadow_draws += draws;
    s.shadow_triangles += triangles;
}

void draw_done(unsigned frame, std::uint32_t draws, std::uint64_t triangles)
{
    std::lock_guard<std::mutex> lock(g_guard);
    if (!g_state)
        return;
    g_state->drawn_frame = frame;
    g_state->drawn = draws;
    g_state->drawn_triangles = triangles;
}
} // namespace xray::render::lw
