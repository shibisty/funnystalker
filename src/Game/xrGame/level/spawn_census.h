#pragma once
// net229: разбивка спавна объекта по частям для переписи кадра (-frame_diag).
// CLevel::g_sv_Spawn заводит Parts на время спавна; визуал, звуки и физика персонажа
// складывают туда своё время. В лог уходит строка "spawn:total" с разбивкой, если спавн > 15 мс.
#include "Core/xrCore/frame_census.h"

namespace spawn_census
{
struct Parts
{
    std::uint64_t visual_ns{};
    std::uint64_t sounds_ns{};
    std::uint64_t char_physics_ns{};
    std::uint32_t visual_n{};
    std::uint32_t sounds_n{};
};

// Текущий спавн этого потока (только главный поток спавнит объекты; на воркерах - nullptr).
inline thread_local Parts* g_current = nullptr;

// Часть спавна: время в ведро "spawn:<name>" и в текущий спавн. detail - для строки slow
// (указатель должен жить до конца области).
class Part
{
    const char* m_name;
    const char* m_detail;
    std::uint64_t Parts::*m_ns;
    std::uint32_t Parts::*m_n;
    std::uint64_t m_start;

public:
    Part(const char* name, const char* detail, std::uint64_t Parts::*ns, std::uint32_t Parts::*n = nullptr) noexcept
        : m_name(name), m_detail(detail), m_ns(ns), m_n(n),
          m_start(frame_census::enabled() ? frame_census::now_ns() : 0) {}
    ~Part()
    {
        if (!m_start)
            return;
        const std::uint64_t ns = frame_census::now_ns() - m_start;
        frame_census::add_time("spawn", m_name, ns);
        if (Parts* p = g_current)
        {
            p->*m_ns += ns;
            if (m_n)
                ++(p->*m_n);
        }
        if (ns >= frame_census::slow_threshold_ns())
            frame_census::report_slow("spawn", m_name, ns, m_detail ? m_detail : "");
    }
    Part(const Part&) = delete;
    Part& operator=(const Part&) = delete;
};
} // namespace spawn_census
