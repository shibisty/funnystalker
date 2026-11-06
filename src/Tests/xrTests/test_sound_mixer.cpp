// net201 (S4): микшер бэкенда miniaudio - панорама и затухание против замера
// OpenAL Soft (1.23, стерео panpot, без HRTF: тон 1 кГц, амплитуда 0.5, RMS
// каналов), кольцо, ресэмплер, недогрузка (xrSound/SoundRender_Pan.h,
// xrSound/SoundRender_Mixer.h).
#include "tests.h"

#include "Engine/Sound/xrSound/SoundRender_Air.h"    // net367
#include "Engine/Sound/xrSound/SoundRender_Layout.h" // net219
#include "Engine/Sound/xrSound/SoundRender_Mixer.h"
#include "Engine/Sound/xrSound/SoundRender_Pan.h"

#include <cmath>
#include <vector>

namespace
{
constexpr float pi = 3.14159265f;

// Замер OpenAL Soft: RMS каналов / RMS полной громкости (0.3536).
struct Measured
{
    float azimuth;
    float left, right;
};

constexpr Measured openal_azimuth[] = {
    {   0, .597f, .597f },
    {  15, .397f, .782f },
    {  30, .215f, .923f },
    {  45, .074f,   1.f },
    {  60,   0.f,   1.f },
    {  75,   0.f,   1.f },
    {  90,   0.f,   1.f },
    { 105, .008f, .960f },
    { 120, .020f, .887f },
    { 135, .079f, .788f },
    { 150, .167f, .669f },
    { 165, .278f, .538f },
    { 180, .405f, .405f },
};

float db(float x)
{
    return 20.f * std::log10(x);
}

// Смешать тон 1 кГц (амплитуда 0.5) одним голосом; вернуть RMS L и R.
void render_tone(sound_mixer::Mixer* m, unsigned channels, unsigned only_channel, const sound_mixer::VoiceParams& p, float& rms_l, float& rms_r,
    unsigned rate = 44100)
{
    const std::uint32_t frames = rate / 2;
    std::vector<float> src(size_t(frames) * channels, 0.f);
    for (std::uint32_t i = 0; i < frames; ++i)
        src[size_t(i) * channels + only_channel] = 0.5f * std::sin(2.f * pi * 1000.f * float(i) / float(rate));

    REQUIRE(sound_mixer::voice_start(m, 0, channels, rate, true, frames));
    sound_mixer::voice_set(m, 0, p);
    CHECK(sound_mixer::voice_write(m, 0, src.data(), frames) == frames);
    sound_mixer::voice_play(m, 0);

    std::vector<float> out(size_t(frames) * 2);
    sound_mixer::render(m, out.data(), frames);
    sound_mixer::voice_stop(m, 0);

    double sl = 0, sr = 0;
    const std::uint32_t from = frames / 4, to = frames * 3 / 4; // середина - без краёв ресэмплера
    for (std::uint32_t i = from; i < to; ++i)
    {
        sl += double(out[i * 2]) * out[i * 2];
        sr += double(out[i * 2 + 1]) * out[i * 2 + 1];
    }
    rms_l = float(std::sqrt(sl / (to - from)));
    rms_r = float(std::sqrt(sr / (to - from)));
}

sound_mixer::Mixer* offline(unsigned voices = 4, unsigned rate = 44100)
{
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(voices, nullptr, false, rate, info, error);
    REQUIRE(m != nullptr);
    CHECK(info.channels == 2);
    CHECK(info.sample_rate == rate);
    return m;
}
} // namespace

