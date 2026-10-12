// net201 (S4): микшер бэкенда miniaudio - см. SoundRender_Mixer.h.
// Единица без PCH: включает miniaudio.h (только объявления; реализация - в
// SoundRender_Miniaudio.cpp), движок не нужен.
#include "SoundRender_MiniaudioConfig.h"

#include "SoundRender_Mixer.h"
#include "SoundRender_Formats.h"
#include "SoundRender_Pan.h"
#include "SoundRender_Layout.h" // net219
#include "SoundRender_Air.h"    // net367

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

namespace sound_mixer
{
std::atomic<void (*)()> on_audio_thread{ nullptr }; // net758

namespace
{
using sound_layout::max_out; // net219: выход - 2, 4, 6 или 8 каналов (Mixer::out_channels)
constexpr std::uint32_t chunk_frames = 256; // выход за один проход голоса
constexpr float max_ratio = 8.f;            // выше - pitch обрезается
constexpr std::uint32_t max_in_frames = std::uint32_t(chunk_frames * max_ratio) + 64;
constexpr std::uint32_t slice_frames = 4096; // net204: колбэк длиннее - по частям (буфер посыла)
constexpr float speed_of_sound = 343.3f;

struct SpinGuard
{
    volatile ma_spinlock& lock;
    explicit SpinGuard(volatile ma_spinlock& l) : lock(l) { ma_spinlock_lock(&lock); }
    ~SpinGuard() { ma_spinlock_unlock(&lock); }
    SpinGuard(const SpinGuard&) = delete;
    SpinGuard& operator=(const SpinGuard&) = delete;
};

struct Voice
{
    volatile ma_spinlock lock = 0;

    // Под lock: главный пишет, колбэк читает.
    bool active{};  // буферы голоса настроены - колбэк может их трогать
    bool playing{}; // смешивать
    unsigned channels{};
    unsigned rate{};
    bool float32{};
    VoiceParams params{};

    // Кольцо: пишет главный (без lock), читает колбэк. Размер меняется только
    // при active == false.
    std::vector<float> ring;
    std::uint32_t capacity{};
    std::atomic<std::uint64_t> wpos{ 0 };
    std::atomic<std::uint64_t> rpos{ 0 };
    std::atomic<std::uint64_t> consumed{ 0 };

