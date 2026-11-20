#pragma once

// net1435 (пакет 15): календарь игрового времени - счёт без зависимостей.
// Игровое время - число миллисекунд от 01.01.0001 00:00:00.000 по григорианскому календарю. Вынесено из
// date_time.cpp, чтобы проверяться тестами (src/Tests/xrTests/test_game_utils.cpp) без xrGame.dll;
// generate_time и split_time зовут эти функции. Подключается после xrCore (типы u32/u64).

namespace date_time_math
{
constexpr bool leap_year(u32 year)
{
    return (year % 400 == 0) || ((year % 4 == 0) && (year % 100 != 0));
}

constexpr u64 days_in_400_years = 400 * 365 + 100 - 4 + 1;
constexpr u64 days_in_100_years = 100 * 365 + 25 - 1;
constexpr u64 days_in_4_years = 4 * 365 + 1;

// Дата и время -> миллисекунды. Год, месяц и день считаются с единицы; значения вне календаря не проверяются.
constexpr u64 generate(u32 years, u32 months, u32 days, u32 hours, u32 minutes, u32 seconds, u32 milliseconds)
{
    const u64 extra_day_count = leap_year(years) ? 1 : 0;
    const u64 years_minus_1 = u64(years - 1);
    u64 result = years_minus_1 * 365 + years_minus_1 / 4 - years_minus_1 / 100 + years_minus_1 / 400;
    if (months > 1)
        result += u64(31);
    if (months > 2)
        result += u64(28 + extra_day_count);
    if (months > 3)
        result += u64(31);
    if (months > 4)
        result += u64(30);
    if (months > 5)
        result += u64(31);
    if (months > 6)
        result += u64(30);
    if (months > 7)
        result += u64(31);
    if (months > 8)
        result += u64(31);
    if (months > 9)
        result += u64(30);
    if (months > 10)
        result += u64(31);
    if (months > 11)
        result += u64(30);
    result += u64(days - 1);
    result = result * u64(24) + u64(hours);
    result = result * u64(60) + u64(minutes);
    result = result * u64(60) + u64(seconds);
    result = result * u64(1000) + u64(milliseconds);
    return result;
}

// Миллисекунды -> дата и время.
constexpr void split(u64 time, u32& years, u32& months, u32& days, u32& hours, u32& minutes, u32& seconds, u32& milliseconds)
{
    milliseconds = u32(time % 1000);
    time /= 1000;
    seconds = u32(time % 60);
    time /= 60;
    minutes = u32(time % 60);
    time /= 60;
    hours = u32(time % 24);
    time /= 24;

    const u64 p0 = time / days_in_400_years;
    time -= p0 * days_in_400_years;
    // net1435: последний день четырёхсотлетия (31 декабря 400-го, 800-го, ... 2000-го, 2400-го года) давал здесь
    // четвёртое «столетие» - дата уходила на 1 января следующего года. Столетий в четырёхсотлетии не больше трёх
    // полных, как и лет в четырёхлетии ниже.
    u64 p1 = time / days_in_100_years;
    if (p1 > 3)
        p1 = 3;
    time -= p1 * days_in_100_years;
    const u64 p2 = time / days_in_4_years;
    time -= p2 * days_in_4_years;
    u64 p3 = time / 365;
    if (p3 > 3)
        p3 = 3;
    time -= p3 * 365;
    years = u32(400 * p0 + 100 * p1 + 4 * p2 + p3 + 1);
    ++time; // день года с единицы

    const u64 february = leap_year(years) ? 29 : 28;
    const u64 month_days[12] = { 31, february, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    months = 1;
    while (months < 12 && time > month_days[months - 1])
    {
        time -= month_days[months - 1];
        ++months;
    }
    days = u32(time);
}
} // namespace date_time_math
