#pragma once
// net411 (F7, doc/fx_plan.md): огонь как часть мира - модель горения клеток без движка (как WorldModel.h).
// Считает сервер; клиент получает изменения клеток и рисует огонь, дым и выжженную траву. Проверяется в xrTests
// (test_fire.cpp).
//
// Сетка по земле (x, z) с шагом cell_size; клетки создаются, только когда к ним подходит огонь (разреженно).
// Топливо клетки даёт хозяин (fuel_fn): трава, кусты, сухая земля - есть, бетон, асфальт, вода - нет.
// Горящая клетка жжёт своё топливо и греет восемь соседей; по ветру сильнее, против ветра - слабее. Сосед
// загорается, когда тепло дошло до порога; влажная клетка (дождь, сырость) требует больше тепла и сначала
// сохнет. Дождь гасит горение. Сгоревшая клетка больше не загорается.
//
// Детерминированно: один и тот же вход - те же изменения (порядок обхода не важен: шаг в две фазы, изменения
// сортируются по клетке; разброс - хэш клетки, а не случайные числа).
//
// net413: огонь не бесконечен. (1) Топливо пятнами (patch_*): плешины с редкой травой рвут фронт. (2) Запас
// распространения (add_spread): поджог даёт столько-то новых горящих клеток; кончается - огонь перестаёт
// перекидываться и догорает. (3) Мягкий предел одновременно горящих (max_burning) - цена шага и картинки.
// Сгоревшие клетки - в отдельной карте (только высота): шаг идёт по живым клеткам, а не по всему пожарищу.
// Тепло соседям копится в целых (фикс. точка) - сумма не зависит от порядка обхода.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace world::fire
{
struct Params
{
    float cell_size{1.f};        // м
    float burn_time{8.f};        // с - горит клетка с топливом 1 при полной силе
    float heat_rate{0.6f};       // тепла в секунду соседу при силе 1 и без ветра (порог загорания - 1)
    float diagonal{0.7071f};     // доля тепла соседям по диагонали
    float wind_gain{0.3f};       // прибавка по ветру за 1 м/с (cos угла к ветру)
    float upwind_floor{0.15f};   // против сильного ветра - не меньше этой доли
    float growth_time{2.f};      // с - от загорания до полной силы
    float cooling{0.1f};         // тепла в секунду теряет негорящая клетка
    float wet_threshold{2.f};    // порог загорания при влажности 1: 1 + wet_threshold
    float drying{0.08f};         // влажности в секунду сушит клетку тепло 1
    float relax{0.01f};          // влажности в секунду - к влажности воздуха без огня и дождя
    float rain_wetting{0.2f};    // влажности в секунду при дожде 1
    float rain_extinguish{0.6f}; // силы горения в секунду гасит дождь 1
    float humidity_wetness{0.6f};// влажность клетки при относительной влажности воздуха 100 %
    float min_fuel{0.05f};       // меньше - не горит
    float out_intensity{0.05f};  // слабее - погасла
    // net413
    std::uint32_t max_cells{200000}; // живых клеток в памяти не больше - дальше огонь не идёт
    std::uint32_t max_burning{0};    // мягкий предел горящих: от 80 % тепло соседям убывает до 0 (0 - без предела)
    float spread_soft{200.f};        // запас распространения меньше этого - тепло соседям убывает пропорционально
    float patch_scale{6.f};          // клеток - размер пятен топлива
    float patch_bare{0.f};           // доля плешин 0..1 (0 - топливо ровное)
    float patch_floor{0.15f};        // топливо в плешине - доля от полного
};

// Что лежит в клетке (хозяин уровня): fuel - сколько горит (трава 1, густая трава и кусты до 2, голая земля 0.2,
// бетон и вода 0), dryness - сухость топлива 0..1 (сухая трава 1, сырой мох 0.3), y - высота земли клетки.
// net412: y_hint - высота клетки, от которой пришёл огонь: хозяин ищет землю рядом с ней (уровни в несколько
// этажей, обрывы); не нашёл - топлива нет
struct Fuel
{
    float fuel{0.f};
    float dryness{1.f};
    float y{0.f};
};
using FuelFn = Fuel (*)(int cx, int cz, float y_hint, void* ctx);

// Погода в шаге (из модели мира, W1-W3): ветер - куда дует (x, z) и сила, дождь 0..1, влажность воздуха 0..100 %
struct Weather
{
    float wind_x{0.f}, wind_z{0.f};
    float wind_speed{0.f};
    float rain{0.f};
    float humidity{60.f};
};

enum class CellState : std::uint8_t
{
    unburned,
    burning,
    burnt,
    extinguished, // погасил дождь, топливо осталось - может загореться снова
};

struct Cell
{
    float fuel{0.f};
    float fuel0{0.f}; // топливо при создании - густота
    float dryness{1.f};
    float wetness{-1.f}; // 0..1; < 0 - ещё не задана (первый шаг - влажность воздуха)
    float heat{0.f};    // тепло к загоранию
    float intensity{0.f}; // сила горения 0..1
    float age{0.f};     // с от загорания
    float y{0.f};       // net412: высота земли
    CellState state{CellState::unburned};
};

// Изменение клетки за шаг - то, что сервер шлёт клиентам
struct Change
{
    int cx, cz;
    float y; // net412
    CellState state;
    float intensity;
    bool operator==(const Change& o) const
    {
        return cx == o.cx && cz == o.cz && y == o.y && state == o.state && intensity == o.intensity;
    }
};

[[nodiscard]] inline std::uint64_t cell_key(int cx, int cz) noexcept
{
    return (std::uint64_t(std::uint32_t(cx)) << 32) | std::uint32_t(cz);
}
[[nodiscard]] inline int key_x(std::uint64_t k) noexcept { return int(std::int32_t(std::uint32_t(k >> 32))); }
[[nodiscard]] inline int key_z(std::uint64_t k) noexcept { return int(std::int32_t(std::uint32_t(k))); }

// Разброс клетки 0..1 - хэш, у сервера и в тестах одинаковый
[[nodiscard]] inline float cell_noise(int cx, int cz) noexcept
{
    std::uint32_t h = std::uint32_t(cx) * 73856093u ^ std::uint32_t(cz) * 19349663u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return float(h & 0xffffu) / 65535.f;
}

class Model
{
public:
    Model(const Params& p, FuelFn fuel_fn, void* ctx) : m_p(p), m_fuel(fuel_fn), m_ctx(ctx) {}

    // net413: запас распространения - ещё cells новых горящих клеток (поджог, взрыв). Без вызова - без предела
    void add_spread(float cells)
    {
        m_budgeted = true;
        m_pool += std::max(0.f, cells);
    }

    [[nodiscard]] int cell_of(float coord) const noexcept { return int(std::floor(coord / m_p.cell_size)); }

    // Поджечь клетку (взрыв, бутылка с горючим, костёр): тепло сверх порога
    void ignite(int cx, int cz, float y = 0.f, float heat = 3.f)
    {
        if (m_burnt.count(cell_key(cx, cz)))
            return;
        Cell* c = cell(cx, cz, y);
        if (!c || c->fuel < m_p.min_fuel)
            return;
        c->heat = std::max(c->heat, heat);
    }

    void step(float dt, const Weather& w, std::vector<Change>& changes)
    {
        changes.clear();
        const float wl = std::sqrt(w.wind_x * w.wind_x + w.wind_z * w.wind_z);
        const float wx = wl > 1e-4f ? w.wind_x / wl : 0.f, wz = wl > 1e-4f ? w.wind_z / wl : 0.f;
        const float air_wet = std::clamp(w.humidity / 100.f, 0.f, 1.f) * m_p.humidity_wetness;

        // net413: сколько тепла идёт соседям - запас распространения и предел горящих
        float spread = 1.f;
        if (m_budgeted)
            spread = std::clamp(m_pool / std::max(m_p.spread_soft, 1.f), 0.f, 1.f);
        if (m_p.max_burning)
        {
            const float cap = float(m_p.max_burning);
            spread *= std::clamp((cap - float(m_burning)) / (0.2f * cap), 0.f, 1.f);
        }
        m_spread = spread;

        // фаза 1: тепло от горящих клеток соседям (в отдельную карту - порядок обхода не важен)
        m_heat_in.clear();
        for (const auto& [key, c] : m_cells)
        {
            if (c.state != CellState::burning)
                continue;
            const int cx = key_x(key), cz = key_z(key);
            for (int dz = -1; dz <= 1; ++dz)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if (!dx && !dz)
                        continue;
                    const bool diag = dx && dz;
                    const float inv = diag ? 0.70710678f : 1.f;
                    const float along = (float(dx) * wx + float(dz) * wz) * inv; // cos угла к ветру
                    const float wind = std::max(m_p.upwind_floor, 1.f + m_p.wind_gain * w.wind_speed * along);
                    const float q = m_p.heat_rate * c.intensity * wind * (diag ? m_p.diagonal : 1.f) * dt * spread;
                    if (q <= 0.f)
                        continue;
                    const std::uint64_t to = cell_key(cx + dx, cz + dz);
                    if (m_burnt.count(to))
                        continue; // сгоревшей тепло не нужно
                    HeatIn& in = m_heat_in[to];
                    in.q += std::int64_t(q * heat_fixed + 0.5f); // целые: сумма не зависит от порядка
                    in.y_max = std::max(in.y_max, c.y); // высота - от горящих соседей (max: порядок не важен)
                }
        }
        for (const auto& [key, in] : m_heat_in)
            if (Cell* c = cell(key_x(key), key_z(key), in.y_max))
                c->heat += float(double(in.q) / heat_fixed);

        // фаза 2: состояние каждой клетки - только от неё самой
        m_dead.clear();
        m_burning = 0;
        for (auto& [key, c] : m_cells)
        {
            const int cx = key_x(key), cz = key_z(key);
            const CellState before = c.state;
            const float target_wet = air_wet * (1.f - c.dryness * 0.5f);
            if (c.wetness < 0.f)
                c.wetness = target_wet;
            if (w.rain > 0.f)
                c.wetness = std::min(1.f, c.wetness + m_p.rain_wetting * w.rain * dt);
            else if (c.heat > 0.f || c.state == CellState::burning)
                c.wetness = std::max(0.f, c.wetness - m_p.drying * std::max(c.heat, c.intensity) * dt); // тепло сушит
            else if (c.wetness > target_wet)
                c.wetness = std::max(target_wet, c.wetness - m_p.relax * dt);
            else
                c.wetness = std::min(target_wet, c.wetness + m_p.relax * dt);

            switch (c.state)
            {
            case CellState::unburned:
            case CellState::extinguished:
            {
                const float threshold = 1.f + m_p.wet_threshold * c.wetness + 0.3f * cell_noise(cx, cz);
                if (c.heat >= threshold && c.fuel >= m_p.min_fuel && w.rain < 0.5f)
                {
                    c.state = CellState::burning;
                    c.intensity = 0.3f;
                    c.age = 0.f;
                    if (m_budgeted)
                        m_pool = std::max(0.f, m_pool - 1.f);
                }
                else
                {
                    c.heat = std::max(0.f, c.heat - m_p.cooling * dt);
                    if (c.heat <= 0.f && c.state == CellState::unburned && std::fabs(c.wetness - target_wet) < 1e-3f)
                        m_dead.push_back(key); // остыла - из памяти (топливо прочтётся снова)
                }
                break;
            }
            case CellState::burning:
            {
                c.age += dt;
                const float full = std::min(1.f, 0.3f + 0.7f * c.age / std::max(m_p.growth_time, 0.01f));
                const float density = std::min(c.fuel0, 1.5f) / 1.5f + 0.33f; // редкое топливо - слабее
                const float left = std::clamp(c.fuel / std::max(c.fuel0 * 0.25f, 1e-3f), 0.f, 1.f); // догорает
                c.intensity = std::min(full, density) * left * (1.f - 0.8f * c.wetness);
                c.intensity -= m_p.rain_extinguish * w.rain * dt * c.age; // дождь гасит, тем сильнее, чем дольше
                c.fuel -= dt / std::max(m_p.burn_time, 0.1f) * std::max(c.intensity, 0.2f);
                if (c.fuel <= m_p.min_fuel)
                {
                    c.state = CellState::burnt;
                    c.intensity = 0.f;
                    c.heat = 0.f;
                }
                else if (c.intensity <= m_p.out_intensity)
                {
                    c.state = CellState::extinguished;
                    c.intensity = 0.f;
                    c.heat = 0.f;
                }
                break;
            }
            case CellState::burnt: break;
            }
            if (c.state == CellState::burning)
                ++m_burning;
            else if (c.state == CellState::burnt)
                m_dead.push_back(key); // net413: в карту сгоревших
            if (c.state != before || (c.state == CellState::burning && std::fabs(c.intensity - m_last[key]) > 0.2f))
            {
                changes.push_back({cx, cz, c.y, c.state, c.state == CellState::burning ? c.intensity : 0.f});
                m_last[key] = c.state == CellState::burning ? c.intensity : 0.f;
            }
        }
        for (std::uint64_t key : m_dead)
        {
            const auto it = m_cells.find(key);
            if (it->second.state == CellState::burnt)
                m_burnt[key] = it->second.y;
            m_cells.erase(it);
            m_last.erase(key);
        }
        std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) {
            return a.cx != b.cx ? a.cx < b.cx : a.cz < b.cz;
        });
    }

    [[nodiscard]] const Cell* find(int cx, int cz) const
    {
        const auto it = m_cells.find(cell_key(cx, cz));
        return it != m_cells.end() ? &it->second : nullptr;
    }
    [[nodiscard]] CellState state(int cx, int cz) const
    {
        if (const Cell* c = find(cx, cz))
            return c->state;
        return m_burnt.count(cell_key(cx, cz)) ? CellState::burnt : CellState::unburned;
    }
    // net413: высота земли клетки, которую огонь уже видел (живой или сгоревшей)
    [[nodiscard]] bool height(int cx, int cz, float& y) const
    {
        if (const Cell* c = find(cx, cz))
        {
            y = c->y;
            return true;
        }
        const auto it = m_burnt.find(cell_key(cx, cz));
        if (it == m_burnt.end())
            return false;
        y = it->second;
        return true;
    }
    [[nodiscard]] std::size_t cells() const noexcept { return m_cells.size(); } // живые (не сгоревшие)
    [[nodiscard]] std::size_t burnt() const noexcept { return m_burnt.size(); }
    [[nodiscard]] std::size_t burning() const noexcept { return m_burning; } // после последнего шага
    [[nodiscard]] std::uint64_t refused() const noexcept { return m_refused; } // клеток не создано из-за предела
    [[nodiscard]] float pool() const noexcept { return m_pool; }
    [[nodiscard]] bool budgeted() const noexcept { return m_budgeted; }
    [[nodiscard]] float spread() const noexcept { return m_spread; } // доля тепла соседям в последнем шаге
    // Все клетки: живые и сгоревшие (у сгоревших заполнены только state и y)
    template <typename Fn>
    void for_each(Fn&& fn) const
    {
        for (const auto& [key, c] : m_cells)
            fn(key_x(key), key_z(key), c);
        Cell b;
        b.state = CellState::burnt;
        for (const auto& [key, y] : m_burnt)
        {
            b.y = y;
            fn(key_x(key), key_z(key), b);
        }
    }
    // net413: только горящие
    template <typename Fn>
    void for_each_burning(Fn&& fn) const
    {
        for (const auto& [key, c] : m_cells)
            if (c.state == CellState::burning)
                fn(key_x(key), key_z(key), c);
    }

    // net413: множитель топлива пятнами 0..1 (patch_*) - шум значений на сетке patch_scale, плавный
    [[nodiscard]] float patch(int cx, int cz) const noexcept
    {
        if (m_p.patch_bare <= 0.f)
            return 1.f;
        const float s = std::max(m_p.patch_scale, 1.f);
        const float fx = float(cx) / s, fz = float(cz) / s;
        const float ix = std::floor(fx), iz = std::floor(fz);
        float tx = fx - ix, tz = fz - iz;
        tx = tx * tx * (3.f - 2.f * tx);
        tz = tz * tz * (3.f - 2.f * tz);
        const int x0 = int(ix), z0 = int(iz);
        auto n = [](int x, int z) { return cell_noise(x * 7 + 1013, z * 13 - 2027); }; // не как разброс клетки
        const float a = n(x0, z0) + (n(x0 + 1, z0) - n(x0, z0)) * tx;
        const float b = n(x0, z0 + 1) + (n(x0 + 1, z0 + 1) - n(x0, z0 + 1)) * tx;
        const float v = a + (b - a) * tz;
        const float e0 = m_p.patch_bare - 0.06f, e1 = m_p.patch_bare + 0.06f;
        float t = std::clamp((v - e0) / (e1 - e0), 0.f, 1.f);
        t = t * t * (3.f - 2.f * t);
        return m_p.patch_floor + (1.f - m_p.patch_floor) * t;
    }

