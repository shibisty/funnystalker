// net370 (W1, doc/world_plan.md): модель мира без движка - климат из погоды и
// ветер (xrEngine/world/WorldModel.h).
#include "tests.h"

#include "Engine/xrEngine/world/WorldModel.h"

#include <cmath>

using namespace world;

namespace
{
Inputs noon()
{
    Inputs in;
    in.day_seconds = 12.f * 3600.f;
    in.time_factor = 10.f;
    in.sun_elevation = 0.6f; // ~37°
    in.seed = seed_from_name("zaton");
    return in;
}
} // namespace

TEST_CASE("world: day and night, rain - temperature and humidity (net370)")
{
    const Climate c;
    Inputs day = noon();
    Inputs night = day;
    night.sun_elevation = -0.5f;

    const State d = evaluate(c, day), n = evaluate(c, night);
    CHECK(d.daylight == doctest::Approx(1.f));
    CHECK(n.daylight == doctest::Approx(0.f));
    CHECK(d.temperature_c == doctest::Approx(c.temperature_day));
    CHECK(n.temperature_c == doctest::Approx(c.temperature_night));
    CHECK(d.humidity == doctest::Approx(c.humidity_day));
    CHECK(n.humidity == doctest::Approx(c.humidity_night));

    // Сумерки - между днём и ночью, монотонно по высоте солнца.
    float prev = -1.f;
    for (float e = -0.3f; e <= 0.6f; e += 0.05f)
    {
        const float dl = daylight(e);
        CHECK(dl >= prev);
        prev = dl;
    }

    // Сильный дождь: холоднее и влажнее, ветер сильнее.
    Inputs rain = day;
    rain.rain = 1.f;
    const State r = evaluate(c, rain);
    CHECK(r.temperature_c == doctest::Approx(c.temperature_day - c.rain_cooling));
    CHECK(r.humidity == doctest::Approx(c.humidity_rain));
    CHECK(r.wind_mean == doctest::Approx(c.wind_clear + c.wind_rain));
    CHECK(d.wind_mean == doctest::Approx(c.wind_clear));
}

TEST_CASE("world: wind - weather key wins, gusts and veer stay in range, same inputs give same wind (net370)")
{
    const Climate c;
    Inputs in = noon();

    // Ключ погоды с ветром - его сила и направление.
    Inputs keyed = in;
    keyed.key_wind_velocity = 7.f;
    keyed.key_wind_direction = 1.f;
    const State k = evaluate(c, keyed);
    CHECK(k.wind_mean == doctest::Approx(7.f));
    CHECK(std::fabs(k.wind_direction - 1.f) <= c.wind_veer_deg * 0.0174533f + 1e-4f);

    // Детерминизм: сервер и клиент с одними входами - одно и то же.
    const State a = evaluate(c, in), b = evaluate(c, in);
    CHECK(a.wind_speed == b.wind_speed);
    CHECK(a.wind_direction == b.wind_direction);

    // Сутки с шагом 7 с: порыв и блуждание - в пределах, ветер не рвётся.
    const float base = c.wind_heading_deg * 0.0174533f;
    float prev_speed = -1.f;
    float max_step = 0.f;
    bool gusty = false;
    for (float t = 0.f; t < 86400.f; t += 7.f)
    {
        in.day_seconds = t;
        const State s = evaluate(c, in);
        CHECK(s.gust >= -1.f);
        CHECK(s.gust <= 1.f);
        CHECK(s.wind_speed >= c.wind_clear * (1.f - c.gust) - 1e-4f);
        CHECK(s.wind_speed <= c.wind_clear * (1.f + c.gust) + 1e-4f);
        CHECK(std::fabs(s.wind_direction - base) <= c.wind_veer_deg * 0.0174533f + 1e-4f);
        if (prev_speed >= 0.f)
            max_step = std::max(max_step, std::fabs(s.wind_speed - prev_speed));
        gusty = gusty || std::fabs(s.gust) > 0.5f;
        prev_speed = s.wind_speed;
    }
    CHECK(gusty);
    CHECK(max_step < 0.5f); // 7 с игры при x10 - 0.7 с: плавно

    // Другое зерно (другой уровень) - другой ветер.
    Inputs other = noon();
    other.seed = seed_from_name("jupiter");
    in.day_seconds = noon().day_seconds;
    CHECK(evaluate(c, other).wind_direction != evaluate(c, in).wind_direction);
}

TEST_CASE("world: indoors - room temperature and humidity, no wind (net371)")
{
    const Climate c;
    Inputs night = noon();
    night.sun_elevation = -0.5f;
    const State s = evaluate(c, night); // 4 °C, 85 %
    const Local out = local(c, s, 1.f), in = local(c, s, 0.f), half = local(c, s, 0.5f);
    CHECK(out.temperature_c == doctest::Approx(s.temperature_c));
    CHECK(out.humidity == doctest::Approx(s.humidity));
    CHECK(out.wind_scale == doctest::Approx(1.f));
    CHECK(in.temperature_c == doctest::Approx(c.indoor_temperature));
    CHECK(in.humidity == doctest::Approx(c.indoor_humidity));
    CHECK(in.wind_scale == doctest::Approx(0.f));
    CHECK(half.temperature_c == doctest::Approx((s.temperature_c + c.indoor_temperature) / 2.f));
    CHECK(local(c, s, 2.f).temperature_c == doctest::Approx(out.temperature_c)); // доля обрезается
}

TEST_CASE("world: light without render - as net191 (net371)")
{
    // Погода Затона днём: окружение 0.03, небо 0.4, солнце 0.9 (по каналам).
    const float ambient[3] = { 0.03f, 0.03f, 0.035f };
    const float hemi[3] = { 0.4f, 0.42f, 0.45f };
    const float sun[3] = { 0.9f, 0.85f, 0.8f };
    CHECK(light(ambient, hemi, sun, 1.f) == doctest::Approx(1.f));    // снаружи днём - предел
    CHECK(light(ambient, hemi, sun, 0.f) == doctest::Approx(0.035f)); // под крышей - только окружение
    const float night_sun[3] = {};
    const float night_hemi[3] = { 0.05f, 0.05f, 0.05f };
    CHECK(light(ambient, night_hemi, night_sun, 1.f) == doctest::Approx(0.035f + 0.025f));
}
