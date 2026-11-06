// net551 (doc/dg_plan.md 3.12, «ночь»): небесная механика (xrEngine/world/Celestial.h) - высота солнца в полдень по
// сезонам, закат, известные полнолуние и новолуние 2012 года, луна в ночь начала игры (03.08.2012, Припять).
#include "tests.h"

#include "Engine/xrEngine/world/Celestial.h"

using namespace world::sky;

namespace
{
// максимальная высота солнца за местные сутки (шаг 1 мин), град, и азимут в этот момент
void noon(int y, int m, int d, double& alt, double& az)
{
    const Observer o;
    alt = -90.0;
    for (double h = 0.0; h < 24.0; h += 1.0 / 60.0)
    {
        const State s = evaluate(y, m, d, h, kyiv_utc_offset(m), o);
        if (s.sun.altitude / kDeg > alt)
            alt = s.sun.altitude / kDeg, az = s.sun.azimuth / kDeg;
    }
}
} // namespace

TEST_CASE("celestial: julian day of J2000 (net551)")
{
    CHECK(julian_day(2000, 1, 1, 12.0) == doctest::Approx(2451545.0));
}

TEST_CASE("celestial: noon sun altitude by season at Pripyat 51.4N (net551)")
{
    double alt = 0.0, az = 0.0;
    noon(2012, 3, 20, alt, az); // равноденствие: 90 - 51,4
    CHECK(alt == doctest::Approx(38.6).epsilon(0.01));
    CHECK(az == doctest::Approx(180.0).epsilon(0.01));
    noon(2012, 6, 21, alt, az); // солнцестояние: + 23,44
    CHECK(alt == doctest::Approx(62.05).epsilon(0.01));
    noon(2012, 12, 21, alt, az);
    CHECK(alt == doctest::Approx(15.17).epsilon(0.02));
}

TEST_CASE("celestial: sunset on game start day ~20:45 local (net551)")
{
    const Observer o;
    double sunset = 0.0;
    for (double h = 18.0; h < 23.0; h += 1.0 / 60.0)
        if (evaluate(2012, 8, 3, h, 3.0, o).sun.altitude < 0.0)
        {
            sunset = h;
            break;
        }
    CHECK(sunset > 20.5);
    CHECK(sunset < 21.0);
    // утро старта игры (9:00): солнце на востоке-юго-востоке, ~30°
    const State s = evaluate(2012, 8, 3, 9.0, 3.0, o);
    CHECK(s.sun.altitude / kDeg == doctest::Approx(31.0).epsilon(0.05));
    CHECK(s.sun_dir.x > 0.5); // восток +x
}

TEST_CASE("celestial: known full and new moon of May 2012 (net551)")
{
    const Observer o;
    const State full = evaluate(2012, 5, 6, 3.0 + 35.0 / 60.0, 0.0, o); // 06.05.2012 03:35 UTC
    CHECK(full.moon_illuminated > 0.995);
    const State nw = evaluate(2012, 5, 20, 23.0 + 47.0 / 60.0, 0.0, o); // 20.05.2012 23:47 UTC (кольцевое затмение)
    CHECK(nw.moon_illuminated < 0.005);
    CHECK(nw.moon_elongation / kDeg < 1.5);
    // через неделю после новолуния - растущая, около половины
    const State q = evaluate(2012, 5, 28, 0.0, 0.0, o);
    CHECK(q.moon_waxing);
    CHECK(q.moon_illuminated == doctest::Approx(0.5).epsilon(0.25));
}

TEST_CASE("celestial: first night of the game - near full moon in the south (net551)")
{
    const Observer o;
    const State s = evaluate(2012, 8, 3, 0.9, 3.0, o); // 03.08.2012 00:54
    CHECK(s.sun.altitude < 0.0);
    CHECK(s.moon.altitude / kDeg > 20.0);
    CHECK(s.moon_illuminated > 0.95);
    CHECK(s.moon_dir.z < 0.0); // юг: -z
    // направление - единичный вектор
    const double len = std::sqrt(s.moon_dir.x * s.moon_dir.x + s.moon_dir.y * s.moon_dir.y + s.moon_dir.z * s.moon_dir.z);
    CHECK(len == doctest::Approx(1.0));
}

TEST_CASE("celestial: calendar day numbers round-trip (net564)")
{
    CHECK(days_from_civil(1970, 1, 1) == 0);
    CHECK(days_from_civil(2000, 3, 1) == 11017);
    CHECK(days_from_civil(2012, 3, 1) - days_from_civil(2012, 2, 28) == 2); // 2012 - високосный
    int y, m, d;
    civil_from_days(days_from_civil(2012, 8, 3) - 1000, y, m, d); // сдвиг env_date_offset назад
    CHECK(y == 2009);
    CHECK(m == 11);
    CHECK(d == 7);
    for (int n = -200000; n < 200000; n += 37)
    {
        civil_from_days(n, y, m, d);
        CHECK(days_from_civil(y, m, d) == n);
    }
}
