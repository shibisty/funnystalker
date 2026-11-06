// net200 (S3): форматы звуковых файлов и каналы - порядок поиска, перестановка
// каналов в порядок OpenAL, декодер miniaudio на WAV из памяти
// (xrSound/SoundRender_Formats.h, xrSound/SoundRender_Miniaudio.h).
#include "tests.h"

#include "Engine/Sound/xrSound/SoundRender_Formats.h"
#include "Engine/Sound/xrSound/SoundRender_Miniaudio.h"

#include <cstring>
#include <vector>

using namespace sound_formats;

namespace
{
template <class T>
void put(std::vector<u8>& b, T v)
{
    const u8* p = reinterpret_cast<const u8*>(&v);
    b.insert(b.end(), p, p + sizeof(v));
}

void put_tag(std::vector<u8>& b, const char* tag)
{
    b.insert(b.end(), tag, tag + 4);
}

// WAV 16 бит: WAVE_FORMAT_EXTENSIBLE с маской каналов (mask != 0) или PCM.
// Канал c кадра f = (c + 1) * 1000 + f: по значению видно, откуда отсчёт.
std::vector<u8> make_wav(u16 channels, u32 frames, u32 mask)
{
    const u32 rate = 44100;
    const u16 bits = 16;
    const u16 align = u16(channels * bits / 8);
    const u32 data_size = frames * align;
    const bool ext = mask != 0;
    const u32 fmt_size = ext ? 40 : 16;

    std::vector<u8> b;
    put_tag(b, "RIFF");
    put(b, u32(4 + 8 + fmt_size + 8 + data_size));
    put_tag(b, "WAVE");
    put_tag(b, "fmt ");
    put(b, fmt_size);
    put(b, u16(ext ? 0xFFFE : 1));
    put(b, channels);
    put(b, rate);
    put(b, u32(rate * align));
    put(b, align);
    put(b, bits);
    if (ext)
    {
        put(b, u16(22));
        put(b, bits);
        put(b, mask);
        // KSDATAFORMAT_SUBTYPE_PCM
        const u8 guid[16] = { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
        b.insert(b.end(), guid, guid + 16);
    }
    put_tag(b, "data");
    put(b, data_size);
    for (u32 f = 0; f < frames; ++f)
        for (u16 c = 0; c < channels; ++c)
            put(b, s16((c + 1) * 1000 + f));
    return b;
}
} // namespace

TEST_CASE("sound formats: search order and extensions")
{
    // Новые форматы первыми: мод перекрывает архивный .ogg файлом .wav.
    CHECK(extensions.back() == ".ogg");
    CHECK(extensions[0] == ".wav");
    for (size_t i = 0; i < extensions.size(); ++i)
        CHECK(container_from_extension(extensions[i]) == Container(i));

    CHECK(container_from_extension(".WAV") == Container::wav);
    CHECK(container_from_extension(".Flac") == Container::flac);
    CHECK_FALSE(container_from_extension(".opus").has_value());
    CHECK_FALSE(container_from_extension("").has_value());

    CHECK(extension_of("sounds\\weapons\\ak74_reload.wav") == ".wav");
    CHECK(extension_of("c:/games/x.y/sound") == "");
    CHECK(extension_of("music.flac") == ".flac");
    CHECK(extension_of("noext") == "");
}

TEST_CASE("sound formats: channel counts and OpenAL order")
{
    for (unsigned n : { 1u, 2u, 4u, 6u, 8u })
        CHECK(supported_channels(n));
    for (unsigned n : { 0u, 3u, 5u, 7u, 9u })
        CHECK_FALSE(supported_channels(n));

    // Vorbis 5.1: FL FC FR BL BR LFE -> OpenAL FL FR FC LFE BL BR.
    const auto r6 = make_remap(vorbis_layout(6), 6);
    REQUIRE(r6.has_value());
    const Remap want6{ 0, 2, 1, 5, 3, 4, 6, 7 };
    for (unsigned i = 0; i < 6; ++i)
        CHECK((*r6)[i] == want6[i]);

    // Vorbis 7.1: FL FC FR SL SR BL BR LFE -> FL FR FC LFE BL BR SL SR.
    const auto r8 = make_remap(vorbis_layout(8), 8);
    REQUIRE(r8.has_value());
    const Remap want8{ 0, 2, 1, 7, 5, 6, 3, 4 };
    for (unsigned i = 0; i < 8; ++i)
        CHECK((*r8)[i] == want8[i]);

    // Квадро у Vorbis и OpenAL совпадает; моно и стерео - как есть.
    CHECK(is_identity(*make_remap(vorbis_layout(4), 4), 4));
    CHECK(is_identity(*make_remap(vorbis_layout(2), 2), 2));
    CHECK(is_identity(*make_remap(Layout{}, 1), 1));

    // Уже в порядке OpenAL - перестановки нет.
    for (unsigned n : { 4u, 6u, 8u })
        CHECK(is_identity(*make_remap(openal_layout(n), n), n));

    // 5.1 с боковыми вместо тыловых (WAV, маска 0x60F) - тоже годится.
    using S = Speaker;
    const Layout side51{ S::front_left, S::front_right, S::front_center, S::lfe, S::side_left, S::side_right };
    CHECK(is_identity(*make_remap(side51, 6), 6));

    // Не хватает динамика или каналов 3/5/7 - перестановки нет.
    const Layout broken{ S::front_left, S::front_right, S::front_center, S::lfe, S::other, S::other };
    CHECK_FALSE(make_remap(broken, 6).has_value());
    CHECK_FALSE(make_remap(vorbis_layout(5), 5).has_value());
}

TEST_CASE("sound formats: apply_remap and s16 conversion")
{
    // Два кадра Vorbis 5.1: значения = номер позиции по Vorbis.
    std::vector<float> frames{ 0, 1, 2, 3, 4, 5, 10, 11, 12, 13, 14, 15 };
    apply_remap(frames.data(), 2, 6, *make_remap(vorbis_layout(6), 6));
    const std::vector<float> want{ 0, 2, 1, 5, 3, 4, 10, 12, 11, 15, 13, 14 };
    CHECK(frames == want);

    CHECK(to_s16(0.f) == 0);
    CHECK(to_s16(1.f) == 32767);
    CHECK(to_s16(-1.f) == -32768);
    CHECK(to_s16(2.f) == 32767);
    CHECK(to_s16(0.5f) == 16384);
}

TEST_CASE("sound formats: miniaudio decodes WAV from memory, 5.1 in OpenAL order")
{
    // 5.1 с боковыми (маска FL FR FC LFE SL SR = 0x60F), 100 кадров.
    const auto wav = make_wav(6, 100, 0x60F);
    sound_miniaudio::Info info;
    const char* error = nullptr;
    sound_miniaudio::Decoder* d = sound_miniaudio::open(wav.data(), wav.size(), Container::wav, false, info, error);
    REQUIRE(d != nullptr);
    CHECK(info.channels == 6);
    CHECK(info.sample_rate == 44100);
    CHECK(info.frames == 100);
    const auto remap = make_remap(info.layout, info.channels);
    REQUIRE(remap.has_value());
    CHECK(is_identity(*remap, 6)); // WAV уже в порядке OpenAL

    std::vector<s16> pcm(6 * 10);
    CHECK(sound_miniaudio::read(d, pcm.data(), 10) == 10);
    for (u32 f = 0; f < 10; ++f)
        for (u32 c = 0; c < 6; ++c)
            CHECK(pcm[f * 6 + c] == s16((c + 1) * 1000 + f));

    // Перемотка и курсор.
    REQUIRE(sound_miniaudio::seek(d, 90));
    CHECK(sound_miniaudio::tell(d) == 90);
    CHECK(sound_miniaudio::read(d, pcm.data(), 10) == 10);
    CHECK(pcm[0] == s16(1000 + 90));
    CHECK(sound_miniaudio::read(d, pcm.data(), 10) == 0); // конец
    sound_miniaudio::close(d);
}

TEST_CASE("sound formats: miniaudio float output, wrong extension, garbage")
{
    const auto wav = make_wav(1, 50, 0);
    sound_miniaudio::Info info;
    const char* error = nullptr;

    // Выход float: 16-битный отсчёт v -> v / 32768.
    sound_miniaudio::Decoder* d = sound_miniaudio::open(wav.data(), wav.size(), Container::wav, true, info, error);
    REQUIRE(d != nullptr);
    CHECK(info.channels == 1);
    float first[2]{};
    CHECK(sound_miniaudio::read(d, first, 2) == 2);
    CHECK(first[0] == doctest::Approx(1000.f / 32768.f));
    CHECK(first[1] == doctest::Approx(1001.f / 32768.f));
    sound_miniaudio::close(d);

    // Расширение соврало (.mp3, а внутри WAV) - декодер узнаёт сам.
    d = sound_miniaudio::open(wav.data(), wav.size(), Container::mp3, false, info, error);
    REQUIRE(d != nullptr);
    CHECK(info.frames == 50);
    sound_miniaudio::close(d);

    // Мусор - отказ с описанием, не падение.
    std::vector<u8> junk(4096, 0x5A);
    d = sound_miniaudio::open(junk.data(), junk.size(), Container::flac, false, info, error);
    CHECK(d == nullptr);
    CHECK(error != nullptr);
    sound_miniaudio::close(nullptr);
}

TEST_CASE("sound formats: downmix to mono for a 3D sound at an object (net202)")
{
    // Стерео: среднее L и R.
    const float st[] = { 1.f, 0.f, 0.5f, 0.5f, -1.f, 1.f };
    float mono[3]{};
    downmix_to_mono(st, mono, 3, 2);
    CHECK(mono[0] == doctest::Approx(0.5f));
    CHECK(mono[1] == doctest::Approx(0.5f));
    CHECK(mono[2] == doctest::Approx(0.f));

    // 5.1: LFE (четвёртый в порядке OpenAL) не входит.
    const float s51[] = { 1.f, 1.f, 1.f, 100.f, 1.f, 1.f };
    float m51 = 0.f;
    downmix_to_mono(s51, &m51, 1, 6);
    CHECK(m51 == doctest::Approx(1.f));

    // s16 - с округлением.
    const s16 pcm[] = { 1000, 1001, -1000, -1001 };
    s16 out[2]{};
    downmix_to_mono(pcm, out, 2, 2);
    CHECK(out[0] == 1001);
    CHECK(out[1] == -1001);
}