    // Ресэмплер и сглаживание громкости - только колбэк (и start при active == false).
    ma_linear_resampler resampler{};
    std::vector<unsigned char> resampler_heap;
    float ratio{};
    bool gains_ready{};
    sound_layout::Gains gain_mono{};  // net219: по каналам выхода
    sound_layout::Matrix gain_multi{}; // [канал источника][канал выхода]
    float gain_send{}; // net204
    float lp[sound_formats::max_channels][2]{}; // net209: ФНЧ окклюзии, 2 звена на канал
    bool lp_active{};
    sound_air::Filter air[sound_formats::max_channels]{}; // net367: поглощение воздухом
    bool air_active{};
    sound_echo::VoiceState echo{}; // net210
};

float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void cross(const float* a, const float* b, float* out)
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

void normalize(float* v)
{
    const float len = std::sqrt(dot(v, v));
    if (len > 1e-6f)
    {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

// Оси слушателя, как у OpenAL: right = forward x up, up ортогонализуется.
struct Basis
{
    float position[3]{};
    float right[3]{ 1.f, 0.f, 0.f };
    float up[3]{ 0.f, 1.f, 0.f };
    float forward[3]{ 0.f, 0.f, -1.f };
};

Basis make_basis(const ListenerParams& l)
{
    Basis b;
    std::memcpy(b.position, l.position, sizeof(b.position));
    std::memcpy(b.forward, l.forward, sizeof(b.forward));
    normalize(b.forward);
    float up[3];
    std::memcpy(up, l.up, sizeof(up));
    cross(b.forward, up, b.right);
    normalize(b.right);
    cross(b.right, b.forward, b.up);
    normalize(b.up);
    return b;
}
} // namespace

struct Mixer
{
    unsigned sample_rate{};
    unsigned out_channels{ 2 }; // net219
    std::array<sound_layout::Matrix, max_out + 1> routes{}; // net219: сведение источника из n каналов
    sound_layout::Matrix reverb_spread{};                  // net219: стерео реверба -> выход
    std::vector<float> tmp_stereo;                         // net219: выход реверба за часть колбэка
    unsigned voice_count{};
    std::unique_ptr<Voice[]> voices;

    volatile ma_spinlock listener_lock = 0;
    ListenerParams listener{};
    std::atomic<float> master{ 1.f };
    // net204: реверб среды; параметры - под listener_lock, применяет колбэк.
    // net207: по шине на среду (0 - слушателя).
    std::array<sound_reverb::Params, reverb_buses> reverb_params{};
    std::array<std::uint32_t, reverb_buses> reverb_version{};
    std::array<std::uint32_t, reverb_buses> reverb_applied{};
    std::array<sound_reverb::Reverb, reverb_buses> reverb;
    std::vector<float> send; // моно-посыл голосов за часть колбэка, по шинам подряд
    // net210: эхо громких звуков снаружи; поле - под listener_lock.
    sound_echo::Field echo_field{};
    std::uint32_t echo_version{};
    std::uint32_t echo_applied{};
    sound_echo::Echo echo;
    // net211: оглушение - доза и состояние только у колбэка, множитель - атомарно.
    std::atomic<float> deaf_scale{ 1.f };
    float dose{}, deaf{}, ring{};
    float listener_outdoor{}; // net218: доля «снаружи» у слушателя (шина 0) на этот колбэк
    float deaf_lp[max_out][2]{};
    double tone_phase{}, wobble_phase{};
    std::atomic<float> deaf_max{ 0.f };
    std::atomic<float> deaf_now{ 0.f }; // net221
    std::atomic<float> dose_max{ 0.f };
    // net367: множитель расстояния для поглощения воздухом (0 - выкл).
    std::atomic<float> air_scale{ 1.f };

    ma_context context{};
    bool context_ready{};
    ma_device device{};
    bool device_ready{};

    // Только колбэк.
    std::vector<float> tmp_in;
    std::vector<float> tmp_out;
    std::vector<float> tmp_dry; // net209: прямой звук после ФНЧ окклюзии
    std::vector<float> tmp_mono; // net210: моно громкого голоса для эха

    std::atomic<std::uint64_t> callbacks{ 0 };
    std::atomic<std::uint64_t> frames{ 0 };
    std::atomic<std::uint64_t> underrun_frames{ 0 };
    std::atomic<std::uint64_t> busy_us{ 0 };
    std::atomic<std::uint64_t> busy_us_max{ 0 };
    std::atomic<unsigned> playing_max{ 0 };
    std::atomic<unsigned> buses_max{ 0 };
};

namespace
{
// net367: расстояние голоса до слушателя (2D - по относительной позиции).
float voice_distance(const VoiceParams& p, const Basis& b)
{
    float d[3] = { p.position[0], p.position[1], p.position[2] };
    if (!p.relative)
    {
        d[0] -= b.position[0];
        d[1] -= b.position[1];
        d[2] -= b.position[2];
    }
    return std::sqrt(dot(d, d));
}

// Громкости голоса на этот проход: моно - панорама и затухание по позиции,
// многоканальный - сведение в стерео и общая громкость.
void target_gains(const Mixer& m, const Voice& v, const Basis& b, float decay, float room_rolloff, float outdoor,
    sound_layout::Gains& mono, sound_layout::Matrix& multi, float& send)
{
    const VoiceParams& p = v.params;
    const float gain = p.gain < 0.f ? 0.f : p.gain;
    float send_level = p.send < 0.f ? 0.f : p.send;
    // net209: снаружи эхо тихих звуков не слышно; net210/211: громкие -
    // громче везде; удар - как есть.
    if (p.loud)
        send_level *= loud_send_indoor + (loud_send_outdoor - loud_send_indoor) * std::clamp(outdoor, 0.f, 1.f);
    else if (!p.impact)
        send_level *= quiet_indoor_send + (quiet_outdoor_send - quiet_indoor_send) * std::clamp(outdoor, 0.f, 1.f);
    if (v.channels == 1)
    {
        float rel[3];
        if (p.relative)
        {
            // Относительная позиция - уже в осях слушателя (правая тройка).
            rel[0] = p.position[0];
            rel[1] = p.position[1];
            rel[2] = -p.position[2];
        }
        else
        {
            const float d[3] = { p.position[0] - b.position[0], p.position[1] - b.position[1],
                p.position[2] - b.position[2] };
            rel[0] = dot(d, b.right);
            rel[1] = dot(d, b.up);
            rel[2] = dot(d, b.forward);
        }
        const float distance = std::sqrt(rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]);
        const float dry = sound_pan::distance_gain(distance, p.min_distance, p.max_distance, p.rolloff);
        const float g = gain * dry;
        mono = sound_layout::pan(m.out_channels, rel[0], rel[1], rel[2]); // net219
        for (float& x : mono)
            x *= g;

        // Посыл в реверб - как у OpenAL Soft: затухание по room rolloff
        // (net205: снаружи probe ставит его равным rolloff прямого - эхо
        // далёкого голоса не громче самого голоса; в помещении 0 - хвост
        // комнаты одинаков по всей комнате), затем «начальное затухание»
        // 0.001^(путь / (decay * c)), сведённое к прямому затуханию.
        float wet = 1.f;
        if (distance > p.min_distance && decay > 0.f)
        {
            const float clamped = std::min(distance, std::max(p.max_distance, p.min_distance));
            const float room_dist = p.min_distance + room_rolloff * (clamped - p.min_distance);
            const float base = room_dist > 0.f ? p.min_distance / room_dist : 1.f;
            const float base_att = base > 0.f ? std::min(dry / base, 1.f) : 1.f;
            const float fact = (clamped - p.min_distance) * p.rolloff / (decay * speed_of_sound);
            wet = base * (std::pow(0.001f, fact) * (1.f - base_att) + base_att);
        }
        send = gain * wet * send_level;
        return;
    }
    send = gain * send_level;
    multi = m.routes[v.channels <= max_out ? v.channels : 0u];
    for (auto& c : multi)
        for (float& x : c)
            x *= gain;
}

void mix_voice(Mixer& m, Voice& v, const Basis& basis, float decay, float room_rolloff, float outdoor, float* out,
    float* send_out, std::uint32_t frames, std::uint32_t echo_at)
{
    const unsigned ch = v.channels;
    std::uint32_t done = 0;
    while (done < frames)
    {
        const std::uint32_t n = std::min(chunk_frames, frames - done);

        float pitch = v.params.pitch;
        if (!(pitch > 0.001f))
            pitch = 0.001f;
        float ratio = float(v.rate) * pitch / float(m.sample_rate);
        ratio = std::min(ratio, max_ratio);
        if (std::fabs(ratio - v.ratio) > ratio * 1e-6f)
        {
            ma_linear_resampler_set_rate_ratio(&v.resampler, ratio);
            v.ratio = ratio;
        }

        ma_uint64 need = 0;
        ma_linear_resampler_get_required_input_frame_count(&v.resampler, n, &need);
        need = std::min<ma_uint64>(need, max_in_frames);

        // Из кольца - сколько есть; нехватка - тишина и счётчик недогрузки.
        const std::uint64_t r = v.rpos.load(std::memory_order_relaxed);
        const std::uint64_t w = v.wpos.load(std::memory_order_acquire);
        const std::uint32_t avail = std::uint32_t(w - r);
        const std::uint32_t take = std::uint32_t(std::min<ma_uint64>(avail, need));
        float* in = m.tmp_in.data();
        for (std::uint32_t i = 0; i < take;)
        {
            const std::uint32_t at = std::uint32_t((r + i) % v.capacity);
            const std::uint32_t run = std::min(take - i, v.capacity - at);
            std::memcpy(in + size_t(i) * ch, v.ring.data() + size_t(at) * ch, size_t(run) * ch * sizeof(float));
            i += run;
        }
        if (take < need)
        {
            std::memset(in + size_t(take) * ch, 0, size_t(need - take) * ch * sizeof(float));
            m.underrun_frames.fetch_add(need - take, std::memory_order_relaxed);
        }
        v.rpos.store(r + take, std::memory_order_release);
        v.consumed.fetch_add(take, std::memory_order_relaxed);

        ma_uint64 in_count = need, out_count = n;
        float* res = m.tmp_out.data();
        ma_linear_resampler_process_pcm_frames(&v.resampler, in, &in_count, res, &out_count);
        if (out_count < n)
            std::memset(res + size_t(out_count) * ch, 0, size_t(n - out_count) * ch * sizeof(float));

        // net367: поглощение воздухом - до посыла в реверб, эха и окклюзии:
        // далёкий источник глух во всём, что от него доходит. Срез - по
        // расстоянию на этот проход (256 кадров), звенья идут за ним без щелчков.
        {
            const float scale = m.air_scale.load(std::memory_order_relaxed);
            const float d = scale > 0.f ? voice_distance(v.params, basis) * scale : 0.f;
            if (d > sound_air::min_distance)
            {
                const float a = sound_air::coefficient(sound_air::cutoff_hz(d), float(m.sample_rate));
                for (unsigned c = 0; c < ch; ++c)
                {
                    if (!v.air_active)
                        v.air[c].reset(res[c]); // с ближнего - без щелчка
                    v.air[c].process(res + c, n, ch, a);
                }
                v.air_active = true;
            }
            else
                v.air_active = false;
        }

        // Громкости: от прежних к новым линейно за проход - без щелчков.
        sound_layout::Gains mono{};
        sound_layout::Matrix multi{};
        float send = 0.f;
        target_gains(m, v, basis, decay, room_rolloff, outdoor, mono, multi, send);
        if (!v.gains_ready)
        {
            // net211: громкий звук начался - доза оглушения по громкости на слушателе.
            if (v.params.loud)
            {
                float received = 0.f;
                for (unsigned o = 0; o < m.out_channels; ++o)
                {
                    if (ch == 1)
                        received += mono[o] * mono[o];
                    else
                        for (unsigned c = 0; c < ch; ++c)
                            received += multi[c][o] * multi[c][o];
                }
                // net218: по среде слушателя, а не источника - по ушам бьют
                // отражения вокруг слушателя. Прогон 26.09: стоя снаружи, под
                // огнём из здания получал оглушение «как в помещении».
                m.dose += std::min(received, 4.f) *
                    (dose_indoor + (dose_outdoor - dose_indoor) * m.listener_outdoor);
            }
            v.gain_mono = mono;
            v.gain_multi = multi;
            v.gain_send = send;
            v.gains_ready = true;
        }
        const unsigned oc = m.out_channels;
        float* o = out + size_t(done) * oc;
        const float step = 1.f / float(n);

        // net204: моно-посыл в реверб (многоканальный - среднее каналов).
        {
            float* so = send_out + done;
            const float s0 = v.gain_send, ds = (send - s0) * step;
            if (s0 != 0.f || ds != 0.f)
            {
                const float inv = 1.f / float(ch);
                for (std::uint32_t f = 0; f < n; ++f)
                {
                    float s = 0.f;
                    for (unsigned c = 0; c < ch; ++c)
                        s += res[size_t(f) * ch + c];
                    so[f] += s * inv * (s0 + ds * float(f + 1));
                }
            }
            v.gain_send = send;
        }

        // net210: эхо громкого звука от стен вокруг слушателя (без ФНЧ
        // окклюзии: отражённый путь идёт в обход стены).
        if (v.params.loud && m.echo.active())
        {
            const float* mono = res;
            if (ch != 1)
            {
                const float inv = 1.f / float(ch);
                for (std::uint32_t f = 0; f < n; ++f)
                {
                    float s = 0.f;
                    for (unsigned c = 0; c < ch; ++c)
                        s += res[size_t(f) * ch + c];
                    m.tmp_mono[f] = s * inv;
                }
                mono = m.tmp_mono.data();
            }
            const float* source = v.params.relative ? basis.position : v.params.position;
            // net369: громкость эха - от громкости выстрела у слушателя (с затуханием
            // по расстоянию), как у прямого звука. Без неё эхо выстрела в 30 м было на
            // уровне самого выстрела, в 150 м - на 8 дБ громче: «большая бочка».
            const float dry = sound_pan::distance_gain(voice_distance(v.params, basis), v.params.min_distance,
                v.params.max_distance, v.params.rolloff);
            m.echo.add(v.echo, source, basis.position, (v.params.gain < 0.f ? 0.f : v.params.gain) * dry, outdoor, mono,
                echo_at + done, n);
        }

        // net209: окклюзия - прямой звук через ФНЧ (2 однополюсных звена).
        // Открыт путь - звенья идут за входом, фильтр не считается.
        const float occlusion = std::clamp(v.params.occlusion, 0.f, 1.f);
        if (occlusion > 0.001f)
        {
            const float a = 1.f -
                std::exp(-6.2831853f * occlusion_cutoff(occlusion) / float(m.sample_rate));
            float* dry = m.tmp_dry.data();
            for (unsigned c = 0; c < ch; ++c)
            {
                float y1 = v.lp[c][0], y2 = v.lp[c][1];
                if (!v.lp_active)
                    y1 = y2 = res[c]; // с открытого пути - без щелчка
                for (std::uint32_t f = 0; f < n; ++f)
                {
                    const size_t i = size_t(f) * ch + c;
                    y1 += a * (res[i] - y1);
                    y2 += a * (y1 - y2);
                    dry[i] = y2;
                }
                v.lp[c][0] = y1;
                v.lp[c][1] = y2;
            }
            v.lp_active = true;
            res = dry;
        }
        else
            v.lp_active = false;

        if (ch == 1)
        {
            for (unsigned k = 0; k < oc; ++k)
            {
                const float g0 = v.gain_mono[k], dg = (mono[k] - g0) * step;
                if (g0 == 0.f && dg == 0.f)
                    continue;
                for (std::uint32_t f = 0; f < n; ++f)
                    o[size_t(f) * oc + k] += res[f] * (g0 + dg * float(f + 1));
            }
            v.gain_mono = mono;
        }
        else
        {
            for (unsigned c = 0; c < ch; ++c)
            {
                for (unsigned k = 0; k < oc; ++k)
                {
                    const float g0 = v.gain_multi[c][k], dg = (multi[c][k] - g0) * step;
                    if (g0 == 0.f && dg == 0.f)
                        continue; // LFE на стерео, каналы мимо
                    for (std::uint32_t f = 0; f < n; ++f)
                        o[size_t(f) * oc + k] += res[size_t(f) * ch + c] * (g0 + dg * float(f + 1));
                }
            }
            v.gain_multi = multi;
        }
        done += n;
    }
}

// net211: заложенные уши - общий ФНЧ и тише, плюс писк; доза забывается.
void apply_deafness(Mixer& m, float* out, std::uint32_t frames)
{
    const float rate = float(m.sample_rate);
    const float secs = float(frames) / rate;
    m.dose *= std::exp(-secs / dose_tau);
    const float scale = m.deaf_scale.load(std::memory_order_relaxed);
    float target = 0.f;
    if (scale > 0.f)
    {
        const float t = std::clamp((m.dose * scale - dose_start) / (dose_full - dose_start), 0.f, 1.f);
        target = t * t * (3.f - 2.f * t);
    }
    const float deaf0 = m.deaf, ring0 = m.ring;
    const auto follow = [secs](float from, float to, float attack, float release) {
        const float tau = to > from ? attack : release;
        return from + (to - from) * (1.f - std::exp(-secs / tau));
    };
    m.deaf = follow(m.deaf, target, 0.03f, 1.5f);
    m.ring = follow(m.ring, m.deaf, 0.1f, tinnitus_release);
    if (m.deaf < 1e-6f)
        m.deaf = 0.f;
    if (m.ring < 1e-6f)
        m.ring = 0.f;
    m.deaf_now.store(m.deaf, std::memory_order_relaxed); // net221
    if (m.deaf > m.deaf_max.load(std::memory_order_relaxed))
        m.deaf_max.store(m.deaf, std::memory_order_relaxed);
    if (m.dose > m.dose_max.load(std::memory_order_relaxed))
        m.dose_max.store(m.dose, std::memory_order_relaxed);
    if (deaf0 < 1e-4f && m.deaf < 1e-4f && ring0 < 1e-4f && m.ring < 1e-4f)
    {
        std::memset(m.deaf_lp, 0, sizeof(m.deaf_lp));
        return;
    }
    const auto coeff = [rate](float d) {
        const float fc = 20000.f * std::pow(deaf_cutoff_hz / 20000.f, std::sqrt(d));
        return 1.f - std::exp(-6.2831853f * fc / rate);
    };
    const float a0 = coeff(deaf0), a1 = coeff(m.deaf);
    const float step = 1.f / float(frames);
    const double dphase = 6.283185307179586 * double(tinnitus_hz) / double(rate);
    const double dwobble = 6.283185307179586 * 5.0 / double(rate);
    for (std::uint32_t f = 0; f < frames; ++f)
    {
        const float k = float(f + 1) * step;
        const float a = a0 + (a1 - a0) * k;
        const float d = deaf0 + (m.deaf - deaf0) * k;
        const float r = ring0 + (m.ring - ring0) * k;
        const float gain = 1.f - deaf_gain_drop * std::sqrt(d);
        const float tone = tinnitus_level * r * float(std::sin(m.tone_phase)) *
            (1.f + 0.15f * float(std::sin(m.wobble_phase)));
        m.tone_phase += dphase;
        m.wobble_phase += dwobble;
        for (unsigned c = 0; c < m.out_channels; ++c)
        {
            float& y1 = m.deaf_lp[c][0];
            float& y2 = m.deaf_lp[c][1];
            float& s = out[size_t(f) * m.out_channels + c];
            y1 += a * (s - y1);
            y2 += a * (y1 - y2);
            s = y2 * gain + (c < 2 ? tone : 0.f); // писк - в передние левую и правую
        }
    }
    if (m.tone_phase > 6.283185307179586e6)
        m.tone_phase = std::fmod(m.tone_phase, 6.283185307179586);
    if (m.wobble_phase > 6.283185307179586e6)
        m.wobble_phase = std::fmod(m.wobble_phase, 6.283185307179586);
}

void mix(Mixer& m, float* out, std::uint32_t frames)
{
    const auto t0 = std::chrono::steady_clock::now();
    const unsigned oc = m.out_channels;
    std::memset(out, 0, size_t(frames) * oc * sizeof(float));

    ListenerParams listener;
    std::array<sound_reverb::Params, reverb_buses> reverb_params;
    std::array<std::uint32_t, reverb_buses> reverb_version{};
    {
        SpinGuard guard(m.listener_lock);
        listener = m.listener;
        reverb_params = m.reverb_params;
        reverb_version = m.reverb_version;
        if (m.echo_version != m.echo_applied) // net210
        {
            m.echo.set(m.echo_field);
            m.echo_applied = m.echo_version;
        }
    }
    std::array<float, reverb_buses> decay{};
    unsigned buses = 0;
    for (unsigned b = 0; b < reverb_buses; ++b)
    {
        if (reverb_version[b] != m.reverb_applied[b])
        {
            m.reverb[b].set(reverb_params[b]);
            m.reverb_applied[b] = reverb_version[b];
        }
        decay[b] = reverb_params[b].gain > 0.f ? reverb_params[b].decay : 0.f;
        buses += reverb_params[b].gain > 0.f ? 1u : 0u;
    }
    const Basis basis = make_basis(listener);
    m.listener_outdoor = std::clamp(reverb_params[0].outdoor, 0.f, 1.f); // net218

    unsigned playing = 0;
    for (std::uint32_t at = 0; at < frames; at += slice_frames)
    {
        const std::uint32_t n = std::min(slice_frames, frames - at);
        float* slice = out + size_t(at) * oc;
        std::fill(m.send.begin(), m.send.end(), 0.f);
        unsigned slice_playing = 0;
        for (unsigned i = 0; i < m.voice_count; ++i)
        {
            Voice& v = m.voices[i];
            SpinGuard guard(v.lock);
            if (!v.active || !v.playing)
                continue;
            ++slice_playing;
            const unsigned bus = v.params.bus < reverb_buses ? v.params.bus : 0u;
            mix_voice(m, v, basis, decay[bus], reverb_params[bus].room_rolloff, reverb_params[bus].outdoor, slice,
                m.send.data() + size_t(bus) * slice_frames, n, 0);
        }
        // net210: эхо - в выход и в реверб среды слушателя (раскат).
        m.echo.process(slice, n, basis.position, basis.right, basis.up, basis.forward, m.send.data());
        // net219: реверб - стерео; на многоканальном выходе - по сторонам.
        float* wet = oc == 2 ? slice : m.tmp_stereo.data();
        if (oc != 2)
            std::fill(m.tmp_stereo.begin(), m.tmp_stereo.begin() + size_t(n) * 2, 0.f);
        for (unsigned b = 0; b < reverb_buses; ++b) // net204, net207
            m.reverb[b].process(m.send.data() + size_t(b) * slice_frames, wet, n);
        if (oc != 2)
            for (std::uint32_t f = 0; f < n; ++f)
                for (unsigned k = 0; k < oc; ++k)
                    slice[size_t(f) * oc + k] +=
                        wet[f * 2] * m.reverb_spread[0][k] + wet[f * 2 + 1] * m.reverb_spread[1][k];
        playing = std::max(playing, slice_playing);
    }

    apply_deafness(m, out, frames); // net211

    const float master = m.master.load(std::memory_order_relaxed);
    if (master != 1.f)
        for (std::uint32_t i = 0; i < frames * oc; ++i)
            out[i] *= master;

    const auto us = std::uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    m.callbacks.fetch_add(1, std::memory_order_relaxed);
    m.frames.fetch_add(frames, std::memory_order_relaxed);
    m.busy_us.fetch_add(us, std::memory_order_relaxed);
    if (us > m.busy_us_max.load(std::memory_order_relaxed))
        m.busy_us_max.store(us, std::memory_order_relaxed);
    if (playing > m.playing_max.load(std::memory_order_relaxed))
        m.playing_max.store(playing, std::memory_order_relaxed);
    if (buses > m.buses_max.load(std::memory_order_relaxed))
        m.buses_max.store(buses, std::memory_order_relaxed);
}

void data_callback(ma_device* device, void* output, const void*, ma_uint32 frames)
{
    // net758: поток miniaudio - в реестр потоков движка (роль sound) при первом входе; микшер без движка (тесты)
    static thread_local bool announced = false;
    if (!announced)
    {
        announced = true;
        if (const auto hook = on_audio_thread.load(std::memory_order_acquire))
            hook();
    }
    mix(*static_cast<Mixer*>(device->pUserData), static_cast<float*>(output), frames);
}

void copy_name(char* dst, std::size_t size, const char* src)
{
    if (!size)
        return;
    std::size_t i = 0;
    for (; src && src[i] && i + 1 < size; ++i)
        dst[i] = src[i];
    dst[i] = 0;
}
} // namespace

namespace
{
// net219: раскладка выхода известна - сведения и разброс реверба заранее.
void set_layout(Mixer& m, unsigned channels)
{
    m.out_channels = sound_layout::supported(channels);
    for (unsigned c = 0; c <= max_out; ++c)
        m.routes[c] = sound_layout::route(c, m.out_channels);
    m.reverb_spread = sound_layout::stereo_spread(m.out_channels);
    m.tmp_stereo.assign(size_t(slice_frames) * 2, 0.f);
}

// net219: карта каналов, которую просим у устройства (порядок - как в
// SoundRender_Layout.h).
void channel_map(unsigned channels, ma_channel* map)
{
    switch (channels)
    {
    case 4:
        map[0] = MA_CHANNEL_FRONT_LEFT; map[1] = MA_CHANNEL_FRONT_RIGHT;
        map[2] = MA_CHANNEL_BACK_LEFT; map[3] = MA_CHANNEL_BACK_RIGHT;
        break;
    case 6:
        map[0] = MA_CHANNEL_FRONT_LEFT; map[1] = MA_CHANNEL_FRONT_RIGHT; map[2] = MA_CHANNEL_FRONT_CENTER;
        map[3] = MA_CHANNEL_LFE; map[4] = MA_CHANNEL_SIDE_LEFT; map[5] = MA_CHANNEL_SIDE_RIGHT;
        break;
    case 8:
        map[0] = MA_CHANNEL_FRONT_LEFT; map[1] = MA_CHANNEL_FRONT_RIGHT; map[2] = MA_CHANNEL_FRONT_CENTER;
        map[3] = MA_CHANNEL_LFE; map[4] = MA_CHANNEL_BACK_LEFT; map[5] = MA_CHANNEL_BACK_RIGHT;
        map[6] = MA_CHANNEL_SIDE_LEFT; map[7] = MA_CHANNEL_SIDE_RIGHT;
        break;
    default: map[0] = MA_CHANNEL_FRONT_LEFT; map[1] = MA_CHANNEL_FRONT_RIGHT; break;
    }
}
} // namespace

bool list_devices(std::vector<std::string>& names)
{
    names.clear();
    ma_context context;
    if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS)
        return false;
    ma_device_info* playback = nullptr;
    ma_uint32 playback_count = 0;
    if (ma_context_get_devices(&context, &playback, &playback_count, nullptr, nullptr) == MA_SUCCESS)
    {
        // устройство по умолчанию - первым (как прежде у OpenAL: snd_device 0)
        for (int pass = 0; pass < 2; ++pass)
            for (ma_uint32 i = 0; i < playback_count; ++i)
                if ((playback[i].isDefault != 0) == (pass == 0))
                    names.emplace_back(playback[i].name);
    }
    ma_context_uninit(&context);
    return true;
}

Mixer* open(unsigned voices, const char* device_name, bool with_device, unsigned sample_rate, Info& info,
    const char*& error, unsigned channels)
{
    info = {};
    error = nullptr;
    if (!voices || (!with_device && !sample_rate))
    {
        error = "invalid arguments";
        return nullptr;
    }

    auto* m = new (std::nothrow) Mixer{};
    if (!m)
    {
        error = "out of memory";
        return nullptr;
    }
    m->voice_count = voices;
    m->voices.reset(new Voice[voices]);
    m->tmp_in.resize(size_t(max_in_frames) * sound_formats::max_channels);
    m->tmp_out.resize(size_t(chunk_frames) * sound_formats::max_channels);
    m->tmp_dry.resize(size_t(chunk_frames) * sound_formats::max_channels);
    m->tmp_mono.resize(chunk_frames);
    m->send.resize(size_t(slice_frames) * reverb_buses);
    m->sample_rate = sample_rate;

    if (with_device)
    {
        if (ma_context_init(nullptr, 0, nullptr, &m->context) != MA_SUCCESS)
        {
            error = "no audio backend (ma_context_init)";
            delete m;
            return nullptr;
        }
        m->context_ready = true;

        // Устройство по имени (как у OpenAL без приставки «OpenAL Soft on »).
        ma_device_id id{};
        bool have_id = false;
        if (device_name && device_name[0])
        {
            ma_device_info* playback = nullptr;
            ma_uint32 playback_count = 0;
            if (ma_context_get_devices(&m->context, &playback, &playback_count, nullptr, nullptr) == MA_SUCCESS)
            {
                for (ma_uint32 i = 0; i < playback_count; ++i)
                {
                    if (std::strcmp(playback[i].name, device_name) == 0)
                    {
                        id = playback[i].id;
                        have_id = true;
                        break;
                    }
                }
            }
        }
        info.device_matched = have_id;

        // net219: каналы - сколько у устройства (channels 0) или сколько
        // просили; поддерживаются 2, 4, 6, 8. Сначала узнаём родное число
        // каналов, затем открываем с явной картой каналов.
        unsigned want = channels;
        if (!want)
        {
            ma_device_config probe = ma_device_config_init(ma_device_type_playback);
            probe.playback.format = ma_format_f32;
            probe.playback.channels = 0;
            probe.playback.pDeviceID = have_id ? &id : nullptr;
            probe.dataCallback = data_callback;
            probe.pUserData = m;
            if (ma_device_init(&m->context, &probe, &m->device) == MA_SUCCESS)
            {
                info.device_channels = m->device.playback.internalChannels;
                want = info.device_channels;
                ma_device_uninit(&m->device);
            }
        }
        const unsigned out = sound_layout::supported(want);
        set_layout(*m, out);
        ma_channel map[max_out]{};
        channel_map(out, map);

        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = out;
        config.playback.pChannelMap = map;
        config.playback.pDeviceID = have_id ? &id : nullptr;
        config.sampleRate = 0; // частота устройства: пересэмплируют голоса
        config.dataCallback = data_callback;
        config.pUserData = m;
        if (ma_device_init(&m->context, &config, &m->device) != MA_SUCCESS)
        {
            error = "can't open the playback device (ma_device_init)";
            ma_context_uninit(&m->context);
            delete m;
            return nullptr;
        }
        m->device_ready = true;
        if (!info.device_channels)
            info.device_channels = m->device.playback.internalChannels;
        m->sample_rate = m->device.sampleRate;
        for (auto& r : m->reverb) // net204: до старта устройства - колбэка ещё нет
            r.init(m->sample_rate);
        m->echo.init(m->sample_rate, m->out_channels); // net210, net219
        copy_name(info.device, sizeof(info.device), m->device.playback.name);
        copy_name(info.backend, sizeof(info.backend), ma_get_backend_name(m->context.backend));
        if (ma_device_start(&m->device) != MA_SUCCESS)
        {
            error = "can't start the playback device (ma_device_start)";
            close(m);
            return nullptr;
        }
    }
    else
    {
        set_layout(*m, channels ? channels : 2u); // net219
        for (auto& r : m->reverb) // net204
            r.init(m->sample_rate);
        m->echo.init(m->sample_rate, m->out_channels); // net210, net219
        copy_name(info.device, sizeof(info.device), "offline");
        copy_name(info.backend, sizeof(info.backend), "none");
    }

    info.sample_rate = m->sample_rate;
    info.channels = m->out_channels;
    info.voices = voices;
    return m;
}

void close(Mixer* m)
{
    if (!m)
        return;
    if (m->device_ready)
        ma_device_uninit(&m->device); // останавливает и дожидается колбэка
    if (m->context_ready)
        ma_context_uninit(&m->context);
    for (unsigned i = 0; i < m->voice_count; ++i)
        if (!m->voices[i].resampler_heap.empty())
            ma_linear_resampler_uninit(&m->voices[i].resampler, nullptr);
    delete m;
}

void render(Mixer* m, float* out, std::uint32_t frames)
{
    if (m && !m->device_ready)
        mix(*m, out, frames);
}

void set_listener(Mixer* m, const ListenerParams& listener)
{
    SpinGuard guard(m->listener_lock);
    m->listener = listener;
}

void set_reverb(Mixer* m, const sound_reverb::Params& params) { set_reverb(m, 0, params); }

float occlusion_cutoff(float occlusion)
{
    const float o = std::clamp(occlusion, 0.f, 1.f);
    return 20000.f * std::pow(occlusion_cutoff_hz / 20000.f, o);
}

void set_reverb(Mixer* m, unsigned bus, const sound_reverb::Params& params)
{
    if (!m || bus >= reverb_buses)
        return;
    SpinGuard guard(m->listener_lock);
    m->reverb_params[bus] = params;
    ++m->reverb_version[bus];
}

void set_echo(Mixer* m, const sound_echo::Field& field)
{
    if (!m)
        return;
    SpinGuard guard(m->listener_lock);
    m->echo_field = field;
    ++m->echo_version;
}

float deafness(Mixer* m) { return m ? m->deaf_now.load(std::memory_order_relaxed) : 0.f; }

void set_deafness(Mixer* m, float scale)
{
    if (m)
        m->deaf_scale.store(scale < 0.f ? 0.f : scale, std::memory_order_relaxed);
}

void set_master(Mixer* m, float gain) { m->master.store(gain < 0.f ? 0.f : gain, std::memory_order_relaxed); }

void set_air(Mixer* m, float scale)
{
    if (m)
        m->air_scale.store(scale > 0.f ? scale : 0.f, std::memory_order_relaxed);
}

void take_stats(Mixer* m, Stats& s)
{
    s.callbacks = m->callbacks.exchange(0, std::memory_order_relaxed);
    s.frames = m->frames.exchange(0, std::memory_order_relaxed);
    s.underrun_frames = m->underrun_frames.exchange(0, std::memory_order_relaxed);
    s.busy_us = m->busy_us.exchange(0, std::memory_order_relaxed);
    s.busy_us_max = m->busy_us_max.exchange(0, std::memory_order_relaxed);
    s.playing_max = m->playing_max.exchange(0, std::memory_order_relaxed);
    s.buses_max = m->buses_max.exchange(0, std::memory_order_relaxed);
    s.deaf_max = m->deaf_max.exchange(0.f, std::memory_order_relaxed);
    s.dose_max = m->dose_max.exchange(0.f, std::memory_order_relaxed);
}

bool voice_start(Mixer* m, unsigned index, unsigned channels, unsigned sample_rate, bool float32,
    std::uint32_t ring_frames)
{
    if (!m || index >= m->voice_count || !sound_formats::supported_channels(channels) || !sample_rate || !ring_frames)
        return false;
    Voice& v = m->voices[index];
    {
        SpinGuard guard(v.lock);
        v.active = false; // с этого места колбэк буферов голоса не трогает
        v.playing = false;
    }

    const size_t ring_size = size_t(ring_frames) * channels;
    if (v.ring.size() < ring_size)
        v.ring.resize(ring_size);
    v.capacity = ring_frames;
    v.wpos.store(0, std::memory_order_relaxed);
    v.rpos.store(0, std::memory_order_relaxed);
    v.consumed.store(0, std::memory_order_relaxed);

    if (!v.resampler_heap.empty())
        ma_linear_resampler_uninit(&v.resampler, nullptr);
    ma_linear_resampler_config rc = ma_linear_resampler_config_init(ma_format_f32, channels, sample_rate, m->sample_rate);
    size_t heap = 0;
    if (ma_linear_resampler_get_heap_size(&rc, &heap) != MA_SUCCESS)
        return false;
    v.resampler_heap.assign(heap ? heap : 1, 0);
    if (ma_linear_resampler_init_preallocated(&rc, v.resampler_heap.data(), &v.resampler) != MA_SUCCESS)
    {
        v.resampler_heap.clear();
        return false;
    }
    v.ratio = float(sample_rate) / float(m->sample_rate);
    v.gains_ready = false;
    v.echo.ready = false; // net210
    v.lp_active = false;  // net210: ФНЧ окклюзии - с нового звука
    v.air_active = false; // net367

    SpinGuard guard(v.lock);
    v.channels = channels;
    v.rate = sample_rate;
    v.float32 = float32;
    v.active = true;
    return true;
}

void voice_play(Mixer* m, unsigned index)
{
    if (!m || index >= m->voice_count)
        return;
    Voice& v = m->voices[index];
    SpinGuard guard(v.lock);
    if (v.active)
        v.playing = true;
}

void voice_stop(Mixer* m, unsigned index)
{
    if (!m || index >= m->voice_count)
        return;
    Voice& v = m->voices[index];
    SpinGuard guard(v.lock);
    v.active = false;
    v.playing = false;
}

std::uint32_t voice_writable(Mixer* m, unsigned index)
{
    if (!m || index >= m->voice_count)
        return 0;
    const Voice& v = m->voices[index];
    const std::uint64_t used = v.wpos.load(std::memory_order_relaxed) - v.rpos.load(std::memory_order_acquire);
    return v.capacity > used ? std::uint32_t(v.capacity - used) : 0;
}

std::uint32_t voice_write(Mixer* m, unsigned index, const void* frames, std::uint32_t count)
{
    if (!m || index >= m->voice_count)
        return 0;
    Voice& v = m->voices[index];
    count = std::min(count, voice_writable(m, index));
    const unsigned ch = v.channels;
    const std::uint64_t w = v.wpos.load(std::memory_order_relaxed);
    for (std::uint32_t i = 0; i < count;)
    {
        const std::uint32_t at = std::uint32_t((w + i) % v.capacity);
        const std::uint32_t run = std::min(count - i, v.capacity - at);
        float* dst = v.ring.data() + size_t(at) * ch;
        if (v.float32)
            std::memcpy(dst, static_cast<const float*>(frames) + size_t(i) * ch, size_t(run) * ch * sizeof(float));
        else
        {
            const auto* src = static_cast<const std::int16_t*>(frames) + size_t(i) * ch;
            for (size_t k = 0; k < size_t(run) * ch; ++k)
                dst[k] = float(src[k]) * (1.f / 32768.f);
        }
        i += run;
    }
    v.wpos.store(w + count, std::memory_order_release);
    return count;
}

void voice_set(Mixer* m, unsigned index, const VoiceParams& params)
{
    if (!m || index >= m->voice_count)
        return;
    Voice& v = m->voices[index];
    SpinGuard guard(v.lock);
    v.params = params;
}

std::uint64_t voice_consumed(Mixer* m, unsigned index)
{
    if (!m || index >= m->voice_count)
        return 0;
    return m->voices[index].consumed.load(std::memory_order_relaxed);
}
} // namespace sound_mixer
