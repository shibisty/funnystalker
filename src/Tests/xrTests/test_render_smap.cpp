// net1435 (пакет 19): xrRender - раскладка карт теней ламп по атласу (SMAP_Allocator).
//
// Затенённые лампы кадра делят один атлас карт теней: каждой лампе - квадрат своего размера. Раскладчик ставит
// квадраты по «критическим точкам» (справа и снизу от уже поставленных), первый подходящий. Лампа, которой места
// не хватило, уходит в следующую группу (ещё один проход атласа). Ошибка здесь - это тень одной лампы поверх
// тени другой. Класс целиком в заголовке; тест проверяет его без рендера.
#include "tests.h"

// clang-format off
#include "Core/xrCore/vector.h" // Ivector2
#ifndef RENDER_NAMESPACE
#define RENDER_NAMESPACE smap_test_render // заголовок рендера кладёт класс в пространство имён выбранного рендера
#endif
#include "Engine/Render/xrRender/pipeline/SMAP_Allocator.h"
// clang-format on

#include <vector>

namespace render_smap_test
{
using xray::render::RENDER_NAMESPACE::SMAP_Allocator;
using xray::render::RENDER_NAMESPACE::SMAP_Rect;

constexpr u32 pool = 2048;

struct sequence
{
    u32 state = 77;

