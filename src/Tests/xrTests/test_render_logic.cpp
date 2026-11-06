// net420 (RT1, doc/render_plan.md «Тесты рендера»): логика рендера без устройства - решение кэша дальнего каскада
// солнца (Layers/xrRender/logic/SunFarCache.h, net337-342) и доля подпространства (SceneSplit.h, net339). Код тот
// же, что зовут R4, DG и GL.
#include "tests.h"

#include "Engine/Render/xrRender/logic/ImageCompare.h" // net426 (RT3)
#include "Engine/Render/xrRender/logic/SceneSplit.h"
#include "Engine/Render/xrRender/logic/SunFarCache.h"

#include <cstring>
#include <vector>

using namespace xray::render::logic;

namespace
{
struct V3
{
    float x, y, z;
};

using State = FarState<V3>;

State base_state()
{
    static int smap;
    State s;
    s.cam_pos = { 100.f, 10.f, -50.f };
    s.cam_dir = { 0.f, 0.f, 1.f };
    s.sun_dir = { 0.f, -0.8f, 0.6f };
    s.fov = 67.5f;
    s.aspect = 16.f / 9.f;
    s.far_dist = 180.f;
    s.flags = 0x55;
    s.smap = &smap;
    return s;
}

FarCacheParams params(std::uint32_t interval = 3)
{
    FarCacheParams p;
    p.interval = interval;
    p.move = 1.f;
    p.turn_deg = 2.f;
    p.rt_arrays = true;
    return p;
}

bool same(const char* a, const char* b)
{
    return a && b && std::strcmp(a, b) == 0;
}

// поворот вектора вокруг y на deg
V3 turn_y(V3 v, float deg)
{
    const float a = deg * 3.14159265f / 180.f, c = std::cos(a), s = std::sin(a);
    return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c };
}
} // namespace

TEST_CASE("render: sun far cache - state the same, map is reused (net420)")
{
    const State a = base_state();
    CHECK(far_state_miss(a, a, params()) == nullptr);
}

TEST_CASE("render: sun far cache - each state change names its reason (net420)")
{
    const State a = base_state();
    const FarCacheParams p = params();
    State b = a;
    int other;
    b.smap = &other;
    CHECK(same(far_state_miss(a, b, p), "state_smap"));
    b = a;
    b.flags ^= 1;
    CHECK(same(far_state_miss(a, b, p), "state_flags"));
    b = a;
    b.fov += 0.5f;
    CHECK(same(far_state_miss(a, b, p), "state_fov"));
    b = a;
    b.aspect = 4.f / 3.f;
    CHECK(same(far_state_miss(a, b, p), "state_aspect"));
    b = a;
    b.far_dist = 200.f;
    CHECK(same(far_state_miss(a, b, p), "state_far"));
    b = a;
    b.cam_pos.x += 1.5f;
    CHECK(same(far_state_miss(a, b, p), "camera_move"));
    b = a;
    b.cam_dir = turn_y(a.cam_dir, 3.f);
    CHECK(same(far_state_miss(a, b, p), "camera_turn"));
    b = a;
    b.sun_dir = turn_y(a.sun_dir, 0.5f);
    CHECK(same(far_state_miss(a, b, p), "sun"));
}

// net338: сглаживание камеры двигает FOV и аспект на младший разряд - это не промах
TEST_CASE("render: sun far cache - camera smoothing jitter is not a miss (net338 regression)")
{
    const State a = base_state();
    State b = a;
    b.fov = a.fov + 0.004f;
    b.aspect = a.aspect * (1.f + 2e-5f);
    b.cam_pos.y += 0.5f;                  // меньше порога 1 м
    b.cam_dir = turn_y(a.cam_dir, 1.5f);  // меньше порога 2 град
    b.sun_dir = turn_y(a.sun_dir, 0.05f); // меньше 0,1 град
    CHECK(far_state_miss(a, b, params()) == nullptr);
}

