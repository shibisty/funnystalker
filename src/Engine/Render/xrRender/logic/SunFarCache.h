#pragma once
// net420 (RT1, doc/render_plan.md «Тесты рендера»): решение кэша дальнего каскада солнца (net337-342) - без
// движка и D3D, чтобы проверять в xrTests. Код рендера (render_phase_sun_old.cpp, R4/DG/GL) зовёт эти функции;
// счётчики переписи и чтение консоли остаются у него.
//
// Карта дальнего каскада и её матрица переживают кадр. Перерисовать (промах) нужно, если:
//   off          - кэш выключен (интервал <= 1);
//   no_rt_arrays - один слой на все каскады и прожекторы: прошлая карта затёрта;
//   gap          - в прошлом кадре солнца не было (кэша нет, молнии, ночь);
//   interval     - карта старше интервала (кроме сборки по частям: свежая карта приходит из цикла);
//   state_*      - сменились цель карты, флаги теней, FOV, аспект, дальность;
//   camera_move / camera_turn / sun - камера сдвинулась или повернулась больше порога, повернулось солнце.
#include <cmath>
#include <cstdint>

namespace xray::render::logic
{
// V - любой вектор с полями x, y, z (Fvector у рендера)
template <class V>
struct FarState
{
    V cam_pos{}, cam_dir{}, sun_dir{};
    float fov{}, aspect{}, far_dist{};
    std::uint32_t flags{};
    const void* smap{};
};

struct FarCacheParams
{
    std::uint32_t interval{1}; // r2_sun_far_interval - карта раз в N кадров
    float move{};              // r2_sun_far_cache_move, м
    float turn_deg{};          // r2_sun_far_cache_turn, град
    bool rt_arrays{true};      // массив слоёв карт теней
};

template <class V>
[[nodiscard]] inline float dot3(const V& a, const V& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] inline float cos_deg(float deg) noexcept
{
    return std::cos(deg * (3.1415926535897932384626433832795f / 180.f));
}

// Годится ли карта, построенная для was, для кадра now; nullptr - годится, иначе причина.
// net338: FOV и аспект камера сглаживает каждый кадр - в покое они гуляют на младший разряд; допуск 0.01 град
// и 1e-4 доли аспекта на порядки меньше порога поворота (зум бинокля его проходит).
template <class V>
[[nodiscard]] const char* far_state_miss(const FarState<V>& was, const FarState<V>& now, const FarCacheParams& p) noexcept
{
    if (was.smap != now.smap)
        return "state_smap";
    if (was.flags != now.flags)
        return "state_flags";
    if (std::fabs(was.fov - now.fov) > 0.01f)
        return "state_fov";
    if (std::fabs(was.aspect - now.aspect) > 1e-4f * was.aspect)
        return "state_aspect";
    if (was.far_dist != now.far_dist)
        return "state_far";
    const float dx = was.cam_pos.x - now.cam_pos.x, dy = was.cam_pos.y - now.cam_pos.y,
                dz = was.cam_pos.z - now.cam_pos.z;
    if (dx * dx + dy * dy + dz * dz > p.move * p.move)
        return "camera_move";
    if (dot3(was.cam_dir, now.cam_dir) < cos_deg(p.turn_deg))
        return "camera_turn";
    if (dot3(was.sun_dir, now.sun_dir) < cos_deg(0.1f))
        return "sun";
    return nullptr;
}

// Кэш дальней карты: есть ли (valid), когда нарисована (rendered_frame), последний кадр с солнцем (last_frame -
// обновляется), для чего строилась (cached). split - карта строится по частям (net339): выход интервала - не промах.
template <class V>
[[nodiscard]] const char* far_cache_miss(bool valid, std::uint32_t rendered_frame, std::uint32_t& last_frame,
    const FarState<V>& cached, std::uint32_t frame, const FarState<V>& now, bool split, const FarCacheParams& p) noexcept
{
    const bool gap = !valid || frame != last_frame + 1;
    last_frame = frame;
    if (p.interval <= 1)
        return "off";
    if (!p.rt_arrays)
        return "no_rt_arrays";
    if (gap)
        return "gap";
    if (!split && frame - rendered_frame >= p.interval)
        return "interval";
    return far_state_miss(cached, now, p);
}
} // namespace xray::render::logic
