// net204 (S5, шаг 2): реверб бэкенда miniaudio - см. SoundRender_Reverb.h.
// Единица без PCH и без движка.
#include "SoundRender_Reverb.h"

#include <algorithm>
#include <cmath>

namespace sound_reverb
{
namespace
{
constexpr float pi = 3.14159265f;
constexpr float line_ms[8] = { 31.3f, 37.9f, 41.9f, 47.3f, 53.7f, 59.9f, 66.1f, 71.3f };
constexpr float tap_ms[6] = { 0.f, 2.9f, 6.7f, 10.3f, 14.9f, 19.7f };
constexpr float tap_level[6] = { 1.f, .85f, .72f, .61f, .52f, .44f };
constexpr float ap_ms[2] = { 3.2f, 2.4f };
constexpr float inv_sqrt8 = 0.35355339f;
constexpr float in_sign[8] = { 1, -1, -1, 1, -1, 1, 1, -1 };
constexpr float out_l[8] = { 1, -1, 1, -1, 1, -1, 1, -1 };
constexpr float out_r[8] = { 1, 1, -1, -1, 1, 1, -1, -1 };
constexpr float max_pre_seconds = 0.6f;
constexpr float reflections_energy_db = -1.96f; // OpenAL Soft: отражения при единичном уровне

float mb(float v) { return std::pow(10.f, v / 2000.f); }

// Полка y = lp + m (x - lp), lp - однополюсный ФНЧ с коэффициентом b:
// доля m, при которой средняя по спектру энергия белого шума равна ratio.
float shelf_mix_for(float ratio, float b, float rate)
{
    if (ratio >= 0.9999f)
        return 1.f;
    const float a = 1.f - b;
    const auto energy = [&](float m) {
        double sum = 0.0;
        constexpr int points = 128;
        for (int i = 0; i < points; ++i)
        {
            const float w = pi * (float(i) + 0.5f) / float(points); // 0..pi
            // lp = b / (1 - a e^-jw)
            const float re_d = 1.f - a * std::cos(w), im_d = a * std::sin(w);
            const float den = re_d * re_d + im_d * im_d;
            const float lp_re = b * re_d / den, lp_im = -b * im_d / den;
            const float h_re = lp_re + m * (1.f - lp_re), h_im = lp_im - m * lp_im;
            sum += double(h_re) * h_re + double(h_im) * h_im;
        }
        return float(sum / points);
    };
    (void)rate;
    float lo = 0.f, hi = 1.f;
    if (energy(0.f) >= ratio)
        return 0.f;
    for (int i = 0; i < 24; ++i)
    {
        const float m = 0.5f * (lo + hi);
        if (energy(m) > ratio)
            hi = m;
        else
            lo = m;
    }
    return 0.5f * (lo + hi);
}

// Быстрое преобразование Адамара для 8, ортонормированное.
void hadamard8(float* v)
{
    for (unsigned len = 1; len < 8; len <<= 1)
        for (unsigned i = 0; i < 8; i += len << 1)
            for (unsigned j = i; j < i + len; ++j)
            {
                const float a = v[j], b = v[j + len];
                v[j] = a + b;
                v[j + len] = a - b;
            }
    for (unsigned i = 0; i < 8; ++i)
        v[i] *= inv_sqrt8;
}
} // namespace

Params from_eax(float room_mb, float room_hf_mb, float decay, float decay_hf_ratio, float reflections_mb,
    float reflections_delay, float reverb_mb, float reverb_delay, float size, float diffusion, float room_rolloff)
{
    Params p;
    p.gain = room_mb <= -9999.f ? 0.f : mb(room_mb);
    p.gain_hf = mb(room_hf_mb);
    p.decay = std::clamp(decay, 0.1f, 20.f);
    p.decay_hf_ratio = std::clamp(decay_hf_ratio, 0.1f, 2.f);
    p.reflections = std::min(mb(reflections_mb), 3.16f);
    p.reflections_delay = std::clamp(reflections_delay, 0.f, 0.3f);
    p.late = std::min(mb(reverb_mb), 10.f);
    p.late_delay = std::clamp(reverb_delay, 0.f, 0.1f);
    p.size = std::clamp(size, 1.f, 100.f);
    p.diffusion = std::clamp(diffusion, 0.f, 1.f);
    p.room_rolloff = std::clamp(room_rolloff, 0.f, 10.f);
    return p;
}

float late_energy_db(float decay)
{
    // Замер OpenAL Soft 1.23 (EFX EAXREVERB, усиления 1, размер 7.5, диффузия 1).
    constexpr float t[4] = { 0.5f, 1.f, 2.f, 4.f };
    constexpr float e[4] = { -17.58f, -7.84f, -2.35f, 0.63f };
    const float x = std::log(std::max(decay, 0.05f));
    int i = 0;
    if (x > std::log(t[1]))
        i = x > std::log(t[2]) ? 2 : 1;
    const float x0 = std::log(t[i]), x1 = std::log(t[i + 1]);
    return e[i] + (e[i + 1] - e[i]) * (x - x0) / (x1 - x0);
}

void Reverb::init(unsigned sample_rate)
{
    m_mod_depth = 0.0008f * float(sample_rate); // net212
    m_rate = sample_rate;
    m_damp_lp = 1.f - std::exp(-2.f * pi * 4000.f / float(sample_rate));
    m_pre.assign(std::size_t(max_pre_seconds * float(sample_rate)) + 1, 0.f);
    for (unsigned k = 0; k < 2; ++k)
        m_ap[k].assign(std::size_t(ap_ms[k] * 0.001f * float(sample_rate)) + 1, 0.f);
    for (unsigned i = 0; i < lines; ++i)
    {
        m_line[i].assign(std::size_t(line_ms[i] * 0.001f * float(sample_rate)) + 1, 0.f);
        m_mod_phase[i] = float(i) / float(lines);
        m_mod_step[i] = (0.3f + 0.8f * float((i * 5) % lines) / float(lines - 1)) / float(sample_rate);
    }

    float early = 0.f;
    for (float g : tap_level)
        early += g * g;
    m_early_norm = std::sqrt(std::pow(10.f, reflections_energy_db / 10.f) / early);

    // Энергия хвоста сети без калибровки: импульс при T = 1 с, без затухания
    // ВЧ - дальше она пропорциональна T.
    m_ap_coeff = 0.f;
    configure_lines(1.f, 1.f);
    reset();
    double energy = 0.0;
    for (unsigned n = 0; n < sample_rate * 3; ++n)
    {
        const float x = n == 0 ? 1.f : 0.f;
        run_line_network(x);
        float l = 0.f, r = 0.f;
        for (unsigned i = 0; i < lines; ++i)
        {
            l += m_line_out[i] * out_l[i];
            r += m_line_out[i] * out_r[i];
        }
        energy += double(l) * l + double(r) * r;
    }
    m_unit_energy = float(energy);
    reset();
    set(m_params);
}

void Reverb::configure_lines(float decay, float hf_ratio)
{
    constexpr float reference_hz = 5000.f;
    for (unsigned i = 0; i < lines; ++i)
    {
        const float len = float(m_line[i].size() - 1) / float(m_rate);
        const float g = std::pow(10.f, -3.f * len / decay);
        const float g_hf = std::pow(10.f, -3.f * len / (decay * hf_ratio));
        m_line_gain[i] = g;
        // Полка в петле: НЧ затухают по decay, ВЧ (выше ~3 кГц) - по
        // decay x hf_ratio, как у OpenAL Soft (опорная 5 кГц).
        m_damp_ratio[i] = hf_ratio >= 1.f ? 1.f : g_hf / g;
        (void)reference_hz;
    }
}

void Reverb::set(const Params& p)
{
    m_params = p;
    if (!m_rate)
        return;

    configure_lines(p.decay, p.decay_hf_ratio);
    m_ap_coeff = 0.6f * p.diffusion;

    // ВЧ на входе: полка - ФНЧ со срезом 1 кГц плюс доля m прямого
    // сигнала. m подбирается так, чтобы энергия белого шума упала на
    // 1.1 x RoomHF (дБ): так у OpenAL Soft (замер: RoomHF -10 дБ -> -11 дБ
    // энергии хвоста).
    m_hf_coeff = 1.f - std::exp(-2.f * pi * 1000.f / float(m_rate));
    m_hf_mix = shelf_mix_for(std::pow(std::clamp(p.gain_hf, 0.001f, 1.f), 2.2f), m_hf_coeff, float(m_rate));

    // Отражения: отводы от задержки отражений, растянутые по размеру.
    // net206: в тесноте (первое отражение раньше 25 мс) - повторы через
    // ту же задержку: звук ходит между близкими стенами («флаттер»).
    const float stretch = std::clamp(p.size / 7.5f, 0.3f, 3.f);
    const bool flutter = p.reflections_delay > 0.f && p.reflections_delay < 0.025f;
    const std::uint32_t max_delay = std::uint32_t(m_pre.size() - 1);
    for (unsigned k = 0; k < taps; ++k)
    {
        const float seconds = flutter ? p.reflections_delay * float(k + 1) * (1.f + 0.03f * float(k & 1))
                                      : p.reflections_delay + tap_ms[k] * 0.001f * stretch;
        m_tap_delay[k] = std::min(max_delay, std::uint32_t(seconds * float(m_rate)));
        m_tap_gain[k] = tap_level[k] * m_early_norm;
    }
    m_late_delay = std::min(max_delay, std::uint32_t((p.reflections_delay + p.late_delay) * float(m_rate)));

    // Хвост: энергия как у OpenAL Soft на этом времени затухания.
    const float target = std::pow(10.f, late_energy_db(p.decay) / 10.f);
    const float ours = m_unit_energy * p.decay;
    m_late_norm = ours > 0.f ? std::sqrt(target / ours) : 0.f;

    m_gain = p.gain;
    m_late = p.late * m_late_norm;
    m_refl = p.reflections;
    if (m_gain_now == 0.f) // из тишины - сразу, без нарастания (хвоста ещё нет)
    {
        m_gain_now = m_gain;
        m_late_now = m_late;
        m_refl_now = m_refl;
    }
}

void Reverb::reset()
{
    m_hf_state = 0.f;
    std::fill(m_pre.begin(), m_pre.end(), 0.f);
    m_pre_pos = 0;
    for (auto& ap : m_ap)
        std::fill(ap.begin(), ap.end(), 0.f);
    m_ap_pos = {};
    for (auto& line : m_line)
        std::fill(line.begin(), line.end(), 0.f);
    m_line_pos = {};
    m_mod_y = {};
    m_damp_state = {};
    m_damp_state2 = {};
    m_line_out = {};
    m_energy = 0.f;
}

float Reverb::run_line_network(float input)
{
    float v[lines];
    for (unsigned i = 0; i < lines; ++i)
    {
        // net212: чтение чуть раньше конца линии, место плавает (треугольник).
        // Дробная задержка - всепропускающим звеном (Тиран): линейная
        // интерполяция срезала бы ВЧ на каждом проходе и укорачивала хвост.
        float ph = m_mod_phase[i] + m_mod_step[i];
        if (ph >= 1.f)
            ph -= 1.f;
        m_mod_phase[i] = ph;
        const float off = m_mod_depth * (ph < 0.5f ? 2.f * ph : 2.f - 2.f * ph);
        const auto whole = std::uint32_t(off);
        const float d = 2.f - (off - float(whole)); // 1..2 - звено устойчиво и ровное
        const float eta = (1.f - d) / (1.f + d);
        const std::uint32_t size = std::uint32_t(m_line[i].size());
        std::uint32_t at1 = m_line_pos[i] + whole + 1; // задержка L - whole - 1
        if (at1 >= size)
            at1 -= size;
        std::uint32_t at2 = at1 + 1; // на отсчёт новее
        if (at2 >= size)
            at2 -= size;
        const float y = eta * m_line[i][at2] + m_line[i][at1] - eta * m_mod_y[i];
        m_mod_y[i] = std::fabs(y) < 1e-20f ? 0.f : y;
        m_damp_state[i] += m_damp_lp * (y - m_damp_state[i]);
        m_damp_state2[i] += m_damp_lp * (m_damp_state[i] - m_damp_state2[i]);
        const float shelved = m_damp_state2[i] + m_damp_ratio[i] * (y - m_damp_state2[i]);
        v[i] = shelved * m_line_gain[i];
        m_line_out[i] = v[i];
    }
    hadamard8(v);
    for (unsigned i = 0; i < lines; ++i)
    {
        m_line[i][m_line_pos[i]] = v[i] + input * in_sign[i] * inv_sqrt8;
        if (++m_line_pos[i] >= m_line[i].size())
            m_line_pos[i] = 0;
    }
    return 0.f;
}

void Reverb::process(const float* in, float* out, std::uint32_t frames)
{
    if (!m_rate || !frames)
        return;
    if (m_gain_now == 0.f && m_gain == 0.f)
    {
        if (m_energy != 0.f)
            reset();
        return;
    }

    const float step = 1.f / float(frames);
    const float dg = (m_gain - m_gain_now) * step;
    const float dl = (m_late - m_late_now) * step;
    const float dr = (m_refl - m_refl_now) * step;
    const std::uint32_t size = std::uint32_t(m_pre.size());
    float energy = 0.f;

    for (std::uint32_t f = 0; f < frames; ++f)
    {
        m_gain_now += dg;
        m_late_now += dl;
        m_refl_now += dr;

        // Полка ВЧ.
        const float x = in[f];
        m_hf_state += m_hf_coeff * (x - m_hf_state);
        const float shaped = m_hf_state + m_hf_mix * (x - m_hf_state);

        m_pre[m_pre_pos] = shaped;
        const auto at = [&](std::uint32_t delay) { return m_pre[(m_pre_pos + size - delay) % size]; };

        float el = 0.f, er = 0.f;
        for (unsigned k = 0; k < taps; ++k)
            (k & 1 ? er : el) += at(m_tap_delay[k]) * m_tap_gain[k];

        // Диффузоры (всепропускающие Шрёдера).
        float d = at(m_late_delay);
        for (unsigned k = 0; k < 2; ++k)
        {
            auto& buf = m_ap[k];
            const float delayed = buf[m_ap_pos[k]];
            const float y = -m_ap_coeff * d + delayed;
            buf[m_ap_pos[k]] = d + m_ap_coeff * y;
            if (++m_ap_pos[k] >= buf.size())
                m_ap_pos[k] = 0;
            d = y;
        }

        run_line_network(d);
        float ll = 0.f, lr = 0.f;
        for (unsigned i = 0; i < lines; ++i)
        {
            ll += m_line_out[i] * out_l[i];
            lr += m_line_out[i] * out_r[i];
        }

        const float wl = m_gain_now * (m_refl_now * el + m_late_now * ll);
        const float wr = m_gain_now * (m_refl_now * er + m_late_now * lr);
        out[f * 2 + 0] += wl;
        out[f * 2 + 1] += wr;
        energy += wl * wl + wr * wr;

        if (++m_pre_pos >= size)
            m_pre_pos = 0;
    }
    m_gain_now = m_gain;
    m_late_now = m_late;
    m_refl_now = m_refl;
    m_energy = energy;
}
} // namespace sound_reverb
