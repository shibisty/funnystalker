// net411 (F7, doc/fx_plan.md): модель горения клеток (xrEngine/world/FireModel.h) - распространение по траве,
// просека, ветер, дождь, выгорание, детерминизм; net413 - запас распространения, предел горящих, цена шага.
#include "tests.h"

#include "Engine/xrEngine/world/FireModel.h"

#include <chrono>

using namespace world::fire;

namespace
{
// Поле травы 1; полоса бетона (просека) по x в [10, 12); по z - вода за пределами |z| > 30
Fuel field(int cx, int cz, float, void* ctx)
{
    const bool with_break = ctx != nullptr;
    if (cz < -30 || cz > 30)
        return { 0.f, 1.f, 0.f };
    if (with_break && cx >= 10 && cx < 12)
        return { 0.f, 1.f, 0.f };
    return { 1.f, 1.f, 0.f };
}

struct Run
{
    std::vector<Change> all;
    int max_x{ -1000 }, min_x{ 1000 };
    std::size_t burnt{}, burning{}, cells{};
};

Run simulate(Model& m, const Weather& w, float seconds, float dt = 0.1f)
{
    Run r;
    std::vector<Change> ch;
    for (float t = 0.f; t < seconds; t += dt)
    {
        m.step(dt, w, ch);
        r.all.insert(r.all.end(), ch.begin(), ch.end());
    }
    m.for_each(
        [&](int cx, int, const Cell& c)
        {
            if (c.state == CellState::burning || c.state == CellState::burnt)
            {
                r.max_x = std::max(r.max_x, cx);
                r.min_x = std::min(r.min_x, cx);
            }
            r.burnt += c.state == CellState::burnt;
            r.burning += c.state == CellState::burning;
        });
    r.cells = m.cells();
    return r;
}
} // namespace

TEST_CASE("fire: spreads over grass, stops at a concrete firebreak, burns out (net411)")
{
    Params p;
    int marker = 1;
    Model m(p, &field, &marker); // с просекой
    m.ignite(0, 0);
    Weather calm;
    calm.humidity = 40.f;
    const Run r = simulate(m, calm, 120.f);
    MESSAGE("calm 120 s: x " << r.min_x << ".." << r.max_x << ", burnt " << r.burnt << ", burning " << r.burning << ", cells in memory " << r.cells);
    CHECK(r.burnt > 100);
    CHECK(r.max_x < 10); // просека держит
    CHECK(r.min_x < -8); // в другую сторону ушёл
    CHECK(m.state(0, 0) == CellState::burnt);
    CHECK(m.state(10, 0) == CellState::unburned);
}

TEST_CASE("fire: wind drives it downwind, upwind it barely moves (net411)")
{
    Params p;
    Model m(p, &field, nullptr);
    m.ignite(0, 0);
    Weather w;
    w.wind_x = 1.f;
    w.wind_speed = 6.f;
    w.humidity = 40.f;
    const Run r = simulate(m, w, 40.f);
    MESSAGE("wind 6 m/s +x, 40 s: x " << r.min_x << ".." << r.max_x);
    CHECK(r.max_x > 2 * std::max(1, -r.min_x));
    CHECK(r.max_x > 8);
}

TEST_CASE("fire: rain puts it out, wet grass does not catch (net411)")
{
    Params p;
    {
        Model m(p, &field, nullptr);
        m.ignite(0, 0);
        Weather dry;
        dry.humidity = 40.f;
        simulate(m, dry, 15.f);
        const std::size_t burning = m.burning();
        REQUIRE(burning > 5);
        Weather rain = dry;
        rain.rain = 1.f;
        rain.humidity = 95.f;
        simulate(m, rain, 15.f);
        MESSAGE("burning before rain " << burning << ", after 15 s of rain " << m.burning());
        CHECK(m.burning() == 0);
        // после дождя мокрое не загорается от искры
        m.ignite(-20, 20, 0.f, 1.5f);
        simulate(m, rain, 5.f);
        CHECK(m.state(-20, 20) != CellState::burning);
    }
    {
        // сырость 100 % - горит медленнее, чем в сухую погоду
        Model dry_m(p, &field, nullptr), wet_m(p, &field, nullptr);
        dry_m.ignite(0, 0);
        wet_m.ignite(0, 0);
        Weather dry, humid;
        dry.humidity = 30.f;
        humid.humidity = 100.f;
        const Run a = simulate(dry_m, dry, 30.f), b = simulate(wet_m, humid, 30.f);
        MESSAGE("30 s: dry span " << a.max_x - a.min_x << ", humid span " << b.max_x - b.min_x);
        CHECK(a.max_x - a.min_x > b.max_x - b.min_x);
    }
}

