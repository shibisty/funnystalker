// net204 (S5): реверб бэкенда miniaudio против замера OpenAL Soft (EFX
// EAXREVERB с полями пресетов senvironment.xr, импульс, только мокрый
// сигнал) и посыл голосов в микшере (xrSound/SoundRender_Reverb.h,
// xrSound/SoundRender_Mixer.h).
#include "tests.h"

#include "Engine/Sound/xrSound/SoundRender_Mixer.h"
#include "Engine/Sound/xrSound/SoundRender_Reverb.h"

#include <cmath>
#include <vector>

using namespace sound_reverb;

namespace
{
constexpr unsigned fs = 44100;

struct Response
{
    float energy_db;
    float t30;
};

// Импульс через реверб: энергия (L + R) к энергии импульса и T30 по кривой
// Шрёдера (-5 .. -35 дБ, x2).
Response impulse(const Params& p, float seconds = 10.f)
{
    Reverb r;
    r.init(fs);
    r.set(p);
    const std::uint32_t n = std::uint32_t(seconds * fs);
    std::vector<float> in(n, 0.f), out(size_t(n) * 2, 0.f);
    in[0] = 1.f;
    for (std::uint32_t at = 0; at < n; at += 480)
        r.process(in.data() + at, out.data() + size_t(at) * 2, std::min<std::uint32_t>(480, n - at));

    std::vector<double> e(n);
    double total = 0;
    for (std::uint32_t i = 0; i < n; ++i)
    {
        e[i] = double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        total += e[i];
    }
    std::vector<double> sch(n);
    double acc = 0;
    for (std::uint32_t i = n; i-- > 0;)
        sch[i] = (acc += e[i]);
    const auto when = [&](double db)
    {
        const double level = total * std::pow(10.0, db / 10.0);
        for (std::uint32_t i = 0; i < n; ++i)
            if (sch[i] <= level)
                return float(i) / fs;
        return float(n) / fs;
    };
    return { float(10.0 * std::log10(total)), (when(-35) - when(-5)) * 2.f };
}

Params preset(float room, float hf, float decay, float hfr, float refl, float rd, float rev, float rvd, float size, float diff, float room_rolloff = 0.f)
{
    return from_eax(room, hf, decay, hfr, refl, rd, rev, rvd, size, diff, room_rolloff);
}
} // namespace

TEST_CASE("sound reverb: EAX fields to linear parameters")
{
    const Params identity = preset(-10000, -100, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 7.5f, 1.f);
    CHECK(identity.gain == 0.f); // identity - реверба нет
    const Params room = preset(0, -2000, 1.f, 0.2f, -1376, 0.006f, -1104, 0.01f, 2.5f, 1.f);
    CHECK(room.gain == doctest::Approx(1.f));
    CHECK(room.gain_hf == doctest::Approx(0.1f).epsilon(0.01));
    CHECK(room.late == doctest::Approx(std::pow(10.f, -1104.f / 2000.f)));
    CHECK(late_energy_db(1.f) == doctest::Approx(-7.84f));
    CHECK(late_energy_db(2.f) == doctest::Approx(-2.35f));
    CHECK(late_energy_db(std::sqrt(2.f)) == doctest::Approx((-7.84f - 2.35f) / 2.f).epsilon(0.01)); // лог-интерполяция
}

TEST_CASE("sound reverb: tail and reflections match OpenAL Soft at unit gains")
{
    // Хвост без отражений: T30 по времени затухания, энергия - по замеру.
    for (const float decay : { 1.f, 2.f, 4.f })
    {
        const Response r = impulse(preset(0, 0, decay, 1.f, -10000, 0.f, 0, 0.f, 7.5f, 1.f), decay * 3.f + 1.f);
        CHECK(r.t30 == doctest::Approx(decay).epsilon(0.1));
        CHECK(r.energy_db == doctest::Approx(late_energy_db(decay)).epsilon(0.12).scale(10.f)); // +-1.2 дБ
    }
    // Отражения без хвоста: -1.96 дБ, как у OpenAL Soft.
    const Response refl = impulse(preset(0, 0, 1.f, 1.f, 0, 0.f, -10000, 0.f, 7.5f, 1.f), 1.f);
    CHECK(refl.energy_db == doctest::Approx(-1.96f).epsilon(0.02).scale(10.f));
    // RoomHF -10 дБ: энергия хвоста -13.3 дБ (OpenAL Soft).
    const Response dark = impulse(preset(0, -2000, 2.f, 1.f, -10000, 0.f, 0, 0.f, 7.5f, 1.f), 7.f);
    CHECK(dark.energy_db == doctest::Approx(-13.3f).epsilon(0.1).scale(10.f));
}

