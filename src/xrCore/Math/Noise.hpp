#pragma once
// net547 (doc/dg_plan.md 3.13): процедурный шум - одна библиотека на всё (облака, поле облаков мира W6.2, потёртость,
// детали земли, расстановка). Заголовок без зависимостей (только std): его берут мир, сервер, SDK, рендер, xrTests.
// HLSL-двойник - gamedata/shaders/dg/dg_noise.h (те же функции, те же числа; сверка ЦП/GPU - xrTests, net547).
//
// Основа - целочисленный хэш pcg4d (Jarzynski, Olano 2020), без таблиц перестановок: одинаково на ЦП и GPU.
// Две точности:
//  * float (value3, perlin3, worley3, fbm3, ridged3, curl3) - для картинки; ЦП и GPU могут разойтись в младших битах;
//  * целочисленная (hash*, value2_fixed) - для игры (сервер и клиент бит в бит), как модель огня (FireModel.h).
// Зёрна - иерархия: seed_mix(родитель, число) / seed_str(родитель, "назначение"): мир -> уровень -> кусок -> объект
// -> назначение. Одно зерно - один результат всегда и везде.
// Тайлинг: period (целые, по осям) > 0 - решётка по модулю периода (3D-текстуры облаков); 0 - без тайлинга.

#include <cmath>
#include <cstdint>

