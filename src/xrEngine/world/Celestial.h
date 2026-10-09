#pragma once
// net551 (doc/dg_plan.md 3.12, «ночь»): небесная механика - солнце и луна по дате, времени и месту наблюдателя.
// Только заголовок, без зависимостей (как WorldModel.h / FireModel.h): его берут окружение движка, xrTests, SDK.
// Точность «для неба», не для навигации: солнце ~0,01°, луна ~0,3° (ряды Astronomical Almanac низкой точности),
// без рефракции и параллакса луны (до 1°). Направления - в мире X-Ray: +y вверх, +x восток, +z север
// (поворот уровня - north_deg: куда смотрит север, по часовой от +z).
#include <cmath>
#include <cstdint>

namespace world::sky
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

struct Observer
{
    double latitude_deg{51.39};  // Припять
    double longitude_deg{30.10}; // восточная
    double north_deg{0.0};       // поворот уровня: азимут +z мира
};

// юлианская дата по григорианскому календарю (UTC), часы - дробные
[[nodiscard]] inline double julian_day(int year, int month, int day, double hours_utc) noexcept
{
    if (month <= 2)
    {
        year -= 1;
        month += 12;
    }
    const int a = year / 100;
    const int b = 2 - a + a / 4;
    return std::floor(365.25 * (year + 4716)) + std::floor(30.6001 * (month + 1)) + day + b - 1524.5 + hours_utc / 24.0;
}

[[nodiscard]] inline double wrap360(double a) noexcept
{
    a = std::fmod(a, 360.0);
    return a < 0.0 ? a + 360.0 : a;
}

struct Equatorial
{
    double ra{};  // прямое восхождение, рад
    double dec{}; // склонение, рад
};

struct Horizontal
{
    double azimuth{};  // от севера к востоку, рад
    double altitude{}; // над горизонтом, рад
};

struct Vec3
{
    double x{}, y{}, z{};
};

// наклон эклиптики, рад
[[nodiscard]] inline double obliquity(double jd) noexcept { return (23.439 - 0.0000004 * (jd - 2451545.0)) * kDeg; }

[[nodiscard]] inline Equatorial ecliptic_to_equatorial(double lambda, double beta, double eps) noexcept
{
    const double sl = std::sin(lambda), cl = std::cos(lambda), sb = std::sin(beta), cb = std::cos(beta);
    const double se = std::sin(eps), ce = std::cos(eps);
    Equatorial q;
    q.ra = std::atan2(sl * ce * cb - sb * se, cl * cb);
    q.dec = std::asin(sb * ce + cb * se * sl);
    return q;
}

// солнце (Astronomical Almanac, низкая точность)
[[nodiscard]] inline Equatorial sun_equatorial(double jd) noexcept
{
    const double n = jd - 2451545.0;
    const double L = wrap360(280.460 + 0.9856474 * n);
    const double g = wrap360(357.528 + 0.9856003 * n) * kDeg;
    const double lambda = (L + 1.915 * std::sin(g) + 0.020 * std::sin(2.0 * g)) * kDeg;
    return ecliptic_to_equatorial(lambda, 0.0, obliquity(jd));
}

// луна (Astronomical Almanac, низкая точность: долгота ~0,3°, широта ~0,2°)
[[nodiscard]] inline Equatorial moon_equatorial(double jd) noexcept
{
    const double T = (jd - 2451545.0) / 36525.0;
    const auto s = [](double deg) { return std::sin(wrap360(deg) * kDeg); };
    const double lambda = 218.32 + 481267.881 * T + 6.29 * s(135.0 + 477198.87 * T) - 1.27 * s(259.3 - 413335.36 * T) +
        0.66 * s(235.7 + 890534.22 * T) + 0.21 * s(269.9 + 954397.74 * T) - 0.19 * s(357.5 + 35999.05 * T) -
        0.11 * s(186.5 + 966404.03 * T);
    const double beta = 5.13 * s(93.3 + 483202.02 * T) + 0.28 * s(228.2 + 960400.89 * T) -
        0.28 * s(318.3 + 6003.15 * T) - 0.17 * s(217.6 - 407332.21 * T);
    return ecliptic_to_equatorial(wrap360(lambda) * kDeg, beta * kDeg, obliquity(jd));
}

// местное звёздное время, рад (поворот звёздного неба)
[[nodiscard]] inline double local_sidereal(double jd, double longitude_deg) noexcept
{
    return wrap360(280.46061837 + 360.98564736629 * (jd - 2451545.0) + longitude_deg) * kDeg;
}