TEST_CASE("sound mixer: pan law matches OpenAL Soft stereo")
{
    for (const Measured& e : openal_azimuth)
    {
        const sound_pan::Gains g = sound_pan::pan_angle(e.azimuth);
        CHECK(std::fabs(g.left) == doctest::Approx(e.left).epsilon(0.02).scale(1.f));
        CHECK(std::fabs(g.right) == doctest::Approx(e.right).epsilon(0.02).scale(1.f));
        const sound_pan::Gains mirror = sound_pan::pan_angle(-e.azimuth); // слева - зеркально
        CHECK(mirror.left == doctest::Approx(g.right));
        CHECK(mirror.right == doctest::Approx(g.left));
    }
    // Высота: над головой 0.5 / 0.5, 45° вверх-вперёд 0.568, 45° вверх-вправо 0.146 / 0.854.
    const sound_pan::Gains up = sound_pan::pan_stereo(0.f, 1.f, 0.f);
    CHECK(up.left == doctest::Approx(0.5f));
    CHECK(up.right == doctest::Approx(0.5f));
    const sound_pan::Gains up_front = sound_pan::pan_stereo(0.f, 0.7071f, 0.7071f);
    CHECK(up_front.left == doctest::Approx(0.568f).epsilon(0.01));
    const sound_pan::Gains up_right = sound_pan::pan_stereo(0.7071f, 0.7071f, 0.f);
    CHECK(up_right.left == doctest::Approx(0.146f).epsilon(0.02));
    CHECK(up_right.right == doctest::Approx(0.854f).epsilon(0.01));
    // На слушателе - как спереди.
    CHECK(sound_pan::pan_stereo(0.f, 0.f, 0.f).left == doctest::Approx(0.597f).epsilon(0.01));
}

TEST_CASE("sound mixer: distance model is OpenAL inverse clamped")
{
    // ref 2, max 100, rolloff 0.75 - как в замере.
    CHECK(sound_pan::distance_gain(1.f, 2.f, 100.f, .75f) == doctest::Approx(1.f));
    CHECK(sound_pan::distance_gain(4.f, 2.f, 100.f, .75f) == doctest::Approx(2.f / 3.5f));
    CHECK(sound_pan::distance_gain(150.f, 2.f, 100.f, .75f) == doctest::Approx(2.f / (2.f + .75f * 98.f)));
    // Замер OpenAL Soft, сумма по каналам: d=8 -11.73 дБ, d=64 -29.19 дБ (с -1.49 дБ панорамы спереди).
    const float front = std::sqrt(2.f) * 0.597f;
    CHECK(db(front * sound_pan::distance_gain(8.f, 2.f, 100.f, .75f)) == doctest::Approx(-11.73f).epsilon(0.02));
    CHECK(db(front * sound_pan::distance_gain(64.f, 2.f, 100.f, .75f)) == doctest::Approx(-29.19f).epsilon(0.02));
}

TEST_CASE("sound mixer: multichannel downmix matches OpenAL Soft")
{
    using sound_pan::downmix_stereo;
    const auto quad = downmix_stereo(4);
    CHECK(quad[0].left == 1.f);
    CHECK(quad[2].left == doctest::Approx(.787f).epsilon(0.02));
    CHECK(std::fabs(quad[2].right) == doctest::Approx(.079f).epsilon(0.1));
    const auto s51 = downmix_stereo(6);
    CHECK(s51[2].left == doctest::Approx(.597f).epsilon(0.01)); // центр
    CHECK(s51[3].left == 0.f);                                  // LFE - некуда
    CHECK(s51[3].right == 0.f);
    CHECK(s51[4].left == doctest::Approx(.937f).epsilon(0.01)); // тыл на ±110°
    const auto s71 = downmix_stereo(8);
    CHECK(s71[4].left == doctest::Approx(.669f).epsilon(0.01)); // тыл на ±150°
    CHECK(s71[4].right == doctest::Approx(.167f).epsilon(0.05));
    CHECK(s71[6].left == doctest::Approx(1.f)); // бок на ±90°
    CHECK(s71[6].right == doctest::Approx(0.f).epsilon(0.01).scale(1.f));
}