TEST_CASE("render: sun far cache - interval, gap and switches over frames (net420)")
{
    const State s = base_state();
    const FarCacheParams p = params(3);
    std::uint32_t last = 10;
    // карта нарисована в кадре 10; кадры 11, 12 - из кэша, 13 - старше интервала
    CHECK(far_cache_miss(true, 10, last, s, 11, s, false, p) == nullptr);
    CHECK(last == 11);
    CHECK(far_cache_miss(true, 10, last, s, 12, s, false, p) == nullptr);
    CHECK(same(far_cache_miss(true, 10, last, s, 13, s, false, p), "interval"));
    // по частям (net339) выход интервала - не промах
    last = 12;
    CHECK(far_cache_miss(true, 10, last, s, 13, s, true, p) == nullptr);
    // пропуск кадра без солнца
    CHECK(same(far_cache_miss(true, 10, last, s, 15, s, false, p), "gap"));
    CHECK(last == 15); // кадр запомнен и при промахе
    // кэша нет
    CHECK(same(far_cache_miss(false, 0, last, s, 16, s, false, p), "gap"));
    // выключено и нет массива слоёв - важнее всего остального
    std::uint32_t l2 = 20;
    CHECK(same(far_cache_miss(true, 20, l2, s, 21, s, false, params(1)), "off"));
    FarCacheParams no_arrays = p;
    no_arrays.rt_arrays = false;
    l2 = 20;
    CHECK(same(far_cache_miss(true, 20, l2, s, 21, s, false, no_arrays), "no_rt_arrays"));
    // состояние проверяется после интервала
    State moved = s;
    moved.cam_pos.z += 5.f;
    l2 = 20;
    CHECK(same(far_cache_miss(true, 20, l2, s, 21, moved, false, p), "camera_move"));
}

TEST_CASE("render: scene split - every visual in exactly one part, parts even (net420)")
{
    // адреса как у аллокатора: шаги 16, 48, 64, 4096 (пулы), разные начала
    for (std::uintptr_t stride : { std::uintptr_t(16), std::uintptr_t(48), std::uintptr_t(64), std::uintptr_t(4096) })
        for (std::uint32_t count = 2; count <= 8; ++count)
        {
            std::vector<std::uint32_t> hits(count, 0);
            const std::uint32_t n = 40000;
            std::uint32_t not_once = 0;
            for (std::uint32_t i = 0; i < n; ++i)
            {
                const void* v = reinterpret_cast<const void*>(std::uintptr_t(0x10000000) + i * stride);
                std::uint32_t in_parts = 0;
                for (std::uint32_t k = 0; k < count; ++k)
                    in_parts += split_skip(v, count, k) ? 0 : 1;
                not_once += in_parts != 1;
                ++hits[split_part(v, count)];
            }
            CHECK(not_once == 0);
            for (std::uint32_t k = 0; k < count; ++k)
            {
                const double share = double(hits[k]) * count / n;
                INFO("stride " << stride << ", count " << count << ", part " << k << ": share " << share);
                CHECK(share > 0.85);
                CHECK(share < 1.15);
            }
        }
    // без деления - ничего не пропускается
    int x;
    CHECK_FALSE(split_skip(&x, 1, 0));
    CHECK_FALSE(split_skip(&x, 0, 0));
}

// ---- net426 (RT3): сравнение снимков r__step (ImageCompare.h) ----
namespace
{
// Снимок как пишет step_write_dds (r2_R_render.cpp): заголовок 128 байт + RGBA16F
std::vector<std::uint8_t> make_step_dds(std::uint32_t w, std::uint32_t h, const std::vector<std::uint16_t>& px)
{
    std::uint32_t header[32]{};
    header[0] = 0x20534444;
    header[1] = 124;
    header[2] = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000;
    header[3] = h;
    header[4] = w;
    header[5] = w * 8;
    header[19] = 32;
    header[20] = 0x4;
    header[21] = 113;
    header[27] = 0x1000;
    std::vector<std::uint8_t> out(sizeof(header) + px.size() * 2);
    std::memcpy(out.data(), header, sizeof(header));
    std::memcpy(out.data() + sizeof(header), px.data(), px.size() * 2);
    return out;
}

StepImage image_of(std::uint32_t w, std::uint32_t h, const std::vector<std::uint16_t>& px)
{
    StepImage i;
    i.width = w;
    i.height = h;
    i.pixels = px.data();
    return i;
}
} // namespace

TEST_CASE("render logic: half to float (net426)")
{
    CHECK(half_to_float(0x0000) == 0.f);
    CHECK(half_to_float(0x3c00) == 1.f);
    CHECK(half_to_float(0x3800) == 0.5f);
    CHECK(half_to_float(0xc000) == -2.f);
    CHECK(half_to_float(0x7bff) == 65504.f);
    CHECK(half_to_float(0x3c01) == 1.0009765625f);
    CHECK(half_to_float(0x0001) == std::ldexp(1.f, -24));    // наименьшее денормализованное
    CHECK(half_to_float(0x03ff) == std::ldexp(1023.f, -24)); // наибольшее денормализованное
    CHECK(std::isinf(half_to_float(0x7c00)));
    CHECK(half_to_float(0xfc00) < 0.f);
    CHECK(std::isnan(half_to_float(0x7e00)));
}

