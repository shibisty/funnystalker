#pragma once
// net370 (W1, doc/world_plan.md): модель мира без движка - климат из погоды,
// ветер. Проверяется в xrTests (test_world.cpp).
//
// Мир - детерминированная функция синхронных входов: время суток и множитель
// времени (сервер шлёт их клиентам), ключ погоды (цикл и эффект тоже идут по
// сети, смесь ключей по времени у всех одна), зерно мира (из имени уровня).
// Сервер и клиент считают одно и то же без пакета условий.
//
// В погодах ЗП нет температуры и влажности, а ветер во всех ключах 0, поэтому:
// * температура и влажность - от высоты солнца (день / ночь) и дождя;
// * ветер - из ключа погоды, если он там задан, иначе умолчание по дождю;
//   направление медленно гуляет (часы игры), сила - порывами (секунды).
// Числа - климат (осень Зоны), правятся в [world] openxray-ltx.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace world
{
struct Climate
{
    float temperature_day{ 12.f };   // °C, ясный день, солнце высоко
    float temperature_night{ 4.f };  // °C, ночь
    float rain_cooling{ 4.f };       // °C холоднее при сильном дожде
    float humidity_day{ 60.f };      // %
    float humidity_night{ 85.f };    // %
    float humidity_rain{ 95.f };     // % при сильном дожде
    float wind_clear{ 2.f };         // м/с без дождя (ключ погоды без ветра)
    float wind_rain{ 6.f };          // м/с прибавка при сильном дожде
    float wind_heading_deg{ 45.f };  // куда дует по умолчанию (угол как у wind_direction ключа, setHP)
    float wind_veer_deg{ 30.f };     // размах блуждания направления
    float gust{ 0.35f };             // размах порывов, доля от средней силы
    // net371 (W2): в помещении - к «комнатным» значениям по доле «снаружи»
    // пробы; ветра внутри нет.
    float indoor_temperature{ 14.f }; // °C
    float indoor_humidity{ 60.f };    // %
};

// net372 (W3): ветер вручную - для проверок (консоль world_wind). Сервер
// шлёт его клиентам в пакете времени; < 0 - поле не задано (как погода).
struct WindOverride
{
    float speed{ -1.f };       // м/с, средняя сила
    float heading_deg{ -1.f }; // куда дует; задан - без блуждания
    float gust{ -1.f };        // размах порывов, доля
    [[nodiscard]] bool active() const noexcept { return speed >= 0.f || heading_deg >= 0.f || gust >= 0.f; }
    bool operator==(const WindOverride&) const = default;
};

// Входы одного кадра - одинаковые у сервера и клиента.
struct Inputs
{
    float day_seconds{};      // время суток игры, с (0..86400)
    float time_factor{ 1.f }; // множитель времени игры (у ЗП 10-12)
    float sun_elevation{};    // синус высоты солнца: 1 - в зените, < 0 - за горизонтом
    float rain{};             // 0..1 (rain_density ключа)
    float fog{};              // fog_density ключа
    float key_wind_velocity{}; // м/с, ключ погоды (у ЗП 0)
    float key_wind_direction{}; // рад, ключ погоды
    std::uint32_t seed{};
};

struct State
{
    float temperature_c{};
    float humidity{};
    float daylight{};         // 0 - ночь, 1 - день
    float rain{};
    float fog{};
    float wind_speed{};       // м/с, с порывом
    float wind_mean{};        // м/с, без порыва
    float wind_direction{};   // рад, куда дует - как wind_direction ключа погоды (Fvector::setHP)
    float gust{};             // -1..1: порыв сейчас
};

[[nodiscard]] inline float smoothstep(float a, float b, float x) noexcept
{
    float t = (x - a) / (b - a);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// День / ночь по высоте солнца: сумерки от -6° до +20°.
[[nodiscard]] inline float daylight(float sun_elevation) noexcept
{
    return smoothstep(-0.105f, 0.342f, sun_elevation);
}

[[nodiscard]] inline std::uint32_t hash(std::uint32_t x) noexcept
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// Гладкий шум -1..1 по t (узлы через 1), свой у каждого зерна.
[[nodiscard]] inline float noise(std::uint32_t seed, double t) noexcept
{
    const double f = std::floor(t);
    const auto i = std::int64_t(f);
    const float u = float(t - f);
    const auto node = [seed](std::int64_t k) {
        return float(hash(seed ^ hash(std::uint32_t(k) * 0x9e3779b9U))) / 2147483647.5f - 1.f;
    };
    const float s = u * u * (3.f - 2.f * u);
    return node(i) + (node(i + 1) - node(i)) * s;
}

// Зерно мира из имени уровня (FNV-1a).
[[nodiscard]] inline std::uint32_t seed_from_name(const char* name) noexcept
{
    std::uint32_t h = 2166136261U;
    for (const char* c = name; c && *c; ++c)
        h = (h ^ std::uint8_t(*c)) * 16777619U;
    return h;
}

// net371 (W2): условия в точке с долей «снаружи» outdoor (0 - в помещении,
// 1 - под небом): температура и влажность - к комнатным, ветер - x outdoor.
struct Local
{
    float temperature_c{};
    float humidity{};
    float wind_scale{};
};
[[nodiscard]] inline Local local(const Climate& c, const State& s, float outdoor) noexcept
{
    const float o = std::clamp(outdoor, 0.f, 1.f);
    Local l;
    l.temperature_c = c.indoor_temperature + (s.temperature_c - c.indoor_temperature) * o;
    l.humidity = c.indoor_humidity + (s.humidity - c.indoor_humidity) * o;
    l.wind_scale = o;
    return l;
}

// net371 (W2): освещённость объекта без рендера (net191, была
// headless_luminocity в xrGame): окружение + полусфера неба (x0.5) + солнце,
// небо и солнце - если луч к солнцу не упирается в статику. Наибольшая из
// компонент RGB, 0..1.
[[nodiscard]] inline float light(const float* ambient, const float* hemi, const float* sun, float sun_open) noexcept
{
    const float o = std::clamp(sun_open, 0.f, 1.f);
    float m = 0.f;
    for (int i = 0; i < 3; ++i)
        m = std::max(m, ambient[i] + 0.5f * o * hemi[i] + o * sun[i]);
    return std::clamp(m, 0.f, 1.f);
}

[[nodiscard]] inline State evaluate(const Climate& c, const Inputs& in, const WindOverride& ov = {}) noexcept
{
    State s;
    const float rain = std::clamp(in.rain, 0.f, 1.f);
    s.rain = rain;
    s.fog = in.fog;
    s.daylight = daylight(in.sun_elevation);
    s.temperature_c = c.temperature_night + (c.temperature_day - c.temperature_night) * s.daylight -
        c.rain_cooling * rain;
    const float dry = c.humidity_night + (c.humidity_day - c.humidity_night) * s.daylight;
    s.humidity = std::clamp(dry + (c.humidity_rain - dry) * rain, 0.f, 100.f);

    // Ветер: средняя сила - из ключа погоды или по дождю; направление гуляет
    // по часам игры (узел шума - час), порыв - по секундам «настоящего»
    // времени (время суток / множитель; узел - 4 с).
    const bool keyed = in.key_wind_velocity > 0.01f;
    s.wind_mean = keyed ? in.key_wind_velocity : c.wind_clear + c.wind_rain * rain;
    const float base_dir = keyed ? in.key_wind_direction : c.wind_heading_deg * 0.0174533f;
    const double hours = double(in.day_seconds) / 3600.0;
    s.wind_direction = base_dir + c.wind_veer_deg * 0.0174533f * noise(in.seed ^ 0x51a7U, hours);
    if (ov.speed >= 0.f) // net372: вручную
        s.wind_mean = ov.speed;
    if (ov.heading_deg >= 0.f)
        s.wind_direction = ov.heading_deg * 0.0174533f;
    const float gust = ov.gust >= 0.f ? ov.gust : c.gust;
    const double real = double(in.day_seconds) / double(std::max(in.time_factor, 0.01f));
    s.gust = noise(in.seed ^ 0x9057U, real / 4.0);
    s.wind_speed = std::max(0.f, s.wind_mean * (1.f + gust * s.gust));
    return s;
}
} // namespace world