TEST_CASE("sound reverb: probe presets are within a few dB of OpenAL Soft")
{
    // Пресеты, которые выбирает probe: энергия OpenAL Soft и допуск (дБ).
    struct Case
    {
        const char* name;
        Params params;
        float openal_db;
    };

    const Case cases[] = {
        {    "open_space",  preset(-600, -2500,  2.5f, 0.15f, -2780,   0.3f, -1434,   0.1f, 100.f, 0.27f), -31.87f },
        {          "yard", preset(-1500, -2500,  2.5f,  0.3f, -2000,  0.15f,  -969,   0.1f,  38.f, 0.33f), -35.47f },
        {         "house",     preset(0,     0,  0.5f,  0.1f, -1376, 0.003f, -1104, 0.008f,  2.5f,   1.f), -17.08f },
        {          "room",     preset(0,     0,   1.f,  0.2f, -1376, 0.006f, -1104,  0.01f,  2.5f,   1.f), -13.98f },
        {         "plant", preset(-1500, -1500,   4.f,  0.7f,  -700,  0.04f,  -214,  0.03f, 50.3f,   1.f), -23.30f },
        { "long_corridor", preset(-1000,  -500, 5.25f, 0.79f, -3262, 0.015f, -1339,  0.05f,  16.f,   1.f), -26.73f },
    };
    for (const Case& c : cases)
    {
        INFO(c.name);
        const Response r = impulse(c.params, c.params.decay * 2.5f + 1.f);
        CHECK(std::fabs(r.energy_db - c.openal_db) < 4.f);
    }
}

TEST_CASE("sound reverb: silent without a room, voice sends in the mixer")
{
    // Без среды - тишина и ноль работы.
    const Response none = impulse(preset(-10000, 0, 1.f, 1.f, 0, 0.f, 0, 0.f, 7.5f, 1.f), 0.5f);
    CHECK(none.energy_db < -200.f);

    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);
    sound_mixer::set_reverb(m, preset(0, 0, 1.f, 1.f, -10000, 0.f, 0, 0.f, 7.5f, 1.f));

    // Короткий щелчок голосом: после него - хвост реверба.
    const auto tail_after_click = [&](float send)
    {
        std::vector<float> click(4410, 0.f);
        click[0] = 1.f;
        REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, 4410));
        sound_mixer::VoiceParams p;
        p.relative = true;
        p.send = send;
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, click.data(), 4410);
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(size_t(fs) * 2);
        sound_mixer::render(m, out.data(), fs);
        sound_mixer::voice_stop(m, 0);
        double tail = 0;
        for (unsigned i = fs / 5; i < fs / 2; ++i) // 0.2..0.5 с - щелчок давно кончился
            tail += double(out[i * 2]) * out[i * 2];
        std::vector<float> flush(size_t(fs) * 4); // дать хвосту угаснуть
        sound_mixer::render(m, flush.data(), fs * 2);
        return tail;
    };
    const double with_send = tail_after_click(1.f);
    const double music = tail_after_click(0.f); // музыка в реверб не идёт
    CHECK(with_send > 1e-6);
    CHECK(music < with_send * 1e-6);
    sound_mixer::close(m);
}

TEST_CASE("sound reverb: send falls off with distance outdoors (room rolloff, net205)")
{
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);
    // net369: закон посыла - без поглощения воздухом (net367): щелчок белый, и
    // на 40 м воздух снимает с него ВЧ - хвост тише не из-за room rolloff.
    sound_mixer::set_air(m, 0.f);

    // Щелчок голосом на расстоянии d: энергия хвоста реверба.
    const auto tail = [&](float room_rolloff, float distance)
    {
        sound_mixer::set_reverb(m, preset(0, 0, 1.f, 1.f, -10000, 0.f, 0, 0.f, 7.5f, 1.f, room_rolloff));
        std::vector<float> click(4410, 0.f);
        click[0] = 1.f;
        REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, 4410));
        sound_mixer::VoiceParams p;
        p.position[2] = -distance; // впереди
        p.min_distance = 1.f;
        p.max_distance = 100.f;
        p.rolloff = 0.75f;
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, click.data(), 4410);
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(size_t(fs) * 2);
        sound_mixer::render(m, out.data(), fs);
        sound_mixer::voice_stop(m, 0);
        double e = 0;
        for (unsigned i = fs / 5; i < fs / 2; ++i)
            e += double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        std::vector<float> flush(size_t(fs) * 4);
        sound_mixer::render(m, flush.data(), fs * 2);
        return e;
    };
    // В комнате (0): вдали хвост того же порядка, что рядом (только
    // «начальное затухание» по времени затухания, как у OpenAL Soft).
    const double room_near = tail(0.f, 1.f), room_far = tail(0.f, 40.f);
    CHECK(room_far > room_near * 0.2);
    // Снаружи (как прямой звук): на 40 м хвост слабее, как и голос:
    // 1 / (1 + 0.75 * 39) = 0.033 по амплитуде -> ~0.001 по энергии.
    const double out_near = tail(0.75f, 1.f), out_far = tail(0.75f, 40.f);
    CHECK(out_far < out_near * 0.003);
    CHECK(out_far > out_near * 0.0003);
    sound_mixer::close(m);
}

