#pragma once
// net200: форматы звуковых файлов и раскладка каналов. Чистый заголовок -
// без движка, проверяется в xrTests (test_sound_formats.cpp).
//
// Контейнеры: .ogg (Vorbis, libvorbis - все звуки игры и SDK-комментарий),
// .wav / .flac / .mp3 (декодеры miniaudio). Имя звука в игре пишется без
// расширения; ищется первое существующее по порядку extensions: новые
// форматы первыми - мод кладёт .wav рядом с архивным .ogg и перекрывает его.
//
// Каналы: 1, 2, 4 (квадро), 6 (5.1), 8 (7.1). Декодер отдаёт кадры в порядке
// своего формата, OpenAL ждёт свой (AL_FORMAT_QUAD/51CHN/71CHN):
//   FL FR | FL FR BL BR | FL FR FC LFE BL BR | FL FR FC LFE BL BR SL SR.
// make_remap строит перестановку out[i] = in[remap[i]]. В 5.1 и квадро
// боковые и тыловые - одно и то же (у WAV 5.1 бывает SL SR вместо BL BR).
// Звук больше чем в 1 канал в мире не позиционируется: он всегда 2D.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace sound_formats
{
// Порядок - порядок поиска (extensions).
enum class Container : std::uint8_t
{
    wav,
    flac,
    mp3,
    ogg,
};

// Порядок поиска файла по имени без расширения. Во всех трёх играх звуки -
// только .ogg, так что лишние поиски стоят три обращения к таблице файлов.
inline constexpr std::array<std::string_view, 4> extensions{ ".wav", ".flac", ".mp3", ".ogg" };

[[nodiscard]] constexpr char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

[[nodiscard]] constexpr bool iequal(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i]))
            return false;
    return true;
}

// Расширение с точкой (".WAV" тоже), иначе - nullopt.
[[nodiscard]] constexpr std::optional<Container> container_from_extension(std::string_view ext) noexcept
{
    for (std::size_t i = 0; i < extensions.size(); ++i)
        if (iequal(ext, extensions[i]))
            return Container(i);
    return std::nullopt;
}

// Расширение пути: от последней точки после последнего разделителя.
[[nodiscard]] constexpr std::string_view extension_of(std::string_view path) noexcept
{
    const std::size_t dot = path.rfind('.');
    if (dot == std::string_view::npos)
        return {};
    const std::size_t slash = path.find_last_of("\\/");
    if (slash != std::string_view::npos && slash > dot)
        return {};
    return path.substr(dot);
}

inline constexpr unsigned max_channels = 8;

[[nodiscard]] constexpr bool supported_channels(unsigned n) noexcept
{
    return n == 1 || n == 2 || n == 4 || n == 6 || n == 8;
}

enum class Speaker : std::uint8_t
{
    none,
    mono,
    front_left,
    front_right,
    front_center,
    lfe,
    back_left,
    back_right,
    side_left,
    side_right,
    back_center,
    other,
};

using Layout = std::array<Speaker, max_channels>;

// Порядок, в котором OpenAL ждёт каналы (alext.h, AL_EXT_MCFORMATS).
[[nodiscard]] constexpr Layout openal_layout(unsigned n) noexcept
{
    using S = Speaker;
    switch (n)
    {
    case 1: return { S::mono };
    case 2: return { S::front_left, S::front_right };
    case 4: return { S::front_left, S::front_right, S::back_left, S::back_right };
    case 6: return { S::front_left, S::front_right, S::front_center, S::lfe, S::back_left, S::back_right };
    case 8:
        return { S::front_left, S::front_right, S::front_center, S::lfe, S::back_left, S::back_right, S::side_left,
            S::side_right };
    }
    return {};
}

// Порядок каналов Vorbis I (спецификация, 4.3.9).
[[nodiscard]] constexpr Layout vorbis_layout(unsigned n) noexcept
{
    using S = Speaker;
    switch (n)
    {
    case 1: return { S::mono };
    case 2: return { S::front_left, S::front_right };
    case 3: return { S::front_left, S::front_center, S::front_right };
    case 4: return { S::front_left, S::front_right, S::back_left, S::back_right };
    case 5: return { S::front_left, S::front_center, S::front_right, S::back_left, S::back_right };
    case 6: return { S::front_left, S::front_center, S::front_right, S::back_left, S::back_right, S::lfe };
    case 7:
        return { S::front_left, S::front_center, S::front_right, S::side_left, S::side_right, S::back_center,
            S::lfe };
    case 8:
        return { S::front_left, S::front_center, S::front_right, S::side_left, S::side_right, S::back_left,
            S::back_right, S::lfe };
    }
    return {};
}