[[nodiscard]] inline Horizontal to_horizontal(const Equatorial& q, double jd, const Observer& o) noexcept
{
    const double H = local_sidereal(jd, o.longitude_deg) - q.ra;
    const double phi = o.latitude_deg * kDeg;
    Horizontal h;
    h.altitude = std::asin(std::sin(phi) * std::sin(q.dec) + std::cos(phi) * std::cos(q.dec) * std::cos(H));
    h.azimuth = std::atan2(-std::sin(H), std::tan(q.dec) * std::cos(phi) - std::sin(phi) * std::cos(H));
    if (h.azimuth < 0.0)
        h.azimuth += 2.0 * kPi;
    return h;
}

// направление НА светило в мире X-Ray (+y вверх, +x восток, +z север, с поворотом уровня)
[[nodiscard]] inline Vec3 to_world(const Horizontal& h, const Observer& o) noexcept
{
    const double az = h.azimuth - o.north_deg * kDeg;
    const double ca = std::cos(h.altitude);
    return {ca * std::sin(az), std::sin(h.altitude), ca * std::cos(az)};
}

// угол между светилами по экваториальным, рад
[[nodiscard]] inline double separation(const Equatorial& a, const Equatorial& b) noexcept
{
    const double c = std::sin(a.dec) * std::sin(b.dec) + std::cos(a.dec) * std::cos(b.dec) * std::cos(a.ra - b.ra);
    return std::acos(c < -1.0 ? -1.0 : (c > 1.0 ? 1.0 : c));
}

struct State
{
    double jd{};
    Horizontal sun, moon;
    Vec3 sun_dir, moon_dir; // НА светило, мир
    double moon_illuminated{}; // доля диска 0..1
    double moon_elongation{};  // угол солнце-луна, рад (0 - новолуние, pi - полнолуние)
    bool moon_waxing{};        // растущая
    double sidereal{};         // местное звёздное время, рад
};

// дата - местная (год, месяц, день), время суток - местное, часы; utc_offset_hours - пояс (Киев летом +3)
[[nodiscard]] inline State evaluate(int year, int month, int day, double local_hours, double utc_offset_hours,
    const Observer& o) noexcept
{
    State s;
    s.jd = julian_day(year, month, day, local_hours - utc_offset_hours);
    const Equatorial se = sun_equatorial(s.jd), me = moon_equatorial(s.jd);
    s.sun = to_horizontal(se, s.jd, o);
    s.moon = to_horizontal(me, s.jd, o);
    s.sun_dir = to_world(s.sun, o);
    s.moon_dir = to_world(s.moon, o);
    s.moon_elongation = separation(se, me);
    s.moon_illuminated = 0.5 * (1.0 - std::cos(s.moon_elongation)); // фазовый угол ~ pi - элонгация
    s.moon_waxing = std::sin(me.ra - se.ra) > 0.0;
    s.sidereal = local_sidereal(s.jd, o.longitude_deg);
    return s;
}

// net557: поворот экваториальных J2000 (x - точка весны, z - полюс мира) в мир X-Ray при местном звёздном времени
// lst (рад): world = M * eq, M[строка][столбец] построчно в out[9]; столбцы - куда в мире смотрят оси экватора.
// Для звёзд (без прецессии с 2000 г. - ~0,2° к 2012, незаметно)
inline void equatorial_to_world(double lst, const Observer& o, float out[9]) noexcept
{
    const auto dir = [&](double ra, double dec) {
        Equatorial q;
        q.ra = ra;
        q.dec = dec;
        const double H = lst - q.ra;
        const double phi = o.latitude_deg * kDeg;
        Horizontal h;
        h.altitude = std::asin(std::sin(phi) * std::sin(q.dec) + std::cos(phi) * std::cos(q.dec) * std::cos(H));
        h.azimuth = std::atan2(-std::sin(H), std::tan(q.dec) * std::cos(phi) - std::sin(phi) * std::cos(H));
        return to_world(h, o);
    };
    const Vec3 c[3] = {dir(0.0, 0.0), dir(kPi * 0.5, 0.0), dir(0.0, kPi * 0.5 - 1e-9)};
    for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 3; ++k)
            out[r * 3 + k] = float(r == 0 ? c[k].x : (r == 1 ? c[k].y : c[k].z));
}

// net564: календарь - номер дня от 1970-01-01 и обратно (Howard Hinnant, пролептический григорианский)
[[nodiscard]] inline int days_from_civil(int y, int m, int d) noexcept
{
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = unsigned((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + int(doe) - 719468;
}
inline void civil_from_days(int z, int& y, int& m, int& d) noexcept
{
    z += 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = unsigned(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = int(doy - (153 * mp + 2) / 5 + 1);
    m = int(mp < 10 ? mp + 3 : mp - 9);
    y = int(yoe) + era * 400 + (m <= 2);
}

// летнее время Украины: последнее воскресенье марта .. последнее воскресенье октября (+3), иначе +2.
// Для неба достаточно по месяцам: апрель..октябрь - +3
[[nodiscard]] inline double kyiv_utc_offset(int month) noexcept { return (month >= 4 && month <= 10) ? 3.0 : 2.0; }
} // namespace world::sky