TEST_CASE("sound reverb: a voice sends into its own bus (net207)")
{
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);

    // Шина 0 - среда слушателя (без реверба), шина 2 - среда источника.
    const Params room = preset(0, 0, 1.f, 1.f, -10000, 0.f, 0, 0.f, 7.5f, 1.f);
    sound_mixer::set_reverb(m, 0, Params{});
    sound_mixer::set_reverb(m, 2, room);

    const auto tail = [&](unsigned bus)
    {
        std::vector<float> click(4410, 0.f);
        click[0] = 1.f;
        REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, 4410));
        sound_mixer::VoiceParams p;
        p.relative = true;
        p.bus = bus;
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, click.data(), 4410);
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(size_t(fs) * 2);
        sound_mixer::render(m, out.data(), fs);
        sound_mixer::voice_stop(m, 0);
        double e = 0;
        for (unsigned i = fs / 5; i < fs / 2; ++i)
            e += double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        std::vector<float> flush(size_t(fs) * 4);
        sound_mixer::render(m, flush.data(), fs * 2);
        return e;
    };
    const double own = tail(2);
    const double listener = tail(0);
    const double missing = tail(1); // шина без среды - тишина
    CHECK(own > 1e-6);
    CHECK(listener < own * 1e-6);
    CHECK(missing < own * 1e-6);
    CHECK(tail(7) < own * 1e-6); // номер вне шин - как шина 0

    // Та же среда на шине 0 - тот же хвост; работают обе шины.
    sound_mixer::set_reverb(m, 0, room);
    CHECK(tail(0) == doctest::Approx(own).epsilon(0.05));
    sound_mixer::Stats s;
    sound_mixer::take_stats(m, s);
    CHECK(s.buses_max == 2);
    sound_mixer::close(m);
}

TEST_CASE("sound mixer: occlusion muffles the direct sound (net209)")
{
    CHECK(sound_mixer::occlusion_cutoff(0.f) == doctest::Approx(20000.f));
    CHECK(sound_mixer::occlusion_cutoff(1.f) == doctest::Approx(sound_mixer::occlusion_cutoff_hz));

    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);

    // Тон частоты hz, голос рядом (без реверба): энергия второй половины.
    const auto level = [&](float hz, float occlusion)
    {
        std::vector<float> tone(fs / 2);
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.5f * std::sin(6.2831853f * hz * float(i) / fs);
        REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, std::uint32_t(tone.size())));
        sound_mixer::VoiceParams p;
        p.relative = true;
        p.send = 0.f;
        p.occlusion = occlusion;
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, tone.data(), std::uint32_t(tone.size()));
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(tone.size() * 2);
        sound_mixer::render(m, out.data(), std::uint32_t(tone.size()));
        sound_mixer::voice_stop(m, 0);
        double e = 0;
        for (size_t i = tone.size() / 2; i < tone.size(); ++i)
            e += double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        return e;
    };
    const auto db = [](double a, double b)
    {
        return 10.0 * std::log10(a / b);
    };
    // Открыт путь - звук как был; за стеной басы почти те же, верхи -25 дБ и больше.
    CHECK(db(level(5000.f, 0.f), level(5000.f, 0.0005f)) == doctest::Approx(0.0).epsilon(0.001).scale(1.0));
    CHECK(db(level(200.f, 1.f), level(200.f, 0.f)) > -1.5);
    CHECK(db(level(5000.f, 1.f), level(5000.f, 0.f)) < -25.0);
    // Наполовину - между.
    const double half = db(level(5000.f, 0.5f), level(5000.f, 0.f));
    CHECK(half < -3.0);
    CHECK(half > -25.0);
    sound_mixer::close(m);
}

