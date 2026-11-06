#pragma once

// Zone accounting for release builds.
//
// Gameplay code carries ~100 START_PROFILE markers, but the profiler behind
// them (xrEngine/profiler.h, CProfiler) is DEBUG-only and allocates, so in a
// release build the markers compiled away to nothing. That left a blind spot
// exactly where the frame spikes live: the scheduler could say "this stalker
// took 9 ms" but not which part of his update did.
//
// This keeps the markers in release at the cost of one timer pair, and only
// while statistics are being gathered (g_bEnableStatGather, set by rs_stats or
// the SDK's frame panel). Zones are keyed by the ADDRESS of the string literal
// - no hashing of the text, no allocation, no string compares.
//
// Game thread only. A stray call from a worker cannot corrupt memory (the table
// is fixed-size and values are plain floats), it would only skew the numbers.

#include "Core/xrCore/FTimer.h" // CTimer, g_bEnableStatGather

// ENGINE_API comes from xrEngine/Engine.h, which must be included first - the
// same convention xrSheduler.h follows. We cannot include it ourselves:
// Engine.h includes xrSheduler.h, which includes this header, and the cycle
// would leave CEngine holding an incomplete CSheduler.

namespace FrameProfile
{
struct Zone
{
    pcstr id{};
    float ms{};    // wall time
    float cpuMs{}; // time the thread actually ran; -1 until the rate is known
    u32 count{};
};

// Begin a new measured region (one object update). Cheap: clears the used slots.
ENGINE_API void Reset();
ENGINE_API void Add(pcstr id, float ms, float cpuMs);
// Copies up to 'max' zones, biggest first. Returns how many were written.
ENGINE_API u32 Snapshot(Zone* out, u32 max);

// Zones say which *region* was slow; a detail says which *item inside it*
// was. Only the single worst since Reset() is kept - enough to name the
// culprit (e.g. which world-property evaluator) without a per-item table.
struct Detail
{
    pcstr kind{};
    u32 id{};
    float ms{};
};

ENGINE_API void NoteDetail(pcstr kind, u32 id, float ms);
ENGINE_API Detail WorstDetail();

// --- wall time vs CPU time -------------------------------------------------
//
// A timer measures wall time, so a thread that is descheduled by the OS for a
// scheduling quantum looks exactly like code that ran for 10 ms. That is not a
// theoretical worry here: the SDK host is a Qt process on the same 12 hardware
// threads as 12 task workers, and a preemption lands on whatever START_PROFILE
// scope happens to be open - which is how a `return m_value;` evaluator ends up
// credited with 9 ms.
//
// ThreadCycles() reads the calling thread's own cycle counter (the OS excludes
// time the thread was not running). CyclesToMs() converts with a rate that is
// learned at runtime: over many samples, the largest observed cycles-per-ms is
// a sample that ran without interruption, i.e. the true rate. So
// cpu_ms << wall_ms is proof of a suspension, and cpu_ms ~= wall_ms is proof
// the code really executed.
ENGINE_API u64 ThreadCycles();
ENGINE_API void CalibrateCycles(u64 cycles, float wallMs);
ENGINE_API float CyclesToMs(u64 cycles);
} // namespace FrameProfile

// RAII counterpart of START_PROFILE/STOP_PROFILE.
class FrameProfileScope
{
    pcstr m_id;
    CTimer m_timer;
    u64 m_cycles;
    bool m_on;

public:
    explicit FrameProfileScope(pcstr id) : m_id(id), m_cycles(0), m_on(g_bEnableStatGather)
    {
        if (m_on)
        {
            m_cycles = FrameProfile::ThreadCycles();
            m_timer.Start();
        }
    }

    ~FrameProfileScope()
    {
        if (!m_on)
            return;
        const float ms = m_timer.GetElapsed_sec() * 1000.f;
        const u64 cycles = FrameProfile::ThreadCycles() - m_cycles;
        FrameProfile::CalibrateCycles(cycles, ms);
        FrameProfile::Add(m_id, ms, FrameProfile::CyclesToMs(cycles));
    }
};
