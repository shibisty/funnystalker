// net194 (R6): сторож зависаний - см. hang_watchdog.h. Перенесён из Level.cpp
// (net165) без изменения логики.
#include "StdAfx.h"

#include "mp/diag/hang_watchdog.h"

#include "xrCore/Debug/StackTrace.h"

#include <atomic>
#include <thread>

namespace mp::diag::hang_watchdog
{
#if defined(XR_PLATFORM_WINDOWS)
namespace
{
std::atomic<bool> s_started{ false };
std::atomic<u32> s_arm_frame{ 0 };

void dump_main_thread(HANDLE thread, u32 frame, u32 stuck_ms)
{
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(thread) == DWORD(-1))
        return;
    const BOOL got = GetThreadContext(thread, &ctx);
    ResumeThread(thread);
    if (!got)
        return;
    const xr_vector<xr_string> frames = BuildStackTrace(&ctx, 256);
    Msg("! diag.hang: main thread stuck on frame %u for %u ms, stack:", frame, stuck_ms);
    for (const xr_string& f : frames)
        Msg("%s", f.c_str());
    FlushLog();
}

void watch(HANDLE main_thread, u32 threshold)
{
    u32 last_frame = Device.dwFrame;
    u32 stuck_since = GetTickCount();
    u32 dumps_for_frame = 0;
    for (;;)
    {
        Sleep(1000);
        const u32 frame = Device.dwFrame;
        const u32 now = GetTickCount();
        if (frame != last_frame || !g_pGameLevel || frame < s_arm_frame.load())
        {
            last_frame = frame;
            stuck_since = now;
            dumps_for_frame = 0;
            continue;
        }
        const u32 stuck = now - stuck_since;
        // net168: главный поток в обработчике падения (окно ошибки) - не
        // зависание, и dbghelp сейчас занят его же стеком («SymInitialize
        // failed with error: 0x87» посреди отчёта о падении).
        if (xrDebug::ProcessingFailure())
            continue;
        if ((dumps_for_frame == 0 && stuck >= threshold) || (dumps_for_frame == 1 && stuck >= 3 * threshold))
        {
            ++dumps_for_frame;
            dump_main_thread(main_thread, frame, stuck);
        }
    }
}
} // namespace
#endif

void arm()
{
#if defined(XR_PLATFORM_WINDOWS)
    s_arm_frame = Device.dwFrame + 300;
    if (strstr(Core.Params, "-no_hang_watchdog") || s_started.exchange(true))
        return;
    u32 threshold = 5000;
    if (pcstr p = strstr(Core.Params, "-hang_ms "))
        threshold = std::max<u32>(1000, u32(atoi(p + 9)));
    HANDLE main_thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
    if (!main_thread)
        return;
    std::thread(
        [main_thread, threshold]
        {
            watch(main_thread, threshold);
        })
        .detach();
    Msg("* diag.hang: watchdog on, threshold %u ms", threshold);
#endif
}
} // namespace mp::diag::hang_watchdog