TEST_CASE("sound mixer: outdoors only loud sounds echo (net209)")
{
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);

    const auto tail = [&](float outdoor, bool loud, bool impact = false)
    {
        Params env = preset(0, 0, 1.f, 1.f, -10000, 0.f, 0, 0.f, 7.5f, 1.f);
        env.outdoor = outdoor;
        sound_mixer::set_reverb(m, 0, env);
        std::vector<float> click(4410, 0.f);
        click[0] = 1.f;
        REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, 4410));
        sound_mixer::VoiceParams p;
        p.relative = true;
        p.loud = loud;
        p.impact = impact;
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, click.data(), 4410);
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(size_t(fs) * 2);
        sound_mixer::render(m, out.data(), fs);
        sound_mixer::voice_stop(m, 0);
        double e = 0;
        for (unsigned i = fs / 5; i < fs / 2; ++i)
            e += double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        std::vector<float> flush(size_t(fs) * 4);
        sound_mixer::render(m, flush.data(), fs * 2);
        return e;
    };
    sound_mixer::set_deafness(m, 0.f);            // щелчки громких - без оглушения
    const double impact = tail(0.f, false, true); // удар - посыл как есть
    // Громкий: в помещении +10 дБ в реверб, снаружи +6 дБ (net210-212).
    CHECK(tail(0.f, true) == doctest::Approx(impact * 10.0).epsilon(0.01));
    CHECK(tail(1.f, true) == doctest::Approx(impact * 4.0).epsilon(0.01));
    // Тихий: в помещении -6 дБ (net213), снаружи -20 дБ (net209); удар
    // снаружи - как в помещении (net211).
    CHECK(tail(0.f, false) == doctest::Approx(impact * 0.25).epsilon(0.01));
    CHECK(tail(1.f, false) == doctest::Approx(impact * 0.01).epsilon(0.05));
    CHECK(tail(1.f, false, true) == doctest::Approx(impact).epsilon(0.01));
    sound_mixer::close(m);
}

TEST_CASE("sound echo: level and delay from the walls (net210)")
{
    using namespace sound_echo;
    CHECK(20.f * std::log10(tap_gain(20.f)) == doctest::Approx(-9.f).epsilon(0.01));
    CHECK(20.f * std::log10(tap_gain(200.f)) == doctest::Approx(-21.f).epsilon(0.01));
    CHECK(line_cutoff(20.f) == doctest::Approx(6000.f));
    CHECK(line_cutoff(2000.f) == doctest::Approx(1000.f));

    // Одна стена справа в 51.5 м: слушатель и выстрел в нуле, эхо через
    // 2 * 51.5 / 343.3 = 0.3 с, справа громче.
    const auto run = [](float amount, float* right_energy, float* left_energy, float* peak_time)
    {
        Echo e;
        e.init(fs);
        Field f;
        f.amount = amount;
        f.distance[4] = 51.5f;
        f.point[4][0] = 51.5f;
        e.set(f);
        VoiceState st;
        const float at[3] = {};
        const float right[3] = { 1.f, 0.f, 0.f }, up[3] = { 0.f, 1.f, 0.f }, fwd[3] = { 0.f, 0.f, -1.f };
        std::vector<float> click(256, 0.f);
        click[0] = 1.f;
        std::vector<float> out(size_t(fs) * 2, 0.f);
        e.add(st, at, at, 1.f, 1.f, click.data(), 0, 256);
        for (std::uint32_t pos = 0; pos < fs; pos += 480)
            e.process(out.data() + size_t(pos) * 2, std::min<std::uint32_t>(480, fs - pos), at, right, up, fwd);
        double l = 0, r = 0, best = 0;
        unsigned best_i = 0;
        for (unsigned i = 0; i < fs; ++i)
        {
            l += double(out[i * 2]) * out[i * 2];
            r += double(out[i * 2 + 1]) * out[i * 2 + 1];
            const double s = std::fabs(out[i * 2]) + std::fabs(out[i * 2 + 1]);
            if (s > best)
            {
                best = s;
                best_i = i;
            }
        }
        *left_energy = float(l);
        *right_energy = float(r);
        *peak_time = float(best_i) / fs;
    };
    float l = 0, r = 0, t = 0;
    run(1.f, &r, &l, &t);
    CHECK(r > l * 4.f);
    CHECK(t > 0.29f); // не раньше отражения
    CHECK(t < 0.45f); // диффузоры размазывают на десятки мс
    // Энергия - уровень отражения по пути 103 м; у щелчка (белый спектр)
    // ФНЧ линии 2.6 кГц срезает ~10 дБ.
    const float expected = tap_gain(103.f) * tap_gain(103.f);
    CHECK(10.f * std::log10((l + r) / expected) < 1.f);
    CHECK(10.f * std::log10((l + r) / expected) > -14.f);
    run(0.f, &r, &l, &t); // внутри - эха нет
    CHECK(l + r == 0.f);
}