TEST_CASE("sound mixer: offline mix - levels like OpenAL Soft")
{
    sound_mixer::Mixer* m = offline();
    sound_mixer::ListenerParams listener; // в нуле, смотрит в -z
    sound_mixer::set_listener(m, listener);
    const float full = 0.5f / std::sqrt(2.f);

    sound_mixer::VoiceParams p;
    p.min_distance = 2.f;
    p.max_distance = 100.f;
    p.rolloff = .75f;

    // Моно справа на расстоянии ref: только правый канал.
    p.position[0] = 2.f;
    p.position[2] = 0.f;
    float l = 0, r = 0;
    render_tone(m, 1, 0, p, l, r);
    CHECK(l / full == doctest::Approx(0.f).epsilon(0.01).scale(1.f));
    CHECK(r / full == doctest::Approx(1.f).epsilon(0.02));

    // Моно спереди на 8 м: -11.73 дБ в сумме.
    p.position[0] = 0.f;
    p.position[2] = -8.f;
    render_tone(m, 1, 0, p, l, r);
    CHECK(db(std::sqrt(l * l + r * r) / full) == doctest::Approx(-11.73f).epsilon(0.03));

    // 2D моно (относительно слушателя, в нуле): -1.49 дБ.
    p.relative = true;
    p.position[2] = 0.f;
    render_tone(m, 1, 0, p, l, r);
    CHECK(db(std::sqrt(l * l + r * r) / full) == doctest::Approx(-1.49f).epsilon(0.05));

    // Стерео: левый канал только в левый.
    render_tone(m, 2, 0, p, l, r);
    CHECK(l / full == doctest::Approx(1.f).epsilon(0.02));
    CHECK(r / full == doctest::Approx(0.f).epsilon(0.01).scale(1.f));

    // 5.1: центр - в оба по 0.597, LFE - тишина.
    render_tone(m, 6, 2, p, l, r);
    CHECK(l / full == doctest::Approx(.597f).epsilon(0.02));
    render_tone(m, 6, 3, p, l, r);
    CHECK(l == doctest::Approx(0.f).scale(1.f));

    // Громкость голоса и общая.
    p.gain = 0.5f;
    render_tone(m, 2, 0, p, l, r);
    CHECK(l / full == doctest::Approx(0.5f).epsilon(0.02));
    p.gain = 1.f;
    sound_mixer::set_master(m, 0.25f);
    render_tone(m, 2, 0, p, l, r);
    CHECK(l / full == doctest::Approx(0.25f).epsilon(0.02));
    sound_mixer::close(m);
}

TEST_CASE("sound mixer: listener turns with the camera")
{
    sound_mixer::Mixer* m = offline();
    // Слушатель смотрит вправо (+x): источник на +x - спереди.
    sound_mixer::ListenerParams listener;
    listener.forward[0] = 1.f;
    listener.forward[2] = 0.f;
    sound_mixer::set_listener(m, listener);
    sound_mixer::VoiceParams p;
    p.min_distance = 2.f;
    p.position[0] = 2.f;
    float l = 0, r = 0;
    render_tone(m, 1, 0, p, l, r);
    CHECK(l == doctest::Approx(r).epsilon(0.02));
    // Источник на -z - теперь слева.
    p.position[0] = 0.f;
    p.position[2] = -2.f;
    render_tone(m, 1, 0, p, l, r);
    CHECK(l > 10.f * r);
    sound_mixer::close(m);
}

TEST_CASE("sound mixer: resampling, pitch and underrun")
{
    sound_mixer::Mixer* m = offline(2, 48000);
    const unsigned rate = 44100;
    std::vector<float> src(rate, 0.25f); // 1 с постоянного сигнала, моно
    REQUIRE(sound_mixer::voice_start(m, 1, 1, rate, true, rate));
    sound_mixer::VoiceParams p;
    p.relative = true;
    sound_mixer::voice_set(m, 1, p);
    CHECK(sound_mixer::voice_write(m, 1, src.data(), rate) == rate);
    CHECK(sound_mixer::voice_writable(m, 1) == 0); // кольцо полно
    sound_mixer::voice_play(m, 1);

    // 0.5 с выхода на 48 кГц съедает ~0.5 с источника на 44.1 кГц.
    std::vector<float> out(48000 * 2);
    sound_mixer::render(m, out.data(), 24000);
    CHECK(double(sound_mixer::voice_consumed(m, 1)) == doctest::Approx(22050.0).epsilon(0.01));
    CHECK(out[2 * 12000] == doctest::Approx(0.25f * 0.597f).epsilon(0.02)); // 2D моно спереди

    // pitch 2: вдвое быстрее.
    p.pitch = 2.f;
    sound_mixer::voice_set(m, 1, p);
    const std::uint64_t before = sound_mixer::voice_consumed(m, 1);
    sound_mixer::render(m, out.data(), 4800);
    CHECK(double(sound_mixer::voice_consumed(m, 1) - before) == doctest::Approx(8820.0).epsilon(0.02));

    // Кольцо кончилось - недогрузка считается, выход - тишина.
    sound_mixer::Stats s;
    sound_mixer::take_stats(m, s);
    CHECK(s.underrun_frames == 0);
    sound_mixer::render(m, out.data(), 48000);
    sound_mixer::take_stats(m, s);
    CHECK(s.underrun_frames > 0);
    CHECK(out[2 * 47000] == 0.f);
    CHECK(s.playing_max == 1);

    // s16 на входе - то же, что float.
    std::vector<std::int16_t> pcm(4410, 16384);
    REQUIRE(sound_mixer::voice_start(m, 0, 1, rate, false, 4410));
    p.pitch = 1.f;
    sound_mixer::voice_set(m, 0, p);
    sound_mixer::voice_stop(m, 1);
    CHECK(sound_mixer::voice_write(m, 0, pcm.data(), 4410) == 4410);
    sound_mixer::voice_play(m, 0);
    sound_mixer::render(m, out.data(), 2400);
    CHECK(out[2 * 1200] == doctest::Approx(0.5f * 0.597f).epsilon(0.02));
    sound_mixer::close(m);
}

