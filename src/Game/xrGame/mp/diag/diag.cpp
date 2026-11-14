// net194 (R6): диагностика сетевой игры - см. diag.h
#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API

#include "mp/diag/diag.h"
#include "mp/diag/hang_watchdog.h"

#include <cstdarg>
#include <cstdio>

namespace mp::diag
{
#if XR_DIAG
namespace
{
[[nodiscard]] const Parsed& parsed()
{
    static const Parsed p = parse_channels(Core.Params ? std::string_view(Core.Params) : std::string_view());
    return p;
}
} // namespace

XRGAMEPLAY_API bool enabled(Channel c)
{
    return (parsed().mask & bit(c)) != 0;
}

XRGAMEPLAY_API void log(Channel c, pcstr format, ...)
{
    string4096 text;
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    Msg("~ diag.%s: %s", channel_name(c), text);
}

#endif // XR_DIAG

void on_level_create()
{
#if XR_DIAG
    const Parsed& p = parsed();
    g_frame_census = enabled(Channel::frame);
    static bool reported = false;
    if (!reported)
    {
        reported = true;
        if (p.mask || p.unknown)
        {
            string256 names = "";
            for (u8 i = 0; i < channel_count; ++i)
            {
                if (p.mask & (1u << i))
                {
                    if (names[0])
                        xr_strcat(names, ",");
                    xr_strcat(names, channel_name(static_cast<Channel>(i)));
                }
            }
            Msg("* diag: channels [%s]%s", names, p.unknown ? " (unknown names in -mp_diag ignored)" : "");
        }
    }
#endif // XR_DIAG
    hang_watchdog::arm();
}
} // namespace mp::diag
