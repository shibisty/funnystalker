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
#include <functional>
#include <map>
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
        const bool placed = arrays.place(texture, image, array, layer, created, detail ? lib::ground_detail_group : 0,
            detail ? lib::ground_detail_layers : 0, !detail);
        for (const int gone : arrays.take_dropped()) // mm24: опустевшие массивы уступили память
            if (gpu->tex_drop)
                gpu->tex_drop(gone);
        if (!placed)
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
        ++tex_put; // mm24: слой может достаться другой - сцене лучей собраться заново
    }

    // mm24: место под новую картинку и сколько его всего у текстур мира: слои земли и её карта цвета - вне счёта, и немного
    // остаётся на неполные массивы
    std::vector<int> room_for(const lib::TextureImage& image, const std::function<std::int64_t(int)>& idle) override
    {
        return tex_failed ? std::vector<int>() : arrays.room(image, idle);
    }

    std::uint64_t texture_budget() const override
    {
        std::uint64_t ground = 0;
        for (const lib::TextureArrays::Array& a : arrays.arrays())
        {
            if (a.group)
                ground += a.layers * a.layer_bytes;
            else
                for (const int t : a.owner)
                    ground += t >= lib::ground_texture_base ? a.layer_bytes : 0u;
        }
        return (std::max)((arrays.budget - (std::min)(arrays.budget, ground)) * 4 / 5, std::uint64_t(16) << 20);
    }

    // mm16: сетки, лежащие в буферах (уровни моделей, плитки земли), - что нужно структурам ускорения лучей. Счёт
    // ведётся всегда; строятся структуры шагом мира (rt_step), когда трассировка включена (lw_rt 1)
    struct Geometry
    {
        std::uint32_t v0 = 0, nv = 0, i0 = 0, ni = 0;
        std::vector<lib::GeometryPart> parts;
        std::vector<std::uint32_t> traced; // mm19: части, что ушли в структуру, по порядку - места в parts
        std::uint64_t triangles = 0;
        int state = 0;                     // 0 - структуры нет, 1 - построена, 2 - построить не удалось
        std::uint64_t bytes = 0, kept = 0; // сколько занимает структура и сколько видеокарта держит под неё
    };

    std::unordered_map<std::uint64_t, Geometry> geometry;
    std::deque<std::uint64_t> rt_wait; // очередь на построение; ушедшие и уже построенные пропускаются
    std::uint64_t rt_built = 0, rt_triangles = 0, rt_bytes = 0, rt_kept = 0, rt_failed = 0, rt_builds = 0, rt_drops = 0;
    std::unordered_map<std::uint32_t, std::uint64_t> at_vertex; // mm19: чья сетка начинается с этой вершины (команды кадра называют её)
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
        forget_vertex(g, id);
        g = Geometry();
        g.v0 = v0;
        g.nv = nv;
        g.i0 = i0;
        g.ni = ni;
        g.parts.assign(parts, parts + count);
        for (const lib::GeometryPart& part : g.parts)
            g.triangles += part.count / 3;
        if (g.triangles)
        {
            rt_wait.push_back(id);
            at_vertex[v0] = id;
        }
    }

    void forget_vertex(const Geometry& g, std::uint64_t id)
    {
        const auto at = at_vertex.find(g.v0);
        if (at != at_vertex.end() && at->second == id)
            at_vertex.erase(at);
    }

    void geometry_dropped(std::uint64_t id) override
    {
        const auto it = geometry.find(id);
        if (it == geometry.end())
            return;
        rt_forget(it->second, id);
        forget_vertex(it->second, id);
        geometry.erase(it);
    }

    // Мир закрыт: буферы и все структуры видеокарта отпускает разом (Gpu::release) - счёт начинается заново
    void rt_closed()
    {
        geometry.clear();
        at_vertex.clear();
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
    // mm21: материалы. materials - снимок таблицы потока данных с учётом команды mat; списки кадра и теней берут его, не копируя
    bool mat = true;
    float relief = 1.f;
    bool mat_stale = true; // команда mat или другой мир: снимок сделать заново
    std::uint64_t mat_made = 0;
    std::shared_ptr<const std::vector<MaterialRow>> materials;
    unsigned log_every = 0;
    unsigned queue = 32; // заданий «в работе» на рабочий поток (модели и уровни)
    unsigned frame = 0;
    bool stepped = false; // mm14: шаг кадра frame уже сделан - второй вызов frame() с тем же номером ничего не делает
    bool was_settled = false;
    double since_open_ms = 0.0;
    std::chrono::steady_clock::time_point opened;
    // mm9: текстуры и приём
    std::uint32_t tex_side = 4096;      // наибольшая сторона текстуры (0 - без текстур); mm24: сколько взять - по нужде
    std::uint64_t tex_budget_mb = 0;    // сколько видеопамяти можно занять массивами текстур; 0 - четверть памяти видеокарты
    double tex_texels = 2.0;            // mm24: точек картинки на пиксель у только что прочитанной; 0 - все одной стороны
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
    // mm19 (LW12b): общая сцена для лучей
    struct Scene
    {
        bool built = false, failed = false;
        unsigned frame = 0;          // в каком кадре собрана
        std::uint64_t builds = 0;    // сколько раз собиралась
        std::uint64_t sum = 0;       // сумма того, из чего собрана: отбор повторился и дал то же - видеокарту не трогать
        // из чего собрана: сменилось - собирается заново
        std::int64_t selects = -1;
        std::uint64_t rt_builds = 0, rt_drops = 0, tex_put = 0, mat_made = 0;
        int cull = 0;
        double anchor[3] = { 0.0, 0.0, 0.0 };
        // последняя сборка
        std::uint32_t instances = 0, left_out = 0; // расстановок; не вошли - больше предела
        std::size_t groups = 0, waiting = 0;       // групп; групп, чьей сетке структура ещё не построена
        std::size_t rows = 0, rows_raw = 0, asked = 0; // строк таблицы материалов, было до сведения одинаковых; групп, где луч спрашивает
        std::uint64_t triangles = 0, bytes = 0;
        double ms = 0.0, worst_ms = 0.0;
        bool told = false; // о сцене устоявшегося мира уже сказано
        // рабочие списки: память между сборками остаётся
        std::vector<lib::DrawCommand> commands;
        std::vector<lib::DrawRecord> records;
        std::vector<lib::DrawRun> runs;
        std::vector<lib::WorldOwner::GroundDraw> ground;
        std::vector<RtGroup> list;
        std::vector<RtRow> raw, table;
        std::vector<RtGround> grounds;
        std::vector<RtLamp> lamps; // mm22
    } scene;
    std::uint32_t scene_most = 1u << 20; // больше расстановок в сцену не берётся
    double rt_ms = 0.0, rt_worst_ms = 0.0; // mm19: сколько занял шаг построения структур сеток
    int rt_view = 0;                       // проверочный вид лучами
    bool rt_sun = false;                   // mm20: тень от солнца лучами
    int rt_sun_rays = 1;                   // лучей на пиксель
    float rt_sun_size = 1.f;               // во сколько раз солнце шире настоящего
    bool rt_sun_all = true;                // тень и от низкой травы, которой в игре её не положено
    // mm22: кадр лучами
    bool path = false; // показывать его вместо обычного
    RtPath path_as;    // настройки
    double lamp_warm = lib::lamp_warm; // mm24: температура белых ламп; 0 - как в игре
    unsigned shot = 0, shots = 0; // заказанный снимок (0 - нет) и сколько их было
    unsigned shot_samples = 256, shot_scale = 1;
    std::string shot_file;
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
std::atomic<int> g_rt_view{ 0 };            // mm19
std::atomic<int> g_rt_sun{ 0 };             // mm20: лучей на пиксель, 0 - тень от карт
std::atomic<float> g_rt_sun_size{ 1.f };
std::atomic<bool> g_rt_sun_all{ true };
std::atomic<bool> g_rt_path{ false }; // mm22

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
    const bool rays = drawn && s.rt && s.scene.built;
    g_rt_view.store(rays ? s.rt_view : 0, std::memory_order_relaxed);
    g_rt_sun_size.store(s.rt_sun_size, std::memory_order_relaxed); // mm20
    g_rt_sun_all.store(s.rt_sun_all, std::memory_order_relaxed);
    g_rt_sun.store(rays && s.rt_sun && !s.level ? s.rt_sun_rays : 0, std::memory_order_relaxed);
    g_rt_path.store(rays && (s.path || s.shot), std::memory_order_relaxed); // mm22
}