TEST_CASE("fire: deterministic - same inputs, same changes (net411)")
{
    Params p;
    Weather w;
    w.wind_x = 0.6f;
    w.wind_z = 0.8f;
    w.wind_speed = 3.f;
    w.humidity = 50.f;
    Model a(p, &field, nullptr), b(p, &field, nullptr);
    a.ignite(0, 0);
    a.ignite(5, -3);
    b.ignite(5, -3);
    b.ignite(0, 0);
    const Run ra = simulate(a, w, 30.f), rb = simulate(b, w, 30.f);
    CHECK(ra.all.size() > 50);
    CHECK(ra.all == rb.all);
}

TEST_CASE("fire: big field - step cost and memory stay small (net411)")
{
    Params p;
    Model m(p, &field, nullptr);
    for (int i = -20; i <= 20; i += 4)
        m.ignite(i, i);
    Weather w;
    w.wind_x = 1.f;
    w.wind_speed = 4.f;
    w.humidity = 40.f;
    std::vector<Change> ch;
    double worst = 0.;
    std::size_t peak = 0, peak_burning = 0;
    for (int i = 0; i < 600; ++i) // 60 с по 0.1
    {
        const auto t0 = std::chrono::steady_clock::now();
        m.step(0.1f, w, ch);
        worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        peak = std::max(peak, m.cells());
        peak_burning = std::max(peak_burning, m.burning());
    }
    MESSAGE("60 s, 11 fires: worst step " << worst << " ms, peak cells " << peak << ", peak burning " << peak_burning);
    CHECK(worst < 5.0);
}

// net412: высота - огонь идёт по земле; обрыв (земля на 10 м выше у x >= 20) хозяин не находит рядом с высотой
// соседа - там топлива нет, огонь стоит
TEST_CASE("fire: follows the ground height, stops at a cliff (net412)")
{
    struct Ground
    {
        static Fuel at(int cx, int cz, float y_hint, void*)
        {
            const float ground = cx >= 20 ? 10.f : 0.05f * float(cx);
            if (cz < -10 || cz > 10 || std::fabs(ground - y_hint) > 2.5f)
                return { 0.f, 1.f, y_hint };
            return { 1.f, 1.f, ground };
        }
    };

    Params p;
    Model m(p, &Ground::at, nullptr);
    m.ignite(0, 0, 0.f);
    Weather w;
    w.wind_x = 1.f;
    w.wind_speed = 5.f;
    w.humidity = 40.f;
    const Run r = simulate(m, w, 60.f);
    MESSAGE("slope then cliff: x up to " << r.max_x);
    CHECK(r.max_x >= 15);
    CHECK(r.max_x < 20);
    float y = 0.f;
    REQUIRE(m.height(10, 0, y)); // net413: сгоревшая - в карте сгоревших, высота помнится
    CHECK(y == doctest::Approx(0.5f));
}

// net412: предел клеток в памяти - огонь дальше не идёт
TEST_CASE("fire: cell limit stops the spread (net412)")
{
    Params p;
    p.max_cells = 300;
    Model m(p, &field, nullptr);
    m.ignite(0, 0);
    Weather w;
    w.humidity = 40.f;
    simulate(m, w, 120.f);
    MESSAGE("limit 300: live cells " << m.cells() << ", refused " << m.refused());
    CHECK(m.cells() <= 300);
    CHECK(m.refused() > 0);
}