    u32 next(u32 count)
    {
        state = state * 1664525u + 1013904223u;
        return (state >> 8) % count;
    }
};

// Раскладывает размеры по порядку; возвращает поставленные квадраты.
std::vector<SMAP_Rect> place(u32 pool_size, const std::vector<u32>& sizes, u32* rejected = nullptr)
{
    SMAP_Allocator allocator;
    allocator.initialize(pool_size);
    std::vector<SMAP_Rect> placed;
    u32 failed = 0;
    for (const u32 size : sizes)
    {
        SMAP_Rect rect;
        if (allocator.push(rect, size))
        {
            // квадрат запрошенного размера: границы включительные
            if (rect.max.x - rect.min.x != int(size) - 1 || rect.max.y - rect.min.y != int(size) - 1)
                ++failed;
            placed.push_back(rect);
        }
        else if (rejected)
            ++*rejected;
    }
    CHECK(failed == 0);
    return placed;
}

// Число нарушений: квадрат вне атласа или пара перекрывающихся квадратов.
u32 violations(u32 pool_size, const std::vector<SMAP_Rect>& rects)
{
    u32 bad = 0;
    for (size_t i = 0; i < rects.size(); ++i)
    {
        const SMAP_Rect& a = rects[i];
        if (a.min.x < 0 || a.min.y < 0 || a.max.x >= int(pool_size) || a.max.y >= int(pool_size))
            ++bad;
        for (size_t j = i + 1; j < rects.size(); ++j)
        {
            const SMAP_Rect& b = rects[j];
            const bool apart = a.max.x < b.min.x || b.max.x < a.min.x || a.max.y < b.min.y || b.max.y < a.min.y;
            if (!apart)
                ++bad;
        }
    }
    return bad;
}

u64 area(const std::vector<SMAP_Rect>& rects)
{
    u64 total = 0;
    for (const SMAP_Rect& rect : rects)
        total += u64(rect.max.x - rect.min.x + 1) * u64(rect.max.y - rect.min.y + 1);
    return total;
}

TEST_SUITE("render_smap")
{
    TEST_CASE("the first square goes to the corner; the next ones - to the right and below")
    {
        SMAP_Allocator allocator;
        allocator.initialize(pool);

        SMAP_Rect first, second, third, fourth, fifth;
        REQUIRE(allocator.push(first, 1024));
        CHECK(first.min.x == 0);
        CHECK(first.min.y == 0);
        CHECK(first.max.x == 1023);
        CHECK(first.max.y == 1023);

        REQUIRE(allocator.push(second, 1024));
        CHECK(second.min.x == 1024); // справа от первого
        CHECK(second.min.y == 0);
        REQUIRE(allocator.push(third, 1024));
        CHECK(third.min.x == 0); // снизу от первого
        CHECK(third.min.y == 1024);
        REQUIRE(allocator.push(fourth, 1024));
        CHECK(fourth.min.x == 1024);
        CHECK(fourth.min.y == 1024);

        // атлас полон: места нет ни большому, ни самому малому
        CHECK_FALSE(allocator.push(fifth, 1024));
        CHECK_FALSE(allocator.push(fifth, 8));

        // новый кадр - атлас снова пуст
        allocator.initialize(pool);
        REQUIRE(allocator.push(fifth, 2048)); // карта во весь атлас
        CHECK(fifth.max.x == 2047);
        CHECK_FALSE(allocator.push(first, 8));
    }

    TEST_CASE("squares of one size fill the atlas completely")
    {
        for (const u32 size : { 1024u, 512u, 256u, 128u })
        {
            CAPTURE(size);
            const u32 fit = (pool / size) * (pool / size);
            u32 rejected = 0;
            const std::vector<SMAP_Rect> placed = place(pool, std::vector<u32>(fit + 3, size), &rejected);
            CHECK(placed.size() == fit);
            CHECK(rejected == 3); // лишние не помещаются
            CHECK(violations(pool, placed) == 0);
            CHECK(area(placed) == u64(pool) * pool);
        }
    }

    TEST_CASE("mixed sizes: no overlaps, nothing outside the atlas")
    {
        // одна большая, четыре средних, шестнадцать малых - в любом порядке помещаются все
        std::vector<u32> descending{ 1024 }, ascending;
        descending.insert(descending.end(), 4, 512);
        descending.insert(descending.end(), 16, 256);
        ascending.assign(descending.rbegin(), descending.rend());

        std::vector<SMAP_Rect> placed = place(pool, descending);
        CHECK(placed.size() == 21);
        CHECK(violations(pool, placed) == 0);
        placed = place(pool, ascending);
        CHECK(placed.size() == 21);
        CHECK(violations(pool, placed) == 0);

        // плотная упаковка от больших к малым: три четверти и четыре шестнадцатых - атлас занят целиком
        std::vector<u32> full{ 1024, 1024, 1024, 512, 512, 512, 512 };
        placed = place(pool, full);
        CHECK(placed.size() == 7);
        CHECK(violations(pool, placed) == 0);
        CHECK(area(placed) == u64(pool) * pool);
    }

    TEST_CASE("random frames: whatever was placed never overlaps")
    {
        sequence random;
        const u32 sizes[] = { 64, 128, 256, 384, 512, 640, 1024, 1536 }; // размеры карт не обязаны быть степенью двойки
        u32 bad_frames = 0, total_rejected = 0, frames_with_reject = 0;
        for (int frame = 0; frame < 300; ++frame)
        {
            std::vector<u32> request(1 + random.next(40));
            for (u32& size : request)
                size = sizes[random.next(8)];
            u32 rejected = 0;
            const std::vector<SMAP_Rect> placed = place(pool, request, &rejected);
            if (violations(pool, placed) != 0 || placed.size() + rejected != request.size() || placed.empty() || area(placed) > u64(pool) * pool)
                ++bad_frames;
            total_rejected += rejected;
            frames_with_reject += rejected ? 1 : 0;
        }
        CHECK(bad_frames == 0);
        CHECK(frames_with_reject > 0); // проверка «не поместилось» в выборке есть
        CHECK(total_rejected > 0);
    }

    TEST_CASE("the order matters: a small square first can cost a big one its place")
    {
        // Четыре четверти помещаются. Но если угол уже занят малым квадратом, сетка точек сдвигается на его
        // размер, и вместо трёх больших рядом с ним встают только два - свободное место есть, точки под него нет.
        // Это свойство раскладки «по первому подходящему», записано как есть: рендер подаёт лампы от больших карт.
        u32 rejected = 0;
        const std::vector<SMAP_Rect> placed = place(pool, { 256, 1024, 1024, 1024 }, &rejected);
        CHECK(violations(pool, placed) == 0);
        CHECK(placed.size() == 3);
        CHECK(rejected == 1);

        rejected = 0;
        CHECK(place(pool, { 1024, 1024, 1024, 256 }, &rejected).size() == 4); // от больших к малым - все
        CHECK(rejected == 0);
    }
}
} // namespace render_smap_test
