#include "stdafx.h"
#include "Lock.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include "FlightRecorder.h" // net771
#include "Core/xrCore/xr_diag.h"
#include "Core/xrCore/Debug/StackTrace.h"

// net771 (E6): проверка порядка захвата - Debug (в том числе Debug ASan), не Mixed: Mixed - для замеров
#if XR_DIAG && !defined(MIXED)
#   define XR_LOCKDEP 1
#else
#   define XR_LOCKDEP 0
#endif
#if defined(TRACY_ENABLE)
#   define XR_LOCK_TRACY 1
#else
#   define XR_LOCK_TRACY 0
#endif

struct LockImpl
{
#ifdef XR_PLATFORM_WINDOWS
    CRITICAL_SECTION cs;

    LockImpl() { InitializeCriticalSection(&cs); }
    ~LockImpl() { DeleteCriticalSection(&cs); }

    ICF void Lock() { EnterCriticalSection(&cs); }
    ICF void Unlock() { LeaveCriticalSection(&cs); }
    ICF bool TryLock() { return !!TryEnterCriticalSection(&cs); }
#else
    std::recursive_mutex mutex;

    ICF void Lock() { mutex.lock(); }
    ICF void Unlock() { mutex.unlock(); }
    ICF bool TryLock() { return mutex.try_lock(); }
#endif

    // net771: кто это (сообщения lockdep, Tracy)
    const char* name{};
    unsigned rank{};
    unsigned id{};          // уникален на всё время процесса (адреса замков повторяются)
    unsigned cls{};         // net794: класс для lockdep - по имени или месту создания (все замки одного места - одно)
    char where[96]{};       // место создания - если имени нет
#if XR_LOCK_TRACY
    tracy::LockableCtx* tracy{}; // только у именованных
#endif
};

namespace
{
std::atomic<unsigned> g_lock_ids{ 0 };

const char* lock_label(const LockImpl& impl) noexcept { return impl.name ? impl.name : impl.where; }

// net794: класс замка - FNV-1a подписи. Пары lockdep - по классам: у каждого ParticleActions свой замок, и пары по
// экземплярам давали тысячи «once per pair» сообщений (13.10) и неограниченный рост набора пар
unsigned lock_class(const LockImpl& impl) noexcept
{
    unsigned h = 2166136261u;
    for (const char* c = lock_label(impl); *c; ++c)
        h = (h ^ static_cast<unsigned char>(*c)) * 16777619u;
    return h ? h : 1;
}

#if XR_LOCKDEP
struct Held
{
    const LockImpl* impl;
    unsigned id;
    unsigned rank;
    unsigned cls; // net794
};

struct ThreadLocks
{
    Held held[32];
    int count{};
    bool reporting{};
    unsigned long long known[256]{}; // пары, уже внесённые в общий набор (прямое отображение) - без общего замка
};
thread_local ThreadLocks t_locks;

std::mutex g_edges_lock; // std::mutex, не Lock: сам lockdep не проверяется
std::unordered_set<unsigned long long>* g_edges{};     // пары «держу A - беру B», (A << 32) | B
std::unordered_set<unsigned long long>* g_reported{};  // о каких уже сообщили

unsigned long long edge(unsigned a, unsigned b) noexcept { return (static_cast<unsigned long long>(a) << 32) | b; }

void report(const char* kind, const char* text) noexcept
{
    ThreadLocks& tl = t_locks;
    if (tl.reporting)
        return;
    tl.reporting = true; // Msg берёт замок лога - его не проверяем, пока сообщаем
    if (strstr(Core.Params, "-strict_locks"))
        FATAL_F("lock order: %s - %s", kind, text);
    Msg("! lock order: %s - %s; once per pair, -strict_locks - fatal", kind, text);
    xray::flight::Markf("lock order", "%s", kind);
#if defined(XR_PLATFORM_WINDOWS)
    for (const xr_string& frame : BuildStackTrace(24))
        Msg("  %s", frame.c_str());
#endif
    tl.reporting = false;
}

// Перед захватом lock: порядок относительно уже держимых этим потоком
void check_order(const LockImpl& lock) noexcept
{
    ThreadLocks& tl = t_locks;
    if (tl.reporting || tl.count == 0)
        return;
    for (int i = 0; i < tl.count; ++i)
    {
        if (tl.held[i].id == lock.id)
            return; // повторный вход (замок рекурсивный) - не новая пара
    }
    for (int i = 0; i < tl.count; ++i)
    {
        const Held& h = tl.held[i];
        // net794: два замка одного класса (два экземпляра) - не пара порядка
        if (h.cls == lock.cls)
            continue;
        // ранг: держу больший или равный - беру меньший
        if (h.rank && lock.rank && h.rank >= lock.rank)
        {
            bool first = false;
            {
                std::lock_guard guard(g_edges_lock);
                if (!g_reported)
                    g_reported = new std::unordered_set<unsigned long long>();
                first = g_reported->insert(edge(h.cls, lock.cls) | (1ull << 63)).second;
            }
            if (first)
            {
                char text[512];
                std::snprintf(text, sizeof(text), "holding '%s' (rank %u), taking '%s' (rank %u) - ranks must grow",
                    lock_label(*h.impl), h.rank, lock_label(lock), lock.rank);
                report("rank inversion", text);
            }
        }
        // пара «держу h - беру lock»; есть обратная - две нити могут встать друг за другом
        const unsigned long long e = edge(h.cls, lock.cls);
        unsigned long long& cached = tl.known[(e ^ (e >> 29)) & 255];
        if (cached == e)
            continue; // пара известна: обратную проверил тот, кто вносил вторую из них
        cached = e;
        bool inverted = false;
        {
            std::lock_guard guard(g_edges_lock);
            if (!g_edges)
                g_edges = new std::unordered_set<unsigned long long>();
            if (!g_reported)
                g_reported = new std::unordered_set<unsigned long long>();
            if (g_edges->insert(edge(h.cls, lock.cls)).second && g_edges->count(edge(lock.cls, h.cls)))
                inverted = g_reported->insert(edge(std::min(h.cls, lock.cls), std::max(h.cls, lock.cls))).second;
        }
        if (inverted)
        {
            char text[512];
            std::snprintf(text, sizeof(text),
                "holding '%s', taking '%s'; elsewhere they were taken the other way round - possible deadlock",
                lock_label(*h.impl), lock_label(lock));
            report("inversion", text);
        }
    }
}

void push_held(const LockImpl& lock) noexcept
{
    ThreadLocks& tl = t_locks;
    if (tl.count < int(std::size(tl.held)))
        tl.held[tl.count++] = { &lock, lock.id, lock.rank, lock.cls };
}

void pop_held(const LockImpl& lock) noexcept
{
    ThreadLocks& tl = t_locks;
    for (int i = tl.count - 1; i >= 0; --i) // отпускать можно не по порядку
    {
        if (tl.held[i].id == lock.id)
        {
            for (int j = i; j + 1 < tl.count; ++j)
                tl.held[j] = tl.held[j + 1];
            --tl.count;
            return;
        }
    }
}
#endif // XR_LOCKDEP
} // namespace

