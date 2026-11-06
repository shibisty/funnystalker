// net200: реализация miniaudio и декодеры (WAV, FLAC, MP3).
// net201: с S4 здесь же собрано устройство вывода (микшер - SoundRender_Mixer.cpp);
// настройки сборки - SoundRender_MiniaudioConfig.h, одни на обе единицы.
// Единица без PCH и без предупреждений: это сторонний код (Externals/miniaudio,
// версия закреплена в Externals/miniaudio/README.md).
#define MINIAUDIO_IMPLEMENTATION
#include "SoundRender_MiniaudioConfig.h"

#include "SoundRender_Miniaudio.h"

#include <new>

namespace sound_miniaudio
{
struct Decoder
{
    ma_decoder decoder;
};

namespace
{
sound_formats::Speaker speaker_of(ma_channel c)
{
    using S = sound_formats::Speaker;
    switch (c)
    {
    case MA_CHANNEL_NONE: return S::none;
    case MA_CHANNEL_MONO: return S::mono;
    case MA_CHANNEL_FRONT_LEFT: return S::front_left;
    case MA_CHANNEL_FRONT_RIGHT: return S::front_right;
    case MA_CHANNEL_FRONT_CENTER: return S::front_center;
    case MA_CHANNEL_LFE: return S::lfe;
    case MA_CHANNEL_BACK_LEFT: return S::back_left;
    case MA_CHANNEL_BACK_RIGHT: return S::back_right;
    case MA_CHANNEL_SIDE_LEFT: return S::side_left;
    case MA_CHANNEL_SIDE_RIGHT: return S::side_right;
    case MA_CHANNEL_BACK_CENTER: return S::back_center;
    default: return S::other;
    }
}

ma_encoding_format encoding_of(sound_formats::Container c)
{
    switch (c)
    {
    case sound_formats::Container::wav: return ma_encoding_format_wav;
    case sound_formats::Container::flac: return ma_encoding_format_flac;
    case sound_formats::Container::mp3: return ma_encoding_format_mp3;
    default: return ma_encoding_format_unknown;
    }
}
} // namespace

Decoder* open(const void* data, std::size_t size, sound_formats::Container container, bool float32, Info& info,
    const char*& error)
{
    error = nullptr;
    info = {};

    // Формат выхода - float или s16, каналы и частота - как в файле:
    // пересэмплирует OpenAL, раскладку каналов переставляет вызывающий.
    ma_decoder_config config = ma_decoder_config_init(float32 ? ma_format_f32 : ma_format_s16, 0, 0);
    config.encodingFormat = encoding_of(container);

    auto* d = new (std::nothrow) Decoder{};
    if (!d)
    {
        error = "out of memory";
        return nullptr;
    }
    ma_result result = ma_decoder_init_memory(data, size, &config, &d->decoder);
    if (result != MA_SUCCESS && config.encodingFormat != ma_encoding_format_unknown)
    {
        // Расширение соврало (mp3 под именем .wav и т.п.) - пусть угадает сам.
        config.encodingFormat = ma_encoding_format_unknown;
        result = ma_decoder_init_memory(data, size, &config, &d->decoder);
    }
    if (result != MA_SUCCESS)
    {
        error = ma_result_description(result);
        delete d;
        return nullptr;
    }

    ma_format format{};
    ma_uint32 channels = 0, rate = 0;
    ma_channel map[MA_MAX_CHANNELS]{};
    ma_decoder_get_data_format(&d->decoder, &format, &channels, &rate, map, MA_MAX_CHANNELS);
    // Раскладку FLAC задаёт спецификация (квадро - FL FR BL BR), а декодер
    // сообщает общую раскладку miniaudio (4 канала - FL FR FC BC).
    if (config.encodingFormat == ma_encoding_format_flac)
        ma_channel_map_init_standard(ma_standard_channel_map_flac, map, MA_MAX_CHANNELS, channels);
    info.channels = channels;
    info.sample_rate = rate;
    for (ma_uint32 i = 0; i < channels && i < sound_formats::max_channels; ++i)
        info.layout[i] = speaker_of(map[i]);

    ma_uint64 length = 0;
    if (ma_decoder_get_length_in_pcm_frames(&d->decoder, &length) == MA_SUCCESS)
        info.frames = length;
    return d;
}

void close(Decoder* decoder)
{
    if (!decoder)
        return;
    ma_decoder_uninit(&decoder->decoder);
    delete decoder;
}

std::uint64_t read(Decoder* decoder, void* frames, std::uint64_t count)
{
    ma_uint64 done = 0;
    const ma_result result = ma_decoder_read_pcm_frames(&decoder->decoder, frames, count, &done);
    if (result != MA_SUCCESS && result != MA_AT_END)
        return 0;
    return done;
}

bool seek(Decoder* decoder, std::uint64_t frame)
{
    return ma_decoder_seek_to_pcm_frame(&decoder->decoder, frame) == MA_SUCCESS;
}

std::uint64_t tell(Decoder* decoder)
{
    ma_uint64 cursor = 0;
    ma_decoder_get_cursor_in_pcm_frames(&decoder->decoder, &cursor);
    return cursor;
}

const char* version() { return MA_VERSION_STRING; }
} // namespace sound_miniaudio
