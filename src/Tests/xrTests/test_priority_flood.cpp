// net1371 (doc/libs_plan.md 1.2): Priority-Flood и сток по дереву стока (xrCore/Math/PriorityFlood.hpp) - проверка против
// простого итерационного эталона заполнения впадин, свойств дерева стока и ручных примеров.
#include "tests.h"

#include "Core/xrCore/Math/PriorityFlood.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

using namespace xr::terrain;

namespace
{
// эталон: filled = inf внутри, край = dem; повторять filled = max(dem, min(соседей)) до покоя (классическое медленное заполнение)
std::vector<float> reference_fill(const std::vector<float>& dem, int w, int h)
{
    const float inf = std::numeric_limits<float>::infinity();
    std::vector<float> f(dem.size(), inf);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1)
                f[std::size_t(y) * w + x] = dem[std::size_t(y) * w + x];
    for (bool changed = true; changed;)
    {
        changed = false;
        for (int y = 1; y + 1 < h; ++y)
            for (int x = 1; x + 1 < w; ++x)
            {
                float m = inf;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (dx || dy)
                            m = std::min(m, f[std::size_t(y + dy) * w + x + dx]);
                const std::size_t i = std::size_t(y) * w + x;
                const float v = std::max(dem[i], m);
                if (v < f[i])
                {
                    f[i] = v;
                    changed = true;
                }
            }
    }
    return f;
}

std::vector<float> random_dem(int w, int h, std::uint32_t seed)
{
    std::vector<float> d(std::size_t(w) * h);
    std::uint32_t s = seed * 2654435761u + 12345u;
    for (float& v : d)
    {
        s = s * 1664525u + 1013904223u;
        v = float((s >> 8) & 0xFFFF) / 65535.f * 10.f; // 0..10 м
    }
    return d;
}
} // namespace

TEST_CASE("Priority-Flood: заполнение = итерационный эталон на случайных высотах")
{
    for (std::uint32_t seed = 1; seed <= 24; ++seed)
    {
        const int w = 6 + int(seed % 7) * 3, h = 5 + int(seed % 5) * 4;
        const std::vector<float> dem = random_dem(w, h, seed);
        const FloodResult r = priority_flood(dem.data(), w, h);
        const std::vector<float> ref = reference_fill(dem, w, h);
        CHECK(r.filled == ref);
        for (std::size_t i = 0; i < dem.size(); ++i)
        {
            CHECK(r.filled[i] >= dem[i]);
            CHECK(r.depth[i] == r.filled[i] - dem[i]);
            CHECK(r.depth[i] >= 0.f);
        }
    }
}

TEST_CASE("Priority-Flood: чаша с ободом - глубина по нижнему переливу, снаружи сухо")
{
    // 7x7: обод высотой 5 с одной выемкой в 3 на верхней грани, дно 0
    const int w = 7, h = 7;
    std::vector<float> dem(std::size_t(w) * h, 0.f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1 || x == 1 || y == 1 || x == w - 2 || y == h - 2)
                dem[std::size_t(y) * w + x] = 5.f;
    dem[std::size_t(1) * w + 3] = 3.f; // перелив в клетке ободa
    dem[std::size_t(0) * w + 3] = 3.f; // и выход за край
    const FloodResult r = priority_flood(dem.data(), w, h);
    for (int y = 2; y <= 4; ++y)
        for (int x = 2; x <= 4; ++x)
        {
            const std::size_t i = std::size_t(y) * w + x;
            CHECK(r.filled[i] == 3.f); // вода стоит до отметки перелива
            CHECK(r.depth[i] == 3.f);
        }
    CHECK(r.depth[std::size_t(0) * w + 0] == 0.f); // край всегда сухой
    CHECK(r.depth[std::size_t(1) * w + 1] == 0.f); // обод выше перелива
}

TEST_CASE("Priority-Flood: дерево стока - каждая клетка стекает к краю, область водосбора сходится")
{
    for (std::uint32_t seed = 40; seed < 52; ++seed)
    {
        const int w = 21, h = 17;
        const std::vector<float> dem = random_dem(w, h, seed);
        const FloodResult r = priority_flood(dem.data(), w, h);
        const std::size_t n = dem.size();
        std::size_t outlets = 0;
        double outlet_flow = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            // идём вниз по течению: уровень не растёт, цепочка короче n, кончается у края
            std::size_t c = i;
            std::size_t steps = 0;
            while (r.parent[c] >= 0 && steps <= n)
            {
                const std::size_t p = std::size_t(r.parent[c]);
                CHECK(r.filled[p] <= r.filled[c]);
                c = p;
                ++steps;
            }
            CHECK(steps <= n);
            const int cx = int(c % w), cy = int(c / w);
            CHECK((cx == 0 || cy == 0 || cx == w - 1 || cy == h - 1));
            if (r.parent[i] < 0)
            {
                ++outlets;
                outlet_flow += r.flow[i];
            }
            CHECK(r.flow[i] >= 1.f);
        }
        CHECK(outlets == std::size_t(2 * w + 2 * (h - 2)));
        CHECK(outlet_flow == double(n)); // вся вода карты уходит через края
    }
}

TEST_CASE("Priority-Flood: плато стекает к выходу, веса сумм сохраняются")
{
    const int w = 9, h = 9;
    std::vector<float> dem(std::size_t(w) * h, 2.f); // ровное плато
    std::vector<float> weight(dem.size(), 0.5f);
    const FloodResult r = priority_flood(dem.data(), w, h, weight.data());
    double total = 0.0;
    for (std::size_t i = 0; i < dem.size(); ++i)
    {
        CHECK(r.depth[i] == 0.f);
        if (r.parent[i] < 0)
            total += r.flow[i];
    }
    CHECK(total == 0.5 * double(dem.size()));
    // порядок и результат повторяемы
    const FloodResult again = priority_flood(dem.data(), w, h, weight.data());
    CHECK(again.parent == r.parent);
    CHECK(again.order == r.order);
}

TEST_CASE("Priority-Flood: пустые и вырожденные входы не падают")
{
    CHECK(priority_flood(nullptr, 4, 4).filled.empty());
    float one = 1.f;
    const FloodResult r1 = priority_flood(&one, 1, 1);
    CHECK(r1.depth[0] == 0.f);
    const float row[3] = { 1.f, 5.f, 1.f };
    const FloodResult r3 = priority_flood(row, 3, 1);
    CHECK(r3.depth[1] == 0.f);
}
