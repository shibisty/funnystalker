#pragma once
// net219 (S5): вывод 5.1/7.1 бэкенда miniaudio - раскладка колонок, панорама
// моно по колонкам и сведение многоканального источника в раскладку выхода.
// Чистый заголовок, проверяется в xrTests (test_sound_mixer.cpp).
//
// Порядок каналов выхода - раскладка miniaudio по умолчанию (её же просим у
// устройства явно):
//   2: FL FR
//   4: FL FR BL BR                 (тыл на ±135°)
//   6: FL FR FC LFE SL SR          (5.1 Windows - боковые, на ±110°)
//   8: FL FR FC LFE BL BR SL SR    (тыл на ±150°, бока на ±90°)
// Порядок каналов источника (OpenAL, SoundRender_Formats.h) для 4/6/8 тот же,
// только у 5.1 файла тыл - BL BR (у OpenAL Soft на ±110°, как SL SR выхода).
//
// Стерео - как было: панорама OpenAL Soft (SoundRender_Pan.h), громкости
// совпадают с бэкендом OpenAL. Больше двух колонок - попарная панорама
// постоянной мощности по горизонту между соседними колонками (VBAP на
// плоскости), LFE не участвует; по мере подъёма звука над головой - ровно на
// все колонки. Сумма квадратов - surround_norm² (-1.5 дБ): как у стерео
// спереди, чтобы громкость при смене вывода не прыгала.
#include "SoundRender_Pan.h"

#include <array>
#include <cmath>