using Remap = std::array<std::uint8_t, max_channels>;

[[nodiscard]] constexpr Remap identity_remap() noexcept
{
    Remap r{};
    for (unsigned i = 0; i < max_channels; ++i)
        r[i] = std::uint8_t(i);
    return r;
}

[[nodiscard]] constexpr bool is_identity(const Remap& r, unsigned n) noexcept
{
    for (unsigned i = 0; i < n && i < max_channels; ++i)
        if (r[i] != i)
            return false;
    return true;
}

// Замена динамика, если такого в файле нет: 5.1 и квадро бывают с боковыми
// вместо тыловых и наоборот.
[[nodiscard]] constexpr Speaker substitute(Speaker s) noexcept
{
    switch (s)
    {
    case Speaker::back_left: return Speaker::side_left;
    case Speaker::back_right: return Speaker::side_right;
    case Speaker::side_left: return Speaker::back_left;
    case Speaker::side_right: return Speaker::back_right;
    default: return Speaker::none;
    }
}

// Перестановка из раскладки файла в раскладку OpenAL: out[i] = in[remap[i]].
// 1-2 канала - всегда как есть (моно-метка у стерео и т.п. не важна).
// nullopt - число каналов не поддержано или динамики файла не сходятся.
[[nodiscard]] constexpr std::optional<Remap> make_remap(const Layout& from, unsigned n) noexcept
{
    if (!supported_channels(n))
        return std::nullopt;
    if (n <= 2)
        return identity_remap();

    const Layout to = openal_layout(n);
    Remap remap = identity_remap();
    bool used[max_channels]{};
    const auto find = [&](Speaker s) -> int {
        if (s == Speaker::none)
            return -1;
        for (unsigned j = 0; j < n; ++j)
            if (!used[j] && from[j] == s)
                return int(j);
        return -1;
    };
    // Сначала точные совпадения, затем замены: у 7.1 есть и тыл, и бок.
    bool placed[max_channels]{};
    for (unsigned i = 0; i < n; ++i)
    {
        const int j = find(to[i]);
        if (j >= 0)
        {
            remap[i] = std::uint8_t(j);
            used[j] = true;
            placed[i] = true;
        }
    }
    for (unsigned i = 0; i < n; ++i)
    {
        if (placed[i])
            continue;
        const int j = find(substitute(to[i]));
        if (j < 0)
            return std::nullopt;
        remap[i] = std::uint8_t(j);
        used[j] = true;
    }
    return remap;
}

// Переставить каналы в count кадрах на месте.
template <class T>
void apply_remap(T* frames, std::size_t count, unsigned n, const Remap& remap) noexcept
{
    if (n <= 1 || n > max_channels || is_identity(remap, n))
        return;
    T tmp[max_channels];
    for (std::size_t f = 0; f < count; ++f, frames += n)
    {
        for (unsigned i = 0; i < n; ++i)
            tmp[i] = frames[remap[i]];
        for (unsigned i = 0; i < n; ++i)
            frames[i] = tmp[i];
    }
}

// net202: многоканальный звук у объекта в мире - сведение в моно (он
// позиционируется как моно). Среднее каналов без LFE (в порядке OpenAL
// LFE - четвёртый у 5.1 и 7.1): коррелированный сигнал сохраняет уровень.
template <class T>
void downmix_to_mono(const T* in, T* out, std::size_t frames, unsigned channels) noexcept
{
    if (!channels)
        return;
    const bool has_lfe = channels == 6 || channels == 8;
    const unsigned used = has_lfe ? channels - 1 : channels;
    for (std::size_t f = 0; f < frames; ++f, in += channels)
    {
        float sum = 0.f;
        for (unsigned c = 0; c < channels; ++c)
            if (!(has_lfe && c == 3))
                sum += float(in[c]);
        const float v = sum / float(used);
        if constexpr (sizeof(T) == 2)
            out[f] = T(v >= 0.f ? v + 0.5f : v - 0.5f);
        else
            out[f] = T(v);
    }
}

// float [-1, 1] -> s16 так же, как ov_read (с округлением и насыщением).
[[nodiscard]] constexpr std::int16_t to_s16(float v) noexcept
{
    float s = v * 32768.f;
    s += s >= 0.f ? 0.5f : -0.5f;
    if (s > 32767.f)
        return 32767;
    if (s < -32768.f)
        return -32768;
    return std::int16_t(s);
}
} // namespace sound_formats
