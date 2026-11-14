#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API
// net194 (R6, doc/refactor_mp.md §3-4): диагностика сетевой игры.
//
// Переписи (счётчики, которые раз в секунду печатают, что происходит) по
// умолчанию выключены: включаются ключом командной строки
//
//     -mp_diag events,stalkers     каналы через запятую
//     -mp_diag all                 все (как и -mp_diag без списка)
//
// Каждая строка переписи начинается одинаково - "~ diag.<канал>: ..." - и её
// легко найти или вырезать из лога. Сторож зависаний (hang_watchdog.h) -
// не перепись: он включён всегда (выключить - -no_hang_watchdog).
#include "Core/xrCore/xr_diag.h" // net750
#include "Core/xrCore/xr_types.h"

#include <algorithm>
#include <string_view>

namespace mp::diag
{
enum class Channel : u8
{
    events,   // события M_EVENT клиента и сервера, судьба запросов владения (census.h)
    stalkers, // стороны сталкеров и качество кадров позы марионеток (шаг 8a)
    anim,     // наборы анимаций визуала - один раз на визуал и сторону
    camera,   // дрожь камеры и худа управляемого актёра (net50)
    timing,   // net_Update: ClientSend и Server->Update по стенным часам (net140)
    frame,    // кадр движка: логика, граф, стадии, сон (xrEngine, g_frame_census)
    sound,    // net197: звук мира с сервера - отправлено сервером, принято клиентом
};

inline constexpr u8 channel_count = 7;

[[nodiscard]] constexpr u32 bit(Channel c) noexcept
{
    return 1u << static_cast<u8>(c);
}

inline constexpr u32 all_channels = (1u << channel_count) - 1;

[[nodiscard]] constexpr pcstr channel_name(Channel c) noexcept
{
    switch (c)
    {
    case Channel::events:   return "events";
    case Channel::stalkers: return "stalkers";
    case Channel::anim:     return "anim";
    case Channel::camera:   return "camera";
    case Channel::timing:   return "timing";
    case Channel::frame:    return "frame";
    case Channel::sound:    return "sound";
    }
    return "?";
}

struct Parsed
{
    u32 mask{ 0 };
    u32 unknown{ 0 }; // имён, которых нет среди каналов
};

// Каналы из командной строки (Core.Params). Чистая функция - для тестов.
[[nodiscard]] constexpr Parsed parse_channels(std::string_view params) noexcept
{
    constexpr std::string_view key = "-mp_diag";
    Parsed out;
    size_t at = 0;
    for (;;)
    {
        at = params.find(key, at);
        if (at == std::string_view::npos)
            return out;
        const bool starts_word = at == 0 || params[at - 1] == ' ';
        size_t pos = at + key.size();
        at = pos;
        if (!starts_word || (pos < params.size() && params[pos] != ' '))
            continue; // -mp_diagnose и подобное - не наш ключ
        while (pos < params.size() && params[pos] == ' ')
            ++pos;
        const size_t end = std::min(params.find(' ', pos), params.size());
        const std::string_view list = params.substr(pos, end - pos);
        if (list.empty() || list.front() == '-')
        {
            out.mask = all_channels; // -mp_diag без списка
            continue;
        }
        size_t from = 0;
        while (from <= list.size())
        {
            const size_t comma = std::min(list.find(',', from), list.size());
            const std::string_view name = list.substr(from, comma - from);
            from = comma + 1;
            if (name.empty())
                continue;
            if (name == "all")
            {
                out.mask = all_channels;
                continue;
            }
            bool known = false;
            for (u8 i = 0; i < channel_count; ++i)
            {
                if (name == channel_name(static_cast<Channel>(i)))
                {
                    out.mask |= 1u << i;
                    known = true;
                }
            }
            if (!known)
                ++out.unknown;
        }
    }
}

#if XR_DIAG
// Включён ли канал (ключ -mp_diag разбирается один раз на процесс).
[[nodiscard]] XRGAMEPLAY_API bool enabled(Channel c); // net1257

// Строка переписи: "~ diag.<канал>: <текст>". Печатает и при выключенном
// канале - проверка enabled() на стороне вызова (счётчики тоже не нужны).
XRGAMEPLAY_API void log(Channel c, pcstr format, ...);
#else  // net750: Release и Master Gold - переписи не компилируются
[[nodiscard]] constexpr bool enabled(Channel) noexcept
{
    return false;
}

inline void log(Channel, pcstr, ...) {}
#endif // XR_DIAG

// Новый уровень (CLevel::CLevel): каналы - в лог и в движок (кадр), сторож
// зависаний взводится заново. net750: сторож есть и в Release, каналы - нет.
void on_level_create();
} // namespace mp::diag