// net219 (S5): вывод 5.1/7.1 - панорама по колонкам и сведение источников.
TEST_CASE("sound layout: pan on 5.1 and 7.1 keeps power and places the sound")
{
    using namespace sound_layout;
    const float norm2 = surround_norm * surround_norm;
    const auto power = [](const Gains& g)
    {
        float s = 0.f;
        for (float x : g)
            s += x * x;
        return s;
    };
    for (const unsigned out : { 4u, 6u, 8u })
        for (float deg = -180.f; deg < 180.f; deg += 7.5f)
        {
            const Gains g = pan_angle(out, deg);
            CHECK(power(g) == doctest::Approx(norm2).epsilon(0.001));
            if (speakers(out).lfe >= 0)
                CHECK(g[unsigned(speakers(out).lfe)] == 0.f);
        }
    // 5.1: спереди - центр; слева на 90° - FL и SL; сзади - SL и SR поровну.
    Gains g = pan_angle(6, 0.f);
    CHECK(g[2] == doctest::Approx(surround_norm));
    g = pan_angle(6, -90.f);
    CHECK(g[0] * g[0] + g[4] * g[4] == doctest::Approx(norm2).epsilon(0.001));
    CHECK(g[1] + g[5] + g[2] == 0.f);
    g = pan_angle(6, 180.f);
    CHECK(g[4] == doctest::Approx(g[5]).epsilon(0.001));
    // 7.1: справа на 90° - ровно SR; сзади справа на 150° - BR.
    g = pan_angle(8, 90.f);
    CHECK(g[7] == doctest::Approx(surround_norm));
    g = pan_angle(8, 150.f);
    CHECK(g[5] == doctest::Approx(surround_norm));
    // Над головой - поровну на все колонки.
    g = pan(6, 0.f, 1.f, 0.f);
    for (const unsigned i : { 0u, 1u, 2u, 4u, 5u })
        CHECK(g[i] == doctest::Approx(surround_norm / std::sqrt(5.f)).epsilon(0.001));
    // Стерео - как было (панорама OpenAL Soft).
    g = pan_angle(2, 30.f);
    const sound_pan::Gains s = sound_pan::pan_angle(30.f);
    CHECK(g[0] == doctest::Approx(s.left));
    CHECK(g[1] == doctest::Approx(s.right));
}

TEST_CASE("sound layout: multichannel sources on surround outputs")
{
    using namespace sound_layout;
    // Как выход - канал в канал.
    Matrix m = route(6, 6);
    for (unsigned c = 0; c < 6; ++c)
        for (unsigned k = 0; k < 6; ++k)
            CHECK(m[c][k] == (c == k ? 1.f : 0.f));
    // Стерео-файл на 5.1 - в FL и FR, без центра.
    m = route(2, 6);
    CHECK(m[0][0] == doctest::Approx(1.f));
    CHECK(m[1][1] == doctest::Approx(1.f));
    CHECK(m[0][2] + m[1][2] == doctest::Approx(0.f).scale(1.f));
    // 7.1 на 5.1: LFE в LFE, тыл (±150) - в основном в боковые SL/SR.
    m = route(8, 6);
    CHECK(m[3][3] == 1.f);
    CHECK(m[4][4] > 0.9f);
    CHECK(m[5][5] > 0.9f);
    // На стерео - прежнее сведение.
    m = route(6, 2);
    const sound_pan::Downmix d = sound_pan::downmix_stereo(6);
    for (unsigned c = 0; c < 6; ++c)
    {
        CHECK(m[c][0] == doctest::Approx(d[c].left));
        CHECK(m[c][1] == doctest::Approx(d[c].right));
    }
    // Реверб (стерео) на 5.1 - по сторонам, мимо центра и LFE, мощность та же.
    m = stereo_spread(6);
    CHECK(m[0][0] * m[0][0] + m[0][4] * m[0][4] == doctest::Approx(1.f));
    CHECK(m[1][1] * m[1][1] + m[1][5] * m[1][5] == doctest::Approx(1.f));
    CHECK(m[0][2] + m[1][2] + m[0][3] + m[1][3] == 0.f);
}

