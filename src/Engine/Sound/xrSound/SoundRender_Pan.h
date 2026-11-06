#pragma once
// net201 (S4): панорама и затухание бэкенда miniaudio - как у OpenAL Soft,
// чтобы при смене бэкенда громкости совпадали (doc/sound_plan.md, §4).
// Чистый заголовок, проверяется в xrTests (test_sound_mixer.cpp) против
// замера OpenAL Soft 1.23 (стерео-выход, режим panpot, без HRTF).
//
// Затухание - модель OpenAL по умолчанию (AL_INVERSE_DISTANCE_CLAMPED):
//   g = ref / (ref + rolloff * (clamp(d, ref, max) - ref)).
// Панорама моно - то, что OpenAL Soft делает для стерео-выхода: амбисоника
// первого порядка по горизонтали и стерео-декодер
//   L = 0.5 + 0.288675 * sqrt(3) * y + 0.0552306 * sqrt(3) * x
// (y - влево, x - вперёд), азимут передней полусферы растянут в 1.5 раза
// (±60° - уже крайнее положение). Звук спереди - 0.597 на канал (-1.5 дБ в
// сумме), сзади - 0.405 (-4.9 дБ), справа - только правый канал.
// Многоканальный источник: FL, FR - прямо в L, R; LFE - нет (на стерео его
// некуда деть, OpenAL Soft так же); остальные каналы - точки на своих углах.
#include <array>
#include <cmath>

namespace sound_pan
{
struct Gains
{
    float left{};
    float right{};
};

[[nodiscard]] inline float distance_gain(float distance, float ref, float max, float rolloff) noexcept
{
    if (ref <= 0.f)
        return 1.f;
    if (max < ref)
        max = ref;
    const float d = distance < ref ? ref : (distance > max ? max : distance);
    const float denom = ref + rolloff * (d - ref);
    return denom > 0.f ? ref / denom : 1.f;
}

// Направление в осях слушателя: right - вправо, up - вверх, front - вперёд.
// Нулевой вектор - звук на слушателе, как спереди (так делает OpenAL Soft).
[[nodiscard]] inline Gains pan_stereo(float right, float up, float front) noexcept
{
    const float len = std::sqrt(right * right + up * up + front * front);
    if (len < 1e-4f)
    {
        right = 0.f;
        up = 0.f;
        front = 1.f;
    }
    else
    {
        right /= len;
        up /= len;
        front /= len;
    }
    constexpr float half_pi = 1.57079632679f;
    float az = std::atan2(right, front); // 0 - вперёд, + вправо
    const float el = std::asin(up > 1.f ? 1.f : (up < -1.f ? -1.f : up));
    if (std::fabs(az) < half_pi) // передняя полусфера шире: ±60° -> ±90°
    {
        const float scaled = std::fabs(az) * 1.5f;
        az = std::copysign(scaled > half_pi ? half_pi : scaled, az);
    }
    const float ce = std::cos(el);
    const float x = std::cos(az) * ce; // вперёд
    const float y = -std::sin(az) * ce; // влево
    constexpr float sqrt3 = 1.73205080757f;
    constexpr float ky = 0.288675135f * sqrt3;
    constexpr float kx = 0.0552305643f * sqrt3;
    return { 0.5f + ky * y + kx * x, 0.5f - ky * y + kx * x };
}

// Точка на горизонте под углом deg (0 - вперёд, + вправо).
[[nodiscard]] inline Gains pan_angle(float deg) noexcept
{
    const float r = deg * 0.0174532925f;
    return pan_stereo(std::sin(r), 0.f, std::cos(r));
}

// Сведение источника из n каналов (порядок OpenAL) в стерео: [канал] -> L, R.
// Моно - нет: его ведёт pan_stereo по позиции.
using Downmix = std::array<Gains, 8>;

[[nodiscard]] inline Downmix downmix_stereo(unsigned channels) noexcept
{
    Downmix m{};
    const Gains left{ 1.f, 0.f }, right{ 0.f, 1.f }, none{};
    switch (channels)
    {
    case 2:
        m[0] = left;
        m[1] = right;
        break;
    case 4: // FL FR BL BR
        m[0] = left;
        m[1] = right;
        m[2] = pan_angle(-135.f);
        m[3] = pan_angle(135.f);
        break;
    case 6: // FL FR FC LFE BL BR (у OpenAL Soft тыл 5.1 - на ±110°)
        m[0] = left;
        m[1] = right;
        m[2] = pan_angle(0.f);
        m[3] = none;
        m[4] = pan_angle(-110.f);
        m[5] = pan_angle(110.f);
        break;
    case 8: // FL FR FC LFE BL BR SL SR
        m[0] = left;
        m[1] = right;
        m[2] = pan_angle(0.f);
        m[3] = none;
        m[4] = pan_angle(-150.f);
        m[5] = pan_angle(150.f);
        m[6] = pan_angle(-90.f);
        m[7] = pan_angle(90.f);
        break;
    default: m[0] = pan_angle(0.f); break;
    }
    return m;
}
} // namespace sound_pan
