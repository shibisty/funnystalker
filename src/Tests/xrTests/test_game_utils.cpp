// net1435 (пакет 15): xrGame вне mp/ - служебные механизмы без зависимостей от игры.
//
// Календарь игрового времени (utils/date_time_math.h - на нём стоят время суток, даты в ПДА и xrTime для скриптов),
// дерево квадрантов (utils/quadtree.h - укрытия, двери, движущиеся объекты: «кто рядом с точкой») и кольцевое
// хранилище (utils/CycleConstStorage.h - история поз для инверсной кинематики). xrGame.dll не подключается: всё
// в заголовках.
#include "tests.h"

// clang-format off
#include "Engine/xrEngine/stdafx.h"
#include "Engine/xrEngine/profiler.h"
#include "Game/xrGame/utils/date_time_math.h"
#include "Game/xrGame/utils/quadtree.h"
#include "Game/xrGame/utils/CycleConstStorage.h"
// clang-format on

#include <algorithm>
#include <vector>

namespace game_utils_test
{
constexpr u64 ms_in_day = 24ull * 60 * 60 * 1000;

struct date
{
    u32 year, month, day, hour, minute, second, ms;
};

date split(u64 time)
{
    date result{};
    date_time_math::split(time, result.year, result.month, result.day, result.hour, result.minute, result.second, result.ms);
    return result;
}

u64 at(u32 year, u32 month, u32 day)
{
    return date_time_math::generate(year, month, day, 0, 0, 0, 0);
}

bool same_day(const date& value, u32 year, u32 month, u32 day)
{
    return value.year == year && value.month == month && value.day == day;
}

// Объект дерева: дереву нужна только position().
struct marker
{
    Fvector point;
    int id;

    const Fvector& position() const
    {
        return point;
    }
};

Fvector vec(float x, float y, float z)
{
    Fvector v;
    v.set(x, y, z);
    return v;
}

// Повторяемые «случайные» числа: тест не должен зависеть от запуска.
struct sequence
{
    u32 state = 12345;