TEST_CASE("sound mixer: only loud voices echo (net210)")
{
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);
    sound_echo::Field f;
    f.amount = 1.f;
    f.distance[0] = 51.5f;
    f.point[0][2] = -51.5f; // впереди
    sound_mixer::set_echo(m, f);
    Params outside{}; // без реверба (gain 0), но снаружи - только эхо
    outside.outdoor = 1.f;
    sound_mixer::set_reverb(m, 0, outside);

    const auto echo = [&](bool loud)
    {
        std::vector<float> click(4410, 0.f);
        click[0] = 1.f;
        REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, 4410));
        sound_mixer::VoiceParams p;
        p.relative = true;
        p.loud = loud;
        sound_mixer::voice_set(m, 0, p);
        sound_mixer::voice_write(m, 0, click.data(), 4410);
        sound_mixer::voice_play(m, 0);
        std::vector<float> out(size_t(fs) * 2);
        sound_mixer::render(m, out.data(), fs);
        sound_mixer::voice_stop(m, 0);
        double e = 0;
        for (unsigned i = fs / 4; i < fs; ++i) // 0.25..1 с
            e += double(out[i * 2]) * out[i * 2] + double(out[i * 2 + 1]) * out[i * 2 + 1];
        std::vector<float> flush(size_t(fs) * 6);
        sound_mixer::render(m, flush.data(), fs * 3);
        return e;
    };
    CHECK(echo(true) > 1e-4);
    CHECK(echo(false) == 0.0);
    sound_mixer::close(m);
}

TEST_CASE("sound mixer: long fire deafens and rings, a single shot does not (net211)")
{
    sound_mixer::Info info;
    const char* error = nullptr;
    sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
    REQUIRE(m != nullptr);
    sound_mixer::set_reverb(m, 0, Params{}); // в помещении (outdoor 0), без реверба

    // shots выстрелов (щелчок громкого голоса у слушателя) через 0.1 с, затем
    // 0.5 с тишины: энергия писка (3.7 кГц) в тишине и максимум оглушения.
    unsigned fire_bus = 0;
    const auto fire = [&](unsigned shots, float* deaf)
    {
        std::vector<float> click(480, 0.f);
        click[0] = 0.5f;
        std::vector<float> out(size_t(fs / 10) * 2);
        sound_mixer::Stats before;
        sound_mixer::take_stats(m, before); // максимум - только за эту очередь
        for (unsigned i = 0; i < shots; ++i)
        {
            REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, 480));
            sound_mixer::VoiceParams p;
            p.relative = true;
            p.loud = true;
            p.send = 0.f;
            p.gain = 0.6f; // как выстрел своего оружия в логе: доза ~1 за выстрел в помещении
            p.bus = fire_bus;
            sound_mixer::voice_set(m, 0, p);
            sound_mixer::voice_write(m, 0, click.data(), 480);
            sound_mixer::voice_play(m, 0);
            sound_mixer::render(m, out.data(), fs / 10);
            sound_mixer::voice_stop(m, 0);
        }
        std::vector<float> quiet(size_t(fs / 2) * 2);
        sound_mixer::render(m, quiet.data(), fs / 2);
        double ring = 0, c = 0, s = 0;
        for (unsigned i = 0; i < fs / 2; ++i) // корреляция с 3.7 кГц
        {
            const double ph = 6.283185307 * sound_mixer::tinnitus_hz * i / fs;
            c += quiet[i * 2] * std::cos(ph);
            s += quiet[i * 2] * std::sin(ph);
            ring += double(quiet[i * 2]) * quiet[i * 2];
        }
        sound_mixer::Stats st;
        sound_mixer::take_stats(m, st);
        *deaf = st.deaf_max;
        std::vector<float> rest(size_t(fs) * 2 * 2);
        for (unsigned i = 0; i < 20; ++i) // отдохнуть (писк спадает ~6 с)
            sound_mixer::render(m, rest.data(), fs * 2);
        return std::sqrt(c * c + s * s) / (fs / 2);
    };
    float deaf = 0.f;
    const double single = fire(1, &deaf);
    CHECK(deaf < 0.01f);
    CHECK(single < 1e-4);
    const double burst = fire(30, &deaf); // 3 с очереди в помещении
    CHECK(deaf > 0.5f);
    CHECK(burst > 0.01); // писк в тишине после очереди
    // net214: та же очередь на улице - без оглушения.
    Params street{};
    street.outdoor = 1.f;
    sound_mixer::set_reverb(m, 0, street);
    fire(30, &deaf);
    CHECK(deaf < 0.1f);
    // net218: слушатель на улице, стреляют из помещения (шина 1 - среда
    // помещения) - тоже без оглушения: доза - по среде слушателя.
    Params room{};
    room.outdoor = 0.f;
    sound_mixer::set_reverb(m, 0, street);
    sound_mixer::set_reverb(m, 1, room);
    fire_bus = 1;
    fire(30, &deaf);
    CHECK(deaf < 0.1f);
    fire_bus = 0;
    sound_mixer::set_reverb(m, 0, Params{});
    sound_mixer::set_deafness(m, 0.f);
    CHECK(fire(30, &deaf) < 1e-4); // snd_deafness 0 - выкл
    CHECK(deaf < 1e-3f);
    sound_mixer::close(m);
}

