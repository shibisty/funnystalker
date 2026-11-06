// net770 (E5): проверки владения и фаз - см. Guards.h
#include "stdafx.h"
#pragma hdrstop

#include "Guards.h"
#include "ThreadRegistry.h"
#include "FlightRecorder.h"
#include "Jobs.hpp"
#include "Core/xrCore/Debug/StackTrace.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#if !defined(XR_PLATFORM_WINDOWS)
#   include <pthread.h>
#endif
#include <cstring>

namespace Threading
{
namespace
{
unsigned long long current_os_id() noexcept
{
#if defined(XR_PLATFORM_WINDOWS)
    return GetCurrentThreadId();
#else
    return static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(pthread_self()));
#endif
}

[[noreturn]] void conflict(const char* what, unsigned long long owner) noexcept
{
    char mine[256]{}, theirs[256]{};
    if (!DescribeThread(current_os_id(), mine, sizeof(mine)))
        std::snprintf(mine, sizeof(mine), "%llu (not in registry)", current_os_id());
    if (!DescribeThread(owner, theirs, sizeof(theirs)))
        std::snprintf(theirs, sizeof(theirs), "%llu (not in registry)", owner);
    xray::flight::Mark("exclusive conflict", what);
    FATAL_F("exclusive section '%s' entered by two threads at once:\n  this : %s\n  owner: %s", what, mine, theirs);
    std::abort(); // FATAL_F уже не вернётся; для [[noreturn]]
}

std::atomic<int> g_render_active{ 0 };

// места, о которых уже сообщили (file, line), без замков: линейный поиск, хватает с запасом
constexpr int max_sites = 128;
std::atomic<const char*> g_site_file[max_sites]{};
std::atomic<int> g_site_line[max_sites]{};
std::atomic<int> g_sites{ 0 };

bool first_report(const char* file, int line) noexcept
{
    const int n = std::min(g_sites.load(std::memory_order_acquire), max_sites);
    for (int i = 0; i < n; ++i)
    {
        if (g_site_line[i].load(std::memory_order_relaxed) == line && g_site_file[i].load(std::memory_order_relaxed) == file)
            return false;
    }
    const int i = g_sites.fetch_add(1, std::memory_order_acq_rel);
    if (i >= max_sites)
        return false; // больше 128 разных мест - дальше молчим
    g_site_file[i].store(file, std::memory_order_relaxed);
    g_site_line[i].store(line, std::memory_order_relaxed);
    return true;
}
} // namespace

void ExclusiveGuard::enter(const char* what) noexcept
{
    const unsigned long long me = current_os_id();
    unsigned long long expected = 0;
    if (m_owner.compare_exchange_strong(expected, me, std::memory_order_acquire))
    {
        m_depth = 1;
        return;
    }
    if (expected == me)
    {
        ++m_depth;
        return;
    }
    conflict(what, expected);
}

void ExclusiveGuard::leave() noexcept
{
    if (--m_depth == 0)
        m_owner.store(0, std::memory_order_release);
}

void ExclusiveGuard::assert_free(const char* what) const noexcept
{
    const unsigned long long owner = m_owner.load(std::memory_order_acquire);
    if (owner && owner != current_os_id())
        conflict(what, owner);
}

void SetRenderActive(bool active) noexcept { g_render_active.fetch_add(active ? 1 : -1, std::memory_order_acq_rel); }

bool RenderActive() noexcept { return g_render_active.load(std::memory_order_acquire) > 0; }

void PhaseViolation(const char* what, const char* rule, const char* file, int line) noexcept
{
    if (!first_report(file, line))
        return;
    char who[256]{};
    if (!DescribeThread(current_os_id(), who, sizeof(who)))
        std::snprintf(who, sizeof(who), "%llu", current_os_id());
    const char* stage = xrJobs::CurrentStageName();
    if (strstr(Core.Params, "-strict_phase"))
        FATAL_F("phase: %s - %s (stage '%s', thread %s) at %s:%d", what, rule, stage ? stage : "-", who, file, line);
    Msg("! phase: %s - %s (stage '%s', thread %s) at %s:%d; once per place, -strict_phase - fatal", what, rule,
        stage ? stage : "-", who, file, line);
    xray::flight::Markf("phase violation", "%s: %s", what, rule);
#if defined(XR_PLATFORM_WINDOWS)
    for (const xr_string& frame : BuildStackTrace(24))
        Msg("  %s", frame.c_str());
#endif
}
} // namespace Threading