    float next(float from, float to)
    {
        state = state * 1664525u + 1013904223u;
        return from + (to - from) * float(state >> 8) / float(1u << 24);
    }
};

using tree_type = CQuadTree<marker>;

Fbox tree_box()
{
    Fbox box;
    box.vMin.set(0.f, 0.f, 0.f);
    box.vMax.set(100.f, 10.f, 100.f);
    return box;
}

std::vector<int> ids(const xr_vector<marker*>& found)
{
    std::vector<int> result;
    for (const marker* item : found)
        result.push_back(item->id);
    std::sort(result.begin(), result.end());
    return result;
}

TEST_SUITE("game_calendar")
{
    TEST_CASE("the count starts at the first day of year one; time of day is the remainder")
    {
        CHECK(at(1, 1, 1) == 0);
        CHECK(at(1, 1, 2) == ms_in_day);
        CHECK(at(1, 2, 1) == 31 * ms_in_day);
        CHECK(at(2, 1, 1) == 365 * ms_in_day);
        CHECK(date_time_math::generate(1, 1, 1, 1, 0, 0, 0) == 3600000);
        CHECK(date_time_math::generate(1, 1, 1, 0, 1, 0, 0) == 60000);
        CHECK(date_time_math::generate(1, 1, 1, 0, 0, 1, 0) == 1000);
        CHECK(date_time_math::generate(1, 1, 1, 0, 0, 0, 1) == 1);

        const date moment = split(date_time_math::generate(2012, 5, 1, 18, 45, 59, 999));
        CHECK(moment.year == 2012);
        CHECK(moment.month == 5);
        CHECK(moment.day == 1);
        CHECK(moment.hour == 18);
        CHECK(moment.minute == 45);
        CHECK(moment.second == 59);
        CHECK(moment.ms == 999);

        // следующая миллисекунда - уже следующая минута
        const date next = split(date_time_math::generate(2012, 5, 1, 18, 45, 59, 999) + 1);
        CHECK(next.minute == 46);
        CHECK(next.second == 0);
        CHECK(next.ms == 0);

        // полночь: последний миг суток и первый миг следующих
        CHECK(same_day(split(at(2012, 5, 2) - 1), 2012, 5, 1));
        CHECK(split(at(2012, 5, 2) - 1).hour == 23);
        CHECK(same_day(split(at(2012, 5, 2)), 2012, 5, 2));
    }

    TEST_CASE("leap years: every fourth, except centuries, except every fourth century")
    {
        CHECK(date_time_math::leap_year(2012));
        CHECK_FALSE(date_time_math::leap_year(2013));
        CHECK_FALSE(date_time_math::leap_year(1900));
        CHECK_FALSE(date_time_math::leap_year(2100));
        CHECK(date_time_math::leap_year(2000));
        CHECK(date_time_math::leap_year(2400));

        CHECK(at(2013, 1, 1) - at(2012, 1, 1) == 366 * ms_in_day);
        CHECK(at(2014, 1, 1) - at(2013, 1, 1) == 365 * ms_in_day);
        CHECK(at(1901, 1, 1) - at(1900, 1, 1) == 365 * ms_in_day);
        CHECK(at(2001, 1, 1) - at(2000, 1, 1) == 366 * ms_in_day);

        CHECK(same_day(split(at(2012, 2, 28) + ms_in_day), 2012, 2, 29));
        CHECK(same_day(split(at(2012, 2, 29) + ms_in_day), 2012, 3, 1));
        CHECK(same_day(split(at(2013, 2, 28) + ms_in_day), 2013, 3, 1));
        CHECK(same_day(split(at(2012, 12, 31) + ms_in_day), 2013, 1, 1));
    }

    TEST_CASE("the last day of a 400-year cycle stays in its own year")
    {
        // 31 декабря 2000-го: до net1435 разбор давал 1 января 2001-го (а 1 января 2001-го - тоже его)
        CHECK(same_day(split(at(2000, 12, 31)), 2000, 12, 31));
        CHECK(same_day(split(at(2001, 1, 1)), 2001, 1, 1));
        CHECK(same_day(split(at(2001, 1, 1) - 1), 2000, 12, 31));
        CHECK(same_day(split(at(400, 12, 31)), 400, 12, 31));
        CHECK(same_day(split(at(2400, 12, 31)), 2400, 12, 31));
        // последние дни обычных столетий и четырёхлетий
        CHECK(same_day(split(at(1900, 12, 31)), 1900, 12, 31));
        CHECK(same_day(split(at(2100, 12, 31)), 2100, 12, 31));
        CHECK(same_day(split(at(2012, 12, 31)), 2012, 12, 31));
    }

    TEST_CASE("every day of 2500 years: the date makes the count and the count gives the date back")
    {
        // Независимый счётчик: идём по календарю день за днём, длины месяцев - из таблицы.
        u32 year = 1, month = 1, day = 1;
        u32 mismatches = 0;
        u32 first_bad_year = 0, first_bad_month = 0, first_bad_day = 0;
        u64 day_index = 0;
        for (; year <= 2500; ++day_index)
        {
            const u64 expected = day_index * ms_in_day;
            const date morning = split(expected);
            const date evening = split(expected + ms_in_day - 1);
            const bool good = at(year, month, day) == expected &&
                same_day(morning, year, month, day) &&
                same_day(evening, year, month, day) &&
                morning.hour == 0 &&
                evening.hour == 23;
            if (!good && !mismatches++)
            {
                first_bad_year = year;
                first_bad_month = month;
                first_bad_day = day;
            }

            const u32 month_days[12] = { 31, date_time_math::leap_year(year) ? 29u : 28u, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
            if (++day > month_days[month - 1])
            {
                day = 1;
                if (++month > 12)
                {
                    month = 1;
                    ++year;
                }
            }
        }
        CAPTURE(first_bad_year);
        CAPTURE(first_bad_month);
        CAPTURE(first_bad_day);
        CHECK(mismatches == 0);
        CHECK(day_index == 913106); // дней в 2500 годах: 2500 * 365 + 625 - 25 + 6
    }
}

TEST_SUITE("game_quadtree")
{
    TEST_CASE("objects are found by position; removal frees the place")
    {
        tree_type tree(tree_box(), 2.f, 16, 16);
        CHECK(tree.empty());
        CHECK(tree.find(vec(10.f, 0.f, 10.f)) == nullptr);

        marker gate{ vec(10.f, 0.f, 10.f), 1 };
        marker yard{ vec(60.f, 3.f, 20.f), 2 };
        marker tower{ vec(60.3f, 0.f, 20.2f), 3 }; // та же ячейка дерева, что у yard
        tree.insert(&gate);
        tree.insert(&yard);
        tree.insert(&tower);
        CHECK(tree.size() == 3);
        CHECK_FALSE(tree.empty());

        CHECK(tree.find(vec(10.f, 0.f, 10.f)) == &gate);
        CHECK(tree.find(vec(60.f, 3.f, 20.f)) == &yard);
        CHECK(tree.find(vec(60.3f, 0.f, 20.2f)) == &tower);
        CHECK(tree.find(vec(60.f, 0.f, 20.f)) == nullptr); // поиск по точке - с учётом высоты
        CHECK(tree.find(vec(90.f, 0.f, 90.f)) == nullptr);

        xr_vector<marker*> found;
        tree.all(found);
        CHECK(ids(found) == std::vector<int>{ 1, 2, 3 });

        CHECK(tree.remove(&yard) == &yard);
        CHECK(tree.size() == 2);
        CHECK(tree.find(vec(60.f, 3.f, 20.f)) == nullptr);
        CHECK(tree.find(vec(60.3f, 0.f, 20.2f)) == &tower); // сосед по ячейке остался

        CHECK(tree.remove(&tower) == &tower);
        CHECK(tree.remove(&gate) == &gate);
        CHECK(tree.empty());
        tree.all(found);
        CHECK(found.empty());

        // после полного опустошения дерево работает дальше
        tree.insert(&yard);
        CHECK(tree.find(vec(60.f, 3.f, 20.f)) == &yard);
        CHECK(tree.remove(&yard) == &yard);
    }

    TEST_CASE("nearest: everything within the radius on the floor plan, nothing else")
    {
        // запас узлов мал нарочно: дерево добирает память блоками
        tree_type tree(tree_box(), 2.f, 8, 8);
        sequence random;
        std::vector<marker> markers(600);
        for (size_t i = 0; i < markers.size(); ++i)
        {
            // часть объектов - за границами ящика дерева: они ложатся в крайние ячейки и тоже должны находиться
            markers[i].point = vec(random.next(-10.f, 110.f), random.next(0.f, 10.f), random.next(-10.f, 110.f));
            markers[i].id = int(i);
            tree.insert(&markers[i]);
        }
        REQUIRE(tree.size() == markers.size());

        xr_vector<marker*> found;
        u32 wrong_queries = 0;
        for (int query = 0; query < 400; ++query)
        {
            const Fvector center = vec(random.next(-10.f, 110.f), random.next(0.f, 10.f), random.next(-10.f, 110.f));
            const float radius = random.next(0.5f, 30.f);
            tree.nearest(center, radius, found);

            // Перебор «в лоб». Объекты на самой границе круга (в пределах погрешности) не сравниваются.
            std::vector<int> expected, uncertain;
            for (const marker& item : markers)
            {
                const float distance = _sqrt(item.point.distance_to_xz_sqr(center));
                if (_abs(distance - radius) < 0.001f)
                    uncertain.push_back(item.id);
                else if (distance < radius)
                    expected.push_back(item.id);
            }
            std::vector<int> got = ids(found);
            got.erase(std::remove_if(got.begin(), got.end(),
                          [&](int id)
                          {
                              return std::find(uncertain.begin(), uncertain.end(), id) != uncertain.end();
                          }),
                got.end());
            if (got != expected)
                ++wrong_queries;
        }
        CHECK(wrong_queries == 0);

        // круг, накрывающий всё, отдаёт всё; круг в пустом углу - ничего
        tree.nearest(vec(50.f, 0.f, 50.f), 1000.f, found);
        CHECK(found.size() == markers.size());
        tree.nearest(vec(-500.f, 0.f, -500.f), 5.f, found);
        CHECK(found.empty());

        // clear = false дописывает к уже найденному
        tree.nearest(markers[0].point, 0.01f, found);
        const size_t first = found.size();
        REQUIRE(first >= 1);
        tree.nearest(markers[1].point, 0.01f, found, false);
        CHECK(found.size() > first);
    }

    TEST_CASE("objects move: remove at the old place, insert at the new one")
    {
        tree_type tree(tree_box(), 2.f, 8, 8);
        sequence random;
        std::vector<marker> markers(200);
        for (size_t i = 0; i < markers.size(); ++i)
        {
            markers[i].point = vec(random.next(0.f, 100.f), 0.f, random.next(0.f, 100.f));
            markers[i].id = int(i);
            tree.insert(&markers[i]);
        }

        // каждый объект переезжает десять раз (так живут движущиеся объекты: позиция меняется каждый кадр)
        for (int step = 0; step < 10; ++step)
        {
            for (marker& item : markers)
            {
                REQUIRE(tree.remove(&item) == &item); // удаление идёт по прежней позиции
                item.point = vec(random.next(0.f, 100.f), 0.f, random.next(0.f, 100.f));
                tree.insert(&item);
            }
        }
        CHECK(tree.size() == markers.size());

        u32 lost = 0;
        for (const marker& item : markers)
            lost += tree.find(item.point) == &item ? 0 : 1;
        CHECK(lost == 0);

        xr_vector<marker*> found;
        tree.all(found);
        CHECK(found.size() == markers.size());

        for (marker& item : markers)
            tree.remove(&item);
        CHECK(tree.empty());
    }

    TEST_CASE("clear empties the tree and the tree can be filled again")
    {
        tree_type tree(tree_box(), 2.f, 8, 8);
        std::vector<marker> markers(50);
        for (size_t i = 0; i < markers.size(); ++i)
        {
            markers[i].point = vec(float(i) * 2.f, 0.f, float(i % 7) * 13.f);
            markers[i].id = int(i);
            tree.insert(&markers[i]);
        }
        REQUIRE(tree.size() == 50);

        tree.clear();
        CHECK(tree.empty());
        xr_vector<marker*> found;
        tree.all(found);
        CHECK(found.empty());
        CHECK(tree.find(markers[3].point) == nullptr);

        // до net1435 после clear() дерево брало узлы из уже освобождённой памяти
        for (marker& item : markers)
            tree.insert(&item);
        CHECK(tree.size() == 50);
        tree.all(found);
        CHECK(found.size() == 50);
        CHECK(tree.find(markers[3].point) == &markers[3]);

        tree.clear();
        tree.clear(); // повторная очистка безвредна
        CHECK(tree.empty());
    }
}

TEST_SUITE("game_cycle_storage")
{
    TEST_CASE("a ring of fixed size keeps the latest values, the oldest first")
    {
        CCycleConstStorage<int, 4> ring;
        ring.fill_in(-1);
        for (int i = 0; i < 4; ++i)
            CHECK(ring[i] == -1);

        for (int value = 1; value <= 3; ++value)
            ring.push_back(value);
        // три записи из четырёх: самая старая ячейка ещё с заполнителем
        CHECK(ring[0] == -1);
        CHECK(ring[1] == 1);
        CHECK(ring[2] == 2);
        CHECK(ring[3] == 3);

        for (int value = 4; value <= 9; ++value)
            ring.push_back(value);
        CHECK(ring[0] == 6);
        CHECK(ring[1] == 7);
        CHECK(ring[2] == 8);
        CHECK(ring[3] == 9);

        // номер за размером идёт по кругу
        CHECK(ring[4] == 6);

        const CCycleConstStorage<int, 4>& view = ring;
        CHECK(view[3] == 9);

        ring[0] = 60; // запись по номеру - в ту же ячейку
        CHECK(view[0] == 60);
        CHECK(view[4] == 60);
    }
}
} // namespace game_utils_test