namespace sound_layout
{
inline constexpr unsigned max_out = 8;
using Gains = std::array<float, max_out>;
using Matrix = std::array<Gains, max_out>; // [канал источника][канал выхода]

inline constexpr float surround_norm = 0.8414f; // -1.5 дБ: стерео спереди 2 x 0.597

struct Speakers
{
    unsigned channels;
    int lfe; // номер LFE или -1
    float azimuth[max_out]; // градусы, 0 - вперёд, + вправо
};

// Поддерживаемые выходы: 2, 4, 6, 8; прочее - стерео.
[[nodiscard]] inline unsigned supported(unsigned channels) noexcept
{
    return channels == 4 || channels == 6 || channels == 8 ? channels : 2u;
}

[[nodiscard]] inline const Speakers& speakers(unsigned channels) noexcept
{
    static constexpr Speakers stereo{ 2, -1, { -30.f, 30.f } };
    static constexpr Speakers quad{ 4, -1, { -45.f, 45.f, -135.f, 135.f } };
    static constexpr Speakers s51{ 6, 3, { -30.f, 30.f, 0.f, 0.f, -110.f, 110.f } };
    static constexpr Speakers s71{ 8, 3, { -30.f, 30.f, 0.f, 0.f, -150.f, 150.f, -90.f, 90.f } };
    switch (supported(channels))
    {
    case 4: return quad;
    case 6: return s51;
    case 8: return s71;
    default: return stereo;
    }
}

[[nodiscard]] inline const char* name(unsigned channels) noexcept
{
    switch (supported(channels))
    {
    case 4: return "quad (FL FR BL BR)";
    case 6: return "5.1 (FL FR FC LFE SL SR)";
    case 8: return "7.1 (FL FR FC LFE BL BR SL SR)";
    default: return "stereo (FL FR)";
    }
}

// Попарная панорама постоянной мощности по горизонту: сумма квадратов 1.
[[nodiscard]] inline Gains pan_horizontal(const Speakers& s, float azimuth_deg) noexcept
{
    Gains g{};
    // Колонки без LFE, по возрастанию угла.
    unsigned order[max_out];
    unsigned count = 0;
    for (unsigned i = 0; i < s.channels; ++i)
        if (int(i) != s.lfe)
            order[count++] = i;
    for (unsigned a = 1; a < count; ++a)
        for (unsigned b = a; b > 0 && s.azimuth[order[b]] < s.azimuth[order[b - 1]]; --b)
        {
            const unsigned t = order[b];
            order[b] = order[b - 1];
            order[b - 1] = t;
        }
    float az = std::fmod(azimuth_deg, 360.f);
    if (az > 180.f)
        az -= 360.f;
    if (az <= -180.f)
        az += 360.f;
    // Пара соседних колонок, между которыми звук (с переходом через тыл).
    for (unsigned k = 0; k < count; ++k)
    {
        const unsigned i0 = order[k], i1 = order[(k + 1) % count];
        const float a0 = s.azimuth[i0];
        float a1 = s.azimuth[i1];
        float x = az;
        if (k + 1 == count) // от последней (правый тыл) к первой (левый тыл) через 180°
        {
            a1 += 360.f;
            if (x < a0)
                x += 360.f;
        }
        if (x >= a0 && x <= a1)
        {
            const float t = a1 > a0 ? (x - a0) / (a1 - a0) : 0.f;
            const float phi = t * 1.57079632679f;
            g[i0] = std::cos(phi);
            g[i1] = std::sin(phi);
            return g;
        }
    }
    g[order[0]] = 1.f;
    return g;
}

// Моно-источник по направлению в осях слушателя (right, up, front) на
// channels колонок. Стерео - панорама OpenAL Soft.
[[nodiscard]] inline Gains pan(unsigned channels, float right, float up, float front) noexcept
{
    Gains g{};
    if (supported(channels) == 2)
    {
        const sound_pan::Gains p = sound_pan::pan_stereo(right, up, front);
        g[0] = p.left;
        g[1] = p.right;
        return g;
    }
    const Speakers& s = speakers(channels);
    const float len = std::sqrt(right * right + up * up + front * front);
    float u = 0.f;
    if (len < 1e-4f)
    {
        right = 0.f;
        front = 1.f;
    }
    else
        u = up / len;
    const float az = std::atan2(right, front) * 57.2957795f;
    const Gains h = pan_horizontal(s, az);
    // Над головой - ровно на все колонки (вес по квадрату подъёма).
    const float w = u * u;
    unsigned speakers_count = s.channels - (s.lfe >= 0 ? 1u : 0u);
    for (unsigned i = 0; i < s.channels; ++i)
    {
        if (int(i) == s.lfe)
            continue;
        g[i] = surround_norm * std::sqrt((1.f - w) * h[i] * h[i] + w / float(speakers_count));
    }
    return g;
}

// Точка на горизонте под углом deg.
[[nodiscard]] inline Gains pan_angle(unsigned channels, float deg) noexcept
{
    const float r = deg * 0.0174532925f;
    return pan(channels, std::sin(r), 0.f, std::cos(r));
}

// Сведение многоканального источника (порядок OpenAL) в выход из out
// каналов. Стерео-выход - как было (sound_pan::downmix_stereo). Одинаковое
// число каналов - канал в канал. Иначе: LFE - в LFE (если есть), остальные -
// точки на своих углах, попарной панорамой (сумма квадратов 1, без
// surround_norm: подложка идёт своей громкостью).
[[nodiscard]] inline Matrix route(unsigned src_channels, unsigned out_channels) noexcept
{
    Matrix m{};
    const unsigned out = supported(out_channels);
    if (out == 2)
    {
        const sound_pan::Downmix d = sound_pan::downmix_stereo(src_channels);
        for (unsigned c = 0; c < max_out; ++c)
        {
            m[c][0] = d[c].left;
            m[c][1] = d[c].right;
        }
        return m;
    }
    if (src_channels == out)
    {
        for (unsigned c = 0; c < out; ++c)
            m[c][c] = 1.f;
        return m;
    }
    const Speakers& o = speakers(out);
    // Углы каналов источника (OpenAL): 5.1 файла - тыл на ±110°.
    float src_az[max_out]{};
    int src_lfe = -1;
    switch (src_channels)
    {
    case 1: src_az[0] = 0.f; break;
    case 2: src_az[0] = -30.f; src_az[1] = 30.f; break;
    case 4: src_az[0] = -45.f; src_az[1] = 45.f; src_az[2] = -135.f; src_az[3] = 135.f; break;
    case 6:
        src_az[0] = -30.f; src_az[1] = 30.f; src_az[2] = 0.f; src_lfe = 3; src_az[4] = -110.f; src_az[5] = 110.f;
        break;
    case 8:
        src_az[0] = -30.f; src_az[1] = 30.f; src_az[2] = 0.f; src_lfe = 3; src_az[4] = -150.f; src_az[5] = 150.f;
        src_az[6] = -90.f; src_az[7] = 90.f;
        break;
    default: break;
    }
    for (unsigned c = 0; c < src_channels && c < max_out; ++c)
    {
        if (int(c) == src_lfe)
        {
            if (o.lfe >= 0)
                m[c][unsigned(o.lfe)] = 1.f;
            continue;
        }
        m[c] = pan_horizontal(o, src_az[c]);
    }
    return m;
}

// Куда класть стерео-выход реверба на многоканальном выходе: левый - на
// колонки слева (поровну по мощности), правый - справа, центр и LFE - нет.
[[nodiscard]] inline Matrix stereo_spread(unsigned out_channels) noexcept
{
    Matrix m{};
    const Speakers& s = speakers(out_channels);
    if (s.channels == 2)
    {
        m[0][0] = 1.f;
        m[1][1] = 1.f;
        return m;
    }
    unsigned left = 0, right = 0;
    for (unsigned i = 0; i < s.channels; ++i)
    {
        if (int(i) == s.lfe || s.azimuth[i] == 0.f)
            continue;
        (s.azimuth[i] < 0.f ? left : right)++;
    }
    for (unsigned i = 0; i < s.channels; ++i)
    {
        if (int(i) == s.lfe || s.azimuth[i] == 0.f)
            continue;
        if (s.azimuth[i] < 0.f)
            m[0][i] = 1.f / std::sqrt(float(left));
        else
            m[1][i] = 1.f / std::sqrt(float(right));
    }
    return m;
}
} // namespace sound_layout
