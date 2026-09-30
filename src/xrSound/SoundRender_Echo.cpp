// net210 (S6): эхо громких звуков снаружи, см. SoundRender_Echo.h
#include "SoundRender_Echo.h"
#include "SoundRender_Layout.h" // net219

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sound_echo
{
namespace
{
// net211: пучок отражений от одной стены: доли разброса и уровни (сумма
// квадратов - 1: энергия отражения та же).
// net212: 6 импульсов: первый - главный (хлопок), остальные - по долям
// разброса со случайным сдвигом и знаком.
constexpr unsigned cluster = 6;
constexpr float cluster_at[cluster] = { 0.f, 0.17f, 0.34f, 0.52f, 0.73f, 1.f };
constexpr float cluster_gain[cluster] = { 0.72f, 0.40f, 0.33f, 0.28f, 0.24f, 0.21f };

std::uint32_t next(std::uint32_t& s)
{
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}

float length(const float* a, const float* b)
{
    const float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
    return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

} // namespace

std::array<Direction, directions> ray_directions() noexcept
{
    std::array<Direction, directions> d{};
    constexpr float elevation = 0.0524f; // 3°
    const float ce = std::cos(elevation), se = std::sin(elevation);
    for (unsigned i = 0; i < directions; ++i)
    {
        const float az = float(i) * (6.2831853f / float(directions));
        d[i] = { std::sin(az) * ce, se, std::cos(az) * ce };
    }
    return d;
}

float tap_gain(float path) noexcept
{
    const float p = std::max(path, 20.f);
    const float db = -9.f - 12.f * std::log10(p / 20.f);
    return std::pow(10.f, db / 20.f);
}

float line_cutoff(float path) noexcept
{
    const float p = std::max(path, 1.f);
    return std::clamp(6000.f * std::sqrt(20.f / p), 1000.f, 6000.f);
}

void Echo::init(unsigned sample_rate, unsigned channels)
{
    m_rate = sample_rate;
    m_channels = sound_layout::supported(channels);
    // Задержка до max_delay плюс блок колбэка с запасом.
    m_size = std::uint32_t(max_delay * float(sample_rate)) + 16384;
    for (unsigned l = 0; l < lines; ++l)
    {
        Line& line = m_lines[l];
        line.buffer.assign(m_size, 0.f);
    }
    reset();
}

void Echo::reset()
{
    for (Line& line : m_lines)
    {
        std::fill(line.buffer.begin(), line.buffer.end(), 0.f);
        line.lp1 = line.lp2 = 0.f;
    }
    m_pos = 0;
    m_tail = 0;
}

void Echo::set(const Field& field)
{
    m_field = field;
    m_amount = std::clamp(field.amount, 0.f, 1.f);
    unsigned hits = 0; // net369
    for (unsigned k = 0; k < directions; ++k)
        hits += field.distance[k] > 0.f ? 1u : 0u;
    m_walls_norm = hits > full_walls ? std::sqrt(float(full_walls) / float(hits)) : 1.f;
    for (unsigned l = 0; l < lines; ++l)
    {
        Line& line = m_lines[l];
        float dir[3]{};
        float path = 0.f;
        unsigned hits = 0;
        for (unsigned k = l * (directions / lines); k < (l + 1) * (directions / lines); ++k)
        {
            if (field.distance[k] <= 0.f)
                continue;
            for (unsigned c = 0; c < 3; ++c)
                dir[c] += field.point[k][c] - field.origin[c];
            path += 2.f * field.distance[k];
            ++hits;
        }
        line.used = hits > 0;
        if (!hits)
            continue;
        std::memcpy(line.dir, dir, sizeof(dir));
        const float mean = path / float(hits);
        const float fc = line_cutoff(mean);
        line.lp_coeff = 1.f - std::exp(-6.2831853f * fc / float(m_rate));
    }
}

void Echo::add(VoiceState& state, const float* source, const float* listener, float gain, float amount,
    const float* mono, std::uint32_t at, std::uint32_t n)
{
    if (!m_rate || !n)
        return;
    const float direct = length(source, listener);
    const float scale = gain * std::clamp(amount, 0.f, 1.f) * m_amount * m_field.gain * m_walls_norm;
    const float step = 1.f / float(n);
    const std::uint32_t max_frames = std::uint32_t(max_delay * float(m_rate));
    bool any = false;
    if (!state.ready)
        state.seed = next(m_rng) | 1u;
    for (unsigned k = 0; k < directions; ++k)
    {
        float g = 0.f;
        std::uint32_t delay = 1;
        if (m_field.distance[k] > 0.f && scale > 0.f)
        {
            const float* w = m_field.point[k];
            const float path = length(source, w) + length(w, listener);
            const float extra = std::max(path - direct, 0.f);
            delay = std::clamp<std::uint32_t>(std::uint32_t(extra / speed_of_sound * float(m_rate)), 1u, max_frames);
            g = scale * tap_gain(path);
        }
        const float g0 = state.ready ? state.gain[k] : g;
        state.gain[k] = g;
        if (g0 == 0.f && g == 0.f)
            continue;
        any = true;
        const float dg = (g - g0) * step;
        std::vector<float>& buffer = m_lines[k / (directions / lines)].buffer;
        // net211: пучок отражений - разброс по пути, смещения свои у каждой стены.
        const float path = m_field.distance[k] > 0.f ? 2.f * m_field.distance[k] : 0.f;
        const float spread = std::clamp(path * 0.0002f, 0.006f, 0.05f) * float(m_rate);
        std::uint32_t r = state.seed ^ (k * 2654435761u);
        for (unsigned j = 0; j < cluster; ++j)
        {
            const float jitter = 0.75f + 0.5f * float(next(r) & 0xffff) / 65535.f;
            const std::uint32_t offset = std::uint32_t(cluster_at[j] * jitter * spread);
            const float cg = j && (next(r) & 1u) ? -cluster_gain[j] : cluster_gain[j];
            std::uint32_t pos = (m_pos + at + std::min(delay + offset, max_frames)) % m_size;
            for (std::uint32_t f = 0; f < n; ++f)
            {
                buffer[pos] += mono[f] * cg * (g0 + dg * float(f + 1));
                if (++pos == m_size)
                    pos = 0;
            }
        }
    }
    state.ready = true;
    if (any)
        m_tail = std::max<std::int64_t>(m_tail, std::int64_t(at) + max_frames + m_rate / 2);
}

void Echo::process(float* out, std::uint32_t n, const float* listener, const float* right, const float* up,
    const float* forward, float* feed)
{
    if (!m_rate)
        return;
    if (m_tail <= 0)
    {
        m_pos = (m_pos + n) % m_size;
        return;
    }
    for (Line& line : m_lines)
    {
        // Панорама - по направлению на стены линии от слушателя.
        float rel[3] = { line.dir[0], line.dir[1], line.dir[2] };
        if (line.used)
        {
            const float to[3] = { m_field.origin[0] + line.dir[0] - listener[0],
                m_field.origin[1] + line.dir[1] - listener[1], m_field.origin[2] + line.dir[2] - listener[2] };
            rel[0] = to[0] * right[0] + to[1] * right[1] + to[2] * right[2];
            rel[1] = to[0] * up[0] + to[1] * up[1] + to[2] * up[2];
            rel[2] = to[0] * forward[0] + to[1] * forward[1] + to[2] * forward[2];
        }
        const unsigned oc = m_channels;
        const sound_layout::Gains pan = sound_layout::pan(oc, rel[0], rel[1], rel[2]);
        float g0[8], dg[8];
        for (unsigned k = 0; k < oc; ++k)
        {
            g0[k] = line.gain[k];
            dg[k] = (pan[k] - g0[k]) / float(n);
            line.gain[k] = pan[k];
        }

        std::uint32_t pos = m_pos;
        const float a = line.lp_coeff;
        float lp1 = line.lp1, lp2 = line.lp2;
        // Эхо будит реверб среды слушателя (+6 дБ): раскат плотнее и дольше
        // (запись 25.09: -26...-30 дБ к пику ровно до ~1 с).
        constexpr float feed_gain = 2.f;
        for (std::uint32_t f = 0; f < n; ++f)
        {
            float x = line.buffer[pos];
            line.buffer[pos] = 0.f;
            if (++pos == m_size)
                pos = 0;
            lp1 += a * (x - lp1);
            lp2 += a * (lp1 - lp2);
            x = lp2;
            for (unsigned k = 0; k < oc; ++k)
                out[size_t(f) * oc + k] += x * (g0[k] + dg[k] * float(f + 1));
            if (feed)
                feed[f] += x * feed_gain;
        }
        // Денормалы в петлях после тишины.
        line.lp1 = std::fabs(lp1) < 1e-20f ? 0.f : lp1;
        line.lp2 = std::fabs(lp2) < 1e-20f ? 0.f : lp2;
    }
    m_pos = (m_pos + n) % m_size;
    m_tail -= n;
}
} // namespace sound_echo
