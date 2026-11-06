// net224: перепись кадра, см. frame_census.h.
#include "stdafx.h"
#include "frame_census.h"
#include "frame_census_math.h"

#include <algorithm>
#include <atomic> // net400
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#if XR_DIAG // net750: в Release и Master Gold - пустые встроенные функции из frame_census.h
namespace frame_census
{
namespace
{
constexpr std::uint64_t window_ns = 5'000'000'000ull; // окно печати - 5 с
constexpr std::size_t top_per_family_default = 12; // net336: было 8 - с ведрами-счётчиками рендера не хватало
// net875: -frame_diag_all - все ведра семейства (раскладка ЦП рендера по фазам целиком, без «+N more»)
std::size_t top_per_family()
{
    static const std::size_t n = Core.Params && strstr(Core.Params, "-frame_diag_all") ? std::size_t(1000) : top_per_family_default;
    return n;
}
constexpr std::size_t worst_top = 8;

struct Bucket
{
    const char* family{};
    const char* name{};
    bool count{}; // ведро-счётчик (значение, а не время)
    // главный поток
    std::uint64_t cur{};       // этот кадр
    std::uint64_t main_sum{};  // окно
    std::uint64_t main_calls{};
    std::size_t first_frame{}; // кадр окна, с которого ведро есть (раньше - нули)
    std::vector<float> series; // значения по кадрам окна (мс или штуки)
    // воркеры - только сумма за окно
    std::uint64_t worker_sum{};
    std::uint64_t worker_calls{};
};

struct WorstItem
{
    const char* family{};
    const char* name{};
    float ms{};
};

constexpr std::uint64_t slow_ns = 15'000'000ull; // net225: порог строки slow
constexpr unsigned slow_per_window = 40;

struct State
{
    std::mutex lock;
    std::thread::id main_thread{};
    bool main_known{};
    std::vector<Bucket> buckets;
    std::vector<const char*> families; // в порядке появления

    std::uint64_t window_start{};
    std::size_t frames{};
    std::vector<float> frame, move, graph, render, parallel, sleep;

