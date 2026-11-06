#include "stdafx.h"

#include "FrameProfile.h"

#include <algorithm>
#include <cstdint>

#if defined(XR_PLATFORM_WINDOWS)
#include <windows.h> // QueryThreadCycleTime
#endif

namespace FrameProfile
{
namespace
{
// Open-addressed table keyed by literal address. 256 slots for ~100 distinct
// markers keeps the load factor low enough that probing stays at one or two
// steps. Overflow (more than 256 distinct markers in one region) drops the
// extra zones rather than growing - this is diagnostics, not accounting.
constexpr u32 SLOTS = 256;
constexpr u32 MASK = SLOTS - 1;

Zone s_zones[SLOTS];
Detail s_worst_detail;
u32 s_used[SLOTS];
u32 s_used_count = 0;

ICF u32 SlotOf(pcstr id) { return u32(std::uintptr_t(id) >> 4) & MASK; }

// Learned cycles-per-millisecond (see the header). Starts unknown; the first
// uninterrupted sample of any decent length sets a floor and later samples can
// only raise it.
double s_cycles_per_ms = 0.0;
} // namespace

u64 ThreadCycles()
{
#if defined(XR_PLATFORM_WINDOWS)
    ULONG64 cycles = 0;
    if (QueryThreadCycleTime(GetCurrentThread(), &cycles))
        return u64(cycles);
    return 0;
#else
    return 0;
#endif
}

void CalibrateCycles(u64 cycles, float wallMs)
{
    // Short samples are dominated by the read overhead itself; ignore them.
    if (wallMs < 0.25f || !cycles)
        return;
    const double rate = double(cycles) / double(wallMs);
    if (rate > s_cycles_per_ms)
        s_cycles_per_ms = rate;
}

float CyclesToMs(u64 cycles)
{
    if (s_cycles_per_ms <= 0.0)
        return -1.f; // not calibrated yet - callers print "?" rather than a lie
    return float(double(cycles) / s_cycles_per_ms);
}

void Reset()
{
    s_worst_detail = {};
    for (u32 i = 0; i < s_used_count; ++i)
        s_zones[s_used[i]] = {};
    s_used_count = 0;
}

void Add(pcstr id, float ms, float cpuMs)
{
    u32 slot = SlotOf(id);
    for (u32 probe = 0; probe < SLOTS; ++probe, slot = (slot + 1) & MASK)
    {
        Zone& z = s_zones[slot];
        if (z.id == id)
        {
            z.ms += ms;
            // A zone entered before the rate was known contributes -1; once
            // that happens the sum for this zone stays unusable, which is
            // exactly what we want it to report.
            z.cpuMs = (z.cpuMs < 0.f || cpuMs < 0.f) ? -1.f : z.cpuMs + cpuMs;
            ++z.count;
            return;
        }
        if (!z.id)
        {
            if (s_used_count >= SLOTS)
                return;
            z.id = id;
            z.ms = ms;
            z.cpuMs = cpuMs;
            z.count = 1;
            s_used[s_used_count++] = slot;
            return;
        }
    }
}

void NoteDetail(pcstr kind, u32 id, float ms)
{
    if (ms <= s_worst_detail.ms)
        return;
    s_worst_detail = {kind, id, ms};
}

Detail WorstDetail() { return s_worst_detail; }

u32 Snapshot(Zone* out, u32 max)
{
    if (!out || !max)
        return 0;

    // Sort ALL used zones, then take the top ones. Taking the first 'max' in
    // insertion order and sorting those would systematically drop the biggest:
    // scopes close innermost-first, so parents are recorded last, and a parent
    // is by definition at least as large as its children.
    Zone all[SLOTS];
    u32 total = 0;
    for (u32 i = 0; i < s_used_count; ++i)
        all[total++] = s_zones[s_used[i]];

    const u32 count = std::min(total, max);
    std::partial_sort(all, all + count, all + total,
        [](const Zone& a, const Zone& b) { return a.ms > b.ms; });

    for (u32 i = 0; i < count; ++i)
        out[i] = all[i];
    return count;
}
} // namespace FrameProfile