// mm22: лампы вокруг камеры - сцене лучей, в мире движка.
void lamps_of(State& s, std::vector<RtLamp>& out)
{
    out.clear();
    constexpr double degrees = 3.14159265358979 / 180.0;
    for (const lib::CellLight* l : s.world.owner().stream().lights_near(s.view.cam, (std::min)(s.view.range, 300.0), rt_lamps_most))
    {
        RtLamp q;
        double colour[3];
        lib::lamp_colour(*l, s.lamp_warm, colour);
        for (int a = 0; a < 3; ++a)
        {
            q.at[a] = static_cast<float>(l->pos[a] - s.anchor[a]);
            q.colour[a] = static_cast<float>(colour[a]) * l->intensity;
        }
        q.indirect = l->indirect ? 1.f : 0.f;
        const double length = std::sqrt(l->dir[0] * l->dir[0] + l->dir[1] * l->dir[1] + l->dir[2] * l->dir[2]);
        for (int a = 0; a < 3 && length > 1e-6; ++a)
            q.dir[a] = static_cast<float>(l->dir[a] / length);
        q.range = l->range;
        q.shadow = l->shadows ? 1.f : 0.f;
        if (l->kind == "spot")
        {
            q.kind = 1.f;
            const double outer = (std::min)((std::max)(static_cast<double>(l->cone[1]), 1.0), 89.0);
            q.cone = static_cast<float>(std::cos(outer * degrees));
            q.inner = static_cast<float>(std::cos((std::min)((std::max)(static_cast<double>(l->cone[0]), 0.0), outer) * degrees));
        }
        else if (l->kind == "rect")
            q.kind = 2.f;
        out.push_back(q);
    }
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
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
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
        g.traced.clear();
        for (std::uint32_t p = 0; p < g.parts.size() && g.traced.size() < rt_parts_most; ++p)
        {
            const lib::GeometryPart& part = g.parts[p];
            if (part.count < 3 || part.first + part.count > g.ni)
                continue;
            g.traced.push_back(p); // mm19: по этому порядку луч называет часть (GeometryIndex)
            s.rt_parts.push_back(g.i0 + part.first);
            s.rt_parts.push_back(part.count - part.count % 3);
            s.rt_parts.push_back(part.kind == 0 ? 1u : part.kind == 2 ? 2u : 0u); // вырезанное и полупрозрачное луч проверяет сам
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
        s.rt_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        s.rt_worst_ms = (std::max)(s.rt_worst_ms, s.rt_ms);
    }
    if (s.rt_busy && k.rt_wait.empty())
    {
        s.rt_busy = false;
        say("* [LW] rt: built - %llu acceleration structures for %zu meshes in the buffers: %llu triangles, %.1f MB (the video card keeps %.1f MB; %llu "
            "are smaller than 64 KB), not built %llu; the last %llu steps with building took %.2f s (the processor's part of a step - up to %.1f ms)",
            static_cast<unsigned long long>(k.rt_built), k.geometry.size(), static_cast<unsigned long long>(k.rt_triangles),
            static_cast<double>(k.rt_bytes) / 1048576.0, static_cast<double>(k.rt_kept) / 1048576.0, static_cast<unsigned long long>(k.rt_small),
            static_cast<unsigned long long>(k.rt_failed), static_cast<unsigned long long>(s.rt_steps),
            std::chrono::duration<double>(std::chrono::steady_clock::now() - s.rt_since).count(), s.rt_worst_ms);
    }
}