TEST_CASE("sound mixer: 5.1 output mix")
{
    constexpr unsigned fs = 48000;
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error, 6);
    REQUIRE(m != nullptr);
    CHECK(info.channels == 6);
    sound_mixer::set_reverb(m, 0, sound_reverb::Params{});

    // Тон моно-голоса слева (90°): энергия по каналам.
    std::vector<float> tone(fs / 4);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.5f * std::sin(6.2831853f * 440.f * float(i) / fs);
    REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, std::uint32_t(tone.size())));
    sound_mixer::VoiceParams p;
    p.relative = true;
    p.position[0] = -1.f; // слева
    p.send = 0.f;
    sound_mixer::voice_set(m, 0, p);
    sound_mixer::voice_write(m, 0, tone.data(), std::uint32_t(tone.size()));
    sound_mixer::voice_play(m, 0);
    std::vector<float> out(tone.size() * 6);
    sound_mixer::render(m, out.data(), std::uint32_t(tone.size()));
    double e[6]{};
    for (size_t f = tone.size() / 2; f < tone.size(); ++f)
        for (unsigned c = 0; c < 6; ++c)
            e[c] += double(out[f * 6 + c]) * out[f * 6 + c];
    const double total = e[0] + e[1] + e[2] + e[3] + e[4] + e[5];
    CHECK(total > 0.0);
    CHECK((e[0] + e[4]) / total > 0.999); // FL и SL
    CHECK(e[3] == 0.0);                   // LFE пуст
    sound_mixer::voice_stop(m, 0);
    sound_mixer::close(m);
}

// net367: поглощение воздухом. Коэффициенты - ISO 9613-1 (таблица стандарта,
// 20 °C, 50 %: 1 кГц 4.66 дБ/км, 4 кГц 29.7, 8 кГц 105); фильтр голоса -
// 4 звена со срезом по расстоянию, в пределах нескольких дБ от кривой ISO.
// net375: «тень» ветра - против ветра глуше (до -18 дБ), по ветру громче (до +4.5), вблизи и в
// штиль - без изменений.
TEST_CASE("sound air: wind shadow (net375)")
{
    CHECK(sound_air::wind_gain_db(0.f, -1.f, 500.f) == doctest::Approx(0.f));
    CHECK(sound_air::wind_gain_db(10.f, -1.f, 10.f) == doctest::Approx(0.f));     // вблизи - нет
    CHECK(sound_air::wind_gain_db(10.f, -1.f, 300.f) == doctest::Approx(-12.f));  // против ветра
    CHECK(sound_air::wind_gain_db(10.f, 1.f, 300.f) == doctest::Approx(3.f));     // по ветру
    CHECK(sound_air::wind_gain_db(10.f, 0.f, 300.f) == doctest::Approx(0.f));     // поперёк
    CHECK(sound_air::wind_gain_db(40.f, -1.f, 1000.f) == doctest::Approx(-18.f)); // предел
    // монотонно по расстоянию против ветра
    float prev = 1.f;
    for (float d = 20.f; d <= 400.f; d += 20.f)
    {
        const float g = sound_air::wind_gain_db(6.f, -0.7f, d);
        CHECK(g <= prev);
        prev = g;
    }
}

