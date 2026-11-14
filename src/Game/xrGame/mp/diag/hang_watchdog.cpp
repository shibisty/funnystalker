// net194 (R6): сторож зависаний - см. hang_watchdog.h. Перенесён из Level.cpp
// (net165) без изменения логики.
#include "StdAfx.h"

#include "mp/diag/hang_watchdog.h"

#include "Core/xrCore/CrashReport.h" // net755
#include "Core/xrCore/Debug/StackTrace.h"
#include "Core/xrCore/Threading/FlightRecorder.h" // net765

#include <atomic>
#include <thread>

#if defined(XR_PLATFORM_WINDOWS)
#    include <tlhelp32.h> // net490: перечень потоков процесса
#endif

namespace mp::diag::hang_watchdog
{
#if defined(XR_PLATFORM_WINDOWS)
namespace
{
std::atomic<bool> s_started{ false };
std::atomic<u32> s_arm_frame{ 0 };
int s_dump_budget = 2; // net778: минидампов зависания за сессию (-hang_dumps N)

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

// net490: стеки всех остальных потоков процесса - где стоит рабочий поток, которого ждёт главный (вылеты и
// зависания из-за порчи кучи: главный ждёт задачу травы/отсечения, а она крутится в mimalloc). Контекст
// снимаем остановкой потока, стек разбираем уже после возобновления (под остановленным потоком dbghelp и куча
// могут быть заняты им же). Имя потока - GetThreadDescription (Windows 10+), если есть
void dump_other_threads(DWORD main_id)
{
    using GetThreadDescription_t = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    static const auto get_desc = reinterpret_cast<GetThreadDescription_t>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadDescription"));

    const DWORD self_id = GetCurrentThreadId();
    const DWORD pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    xr_vector<DWORD> ids;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == pid && te.th32ThreadID != self_id && te.th32ThreadID != main_id)
            ids.push_back(te.th32ThreadID);
    CloseHandle(snap);

    Msg("! diag.hang: other threads (%u):", u32(ids.size()));
    for (const DWORD id : ids)
    {
        HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
        if (!th)
            continue;
        string128 name{};
        if (get_desc)
        {
            PWSTR w = nullptr;
            if (SUCCEEDED(get_desc(th, &w)) && w)
            {
                WideCharToMultiByte(CP_UTF8, 0, w, -1, name, sizeof(name), nullptr, nullptr);
                LocalFree(w);
            }
        }
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_FULL;
        BOOL got = FALSE;
        if (SuspendThread(th) != DWORD(-1))
        {
            got = GetThreadContext(th, &ctx);
            ResumeThread(th);
        }
        CloseHandle(th);
        if (!got)
            continue;
        const xr_vector<xr_string> frames = BuildStackTrace(&ctx, 48);
        string256 info{}; // net758: роль и работа из реестра потоков
        if (Threading::DescribeThread(id, info, sizeof(info)))
            Msg("! diag.hang: thread %u '%s' [%s]:", u32(id), name, info);
        else
            Msg("! diag.hang: thread %u '%s':", u32(id), name);
        for (const xr_string& f : frames)
            Msg("  %s", f.c_str());
    }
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
            if (dumps_for_frame == 1)
            {
                // net765/net766 (E3): что делали потоки до зависания - в лог первым делом (до стеков)
                Msg("! diag.hang: flight recorder (last 80 events):");
                xray::flight::DumpToLog(80);
            }
            dump_main_thread(main_thread, frame, stuck);
            // net490: при первом срабатывании - и все остальные потоки (второе - только главный: сдвинулся ли)
            if (dumps_for_frame == 1 && !strstr(Core.Params, "-hang_main_only"))
                dump_other_threads(GetThreadId(main_thread));
            // net755: минидамп всех потоков без падения - в отчёт Crashpad.
            // net778: только на втором срабатывании (кадр стоит 3x порог - настоящее зависание, а не медленный кадр
            // Debug/ASan сборки: сервер под ASan давал 4 дампа по 50-200 МБ за 4 минуты при 0.4 fps) и не больше
            // -hang_dumps N за сессию (по умолчанию 2, 0 - без дампов; стеки в лог пишутся всегда)
            if (dumps_for_frame == 2 && s_dump_budget > 0)
            {
                --s_dump_budget;
                string256 reason;
                xr_sprintf(reason, "main thread stuck on frame %u for %u ms", frame, stuck);
                xray::crash::CaptureHang(reason);
            }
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
    // net778: Debug/ASan кадр на большом уровне легко идёт 5-7 с (alife + сеть) - порог втрое выше
#    if defined(__SANITIZE_ADDRESS__)
    u32 threshold = 15000;
#    else
    u32 threshold = 5000;
#    endif
    if (pcstr p = strstr(Core.Params, "-hang_dumps "))
        s_dump_budget = std::max(0, atoi(p + 12));
    if (pcstr p = strstr(Core.Params, "-hang_ms "))
        threshold = std::max<u32>(1000, u32(atoi(p + 9)));
    HANDLE main_thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
    if (!main_thread)
        return;
    std::thread(
        [main_thread, threshold]
        {
            Threading::SetCurrentThreadRole(Threading::ThreadRole::watchdog); // net758
            Threading::SetCurrentThreadName("hang-watchdog");
            watch(main_thread, threshold);
        })
        .detach();
    Msg("* diag.hang: watchdog on, threshold %u ms, minidump at %u ms (max %d)", threshold, 3 * threshold, s_dump_budget);
#endif
}
} // namespace mp::diag::hang_watchdog