Lock::Lock(const char* name, unsigned rank, std::source_location where) : impl(xr_new<LockImpl>()), lockCounter(0)
{
    impl->name = name;
    impl->rank = rank;
    impl->id = g_lock_ids.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!name)
    {
        const char* file = where.file_name();
        if (const char* slash = std::max(strrchr(file, '\\'), strrchr(file, '/')))
            file = slash + 1;
        std::snprintf(impl->where, sizeof(impl->where), "lock@%s:%u", file, unsigned(where.line()));
    }
    impl->cls = lock_class(*impl); // net794
#if XR_LOCK_TRACY
    if (name)
    {
        // srcloc Tracy читает, пока жив профиль, - не освобождаем (именованных замков немного)
        auto* srcloc = new tracy::SourceLocationData{ name, where.function_name(), where.file_name(),
            uint32_t(where.line()), 0 };
        impl->tracy = new tracy::LockableCtx(srcloc);
        impl->tracy->CustomName(name, strlen(name));
    }
#endif
}

Lock::~Lock()
{
#if XR_LOCK_TRACY
    if (impl)
        delete impl->tracy;
#endif
    xr_delete(impl);
}

Lock::Lock(Lock&& other) noexcept(false)
{
    impl = other.impl;
    lockCounter.store(other.lockCounter.load(std::memory_order_acquire), std::memory_order_release);
    other.impl = xr_new<LockImpl>();
    other.impl->id = g_lock_ids.fetch_add(1, std::memory_order_relaxed) + 1;
    std::snprintf(other.impl->where, sizeof(other.impl->where), "lock(moved-from)");
    other.impl->name = nullptr;
    other.impl->cls = lock_class(*other.impl); // net794
    other.lockCounter.store(0, std::memory_order_release);
}

Lock& Lock::operator=(Lock&& other) noexcept(false)
{
#if XR_LOCK_TRACY
    if (impl)
        delete impl->tracy;
#endif
    xr_delete(impl);
    impl = other.impl;
    lockCounter.store(other.lockCounter.load(std::memory_order_acquire), std::memory_order_release);
    other.impl = xr_new<LockImpl>();
    other.impl->id = g_lock_ids.fetch_add(1, std::memory_order_relaxed) + 1;
    std::snprintf(other.impl->where, sizeof(other.impl->where), "lock(moved-from)");
    other.impl->name = nullptr;
    other.impl->cls = lock_class(*other.impl); // net794
    other.lockCounter.store(0, std::memory_order_release);
    return *this;
}

const char* Lock::Name() const noexcept { return impl ? lock_label(*impl) : "?"; }

void Lock::Enter()
{
#if XR_LOCKDEP
    check_order(*impl);
#endif
#if XR_LOCK_TRACY
    const bool after = impl->tracy && impl->tracy->BeforeLock();
#endif
    impl->Lock();
#if XR_LOCK_TRACY
    if (after)
        impl->tracy->AfterLock();
#endif
#if XR_LOCKDEP
    push_held(*impl);
#endif
    lockCounter.fetch_add(1, std::memory_order_acq_rel);
}

bool Lock::TryEnter()
{
    const bool locked = impl->TryLock(); // попытка не ждёт - порядок не проверяем
#if XR_LOCK_TRACY
    if (impl->tracy)
        impl->tracy->AfterTryLock(locked);
#endif
    if (locked)
    {
#if XR_LOCKDEP
        push_held(*impl);
#endif
        lockCounter.fetch_add(1, std::memory_order_acq_rel);
    }
    return locked;
}

void Lock::Leave()
{
#if XR_LOCKDEP
    pop_held(*impl);
#endif
    lockCounter.fetch_sub(1, std::memory_order_acq_rel);
    impl->Unlock();
#if XR_LOCK_TRACY
    if (impl->tracy)
        impl->tracy->AfterUnlock();
#endif
}
