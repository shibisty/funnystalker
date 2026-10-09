#pragma once
// net367: поглощение звука воздухом. Без движка - проверяется в xrTests
// (test_sound_mixer.cpp).
//
// Воздух теряет энергию волны на вязкость, теплопроводность и релаксацию
// молекул кислорода и азота; потери в дБ на метр растут примерно как квадрат
// частоты (ISO 9613-1). При 20 °C и влажности 50 %: 1 кГц - 4.7 дБ/км,
// 4 кГц - 30, 8 кГц - 105. На 300 м выстрел теряет ~9 дБ на 4 кГц и ~32 на
// 8 кГц, а 1 кГц - только 1.4: резкость уходит, «тело» остаётся.
//
// Фильтр голоса - 4 одинаковых однополюсных звена (частота среза - по
// расстоянию из таблицы): форма ближе к кривой ISO, чем у 2 звеньев (замер
// подбором, 250 Гц - 12 кГц: RMS ошибки 0.9 дБ на 100 м, 3 дБ на 300 м;
// у 2 звеньев - 1.5 и 4.9, и на 8 кГц не хватает 8 дБ).
//
// Условия (температура, влажность) меняют поглощение в разы: сухо и холодно -
// сильнее. Учитываются «эффективным расстоянием»: d * alpha(4 кГц, условия) /
// alpha(4 кГц, 20 °C, 50 %). Источник условий - ядро звука; пока мира
// (xrWorld) нет, это условия по умолчанию.
#include <algorithm>
#include <cmath>

namespace sound_air
{
struct Conditions
{
    float temperature_c{ 20.f };
    float humidity{ 50.f };        // относительная, %
    float pressure_kpa{ 101.325f };
};

// ISO 9613-1, коэффициент поглощения, дБ на метр.
[[nodiscard]] inline float alpha_db_per_m(float f_hz, const Conditions& c) noexcept
{
    const double pr = 101.325, t0 = 293.15, t01 = 273.16;
    const double pa = c.pressure_kpa > 1.0f ? c.pressure_kpa : pr;
    const double t = double(c.temperature_c) + 273.15;
    const double rh = std::clamp(double(c.humidity), 0.0, 100.0);
    const double csat = -6.8346 * std::pow(t01 / t, 1.261) + 4.6151;
    const double h = rh * std::pow(10.0, csat) * (pr / pa); // молярная доля пара, %
    const double fr_o = (pa / pr) * (24.0 + 4.04e4 * h * (0.02 + h) / (0.391 + h));
    const double fr_n =
        (pa / pr) * std::pow(t / t0, -0.5) * (9.0 + 280.0 * h * std::exp(-4.170 * (std::pow(t / t0, -1.0 / 3.0) - 1.0)));
    const double f2 = double(f_hz) * double(f_hz);
    const double a = 8.686 * f2 *
        (1.84e-11 * (pr / pa) * std::sqrt(t / t0) +
            std::pow(t / t0, -2.5) *
                (0.01275 * std::exp(-2239.1 / t) / (fr_o + f2 / fr_o) +
                    0.1068 * std::exp(-3352.0 / t) / (fr_n + f2 / fr_n)));
    return float(a);
}

// Во сколько раз условия сильнее условий таблицы (20 °C, 50 %) - по 4 кГц.
[[nodiscard]] inline float distance_scale(const Conditions& c) noexcept
{
    static const float ref = alpha_db_per_m(4000.f, Conditions{});
    const float a = alpha_db_per_m(4000.f, c);
    return ref > 0.f && a > 0.f ? a / ref : 1.f;
}

inline constexpr unsigned stages = 4;
// Ближе - фильтр не нужен (на 8 кГц меньше 1 дБ).
inline constexpr float min_distance = 10.f;

// Срез одного звена по эффективному расстоянию (20 °C, 50 %): подбор под
// кривую ISO 9613-1, 250 Гц - 12 кГц, 48 кГц. Между точками - лог-интерполяция.
[[nodiscard]] inline float cutoff_hz(float distance_m) noexcept
{
    struct Point
    {
        float d, fc;
    };
    static constexpr Point table[] = { { 10.f, 21600.f }, { 15.f, 18955.f }, { 20.f, 17014.f }, { 30.f, 14378.f },
        { 40.f, 12586.f }, { 50.f, 11269.f }, { 75.f, 9034.f }, { 100.f, 7577.f }, { 150.f, 5762.f },
        { 200.f, 4784.f }, { 300.f, 3788.f }, { 400.f, 3185.f }, { 500.f, 2767.f }, { 700.f, 2269.f },
        { 1000.f, 1856.f }, { 1500.f, 1436.f }, { 2000.f, 1178.f } };
    constexpr unsigned n = sizeof(table) / sizeof(table[0]);
    if (!(distance_m > table[0].d))
        return table[0].fc;
    if (distance_m >= table[n - 1].d)
        return table[n - 1].fc * std::sqrt(table[n - 1].d / distance_m); // дальше - как d^-0.5
    unsigned i = 1;
    while (table[i].d < distance_m)
        ++i;
    const Point& a = table[i - 1];
    const Point& b = table[i];
    const float t = std::log(distance_m / a.d) / std::log(b.d / a.d);
    return a.fc * std::pow(b.fc / a.fc, t);
}

// Коэффициент однополюсного звена y += a * (x - y).
[[nodiscard]] inline float coefficient(float cutoff, float sample_rate) noexcept
{
    return 1.f - std::exp(-6.2831853f * cutoff / sample_rate);
}

// Ослабление фильтра на частоте f, дБ (для лога и тестов).
[[nodiscard]] inline float filter_db(float cutoff, float f_hz, float sample_rate) noexcept
{
    const double a = coefficient(cutoff, sample_rate);
    const double w = 6.283185307179586 * double(f_hz) / double(sample_rate);
    const double re = 1.0 - (1.0 - a) * std::cos(w), im = (1.0 - a) * std::sin(w);
    const double mag = a / std::sqrt(re * re + im * im);
    return float(stages * 20.0 * std::log10(mag));
}

// Состояние фильтра одного канала.
struct Filter
{
    float y[stages]{};