// net369: «большая бочка» (прогон 30.09, эхо выкл - бочки нет). Двор: 14 из 16
// лучей в стенах 4-200 м. Раньше эхо не знало, что выстрел далеко: у выстрела
// в 30 м оно было на уровне самого выстрела (+0.6 дБ), в 150 м - на 8 дБ громче.
// Теперь громкость эха - от громкости выстрела у слушателя, и лучей в одной
// стене не больше 4 стен по энергии.
TEST_CASE("sound mixer: echo of a distant shot stays below the shot (net369)")
{
    constexpr float walls[16] = { 4, 5, 7, 9, 12, 15, 20, 25, 30, 40, 60, 80, 120, 200, 0, 0 };
    const auto ratio_db = [&](float shooter, unsigned count)
    {
        sound_mixer::Info info;
        const char* error = nullptr;
        sound_mixer::Mixer* m = sound_mixer::open(2, nullptr, false, fs, info, error);
        REQUIRE(m != nullptr);
        sound_echo::Field f;
        f.amount = 1.f;
        const auto dirs = sound_echo::ray_directions();
        for (unsigned i = 0; i < count; ++i)
        {
            f.distance[i] = walls[i];
            f.point[i][0] = dirs[i].x * walls[i];
            f.point[i][1] = dirs[i].y * walls[i];
            f.point[i][2] = -dirs[i].z * walls[i];
        }
        sound_mixer::set_echo(m, f);
        Params outside{}; // реверба нет, снаружи - только прямой звук и эхо
        outside.outdoor = 1.f;
        sound_mixer::set_reverb(m, 0, outside);

        const auto render = [&](bool loud)
        {
            std::vector<float> click(fs / 10, 0.f);
            click[0] = 1.f;
            REQUIRE(sound_mixer::voice_start(m, 0, 1, fs, true, std::uint32_t(click.size())));
            sound_mixer::VoiceParams p;
            p.position[2] = -shooter;
            p.min_distance = 5.f;
            p.max_distance = 300.f;
            p.rolloff = 0.75f;
            p.loud = loud;
            p.send = 0.f;
            sound_mixer::voice_set(m, 0, p);
            sound_mixer::voice_write(m, 0, click.data(), std::uint32_t(click.size()));
            sound_mixer::voice_play(m, 0);
            std::vector<float> out(size_t(fs) * 3 * 2);
            sound_mixer::render(m, out.data(), fs * 3);
            sound_mixer::voice_stop(m, 0);
            double e = 0;
            for (float s : out)
                e += double(s) * s;
            return e;
        };
        const double direct = render(false); // тихий голос - без эха
        const double all = render(true);
        sound_mixer::close(m);
        return float(10.0 * std::log10(std::max(all - direct, 1e-20) / direct));
    };
    CAPTURE(ratio_db(30.f, 14));
    CHECK(ratio_db(30.f, 14) < -10.f);
    CHECK(ratio_db(150.f, 14) < -10.f);
    CHECK(ratio_db(150.f, 14) < ratio_db(30.f, 14) + 3.f);
    // Одна-четыре стены - как раньше (у выстрела рядом эхо того же уровня, что в net210).
    CHECK(ratio_db(1.f, 4) > -20.f);
}
