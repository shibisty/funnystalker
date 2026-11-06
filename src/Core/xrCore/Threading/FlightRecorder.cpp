// net765 (E3): самописец - см. FlightRecorder.h
#include "stdafx.h"
#pragma hdrstop

#include "FlightRecorder.h"
#include "ThreadRegistry.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <new>

#if !defined(XR_PLATFORM_WINDOWS)
#   include <fcntl.h>
#   include <pthread.h>
#   include <unistd.h>
#endif

namespace xray::flight
{
namespace
{
constexpr unsigned max_slots = 128;       // как max_threads реестра
constexpr unsigned ring_main = 4096;      // главный поток: кадры, стадии, почти весь лог
constexpr unsigned ring_other = 1024;
constexpr size_t max_picks = 2048;

struct Entry
{
    unsigned long long time;     // нс steady_clock
    const char* literal;
    std::atomic<unsigned> seq;   // номер записи + 1; 0 - пишется
    unsigned frame;
    unsigned tid;
    Kind kind;
    char text[67];
};
static_assert(sizeof(Entry) == 96);

struct Ring
{
    std::atomic<unsigned> head{ 0 }; // сколько записей сделано всего
    unsigned capacity{};             // степень двойки
    Entry* entries{};
};

std::atomic<Ring*> g_rings[max_slots]{};
std::atomic<bool> g_enabled{ true };

unsigned long long now_ns() noexcept
{
    return static_cast<unsigned long long>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

unsigned os_tid() noexcept
{
#if defined(XR_PLATFORM_WINDOWS)
    return GetCurrentThreadId();
#else
    return static_cast<unsigned>(reinterpret_cast<uintptr_t>(pthread_self()));
#endif
}

thread_local Ring* t_ring = nullptr;
thread_local unsigned t_tid = 0;

Ring* ring() noexcept
{
    if (t_ring)
        return t_ring;
    const unsigned char slot = Threading::CurrentThreadSlot();
    if (slot >= max_slots)
        return nullptr;
    Ring* r = g_rings[slot].load(std::memory_order_acquire);
    if (!r)
    {
        // кольцо привязано к слоту реестра и переживает поток (слот достаётся следующему)
        const unsigned capacity = Threading::CurrentThreadRole() == Threading::ThreadRole::primary ? ring_main : ring_other;
        void* mem = std::calloc(1, sizeof(Ring) + sizeof(Entry) * capacity);
        if (!mem)
            return nullptr;
        r = new (mem) Ring();
        r->capacity = capacity;
        r->entries = reinterpret_cast<Entry*>(static_cast<char*>(mem) + sizeof(Ring));
        Ring* expected = nullptr;
        if (!g_rings[slot].compare_exchange_strong(expected, r, std::memory_order_acq_rel))
        {
            std::free(mem);
            r = expected;
        }
    }
    t_ring = r;
    t_tid = os_tid();
    return r;
}

const char* kind_name(Kind kind) noexcept
{
    switch (kind)
    {
    case Kind::log:   return "log";
    case Kind::work:  return "work";
    case Kind::frame: return "frame";
    case Kind::mark:  return "mark";
    }
    return "?";
}

struct Pick
{
    unsigned char slot;
    unsigned index;
};
Pick g_picks[max_picks];
unsigned g_cursor[max_slots];
unsigned g_limit[max_slots];
std::atomic_flag g_dump_busy = ATOMIC_FLAG_INIT;
char g_file_buffer[256 * 1024];
char g_log_buffer[32 * 1024];

size_t append(char* out, size_t size, size_t len, const char* format, ...) noexcept
{
    if (len + 1 >= size)
        return len;
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(out + len, size - len, format, args);
    va_end(args);
    if (n < 0)
        return len;
    return len + std::min(size_t(n), size - len - 1);
}
} // namespace

void Initialize(const char* commandLine) noexcept
{
    if (commandLine && std::strstr(commandLine, "-no_flight"))
        g_enabled.store(false, std::memory_order_relaxed);
}

bool Enabled() noexcept { return g_enabled.load(std::memory_order_relaxed); }

void Record(Kind kind, const char* literal, const char* text) noexcept
{
    if (!g_enabled.load(std::memory_order_relaxed))
        return;
    // net766: строки лога сторожа (стеки всех потоков, сотни строк) вытесняли из колец всё полезное - не пишем
    if (kind == Kind::log && Threading::CurrentThreadRole() == Threading::ThreadRole::watchdog)
        return;
    Ring* r = ring();
    if (!r)
        return;
    const unsigned n = r->head.load(std::memory_order_relaxed);
    Entry& e = r->entries[n & (r->capacity - 1)];
    e.seq.store(0, std::memory_order_relaxed);
    std::atomic_signal_fence(std::memory_order_seq_cst);
    e.time = now_ns();
    e.literal = literal;
    e.frame = Threading::Frame();
    e.tid = t_tid;
    e.kind = kind;
    size_t i = 0;
    if (text)
    {
        for (; text[i] && i + 1 < sizeof(e.text); ++i)
            e.text[i] = text[i] == '\n' || text[i] == '\r' ? ' ' : text[i];
    }
    e.text[i] = 0;
    e.seq.store(n + 1, std::memory_order_release);
    r->head.store(n + 1, std::memory_order_release);
}

void Markf(const char* literal, const char* format, ...) noexcept
{
    if (!g_enabled.load(std::memory_order_relaxed))
        return;
    char text[96];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    Record(Kind::mark, literal, text);
}

size_t Dump(char* out, size_t size, size_t max_events) noexcept
{
    if (!out || !size)
        return 0;
    out[0] = 0;
    max_events = std::min(max_events, max_picks);
    const unsigned long long now = now_ns();

    for (unsigned s = 0; s < max_slots; ++s)
    {
        g_cursor[s] = g_limit[s] = 0;
        if (Ring* r = g_rings[s].load(std::memory_order_acquire))
        {
            const unsigned head = r->head.load(std::memory_order_acquire);
            g_cursor[s] = head;
            g_limit[s] = head > r->capacity ? head - r->capacity : 0;
        }
    }
    // слияние от свежих к старым: на каждом шаге - самое позднее из голов колец
    size_t picked = 0;
    while (picked < max_events)
    {
        int best = -1;
        unsigned long long best_time = 0;
        for (unsigned s = 0; s < max_slots; ++s)
        {
            Ring* r = g_rings[s].load(std::memory_order_relaxed);
            if (!r)
                continue;
            while (g_cursor[s] > g_limit[s])
            {
                const unsigned idx = g_cursor[s] - 1;
                const Entry& e = r->entries[idx & (r->capacity - 1)];
                if (e.seq.load(std::memory_order_acquire) == idx + 1)
                    break;
                --g_cursor[s]; // пишется или уже перезаписана - пропуск
            }
            if (g_cursor[s] <= g_limit[s])
                continue;
            const Entry& e = r->entries[(g_cursor[s] - 1) & (r->capacity - 1)];
            if (best < 0 || e.time > best_time)
            {
                best = int(s);
                best_time = e.time;
            }
        }
        if (best < 0)
            break;
        g_picks[picked++] = { static_cast<unsigned char>(best), g_cursor[best] - 1 };
        --g_cursor[best];
    }

    size_t len = append(out, size, 0, "flight recorder: %u events, frame %u (time - ms before dump)\n",
        unsigned(picked), Threading::Frame());
    char who[64];
    for (size_t p = picked; p-- > 0 && len + 1 < size;)
    {
        const Pick& pick = g_picks[p];
        const Ring* r = g_rings[pick.slot].load(std::memory_order_relaxed);
        const Entry& e = r->entries[pick.index & (r->capacity - 1)];
        const double ms = e.time <= now ? -double(now - e.time) / 1e6 : 0.0;
        if (!Threading::DescribeSlotShort(pick.slot, e.tid, who, sizeof(who)))
            std::snprintf(who, sizeof(who), "%u", e.tid);
        if (e.kind == Kind::frame)
            len = append(out, size, len, "%10.3f f%-7u %-28.28s frame\n", ms, e.frame, who);
        else
            len = append(out, size, len, "%10.3f f%-7u %-28.28s %-5s %s%s%s\n", ms, e.frame, who, kind_name(e.kind),
                e.literal ? e.literal : "", e.literal && e.text[0] ? ": " : "", e.text);
    }
    return len;
}

bool DumpToFile(const char* path, size_t max_events) noexcept
{
    if (!path || !*path || g_dump_busy.test_and_set(std::memory_order_acquire))
        return false;
    const size_t len = Dump(g_file_buffer, sizeof(g_file_buffer), max_events);
    bool ok = false;
#if defined(XR_PLATFORM_WINDOWS)
    const HANDLE file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        ok = WriteFile(file, g_file_buffer, DWORD(len), &written, nullptr) && written == len;
        CloseHandle(file);
    }
#else
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0)
    {
        ok = ::write(fd, g_file_buffer, len) == ssize_t(len);
        ::close(fd);
    }
#endif
    g_dump_busy.clear(std::memory_order_release);
    return ok;
}

void DumpToLog(size_t max_events) noexcept
{
    if (g_dump_busy.test_and_set(std::memory_order_acquire))
        return;
    // своё не пишем: строки, которые сейчас уйдут в лог, сами попали бы в кольцо
    const bool was = g_enabled.exchange(false, std::memory_order_relaxed);
    Dump(g_log_buffer, sizeof(g_log_buffer), max_events);
    for (char* line = g_log_buffer; *line;)
    {
        char* end = std::strchr(line, '\n');
        if (end)
            *end = 0;
        Log(line);
        if (!end)
            break;
        line = end + 1;
    }
    g_enabled.store(was, std::memory_order_relaxed);
    g_dump_busy.clear(std::memory_order_release);
}
} // namespace xray::flight