TEST_CASE("render logic: r__step DDS is parsed, foreign files are refused (net426)")
{
    const std::vector<std::uint16_t> px(3 * 2 * 4, 0x3c00);
    std::vector<std::uint8_t> dds = make_step_dds(3, 2, px);
    StepImage img;
    REQUIRE(parse_step_dds(dds.data(), dds.size(), img));
    CHECK(img.width == 3);
    CHECK(img.height == 2);
    CHECK(img.pixels[0] == 0x3c00);
    CHECK_FALSE(parse_step_dds(dds.data(), dds.size() - 1, img)); // обрезан
    CHECK_FALSE(parse_step_dds(dds.data(), 100, img));
    CHECK_FALSE(parse_step_dds(nullptr, dds.size(), img));
    std::vector<std::uint8_t> bad = dds;
    bad[0] = 'X'; // не DDS
    CHECK_FALSE(parse_step_dds(bad.data(), bad.size(), img));
    bad = dds;
    bad[21 * 4] = 71; // FourCC DXT1 вместо RGBA16F
    CHECK_FALSE(parse_step_dds(bad.data(), bad.size(), img));
}

TEST_CASE("render logic: r__step images compared per channel with a tolerance (net426)")
{
    const std::uint32_t w = 4, h = 3;
    std::vector<std::uint16_t> a(w * h * 4, 0x3c00), b = a;
    ImageDiff d = compare_rgba16f(image_of(w, h, a), image_of(w, h, b), 0.002f);
    CHECK(d.same());
    CHECK(d.max_abs == 0.0);
    CHECK(std::isinf(d.psnr));
    CHECK(d.channels == w * h * 4);

    // разница в младший бит (0,00098) - в допуске
    b[5] = 0x3c01;
    d = compare_rgba16f(image_of(w, h, a), image_of(w, h, b), 0.002f);
    CHECK(d.same());
    CHECK(d.max_abs > 0.0009);
    CHECK(d.psnr < 1000.0);

    // пиксель (2, 1), канал G: 1 -> 0,5 - больше допуска
    b[(1 * w + 2) * 4 + 1] = 0x3800;
    d = compare_rgba16f(image_of(w, h, a), image_of(w, h, b), 0.002f);
    CHECK_FALSE(d.same());
    CHECK(d.over == 1);
    CHECK(d.pixels_over == 1);
    CHECK(d.max_abs == doctest::Approx(0.5));
    CHECK(d.worst_x == 2);
    CHECK(d.worst_y == 1);
    CHECK(d.pixels_over_fraction(w, h) == doctest::Approx(1.0 / 12));
    // тот же снимок с допуском 0,6 - одинаковые
    CHECK(compare_rgba16f(image_of(w, h, a), image_of(w, h, b), 0.6f).same());

    // NaN с обеих сторон (разные биты) - равны; NaN против числа - разница
    std::vector<std::uint16_t> n1 = a, n2 = a;
    n1[0] = 0x7e00;
    n2[0] = 0x7e01;
    CHECK(compare_rgba16f(image_of(w, h, n1), image_of(w, h, n2), 0.002f).same());
    d = compare_rgba16f(image_of(w, h, n1), image_of(w, h, a), 0.002f);
    CHECK_FALSE(d.same());
    CHECK(d.nan_mismatch == 1);

    // net427: допуск относительный - 1000 против 1000,5 (шаг half у 1000 - 0,5) при допуске 0,002 одинаковы
    std::vector<std::uint16_t> big1(w * h * 4, 0x63d0), big2 = big1; // 1000
    big2[0] = 0x63d1;                                                // 1000,5
    d = compare_rgba16f(image_of(w, h, big1), image_of(w, h, big2), 0.002f);
    CHECK(d.same());
    CHECK(d.max_abs == doctest::Approx(0.5));
    CHECK(half_to_float(0x63d0) == 1000.f);

    // net433: маска - только там, где G-буфер писал. Пиксель 0 - «небо» (маска 0 в обеих), там разница не считается
    std::vector<std::uint16_t> c1 = a, c2 = a, m1 = a, m2 = a;
    c2[0] = 0x3800;     // пиксель 0: 1 -> 0,5
    c2[5 * 4] = 0x3800; // пиксель 5: тоже
    for (int c = 0; c < 4; ++c)
        m1[c] = m2[c] = (c == 1 ? 0x8000 : 0); // пиксель 0 маски - нули (в т.ч. -0)
    const StepImage ma = image_of(w, h, m1), mb = image_of(w, h, m2);
    d = compare_rgba16f(image_of(w, h, c1), image_of(w, h, c2), 0.002f, &ma, &mb);
    CHECK(d.masked == 1);
    CHECK(d.pixels_over == 1); // только пиксель 5
    CHECK(d.pixels_over_fraction(w, h) == doctest::Approx(1.0 / 11));
    CHECK(compare_rgba16f(image_of(w, h, c1), image_of(w, h, c2), 0.002f).pixels_over == 2); // без маски

    // размеры разные
    CHECK(compare_rgba16f(image_of(w, h, a), image_of(h, w, a), 0.002f).size_mismatch);
}