namespace xr::noise
{
using u32 = std::uint32_t;
using s32 = std::int32_t;

struct v3
{
    float x{}, y{}, z{};
};
struct i3
{
    s32 x{}, y{}, z{};
};
struct u4
{
    u32 x{}, y{}, z{}, w{};
};

// ---- хэш ----
constexpr u4 pcg4d(u4 v)
{
    v.x = v.x * 1664525u + 1013904223u;
    v.y = v.y * 1664525u + 1013904223u;
    v.z = v.z * 1664525u + 1013904223u;
    v.w = v.w * 1664525u + 1013904223u;
    v.x += v.y * v.w;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v.w += v.y * v.z;
    v.x ^= v.x >> 16u;
    v.y ^= v.y >> 16u;
    v.z ^= v.z >> 16u;
    v.w ^= v.w >> 16u;
    v.x += v.y * v.w;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v.w += v.y * v.z;
    return v;
}

constexpr u32 hash(u32 a, u32 b = 0, u32 c = 0, u32 seed = 0) { return pcg4d({a, b, c, seed}).x; }

// [0, 1) из старших 24 бит - точно одинаково на ЦП и GPU
constexpr float unit(u32 h) { return float(h >> 8) * (1.f / 16777216.f); }

// ---- зёрна ----
constexpr u32 seed_mix(u32 parent, u32 v) { return pcg4d({parent, v, 0x9E3779B9u, 0x7F4A7C15u}).x; }
constexpr u32 fnv1a(const char* s)
{
    u32 h = 0x811C9DC5u;
    while (s && *s)
        h = (h ^ u32(static_cast<unsigned char>(*s++))) * 0x01000193u;
    return h;
}
constexpr u32 seed_str(u32 parent, const char* purpose) { return seed_mix(parent, fnv1a(purpose)); }

// ---- общее ----
namespace detail
{
inline s32 wrap(s32 i, s32 period) { return period > 0 ? ((i % period) + period) % period : i; }
inline float fade(float t) { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline u4 cell(s32 x, s32 y, s32 z, u32 seed, const i3& period)
{
    return pcg4d({u32(wrap(x, period.x)), u32(wrap(y, period.y)), u32(wrap(z, period.z)), seed});
}
// улучшенный Перлин (2002): 12 рёбер куба (+4 повтора) по младшим 4 битам
inline float grad(u32 h, float x, float y, float z)
{
    const u32 k = h & 15u;
    const float u = k < 8u ? x : y;
    const float v = k < 4u ? y : ((k == 12u || k == 14u) ? x : z);
    return ((k & 1u) == 0u ? u : -u) + ((k & 2u) == 0u ? v : -v);
}
} // namespace detail

// значение (value) в [-1, 1]
inline float value3(v3 p, u32 seed = 0, i3 period = {})
{
    using namespace detail;
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const s32 ix = s32(fx), iy = s32(fy), iz = s32(fz);
    const float tx = fade(p.x - fx), ty = fade(p.y - fy), tz = fade(p.z - fz);
    float c[8];
    for (int i = 0; i < 8; ++i)
        c[i] = unit(cell(ix + (i & 1), iy + ((i >> 1) & 1), iz + (i >> 2), seed, period).x) * 2.f - 1.f;
    const float x00 = mix(c[0], c[1], tx), x10 = mix(c[2], c[3], tx);
    const float x01 = mix(c[4], c[5], tx), x11 = mix(c[6], c[7], tx);
    return mix(mix(x00, x10, ty), mix(x01, x11, ty), tz);
}

// градиентный (Перлин), примерно [-1, 1]
inline float perlin3(v3 p, u32 seed = 0, i3 period = {})
{
    using namespace detail;
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const s32 ix = s32(fx), iy = s32(fy), iz = s32(fz);
    const float dx = p.x - fx, dy = p.y - fy, dz = p.z - fz;
    const float tx = fade(dx), ty = fade(dy), tz = fade(dz);
    float c[8];
    for (int i = 0; i < 8; ++i)
    {
        const int ox = i & 1, oy = (i >> 1) & 1, oz = i >> 2;
        c[i] = grad(cell(ix + ox, iy + oy, iz + oz, seed, period).x, dx - float(ox), dy - float(oy), dz - float(oz));
    }
    const float x00 = mix(c[0], c[1], tx), x10 = mix(c[2], c[3], tx);
    const float x01 = mix(c[4], c[5], tx), x11 = mix(c[6], c[7], tx);
    return mix(mix(x00, x10, ty), mix(x01, x11, ty), tz);
}

// клеточный (Уорли): расстояние до ближайшей точки (F1), [0, 1]
inline float worley3(v3 p, u32 seed = 0, i3 period = {})
{
    using namespace detail;
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const s32 ix = s32(fx), iy = s32(fy), iz = s32(fz);
    const float dx = p.x - fx, dy = p.y - fy, dz = p.z - fz;
    float best = 3.f;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
            {
                const u4 h = cell(ix + x, iy + y, iz + z, seed, period);
                const float qx = float(x) + unit(h.x) - dx, qy = float(y) + unit(h.y) - dy, qz = float(z) + unit(h.z) - dz;
                const float d = qx * qx + qy * qy + qz * qz;
                best = d < best ? d : best;
            }
    const float r = std::sqrt(best);
    return r < 1.f ? r : 1.f;
}

// октавы: частота x2, вес x0,5 (gain), период x2; нормировано на сумму весов
enum class kind : u32
{
    value = 0,
    perlin = 1,
    worley = 2,
};
inline float base(kind k, v3 p, u32 seed, i3 period)
{
    switch (k)
    {
    case kind::value: return value3(p, seed, period);
    case kind::worley: return worley3(p, seed, period);
    default: return perlin3(p, seed, period);
    }
}
inline float fbm3(v3 p, int octaves, u32 seed = 0, i3 period = {}, kind k = kind::perlin, float gain = 0.5f)
{
    float sum = 0.f, amp = 1.f, norm = 0.f, f = 1.f;
    for (int o = 0; o < octaves; ++o)
    {
        const i3 per{period.x * s32(f), period.y * s32(f), period.z * s32(f)};
        sum += amp * base(k, {p.x * f, p.y * f, p.z * f}, seed + u32(o), per);
        norm += amp;
        amp *= gain;
        f *= 2.f;
    }
    return norm > 0.f ? sum / norm : 0.f;
}

// гребни: (1 - |perlin|)² по октавам, [0, 1]
inline float ridged3(v3 p, int octaves, u32 seed = 0, i3 period = {}, float gain = 0.5f)
{
    float sum = 0.f, amp = 1.f, norm = 0.f, f = 1.f;
    for (int o = 0; o < octaves; ++o)
    {
        const i3 per{period.x * s32(f), period.y * s32(f), period.z * s32(f)};
        const float n = 1.f - std::fabs(perlin3({p.x * f, p.y * f, p.z * f}, seed + u32(o), per));
        sum += amp * n * n;
        norm += amp;
        amp *= gain;
        f *= 2.f;
    }
    return norm > 0.f ? sum / norm : 0.f;
}

// смещение области (domain warp): p + strength x (три perlin со своими зёрнами)
inline v3 warp3(v3 p, float strength, u32 seed = 0)
{
    return {p.x + strength * perlin3(p, seed_mix(seed, 1)), p.y + strength * perlin3(p, seed_mix(seed, 2)),
        p.z + strength * perlin3(p, seed_mix(seed, 3))};
}

// вихревое поле (curl) - без расхождения: дым, пыль, ветер (F-план); ротор трёх perlin, разности с шагом e
inline v3 curl3(v3 p, u32 seed = 0, float e = 0.01f)
{
    const u32 sa = seed_mix(seed, 11), sb = seed_mix(seed, 12), sc = seed_mix(seed, 13);
    const auto d = [&](u32 s, v3 a, v3 b) { return (perlin3(a, s) - perlin3(b, s)) / (2.f * e); };
    const v3 px0{p.x - e, p.y, p.z}, px1{p.x + e, p.y, p.z};
    const v3 py0{p.x, p.y - e, p.z}, py1{p.x, p.y + e, p.z};
    const v3 pz0{p.x, p.y, p.z - e}, pz1{p.x, p.y, p.z + e};
    // потенциал (A, B, C): curl = (dC/dy - dB/dz, dA/dz - dC/dx, dB/dx - dA/dy)
    return {d(sc, py1, py0) - d(sb, pz1, pz0), d(sa, pz1, pz0) - d(sc, px1, px0), d(sb, px1, px0) - d(sa, py1, py0)};
}

// ---- целочисленный путь (игра: бит в бит на сервере и клиенте) ----
// value-шум 2D по целым координатам (например, сантиметры), ячейка 2^cell_shift; результат [0, 65535].
// Сглаживание - кубическое 3t² - 2t³ в фиксированной точке 16.16; только целые операции.
inline u32 value2_fixed(s32 x, s32 z, u32 seed, u32 cell_shift)
{
    const s32 cx = x >> cell_shift, cz = z >> cell_shift; // арифметический сдвиг - пол и для отрицательных
    const u32 mask = (1u << cell_shift) - 1u;
    const auto frac16 = [&](s32 v) -> std::uint64_t {
        const u32 f = u32(v) & mask;
        return cell_shift >= 16 ? std::uint64_t(f >> (cell_shift - 16)) : std::uint64_t(f) << (16 - cell_shift);
    };
    const auto smooth = [](std::uint64_t t) -> std::uint64_t { // t в [0, 65536)
        return (t * t * (3u * 65536u - 2u * t)) >> 32;
    };
    const std::uint64_t tx = smooth(frac16(x)), tz = smooth(frac16(z));
    const auto v = [&](s32 a, s32 b) -> std::uint64_t { return pcg4d({u32(a), u32(b), 0u, seed}).x >> 16; };
    const std::uint64_t a = v(cx, cz), b = v(cx + 1, cz), c = v(cx, cz + 1), d = v(cx + 1, cz + 1);
    const std::uint64_t ab = (a * (65536u - tx) + b * tx) >> 16;
    const std::uint64_t cd = (c * (65536u - tx) + d * tx) >> 16;
    return u32((ab * (65536u - tz) + cd * tz) >> 16);
}
} // namespace xr::noise