namespace
{
// net413: бесконечное поле травы
Fuel steppe(int, int, float, void*)
{
    return { 1.2f, 1.f, 0.f };
}

void ignite_circle(Model& m)
{
    for (int dz = -2; dz <= 2; ++dz)
        for (int dx = -2; dx <= 2; ++dx)
            if (dx * dx + dz * dz <= 5)
                m.ignite(dx, dz, 0.f, 1.7f);
}

// До погасания (не дольше limit с): время, пик горящих, худший шаг
struct Burn
{
    float t{};
    std::size_t peak{};
    double worst_ms{};
};

Burn burn_out(Model& m, const Weather& w, float limit)
{
    Burn b;
    std::vector<Change> ch;
    for (; b.t < limit; b.t += 0.1f)
    {
        const auto t0 = std::chrono::steady_clock::now();
        m.step(0.1f, w, ch);
        b.worst_ms = std::max(b.worst_ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        b.peak = std::max(b.peak, m.burning());
        if (!m.burning())
            break;
    }
    return b;
}
} // namespace

// net413: запас распространения - поджог выжигает около заданной площади и гаснет сам; пятна топлива рвут край
TEST_CASE("fire: spread budget - a field fire burns about the given area and goes out (net413)")
{
    Params p;
    p.patch_bare = 0.4f;
    p.patch_floor = 0.f;
    Weather w;
    w.humidity = 50.f;
    for (float wind : { 0.f, 5.f })
    {
        Model m(p, &steppe, nullptr);
        m.add_spread(1500.f);
        ignite_circle(m);
        w.wind_x = 1.f;
        w.wind_speed = wind;
        const Burn b = burn_out(m, w, 600.f);
        MESSAGE("wind " << wind << ": out at " << b.t << " s, burnt " << m.burnt() << ", peak burning " << b.peak << ", worst step " << b.worst_ms
                        << " ms, live cells " << m.cells());
        CHECK(m.burning() == 0);
        CHECK(b.t < 200.f);
        CHECK(m.burnt() > 1000);
        CHECK(m.burnt() < 1700);
        CHECK(m.cells() < 1000); // остывшие уходят из памяти
    }
}

// net413: мягкий предел горящих держит фронт; без запаса пожар идёт дальше, но не шире предела
TEST_CASE("fire: max_burning keeps the front bounded (net413)")
{
    Params p;
    p.max_burning = 300;
    Model m(p, &steppe, nullptr);
    ignite_circle(m);
    Weather w;
    w.humidity = 50.f;
    std::vector<Change> ch;
    std::size_t peak = 0;
    for (int i = 0; i < 1200; ++i) // 120 с
    {
        m.step(0.1f, w, ch);
        peak = std::max(peak, m.burning());
    }
    MESSAGE("max_burning 300: peak " << peak << ", burnt " << m.burnt() << ", spread " << m.spread());
    CHECK(peak <= 330);
}

// net413: шаг не дорожает от пожарища - сгоревшие не обходятся
TEST_CASE("fire: step cost does not grow with the burnt area (net413)")
{
    Params p;
    p.max_burning = 400;
    Model m(p, &steppe, nullptr);
    ignite_circle(m);
    Weather w;
    w.humidity = 50.f;
    std::vector<Change> ch;
    double early = 0., late = 0.;
    for (int i = 0; i < 3000; ++i) // 300 с
    {
        const auto t0 = std::chrono::steady_clock::now();
        m.step(0.1f, w, ch);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        (i < 1500 ? early : late) += ms;
    }
    MESSAGE("burnt " << m.burnt() << ", live " << m.cells() << ", burning " << m.burning() << "; step avg first half " << early / 1500 << " ms, second half "
                     << late / 1500 << " ms");
    CHECK(m.burnt() > 5000);
    CHECK(late / 1500 < 1.0);
}