    void reset(float x) noexcept
    {
        for (float& s : y)
            s = x;
    }
    // Отфильтровать n отсчётов канала (шаг stride) на месте.
    void process(float* data, unsigned n, unsigned stride, float a) noexcept
    {
        float y0 = y[0], y1 = y[1], y2 = y[2], y3 = y[3];
        for (unsigned i = 0; i < n; ++i)
        {
            float& x = data[size_t(i) * stride];
            y0 += a * (x - y0);
            y1 += a * (y0 - y1);
            y2 += a * (y1 - y2);
            y3 += a * (y2 - y3);
            x = y3;
        }
        y[0] = y0;
        y[1] = y1;
        y[2] = y2;
        y[3] = y3;
    }
};

// net375 (W3): «тень» ветра - рефракция. Скорость ветра растёт с высотой, поэтому против ветра
// фронт звука загибается вверх (у земли за десятки метров - зона тени, -10..-20 дБ), по ветру -
// прижимается к земле (+несколько дБ). cos_downwind - косинус угла между ветром и направлением
// источник -> слушатель (1 - слушатель под ветром, -1 - против). 10 м/с - полная сила (до 1.5).
[[nodiscard]] inline float wind_gain_db(float wind_speed, float cos_downwind, float distance) noexcept
{
    const float s = std::clamp(wind_speed / 10.f, 0.f, 1.5f);
    float t = (distance - 30.f) / (300.f - 30.f); // вблизи ветер не мешает, к 300 м - полностью
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    const float reach = t * t * (3.f - 2.f * t);
    const float c = std::clamp(cos_downwind, -1.f, 1.f);
    return (c >= 0.f ? 3.f * c : 12.f * c) * s * reach;
}
} // namespace sound_air
