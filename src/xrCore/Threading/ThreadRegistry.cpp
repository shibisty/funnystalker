// net758 (E1): реестр потоков - см. ThreadRegistry.h
#include "stdafx.h"
#pragma hdrstop

#include "ThreadRegistry.h"
#include "FlightRecorder.h" // net765

#include <algorithm>
#include <cstdio>
#include <cstring>

#if defined(XR_PLATFORM_WINDOWS)
// GetCurrentThreadId - из windows.h (stdafx)
#else
#   include <sys/syscall.h>
#   include <unistd.h>
#endif

namespace Threading
{
namespace
{
constexpr size_t max_threads = 128;

enum : unsigned char
{
    slot_free = 0,
    slot_live = 1,
    slot_dead = 2,
};

struct Slot
{
    std::atomic<unsigned char> state{ slot_free };
    std::atomic<unsigned char> role{ 0 };
    std::atomic<unsigned long long> os_id{ 0 };
    std::atomic<const char*> work{ nullptr };
    std::atomic<unsigned char> helping{ no_thread_slot }; // net764: чью задачу выполняет
    char name[40]{};
};

Slot g_slots[max_threads];
std::atomic<unsigned> g_used{ 0 };
std::atomic<unsigned> g_frame{ 0 };

unsigned long long os_thread_id() noexcept
{
#if defined(XR_PLATFORM_WINDOWS)
    return GetCurrentThreadId();
#elif defined(XR_PLATFORM_LINUX)
    return static_cast<unsigned long long>(syscall(SYS_gettid));
#else
    return reinterpret_cast<unsigned long long>(pthread_self());
#endif
}

thread_local Slot* t_slot = nullptr;

// Поток кончился - слот свободен для следующего (воркеры и сеть пересоздаются)
struct SlotRelease
{
    ~SlotRelease()
    {
        if (t_slot)
        {
            t_slot->work.store(nullptr, std::memory_order_relaxed);
            t_slot->helping.store(no_thread_slot, std::memory_order_relaxed);
            t_slot->state.store(slot_dead, std::memory_order_release);
            t_slot = nullptr;
        }
    }
};
thread_local SlotRelease t_release;

Slot* claim() noexcept
{
    if (t_slot)
        return t_slot;
    Slot* slot = nullptr;
    const unsigned used = std::min<unsigned>(g_used.load(std::memory_order_acquire), unsigned(max_threads));
    for (unsigned i = 0; i < used && !slot; ++i)
    {
        unsigned char expected = slot_dead;
        if (g_slots[i].state.compare_exchange_strong(expected, slot_live, std::memory_order_acq_rel))
            slot = &g_slots[i];
    }
    if (!slot)
    {
        const unsigned i = g_used.fetch_add(1, std::memory_order_acq_rel);
        if (i >= max_threads)
            return nullptr; // больше 128 потоков - остальные без записи
        slot = &g_slots[i];
        slot->state.store(slot_live, std::memory_order_release);
    }
    slot->os_id.store(os_thread_id(), std::memory_order_relaxed);
    slot->role.store(static_cast<unsigned char>(ThreadRole::unknown), std::memory_order_relaxed);
    slot->work.store(nullptr, std::memory_order_relaxed);
    slot->helping.store(no_thread_slot, std::memory_order_relaxed);
    slot->name[0] = 0;
    t_slot = slot;
    (void)&t_release; // деструктор t_release - в конце потока
    return slot;
}

void copy_name(Slot& slot, const char* name) noexcept
{
    if (!name)
        return;
    size_t i = 0;
    for (; name[i] && i + 1 < sizeof(slot.name); ++i)
        slot.name[i] = name[i];
    slot.name[i] = 0;
}

size_t describe(const Slot& slot, char* out, size_t size) noexcept
{
    const char* work = slot.work.load(std::memory_order_relaxed);
    int n = std::snprintf(out, size, "%llu %s '%.39s' %s", slot.os_id.load(std::memory_order_relaxed),
        RoleName(static_cast<ThreadRole>(slot.role.load(std::memory_order_relaxed))), slot.name,
        work ? work : "-");
    if (n < 0)
        return 0;
    size_t len = std::min(size_t(n), size ? size - 1 : 0);
    // net764: цепочка «для кого» (воркер помогает воркеру, тот - главному); не больше 3 звеньев, без петель
    const Slot* cur = &slot;
    for (int depth = 0; depth < 3 && len + 1 < size; ++depth)
    {
        const unsigned char h = cur->helping.load(std::memory_order_relaxed);
        if (h >= max_threads || &g_slots[h] == cur || g_slots[h].state.load(std::memory_order_acquire) != slot_live)
            break;
        cur = &g_slots[h];
        const char* w = cur->work.load(std::memory_order_relaxed);
        n = std::snprintf(out + len, size - len, " <- for %s '%.39s' %s",
            RoleName(static_cast<ThreadRole>(cur->role.load(std::memory_order_relaxed))), cur->name, w ? w : "-");
        if (n < 0)
            break;
        len += std::min(size_t(n), size - len - 1);
    }
    if (len + 1 < size)
    {
        out[len++] = '\n';
        out[len] = 0;
    }
    return len;
}
} // namespace

const char* RoleName(ThreadRole role) noexcept
{
    switch (role)
    {
    case ThreadRole::primary:     return "main";
    case ThreadRole::job:      return "job";
    case ThreadRole::render:   return "render";
    case ThreadRole::sound:    return "sound";
    case ThreadRole::net:      return "net";
    case ThreadRole::loader:   return "loader";
    case ThreadRole::watchdog: return "watchdog";
    case ThreadRole::host:     return "host";
    case ThreadRole::unknown:  break;
    }
    return "?";
}

void RegisterCurrentThread(ThreadRole role, const char* name) noexcept
{
    if (Slot* slot = claim())
    {
        slot->role.store(static_cast<unsigned char>(role), std::memory_order_relaxed);
        copy_name(*slot, name);
    }
}

void SetCurrentThreadRole(ThreadRole role) noexcept
{
    if (Slot* slot = claim())
        slot->role.store(static_cast<unsigned char>(role), std::memory_order_relaxed);
}

ThreadRole CurrentThreadRole() noexcept
{
    return t_slot ? static_cast<ThreadRole>(t_slot->role.load(std::memory_order_relaxed)) : ThreadRole::unknown;
}

void SetCurrentWork(const char* literal) noexcept
{
    if (Slot* slot = claim())
    {
        slot->work.store(literal, std::memory_order_relaxed);
        if (literal)
            xray::flight::Record(xray::flight::Kind::work, literal); // net765
    }
}

const char* CurrentWork() noexcept
{
    return t_slot ? t_slot->work.load(std::memory_order_relaxed) : nullptr;
}

unsigned char CurrentThreadSlot() noexcept
{
    Slot* slot = claim();
    return slot ? static_cast<unsigned char>(slot - g_slots) : no_thread_slot;
}

void SetCurrentHelping(unsigned char slot) noexcept
{
    if (t_slot)
        t_slot->helping.store(slot, std::memory_order_relaxed);
}

unsigned char CurrentHelping() noexcept
{
    return t_slot ? t_slot->helping.load(std::memory_order_relaxed) : no_thread_slot;
}

void SetFrame(unsigned frame) noexcept
{
    g_frame.store(frame, std::memory_order_relaxed);
    xray::flight::Record(xray::flight::Kind::frame, nullptr); // net765
}
unsigned Frame() noexcept { return g_frame.load(std::memory_order_relaxed); }

// имя ОС поменялось (SetCurrentThreadName) - и в реестре
void NameCurrentThreadSlot(const char* name) noexcept
{
    if (Slot* slot = claim())
        copy_name(*slot, name);
}

size_t DescribeThreads(char* out, size_t size) noexcept
{
    if (!out || !size)
        return 0;
    size_t len = 0;
    const int n = std::snprintf(out, size, "frame %u\n", Frame());
    if (n > 0)
        len = std::min(size_t(n), size - 1);
    const unsigned used = std::min<unsigned>(g_used.load(std::memory_order_acquire), unsigned(max_threads));
    for (unsigned i = 0; i < used && len + 1 < size; ++i)
    {
        if (g_slots[i].state.load(std::memory_order_acquire) != slot_live)
            continue;
        len += describe(g_slots[i], out + len, size - len);
    }
    out[len] = 0;
    return len;
}

bool DescribeSlotShort(unsigned char index, unsigned long long os_id, char* out, size_t size) noexcept
{
    if (index >= max_threads || !out || !size)
        return false;
    const Slot& slot = g_slots[index];
    if (slot.state.load(std::memory_order_acquire) == slot_free || slot.os_id.load(std::memory_order_relaxed) != os_id)
        return false;
    std::snprintf(out, size, "%llu %s '%.20s'", os_id,
        RoleName(static_cast<ThreadRole>(slot.role.load(std::memory_order_relaxed))), slot.name);
    return true;
}

bool DescribeThread(unsigned long long os_id, char* out, size_t size) noexcept
{
    const unsigned used = std::min<unsigned>(g_used.load(std::memory_order_acquire), unsigned(max_threads));
    for (unsigned i = 0; i < used; ++i)
    {
        const Slot& slot = g_slots[i];
        if (slot.state.load(std::memory_order_acquire) == slot_live && slot.os_id.load(std::memory_order_relaxed) == os_id)
        {
            const size_t n = describe(slot, out, size);
            if (n && out[n - 1] == '\n')
                out[n - 1] = 0;
            return true;
        }
    }
    return false;
}
} // namespace Threading
