#pragma once
// net1371 (doc/libs_plan.md 1.2, §4 п.2): заполнение впадин по Priority-Flood (Barnes, Lehman, Mulla 2014) и сток по дереву
// стока - для карты высот земли (лужи в НАСТОЯЩИХ впадинах, ручьи по стоку). Заголовок без зависимостей (только std): его
// берут DetailManager (построение карты) и xrTests. Алгоритм последовательный по природе (3b) - идёт на ЦП.
//
// Сетка w x h, строка за строкой; соседи - 8 (D8). Край карты - выход воды (вода уходит за карту).
//  * filled[i] - уровень воды в клетке после заполнения: >= dem[i]; в впадине - уровень её нижнего перелива;
//  * depth[i] = filled[i] - dem[i] >= 0 - глубина лужи;
//  * parent[i] - клетка, в которую течёт i (по дереву стока, плато и впадины тоже стекают к выходу), -1 - у выходов (край);
//  * flow[i] - число клеток выше по течению, включая саму i (с weight - сумма весов); у выходов - вся их область водосбора.
// Порядок и результат детерминированы: равные уровни - в порядке добавления в очередь.
#include <cstddef>
#include <cstdint>
#include <queue>
#include <vector>

namespace xr::terrain
{
struct FloodResult
{
    int w{}, h{};
    std::vector<float> filled, depth, flow;
    std::vector<std::int32_t> parent;
    std::vector<std::uint32_t> order; // клетки в порядке извлечения из очереди (по возрастанию filled)
};

// dem - w*h высот (конечные числа); weight - вклад клетки в сток (nullptr - 1 у каждой)
inline FloodResult priority_flood(const float* dem, int w, int h, const float* weight = nullptr)
{
    FloodResult r;
    r.w = w;
    r.h = h;
    if (w <= 0 || h <= 0 || !dem)
        return r;
    const std::size_t n = std::size_t(w) * std::size_t(h);
    r.filled.assign(n, 0.f);
    r.depth.assign(n, 0.f);
    r.flow.assign(n, 0.f);
    r.parent.assign(n, -1);
    r.order.reserve(n);

    struct Item
    {
        float level;
        std::uint64_t seq;
        std::uint32_t cell;
    };
    struct Later
    {
        bool operator()(const Item& a, const Item& b) const { return a.level > b.level || (a.level == b.level && a.seq > b.seq); }
    };
    std::priority_queue<Item, std::vector<Item>, Later> open;
    std::vector<std::uint8_t> seen(n, 0);
    std::uint64_t seq = 0;
    const auto push = [&](std::size_t i, float level, std::int32_t from)
    {
        seen[i] = 1;
        r.filled[i] = level;
        r.parent[i] = from;
        open.push({ level, seq++, std::uint32_t(i) });
    };
    // край - выходы воды
    for (int x = 0; x < w; ++x)
    {
        push(std::size_t(x), dem[x], -1);
        if (h > 1)
            push(std::size_t(h - 1) * w + x, dem[std::size_t(h - 1) * w + x], -1);
    }
    for (int y = 1; y + 1 < h; ++y)
    {
        push(std::size_t(y) * w, dem[std::size_t(y) * w], -1);
        if (w > 1)
            push(std::size_t(y) * w + w - 1, dem[std::size_t(y) * w + w - 1], -1);
    }
    while (!open.empty())
    {
        const Item it = open.top();
        open.pop();
        r.order.push_back(it.cell);
        const int cx = int(it.cell % std::uint32_t(w)), cy = int(it.cell / std::uint32_t(w));
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (!dx && !dy)
                    continue;
                const int nx = cx + dx, ny = cy + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                    continue;
                const std::size_t ni = std::size_t(ny) * w + nx;
                if (seen[ni])
                    continue;
                push(ni, dem[ni] > it.level ? dem[ni] : it.level, std::int32_t(it.cell)); // сосед стекает в извлечённую клетку
            }
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        r.depth[i] = r.filled[i] - dem[i];
        r.flow[i] = weight ? weight[i] : 1.f;
    }
    // сток: в порядке, обратном извлечению, каждая клетка отдаёт сумму родителю (родитель извлечён раньше)
    for (std::size_t k = r.order.size(); k-- > 0;)
    {
        const std::uint32_t c = r.order[k];
        const std::int32_t p = r.parent[c];
        if (p >= 0)
            r.flow[std::size_t(p)] += r.flow[c];
    }
    return r;
}
} // namespace xr::terrain