// mm19 (LW12b): общая сцена мира для лучей. Собирается из последнего отбора без пирамиды камеры: луч летит и туда, куда
// камера не смотрит. Уровни моделей и расстановки - те же, что рисует кадр (и трава), материал части - та же строка, что
// у вызова рисования. Команды одной группы расстановок (общая первая матрица и сетка) - один экземпляр сцены на
// расстановку; какой части команда - по первому индексу.
void scene_drop(State& s)
{
    if (s.scene.built && s.sink.gpu && s.sink.gpu->scene_drop)
        s.sink.gpu->scene_drop();
    s.scene.built = false;
    s.scene.selects = -1;
    s.scene.told = false;
}

void scene_step(State& s)
{
    CountingSink& k = s.sink;
    State::Scene& c = s.scene;
    const bool can = s.rt && s.draw && k.gpu && !k.gpu_failed && k.gpu->scene_build && (s.rt_caps & 2u);
    if (!can)
    {
        scene_drop(s);
        return;
    }
    if (c.failed)
        return;
    const std::int64_t selects = s.world.stats().selects;
    const bool gone = c.rt_drops != k.rt_drops; // структура какой-то сетки отпущена: прежняя сцена на неё ссылается
    const bool other = gone || c.rt_builds != k.rt_builds || !c.built; // структуры не те, что были
    const bool changed = gone || c.selects != selects || c.rt_builds != k.rt_builds || c.tex_put != k.tex_put || c.mat_made != s.mat_made || c.cull != s.cull ||
        c.anchor[0] != s.anchor[0] || c.anchor[1] != s.anchor[1] || c.anchor[2] != s.anchor[2];
    if (!changed)
        return;
    // пока мир читается, меняется он каждый кадр: сцена поспевает за ним раз в несколько кадров
    if (c.built && !gone && (!s.world.stats().settled || !k.rt_wait.empty()) && s.frame - c.frame < 8)
        return;
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    s.world.frame_for(s.anchor, nullptr, 0, s.anchor, c.commands, c.records, c.runs, c.ground);
    c.list.clear();
    c.raw.clear();
    c.table.clear();
    c.grounds.clear();
    c.waiting = c.asked = 0;
    c.triangles = 0;
    c.left_out = 0;
    const std::size_t ground_first = c.ground.empty() ? c.commands.size() : c.ground.front().command;
    const std::uint32_t most = s.rt_limits[0] ? (std::min)(s.scene_most, s.rt_limits[0]) : s.scene_most;
    std::unordered_map<std::uint64_t, std::uint32_t> group_of; // (первая матрица, первая вершина) -> место в c.list; ~0 - не вошла
    group_of.reserve(c.commands.size());
    std::vector<const CountingSink::Geometry*> meshes; // сетка группы
    std::uint32_t total = 0;
    for (const lib::DrawRun& run : c.runs)
        for (std::uint32_t n = run.first; n < run.first + run.count && n < c.commands.size() && n < c.records.size(); ++n)
        {
            const lib::DrawCommand& d = c.commands[n];
            const lib::DrawRecord& r = c.records[n];
            if (!d.count || !d.instances)
                continue;
            const std::uint64_t name = (static_cast<std::uint64_t>(d.base_instance) << 32) | static_cast<std::uint32_t>(d.base_vertex);
            const auto [at, fresh] = group_of.emplace(name, ~0u);
            if (fresh)
            {
                const auto mesh = k.at_vertex.find(static_cast<std::uint32_t>(d.base_vertex));
                const auto g = mesh == k.at_vertex.end() ? k.geometry.end() : k.geometry.find(mesh->second);
                if (g == k.geometry.end() || g->second.state != 1)
                {
                    ++c.waiting; // структура ещё не построена - расстановки войдут, когда будет
                    continue;
                }
                if (d.instances > most - total)
                {
                    c.left_out += d.instances;
                    continue;
                }
                RtGroup group;
                group.geometry = g->first;
                group.matrix = d.base_instance;
                group.instances = d.instances;
                group.first = total;
                group.row = static_cast<std::uint32_t>(c.raw.size());
                for (int a = 0; a < 3; ++a)
                    group.offset[a] = r.offset[a];
                group.flags = r.no_shadow > 0.f ? 0u : static_cast<std::uint32_t>(RT_GROUP_SHADOW);
                at->second = static_cast<std::uint32_t>(c.list.size());
                c.list.push_back(group);
                meshes.push_back(&g->second);
                total += d.instances;
                c.triangles += g->second.triangles * d.instances;
                // строки всех частей структуры; о какой команды нет - та в этих материалах не рисуется
                for (const std::uint32_t p : g->second.traced)
                {
                    RtRow row;
                    row.first = g->second.i0 + g->second.parts[p].first;
                    row.vertex = g->second.v0;
                    c.raw.push_back(row);
                }
            }
            if (at->second == ~0u)
                continue;
            const RtGroup& group = c.list[at->second];
            const std::size_t parts = meshes[at->second]->traced.size();
            RtRow* row = nullptr;
            for (std::size_t p = 0; p < parts && !row; ++p)
                if (c.raw[group.row + p].first == d.first)
                    row = &c.raw[group.row + p];
            if (!row || r.tint < 0.f)
                continue;
            row->array = run.texture_array;
            row->layer = r.layer;
            row->alpha = r.alpha;
            row->tint = r.tint;
            row->normal_array = static_cast<int>(r.normal[0]); // mm21
            row->normal_layer = r.normal[1];
            row->mask_array = static_cast<int>(r.mask[0]);
            row->mask_layer = r.mask[1];
            row->detail_array = static_cast<int>(r.detail[0]); // mm24
            row->detail_layer = r.detail[1];
            row->shape_array = static_cast<int>(r.shape[0]);
            row->shape_layer = r.shape[1];
            row->ground = static_cast<std::uint32_t>(r.material); // у земли ниже - её запись
            row->flags = (run.pass != lib::PASS_SOLID || s.cull == 2) ? static_cast<std::uint32_t>(RT_ROW_TWO_SIDED) : 0u;
            // что из этого видно в G-буфере - то же правило, что у items_of
            const bool blend = run.pass == lib::PASS_BLEND && static_cast<int>(r.tint) != lib::TINT_WATER;
            // mm23: стекло; осколки обычный кадр рисует непрозрачными (settle_shards), а луч - стеклом
            const std::size_t look = static_cast<std::size_t>(row->ground);
            const bool glass = (blend && static_cast<int>(r.tint) == lib::TINT_GLASS) ||
                (look < s.materials->size() && static_cast<int>((*s.materials)[look].v[16]) == lib::SHADE_GLASS);
            if (blend || glass)
            {
                row->flags |= RT_ROW_BLEND | (glass ? RT_ROW_GLASS : 0);
                const CountingSink::Geometry& mesh = *meshes[at->second];
                if (mesh.parts[mesh.traced[static_cast<std::size_t>(row - &c.raw[group.row])]].closed)
                    row->flags |= RT_ROW_CLOSED;
            }
            if (!blend && !(r.alpha > 0.f && run.texture_array < 0))
                row->flags |= RT_ROW_DRAWN;
            if (n >= ground_first && n - ground_first < c.ground.size() && c.ground[n - ground_first].command == n)
            {
                const lib::WorldOwner::GroundDraw& g = c.ground[n - ground_first];
                RtGround t;
                t.uv[0] = g.uv0[0];
                t.uv[1] = g.uv0[1];
                t.uv[2] = g.duv[0];
                t.uv[3] = g.duv[1];
                t.detail[0] = g.detail0[0];
                t.detail[1] = g.detail0[1];
                t.detail[2] = g.inv_repeat;
                t.detail[3] = g.detail_array >= 0 ? 1.f : 0.f;
                for (int a = 0; a < 4; ++a)
                {
                    t.layers[a] = g.layers[a];
                    t.normals[a] = g.normals[a];
                }
                t.world[0] = g.world[0];
                t.world[1] = g.world[1];
                t.world[2] = static_cast<float>(g.detail_array);
                row->flags |= RT_ROW_GROUND;
                row->ground = static_cast<std::uint32_t>(c.grounds.size());
                c.grounds.push_back(t);
            }
        }
    c.rows_raw = c.raw.size();
    // одинаковые наборы строк (та же сетка в тех же материалах - в сотнях ячеек) - один раз
    std::unordered_multimap<std::uint64_t, std::pair<std::uint32_t, std::uint32_t>> known; // сумма набора -> (первая строка, строк)
    known.reserve(c.list.size());
    for (std::size_t n = 0; n < c.list.size(); ++n)
    {
        RtGroup& group = c.list[n];
        const CountingSink::Geometry& mesh = *meshes[n];
        const std::uint32_t parts = static_cast<std::uint32_t>(mesh.traced.size());
        const RtRow* rows = c.raw.data() + group.row;
        // свойства экземпляра: стороны граней у него одни на все части, поэтому, где части разные, решает тот, кто
        // пускает луч, - по строке
        bool one = false, two = false, plain = true, ask = false;
        for (std::uint32_t p = 0; p < parts; ++p)
        {
            const bool drawn = (rows[p].flags & RT_ROW_DRAWN) != 0;
            const bool solid = drawn && !(rows[p].alpha > 0.f) && !(rows[p].flags & RT_ROW_BLEND);
            plain = plain && solid;
            ask = ask || (!solid && mesh.parts[mesh.traced[p]].kind == 0); // в структуре часть помечена непрозрачной
            if (rows[p].flags)
                ((rows[p].flags & RT_ROW_TWO_SIDED) ? two : one) = true;
        }
        if (two)
            group.flags |= RT_GROUP_NO_CULL;
        if (one && two)
        {
            ask = true;
            plain = false;
        }
        group.flags |= plain ? static_cast<std::uint32_t>(RT_GROUP_PLAIN) : (ask ? static_cast<std::uint32_t>(RT_GROUP_ASK) : 0u);
        if (s.cull == 1)
            group.flags |= RT_GROUP_CCW;
        c.asked += plain ? 0u : 1u;
        std::uint64_t sum = 1469598103934665603ull;
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(rows);
        for (std::size_t b = 0; b < parts * sizeof(RtRow); ++b)
            sum = (sum ^ bytes[b]) * 1099511628211ull;
        std::uint32_t found = ~0u;
        const auto same = known.equal_range(sum);
        for (auto it = same.first; it != same.second && found == ~0u; ++it)
            if (it->second.second == parts && std::memcmp(c.table.data() + it->second.first, rows, parts * sizeof(RtRow)) == 0)
                found = it->second.first;
        if (found == ~0u)
        {
            found = static_cast<std::uint32_t>(c.table.size());
            c.table.insert(c.table.end(), rows, rows + parts);
            known.emplace(sum, std::make_pair(found, parts));
        }
        group.row = found;
    }
    c.selects = selects;
    c.rt_builds = k.rt_builds;
    c.rt_drops = k.rt_drops;
    c.tex_put = k.tex_put;
    c.mat_made = s.mat_made;
    c.cull = s.cull;
    for (int a = 0; a < 3; ++a)
        c.anchor[a] = s.anchor[a];
    c.frame = s.frame;
    c.instances = total;
    c.groups = c.list.size();
    c.rows = c.table.size();
    if (c.list.empty()) // мира рядом ещё нет или структуры его сеток не построены
    {
        const std::int64_t seen = c.selects;
        scene_drop(s);
        c.selects = seen;
        return;
    }
    std::uint64_t sum = 1469598103934665603ull;
    const auto mix = [&sum](const void* data, std::size_t bytes)
    {
        const unsigned char* p = static_cast<const unsigned char*>(data);
        for (std::size_t b = 0; b + 8 <= bytes; b += 8)
        {
            std::uint64_t word = 0;
            std::memcpy(&word, p + b, 8);
            sum = (sum ^ word) * 0x9E3779B97F4A7C15ull;
            sum ^= sum >> 32;
        }
    };
    static_assert(sizeof(RtGroup) == 40, "no gaps: the sum takes the bytes as they are");
    mix(c.list.data(), c.list.size() * sizeof(RtGroup));
    mix(c.table.data(), c.table.size() * sizeof(RtRow));
    mix(c.grounds.data(), c.grounds.size() * sizeof(RtGround));
    mix(s.materials->data(), s.materials->size() * sizeof(MaterialRow));
    lamps_of(s, c.lamps); // mm22
    mix(c.lamps.data(), c.lamps.size() * sizeof(RtLamp));
    const auto took = [&]
    {
        c.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        c.worst_ms = (std::max)(c.worst_ms, c.ms);
    };
    // раз, когда мир прочитан и все структуры построены: последний отбор мог дать ту же сцену, что уже собрана
    const auto tell = [&]
    {
        if (!c.told && s.world.stats().settled && k.rt_wait.empty() && !c.waiting)
        {
            c.told = true;
            say("* [LW] rt scene: %u instances in %zu groups (%zu ask the ray's sender), %zu rows of materials (%zu before the same ones were joined), "
                "%zu ground tiles, %zu lamps, %llu triangles, %.1f MB; left out %u; the processor's part %.1f ms (up to %.1f ms, builds %llu)",
                c.instances, c.groups, c.asked, c.rows, c.rows_raw, c.grounds.size(), c.lamps.size(), static_cast<unsigned long long>(c.triangles),
                static_cast<double>(c.bytes) / 1048576.0, c.left_out, c.ms, c.worst_ms, static_cast<unsigned long long>(c.builds));
        }
    };
    if (!other && sum == c.sum)
    {
        took();
        tell();
        return;
    }
    c.sum = sum;
    RtScene scene;
    scene.groups = c.list.data();
    scene.rows = c.table.data();
    scene.grounds = c.grounds.data();
    scene.group_count = static_cast<std::uint32_t>(c.list.size());
    scene.row_count = static_cast<std::uint32_t>(c.table.size());
    scene.ground_count = static_cast<std::uint32_t>(c.grounds.size());
    scene.materials = s.materials->data();
    scene.material_count = static_cast<std::uint32_t>(s.materials->size());
    scene.lamps = c.lamps.data();
    scene.lamp_count = static_cast<std::uint32_t>(c.lamps.size());
    scene.instances = total;
    scene.ground_blend = s.gblend;
    scene.ground_relief = s.grelief;
    c.bytes = 0;
    c.built = k.gpu->scene_build(scene, &c.bytes);
    took();
    if (!c.built)
    {
        c.failed = true;
        say("! [LW] rt scene: not built - no rays into the world (lw_rt 0 and 1 to try again)");
        return;
    }
    ++c.builds;
    tell();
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
    if (s.world.is_open() && s.options.limits.texture_texels > 0.0 && s.options.limits.texture_side) // mm24
    {
        const lib::Stream& stream = s.world.owner().stream();
        std::map<std::uint32_t, unsigned> sides;
        for (std::size_t t = 0; t < stream.textures(); ++t)
            if (stream.texture_state(static_cast<int>(t)) == 1)
                ++sides[stream.texture_side(static_cast<int>(t))];
        std::string list;
        for (const auto& side : sides)
            list += (list.empty() ? "" : ", ") + std::to_string(side.first) + " x" + std::to_string(side.second);
        say("* [LW] %s: textures by need: those in sight ask for %.1f MB, needs cut to %.2f to fit %.1f MB; sides: %s", why,
            static_cast<double>(stream.texture_wish()) / 1048576.0, stream.texture_share(), static_cast<double>(s.sink.texture_budget()) / 1048576.0,
            list.c_str());
    }
    // mm21: материалы
    std::size_t reliefs = 0, masks = 0;
    for (const DrawItem& it : s.items)
    {
        reliefs += it.normal_array >= 0 ? 1u : 0u;
        masks += it.mask_array >= 0 ? 1u : 0u;
    }
    say("* [LW] %s: materials %d, relief %.2f: %zu in the table; calls with a relief map %zu, with a mask %zu", why, s.mat ? 1 : 0,
        static_cast<double>(s.relief), s.materials ? s.materials->size() : std::size_t(0), reliefs, masks);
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
    // mm19: общая сцена для лучей
    say("* [LW] %s: rt scene %s: instances %u in %zu groups (%zu ask), material rows %zu of %zu, ground tiles %zu, %llu triangles, %.1f MB; left out %u, "
        "groups waiting for a structure %zu; built %llu times, last in frame %u in %.1f ms, worst %.1f ms; view %d; sun's shadow %s",
        why, s.scene.built ? "ready" : (s.scene.failed ? "failed" : "none"), s.scene.instances, s.scene.groups, s.scene.asked, s.scene.rows, s.scene.rows_raw,
        s.scene.grounds.size(), static_cast<unsigned long long>(s.scene.triangles), static_cast<double>(s.scene.bytes) / 1048576.0, s.scene.left_out,
        s.scene.waiting, static_cast<unsigned long long>(s.scene.builds), s.scene.frame, s.scene.ms, s.scene.worst_ms, s.rt_view,
        g_rt_sun.load(std::memory_order_relaxed) ? "by rays" : "from the shadow maps");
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
            it.normal_array = static_cast<int>(r.normal[0]); // mm21
            it.normal_layer = r.normal[1];
            it.mask_array = static_cast<int>(r.mask[0]);
            it.mask_layer = r.mask[1];
            it.detail_array = static_cast<int>(r.detail[0]); // mm24
            it.detail_layer = r.detail[1];
            it.shape_array = static_cast<int>(r.shape[0]);
            it.shape_layer = r.shape[1];
            it.material = static_cast<std::uint32_t>(r.material);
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

// mm21: снимок чисел материалов потока данных. Таблица только растёт, поэтому прежний снимок годится, пока её длина та же.
// lw_mat 0 - цвет, его повтор и множитель остаются, остальное - как у материала без карт.
void sync_materials(State& s)
{
    const std::vector<lib::MaterialNumbers>& table = s.world.owner().stream().material_table();
    if (s.materials && !s.mat_stale && s.materials->size() == table.size())
        return;
    auto fresh = std::make_shared<std::vector<MaterialRow>>(table.size());
    static_assert(sizeof(MaterialRow) == sizeof(lib::MaterialNumbers), "the same numbers");
    for (std::size_t k = 0; k < table.size(); ++k)
    {
        const lib::MaterialNumbers& from = table[k];
        MaterialRow& to = (*fresh)[k];
        if (s.mat)
        {
            std::memcpy(to.v, &from, 20 * sizeof(float));
            to.v[7] *= s.relief;
            // изнанка: 1 - нормаль наоборот; 2 - лист: отражается в его плоскости, так что нормаль травы, поднятая вверх,
            // остаётся (свет листвы - lmodel.h - ждёт нормаль со стороны глаза)
            to.v[18] = static_cast<int>(from.shade) == lib::SHADE_LEAF ? 2.f : 1.f;
        }
        else
            std::memcpy(to.v, &from, 7 * sizeof(float)); // повторы и множитель цвета
        to.v[19] = 0.f;
        if (static_cast<int>(from.shade) == lib::SHADE_GLASS) // mm23: стекло остаётся стеклом и без карт материала
        {
            to.v[11] = from.rough[3];
            to.v[16] = from.shade;
            to.v[18] = from.scatter > 0.f ? 3.f : 1.f;
            to.v[19] = from.opacity;
        }
        // mm24: картинки по месту в мире - в мире библиотеки, поэтому начало координат движка в него попадает долей повтора
        to.v[20] = from.world > 0.f ? 1.f / from.world : 0.f;
        for (int a = 0; a < 3; ++a)
        {
            const double turns = from.world > 0.f ? s.anchor[a] / static_cast<double>(from.world) : 0.0;
            to.v[21 + a] = static_cast<float>(turns - std::floor(turns));
        }
        if (from.world <= 0.f)
            to.v[21] = s.mat ? from.shape_relief * s.relief : 0.f; // сила рельефа самой вещи
    }
    s.materials = std::move(fresh);
    s.mat_stale = false;
    ++s.mat_made;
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
    s.materials.reset(); // mm21
    s.mat_stale = true;
    scene_drop(s); // mm19
    s.scene = State::Scene();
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
    s.options.limits.texture_texels = s.tex_texels; // mm24
    s.sink.arrays.least = s.tex_texels > 0.0 ? 1ull << 20 : 0;
    const std::uint64_t memory = textures && s.sink.gpu->memory ? s.sink.gpu->memory() : 0;
    s.sink.arrays.budget = s.tex_budget_mb ? s.tex_budget_mb << 20 : (std::min)((std::max)(memory / 4, 1024ull << 20), 8192ull << 20);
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
            s.mat_stale = true; // mm24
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
    else if (what == "mat") // mm21
    {
        if (one)
            s.mat = v[0] != 0.0;
        if (w.size() >= 2 && number(w[1], v[1]) && v[1] >= 0.0 && v[1] <= 4.0)
            s.relief = static_cast<float>(v[1]);
        s.mat_stale = true;
        say("* [LW] mat: %d - %s, relief %.2f", s.mat ? 1 : 0, s.mat ? "relief maps, gloss, metal and occlusion of the materials" : "colour only",
            static_cast<double>(s.relief));
    }
    else if (what == "rt")
    {
        if (one)
        {
            const bool on = v[0] != 0.0;
            if (s.rt && !on)
                s.rt_reset = true; // построенное отпустит ближайший шаг мира
            if (!on)
                s.scene.failed = false; // mm19: включат снова - сцена соберётся заново
            s.rt = on;
        }
        if (w.size() >= 2 && number(w[1], v[1]) && v[1] >= 1.0 && v[1] <= 1e9)
            s.rt_budget = static_cast<std::uint64_t>(v[1]);
        if (w.size() >= 3 && number(w[2], v[2]) && v[2] >= 1.0 && v[2] <= 16777216.0)
        {
            s.scene_most = static_cast<std::uint32_t>(v[2]);
            s.scene.selects = -1; // mm19: сцена - заново под новый предел
        }
        say("* [LW] rt: %d - acceleration structures of the meshes in the buffers %s built, up to %llu triangles a step; the scene for rays takes up to %u "
            "instances",
            s.rt ? 1 : 0, s.rt ? "are" : "are not", static_cast<unsigned long long>(s.rt_budget), s.scene_most);
    }
    else if (what == "rt_view") // mm19
    {
        static const char* const names[6] = { "the frame as it is", "colour", "normals", "depth", "difference from the G-buffer",
            "roughness, metal and occlusion" };
        if (one && v[0] >= 0.0 && v[0] <= 5.0)
            s.rt_view = static_cast<int>(v[0]);
        s.rt = s.rt || s.rt_view > 0;
        say("* [LW] rt_view: %d - %s%s", s.rt_view, names[s.rt_view], s.rt_view ? " by rays" : "");
    }
    else if (what == "rt_sun") // mm20
    {
        if (one)
            s.rt_sun = v[0] != 0.0;
        if (w.size() >= 2 && number(w[1], v[1]) && v[1] >= 1.0 && v[1] <= 64.0)
            s.rt_sun_rays = static_cast<int>(v[1]);
        if (w.size() >= 3 && number(w[2], v[2]) && v[2] >= 0.0 && v[2] <= 20.0)
            s.rt_sun_size = static_cast<float>(v[2]);
        double all = 0.0;
        if (w.size() >= 4 && number(w[3], all))
            s.rt_sun_all = all != 0.0;
        s.rt = s.rt || s.rt_sun;
        say("* [LW] rt_sun: %d - the sun's shadow %s, %d rays a pixel, the sun %.2f times its real size, %s%s", s.rt_sun ? 1 : 0,
            s.rt_sun ? "by rays" : "from the shadow maps", s.rt_sun_rays, static_cast<double>(s.rt_sun_size),
            s.rt_sun_all ? "low grass casts it too" : "low grass casts none, as in the game",
            s.rt_sun && s.level ? "; the game's level is drawn (lw_level 1) and rays do not see it - the shadow maps stay" : "");
    }
    else if (what == "path") // mm22
    {
        double more[3] = { 0.0, 0.0, 0.0 };
        if (one)
            s.path = v[0] != 0.0;
        if (w.size() >= 2 && number(w[1], more[0]) && more[0] >= 0.0 && more[0] <= 32.0)
            s.path_as.bounces = static_cast<int>(more[0]);
        if (w.size() >= 3 && number(w[2], more[1]) && more[1] >= 1.0 && more[1] <= 1500.0)
            s.path_as.ms = static_cast<float>(more[1]);
        if (w.size() >= 4 && number(w[3], more[2]) && more[2] >= 1.0 && more[2] <= 65536.0)
            s.path_as.samples = static_cast<unsigned>(more[2]);
        s.rt = s.rt || s.path;
        say("* [LW] path: %d - %s; %d bounces, %.0f ms of the video card a frame, a pixel is ready at %u paths%s", s.path ? 1 : 0,
            s.path ? "the frame by rays, it gathers while the camera stands still" : "the usual frame", s.path_as.bounces, static_cast<double>(s.path_as.ms),
            s.path_as.samples, s.path && s.level ? "; the game's level (lw_level 1) is not in it" : "");
    }
    else if (what == "path_light") // mm22
    {
        double n[6] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
        const auto at = [&](std::size_t k, double low, double high) { return w.size() > k && number(w[k], n[k]) && n[k] >= low && n[k] <= high; };
        if (at(0, 0.0, 100.0))
            s.path_as.sky = static_cast<float>(n[0]);
        if (at(1, 0.0, 1000.0))
            s.path_as.lamps = static_cast<float>(n[1]);
        if (at(2, 0.01, 1e6))
            s.path_as.limit = static_cast<float>(n[2]);
        if (at(3, 0.0, 1.0))
            s.path_as.sharp = n[3] != 0.0;
        if (at(4, 0.0, 4.0))
            s.path_as.spot = static_cast<float>(n[4]);
        if (at(5, 0.0, 100.0))
            s.path_as.sun = static_cast<float>(n[5]);
        say("* [LW] path_light: the sun x%.3f, the sky x%.3f, lamps x%.5f, one reflected contribution up to %.2f of the sun, cut-outs by %s, a texture takes %.2f of a pixel",
            static_cast<double>(s.path_as.sun), static_cast<double>(s.path_as.sky), static_cast<double>(s.path_as.lamps), static_cast<double>(s.path_as.limit),
            s.path_as.sharp ? "the sharpest texture" : "the pixel's size", static_cast<double>(s.path_as.spot));
    }
    else if (what == "lamps") // mm24
    {
        if (one && (v[0] == 0.0 || (v[0] >= 1000.0 && v[0] <= 15000.0)))
            s.lamp_warm = v[0];
        if (s.lamp_warm > 0.0)
            say("* [LW] lamps: the white ones shine at %.0f K, the rest as in the game", s.lamp_warm);
        else
            say("* [LW] lamps: all as in the game");
    }
    else if (what == "shot") // mm22
    {
        double n[2] = { 0.0, 0.0 };
        if (w.empty())
            say("* [LW] shot: %s", s.shot ? ("waiting for " + s.shot_file).c_str() : "nothing is asked for (lw_shot <file.png|file.exr> [paths] [times larger])");
        else if (!s.world.is_open())
            say("! [LW] shot: no world is open");
        else
        {
            s.shot_file = w[0];
            s.shot_samples = w.size() >= 2 && number(w[1], n[0]) && n[0] >= 1.0 && n[0] <= 65536.0 ? static_cast<unsigned>(n[0]) : 256u;
            s.shot_scale = w.size() >= 3 && number(w[2], n[1]) && n[1] >= 1.0 && n[1] <= 4.0 ? static_cast<unsigned>(n[1]) : 1u;
            s.shot = ++s.shots;
            s.rt = true;
            say("* [LW] shot: %s - %u paths a pixel, %u times the window's size; it starts when the world around the camera is read", s.shot_file.c_str(),
                s.shot_samples, s.shot_scale);
        }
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
        else if (one && w.size() >= 2 && v[1] == 0.0) // mm24
            s.tex_budget_mb = 0;
        if (one && w.size() >= 3 && number(w[2], v[2]) && v[2] >= 0.0 && v[2] <= 16.0)
            s.tex_texels = v[2];
        char room[64];
        std::snprintf(room, sizeof(room), s.tex_budget_mb ? "up to %llu MB" : "up to a quarter", static_cast<unsigned long long>(s.tex_budget_mb));
        say("* [LW] tex: side %u%s, %s of video memory, %s (from the next lw_open)", s.tex_side, s.tex_side ? " at most" : " - no textures", room,
            s.tex_texels > 0.0 ? "each as big as its distance asks for" : "all of one size");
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
    sync_materials(s); // mm21
    build_items(s);
    rt_step(s); // mm16: структуры ускорения сеток, пришедших в буферы
    if (s.sink.gpu && s.sink.gpu->flush && !s.sink.gpu_failed)
        s.sink.gpu->flush();
    scene_step(s); // mm19: общая сцена для лучей - из отбора этого шага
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
    g_rt_view.store(0, std::memory_order_relaxed);
    g_rt_sun.store(0, std::memory_order_relaxed);
    g_rt_path.store(false, std::memory_order_relaxed);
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
    out.materials = g_state->materials;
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

int rt_view()
{
    return g_rt_view.load(std::memory_order_relaxed);
}

RtSun rt_sun()
{
    RtSun out;
    out.rays = g_rt_sun.load(std::memory_order_relaxed);
    out.size = g_rt_sun_size.load(std::memory_order_relaxed);
    out.all = g_rt_sun_all.load(std::memory_order_relaxed);
    return out;
}

RtPath rt_path()
{
    RtPath out;
    if (!g_rt_path.load(std::memory_order_relaxed))
        return out;
    std::lock_guard<std::mutex> lock(g_guard);
    if (!g_state)
        return out;
    const State& s = *g_state;
    out = s.path_as;
    out.on = s.path;
    // снимок - только с мира, который прочитан весь, со всеми структурами
    if (s.shot && s.scene.told && s.world.stats().settled)
    {
        out.on = true;
        out.shot = s.shot;
        out.file = s.shot_file;
        out.samples = s.shot_samples;
        out.scale = s.shot_scale;
        out.ms = (std::max)(out.ms, 400.f); // окно в это время никто не смотрит
    }
    return out;
}

void shot_done(unsigned shot, const char* text)
{
    std::lock_guard<std::mutex> lock(g_guard);
    if (g_state && g_state->shot == shot)
    {
        g_state->shot = 0;
        sync_level(*g_state);
    }
    say("%s", text);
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
    out.materials = s.materials;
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