TEST_CASE("sound air: ISO 9613-1 absorption and the voice filter")
{
    const sound_air::Conditions normal;
    CHECK(sound_air::alpha_db_per_m(1000.f, normal) * 1000.f == doctest::Approx(4.66f).epsilon(0.02));
    CHECK(sound_air::alpha_db_per_m(4000.f, normal) * 1000.f == doctest::Approx(29.7f).epsilon(0.02));
    CHECK(sound_air::alpha_db_per_m(8000.f, normal) * 1000.f == doctest::Approx(105.3f).epsilon(0.02));
    CHECK(sound_air::distance_scale(normal) == doctest::Approx(1.f));
    sound_air::Conditions cold;
    cold.temperature_c = 0.f;
    CHECK(sound_air::distance_scale(cold) > 2.f); // холодно - поглощает сильнее
    sound_air::Conditions wet;
    wet.humidity = 80.f;
    CHECK(sound_air::distance_scale(wet) < 0.8f);

    // Срез падает с расстоянием.
    float prev = 1e9f;
    for (float d = 10.f; d <= 3000.f; d *= 1.3f)
    {
        const float fc = sound_air::cutoff_hz(d);
        CHECK(fc < prev);
        prev = fc;
    }

    // Фильтр против ISO на полосах 1-8 кГц. Допуск растёт с расстоянием
    // (подбор среза по одной кривой): на 300 м 4 кГц -13 против -9 по ISO.
    struct Case
    {
        float d, tol;
    };

    for (const Case c : {
             Case{  50.f,  1.f },
             Case{ 100.f, 1.5f },
             Case{ 200.f, 3.5f },
             Case{ 300.f, 4.5f }
    })
    {
        const float fc = sound_air::cutoff_hz(c.d);
        for (const float f : { 1000.f, 2000.f, 4000.f, 8000.f })
        {
            const float model = sound_air::filter_db(fc, f, 48000.f);
            const float iso = -sound_air::alpha_db_per_m(f, normal) * c.d;
            CAPTURE(c.d);
            CAPTURE(f);
            CHECK(std::fabs(model - iso) < c.tol);
        }
    }
}

TEST_CASE("sound mixer: air absorption dulls far sounds only")
{
    constexpr unsigned rate = 48000;
    sound_mixer::Mixer* m = offline(4, rate);
    sound_mixer::set_listener(m, sound_mixer::ListenerParams{});

    // RMS тона f на расстоянии d (спереди), с воздухом и без.
    const auto level = [&](float f, float d, float air)
    {
        sound_mixer::set_air(m, air);
        const std::uint32_t frames = rate / 2;
        std::vector<float> src(frames);
        for (std::uint32_t i = 0; i < frames; ++i)
            src[i] = 0.5f * std::sin(2.f * pi * f * float(i) / float(rate));
        sound_mixer::VoiceParams p;
        p.position[2] = -d;
        p.min_distance = 5.f;
        p.max_distance = 1000.f;
        p.send = 0.f;
        REQUIRE(sound_mixer::voice_start(m, 0, 1, rate, true, frames));
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, src.data(), frames);
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(size_t(frames) * 2);
        sound_mixer::render(m, out.data(), frames);
        sound_mixer::voice_stop(m, 0);
        double s = 0;
        for (std::uint32_t i = frames / 4; i < frames * 3 / 4; ++i)
            s += double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        return float(std::sqrt(s));
    };

    // Близко (8 м) - без изменений.
    CHECK(db(level(8000.f, 8.f, 1.f) / level(8000.f, 8.f, 0.f)) == doctest::Approx(0.f).scale(1.f).epsilon(0.05));
    // 300 м: 4 и 8 кГц - как у фильтра, 500 Гц почти не тронут.
    const float fc = sound_air::cutoff_hz(300.f);
    CHECK(db(level(4000.f, 300.f, 1.f) / level(4000.f, 300.f, 0.f)) == doctest::Approx(sound_air::filter_db(fc, 4000.f, float(rate))).epsilon(0.05));
    CHECK(db(level(8000.f, 300.f, 1.f) / level(8000.f, 300.f, 0.f)) == doctest::Approx(sound_air::filter_db(fc, 8000.f, float(rate))).epsilon(0.05));
    CHECK(db(level(500.f, 300.f, 1.f) / level(500.f, 300.f, 0.f)) > -0.5f);
    // Множитель 2 - как вдвое дальше.
    CHECK(db(level(4000.f, 150.f, 2.f) / level(4000.f, 150.f, 0.f)) == doctest::Approx(sound_air::filter_db(fc, 4000.f, float(rate))).epsilon(0.05));
    sound_mixer::close(m);
}