    float worst_ms{};
    std::size_t worst_frame{};
    float worst_move{}, worst_graph{};
    WorstItem worst[worst_top]{};
    std::size_t worst_count{};
    unsigned slow_lines{}; // net225: строк slow в этом окне
    unsigned slow_dropped{};
};

State& state()
{
    static State s;
    return s;
}

bool same(const char* a, const char* b) noexcept { return a == b || std::strcmp(a, b) == 0; }

Bucket& bucket(State& s, const char* family, const char* name, bool count)
{
    for (Bucket& b : s.buckets)
        if (b.count == count && same(b.name, name) && same(b.family, family))
            return b;
    bool known = false;
    for (const char* f : s.families)
        known |= same(f, family);
    if (!known)
        s.families.push_back(family);
    Bucket& b = s.buckets.emplace_back();
    b.family = family;
    b.name = name;
    b.count = count;
    b.first_frame = s.frames;
    b.series.reserve(1024);
    return b;
}

void add(const char* family, const char* name, std::uint64_t value, bool count) noexcept
{
    State& s = state();
    std::lock_guard guard(s.lock);
    if (!s.main_known)
        return; // до первого end_frame главный поток неизвестен - кадр не в счёт
    const bool main = std::this_thread::get_id() == s.main_thread;
    Bucket& b = bucket(s, family, name, count);
    if (main || count)
    {
        b.cur += value;
        b.main_sum += value;
        ++b.main_calls;
    }
    else
    {
        b.worker_sum += value;
        ++b.worker_calls;
    }
}

float ms(std::uint64_t ns) noexcept { return float(double(ns) / 1e6); }

void append(xr_string& line, const char* text) { line += text; }

xr_string name_of(const char* name)
{
    const std::string_view n = frame_census_math::short_name(name);
    return xr_string(n.data(), n.size());
}

void report(State& s, std::uint64_t now)
{
    using frame_census_math::summarize;
    const float seconds = float(double(now - s.window_start) / 1e9);
    const auto fixed = [](const std::vector<float>& v) { return summarize(v, 0); };
    const auto f = fixed(s.frame), m = fixed(s.move), g = fixed(s.graph), r = fixed(s.render),
               p = fixed(s.parallel), z = fixed(s.sleep);
    Msg("~ frame.census: %.1f s, %u frames (%.1f fps) | frame %.2f/%.2f/%.2f | move %.2f/%.2f/%.2f | "
        "graph %.2f/%.2f/%.2f [render %.2f/%.2f, parallel %.2f/%.2f] | sleep %.2f/%.2f (ms med/p95/max)",
        seconds, u32(s.frames), float(s.frames) / seconds, f.med, f.p95, f.max, m.med, m.p95, m.max, g.med, g.p95,
        g.max, r.med, r.p95, p.med, p.p95, z.med, z.p95);

    for (const char* family : s.families)
    {
        std::vector<const Bucket*> list;
        for (const Bucket& b : s.buckets)
            if (same(b.family, family) && (b.main_calls || b.worker_calls))
                list.push_back(&b);
        if (list.empty())
            continue;
        // net336: сначала время, потом счётчики - иначе суммы счётчиков (треугольники за кадр -
        // сотни тысяч) вытесняли бы из строки все ведра времени
        std::sort(list.begin(), list.end(), [](const Bucket* a, const Bucket* b) {
            if (a->count != b->count)
                return !a->count;
            return a->main_sum + a->worker_sum > b->main_sum + b->worker_sum;
        });
        xr_string line;
        const std::size_t shown = std::min(list.size(), top_per_family());
        for (std::size_t i = 0; i < shown; ++i)
        {
            const Bucket& b = *list[i];
            const auto sum = summarize(b.series, b.first_frame);
            string256 one;
            if (b.count)
                xr_sprintf(one, "%s%s %.1f/%.0f/%.0f", i ? " | " : "", name_of(b.name).c_str(), sum.avg, sum.p95,
                    sum.max);
            else if (b.main_calls && b.worker_calls)
                xr_sprintf(one, "%s%s %.2f/%.2f/%.2f n=%.0f/s +w=%.1fms/s n=%.0f/s", i ? " | " : "",
                    name_of(b.name).c_str(), sum.avg, sum.p95, sum.max, float(b.main_calls) / seconds,
                    ms(b.worker_sum) / seconds, float(b.worker_calls) / seconds);
            else if (b.main_calls)
                xr_sprintf(one, "%s%s %.2f/%.2f/%.2f n=%.0f/s", i ? " | " : "", name_of(b.name).c_str(), sum.avg,
                    sum.p95, sum.max, float(b.main_calls) / seconds);
            else
                xr_sprintf(one, "%s%s w=%.1fms/s n=%.0f/s", i ? " | " : "", name_of(b.name).c_str(),
                    ms(b.worker_sum) / seconds, float(b.worker_calls) / seconds);
            append(line, one);
        }
        if (list.size() > shown)
        {
            string32 more;
            xr_sprintf(more, " | +%u more", u32(list.size() - shown));
            append(line, more);
        }
        Msg("~ frame.census %s: %s", family, line.c_str());
    }

    if (s.worst_count)
    {
        xr_string line;
        for (std::size_t i = 0; i < s.worst_count; ++i)
        {
            string256 one;
            xr_sprintf(one, "%s%s:%s %.2f", i ? ", " : "", s.worst[i].family, name_of(s.worst[i].name).c_str(),
                s.worst[i].ms);
            append(line, one);
        }
        Msg("~ frame.census worst: %.2f ms (move %.2f, graph %.2f) at window frame %u: %s", s.worst_ms, s.worst_move,
            s.worst_graph, u32(s.worst_frame), line.c_str());
    }
}

void reset_window(State& s, std::uint64_t now)
{
    s.window_start = now;
    s.frames = 0;
    for (std::vector<float>* v : { &s.frame, &s.move, &s.graph, &s.render, &s.parallel, &s.sleep })
        v->clear();
    for (Bucket& b : s.buckets)
    {
        b.main_sum = b.main_calls = b.worker_sum = b.worker_calls = 0;
        b.first_frame = 0;
        b.series.clear();
    }
    s.worst_ms = 0.f;
    s.worst_count = 0;
    if (s.slow_dropped)
        Msg("~ frame.census slow: +%u more in the window (limit %u)", s.slow_dropped, slow_per_window);
    s.slow_lines = s.slow_dropped = 0;
}
} // namespace

bool enabled() noexcept
{
    static const bool on = Core.Params && std::strstr(Core.Params, "-frame_diag") != nullptr;
    return on;
}

std::uint64_t now_ns() noexcept
{
    return std::uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void add_time(const char* family, const char* name, std::uint64_t ns) noexcept
{
    if (enabled())
        add(family, name, ns, false);
}

void add_count(const char* family, const char* name, std::uint64_t value) noexcept
{
    if (enabled())
        add(family, name, value, true);
}

namespace
{
std::atomic<const char*> g_section{"other"}; // net400
}

void set_section(const char* name) noexcept { g_section.store(name, std::memory_order_relaxed); }
const char* section() noexcept { return g_section.load(std::memory_order_relaxed); }

std::uint64_t slow_threshold_ns() noexcept { return slow_ns; }

void report_slow(const char* family, const char* name, std::uint64_t ns, const char* detail) noexcept
{
    if (!enabled())
        return;
    State& s = state();
    {
        std::lock_guard guard(s.lock);
        if (s.slow_lines >= slow_per_window)
        {
            ++s.slow_dropped;
            return;
        }
        ++s.slow_lines;
    }
    Msg("~ frame.census slow: %s:%s %.1f ms %s", family, name_of(name).c_str(), ms(ns), detail ? detail : "");
}

void end_frame(const FrameTimes& t) noexcept
{
    if (!enabled())
        return;
    State& s = state();
    std::lock_guard guard(s.lock);
    const std::uint64_t now = now_ns();
    if (!s.main_known)
    {
        s.main_thread = std::this_thread::get_id();
        s.main_known = true;
        s.window_start = now;
        Msg("* frame.census: on (-frame_diag), report every %u s", u32(window_ns / 1'000'000'000ull));
    }

    const float frame_ms = ms(t.move_ns + t.graph_ns);
    s.frame.push_back(frame_ms);
    s.move.push_back(ms(t.move_ns));
    s.graph.push_back(ms(t.graph_ns));
    s.render.push_back(ms(t.render_ns));
    s.parallel.push_back(ms(t.parallel_ns));
    s.sleep.push_back(ms(t.sleep_ns));

    if (frame_ms > s.worst_ms || !s.worst_count)
    {
        s.worst_ms = frame_ms;
        s.worst_frame = s.frames;
        s.worst_move = ms(t.move_ns);
        s.worst_graph = ms(t.graph_ns);
        std::vector<WorstItem> items;
        for (const Bucket& b : s.buckets)
            if (!b.count && b.cur)
                items.push_back({ b.family, b.name, ms(b.cur) });
        s.worst_count = std::min(items.size(), worst_top);
        std::partial_sort(items.begin(), items.begin() + s.worst_count, items.end(),
            [](const WorstItem& a, const WorstItem& b) { return a.ms > b.ms; });
        std::copy_n(items.begin(), s.worst_count, s.worst);
    }

    for (Bucket& b : s.buckets)
    {
        b.series.push_back(b.count ? float(b.cur) : ms(b.cur));
        b.cur = 0;
    }
    ++s.frames;

    if (now - s.window_start >= window_ns)
    {
        report(s, now);
        reset_window(s, now);
    }
}
} // namespace frame_census
#endif // XR_DIAG