private:
    static constexpr double heat_fixed = 1048576.0; // net413: единиц тепла в 1

    // Живая клетка (создаётся по топливу хозяина); nullptr - предел памяти. Сгоревшие сюда не попадают
    Cell* cell(int cx, int cz, float y_hint)
    {
        const std::uint64_t key = cell_key(cx, cz);
        auto it = m_cells.find(key);
        if (it != m_cells.end())
            return &it->second;
        if (m_cells.size() >= m_p.max_cells)
        {
            ++m_refused;
            return nullptr; // предел памяти: новых клеток нет
        }
        Cell c;
        const Fuel f = m_fuel ? m_fuel(cx, cz, y_hint, m_ctx) : Fuel{0.f, 1.f, y_hint};
        c.fuel = std::max(0.f, f.fuel) * (0.85f + 0.3f * cell_noise(cx, cz)) * patch(cx, cz);
        c.fuel0 = c.fuel;
        c.y = f.y;
        c.dryness = std::clamp(f.dryness, 0.f, 1.f);
        return &m_cells.emplace(key, c).first->second;
    }

    Params m_p;
    FuelFn m_fuel;
    void* m_ctx;
    std::unordered_map<std::uint64_t, Cell> m_cells;
    std::unordered_map<std::uint64_t, float> m_burnt; // net413: сгоревшие - высота
    struct HeatIn
    {
        std::int64_t q{0}; // net413: фикс. точка heat_fixed
        float y_max{-1e9f};
    };
    std::unordered_map<std::uint64_t, HeatIn> m_heat_in;
    std::unordered_map<std::uint64_t, float> m_last; // сила, о которой уже сказали
    std::vector<std::uint64_t> m_dead;
    // net413
    std::size_t m_burning{};
    std::uint64_t m_refused{};
    float m_pool{};
    bool m_budgeted{};
    float m_spread{1.f};
};
} // namespace world::fire
