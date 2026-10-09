#include "stdafx.h"

#include "SoundRender_Stream.h"
#include "SoundRender_Miniaudio.h"

#include <vorbis/vorbisfile.h>

// net200: Vorbis (libvorbis, как было) и WAV / FLAC / MP3 (miniaudio) за
// одним интерфейсом SoundStream. Код Vorbis перенесён из SoundRender_Source.cpp.

namespace
{
bool ov_can_continue_read(long res)
{
    switch (res)
    {
    case 0:
        return false;
    // info
    case OV_HOLE:
        Msg("Vorbisfile encoutered missing or corrupt data in the bitstream. Recovery is normally automatic and this "
            "return code is for informational purposes only.");
        return true;
    case OV_EBADLINK:
        Msg("The given link exists in the Vorbis data stream, but is not decipherable due to garbage or corruption.");
        return true;
    // error
    case OV_FALSE: Msg("Not true, or no data available"); return false;
    case OV_EREAD: Msg("Read error while fetching compressed data for decode"); return false;
    case OV_EFAULT: Msg("Internal inconsistency in decode state. Continuing is likely not possible."); return false;
    case OV_EIMPL: Msg("Feature not implemented"); return false;
    case OV_EINVAL:
        Msg("Either an invalid argument, or incompletely initialized argument passed to libvorbisfile call");
        return false;
    case OV_ENOTVORBIS: Msg("The given file/data was not recognized as Ogg Vorbis data."); return false;
    case OV_EBADHEADER:
        Msg("The file/data is apparently an Ogg Vorbis stream, but contains a corrupted or undecipherable header.");
        return false;
    case OV_EVERSION: Msg("The bitstream format revision of the given stream is not supported."); return false;
    case OV_ENOSEEK: Msg("The given stream is not seekable"); return false;
    }
    return false;
}

constexpr ov_callbacks g_ov_callbacks =
{
    // read
    [](void* ptr, size_t size, size_t nmemb, void* datasource) -> size_t
    {
        auto* file = static_cast<IReader*>(datasource);
        const size_t exist_block = _max(0ul, iFloor(file->elapsed() / (float)size));
        const size_t read_block = std::min(exist_block, nmemb);
        file->r(ptr, read_block * size);
        return read_block;
    },
    // seek
    [](void* datasource, ogg_int64_t offset, int whence) -> int
    {
        //SEEK_SET 0 File beginning
        //SEEK_CUR 1 Current file pointer position
        //SEEK_END 2 End-of-file
        switch (whence)
        {
        case SEEK_SET: ((IReader*)datasource)->seek((int)offset); break;
        case SEEK_CUR: ((IReader*)datasource)->advance((int)offset); break;
        case SEEK_END: ((IReader*)datasource)->seek((int)offset + ((IReader*)datasource)->length()); break;
        }
        return 0;
    },
    // close
    [](void* datasource) -> int
    {
        auto* file = static_cast<IReader*>(datasource);
        FS.r_close(file);
        return 0;
    },
    // tell
    [](void* datasource) -> long
    {
        const auto file = static_cast<IReader*>(datasource);
        return static_cast<long>(file->tell());
    },
};

class VorbisStream final : public SoundStream
{
    OggVorbis_File m_ovf{};
    bool m_open{};
    sound_formats::Remap m_remap{ sound_formats::identity_remap() };

public:
    explicit VorbisStream(bool float32) : SoundStream(float32) {}
    ~VorbisStream() override
    {
        if (m_open)
            ov_clear(&m_ovf); // закроет и IReader
    }

    // Файл переходит потоку при успехе; при неудаче закрывает вызывающий.
    bool open(IReader* file, pcstr path)
    {
        if (ov_open_callbacks(file, &m_ovf, nullptr, 0, g_ov_callbacks) < 0)
        {
            Msg("! sound: %s: not an Ogg Vorbis file", path);
            return false;
        }
        m_open = true;

        const vorbis_info* ovi = ov_info(&m_ovf, -1);
        if (!ovi)
        {
            Msg("! sound: %s: invalid Vorbis stream info", path);
            return true; // файл уже у потока; каналов 0 - отвергнет вызывающий
        }
        m_info.channels = u32(ovi->channels);
        m_info.sample_rate = u32(ovi->rate);
        const ogg_int64_t total = ov_pcm_total(&m_ovf, -1);
        m_info.frames = total > 0 ? u64(total) : 0;
        if (const auto remap = sound_formats::make_remap(sound_formats::vorbis_layout(m_info.channels), m_info.channels))
            m_remap = *remap;
        return true;
    }

    u32 read(void* dest, u32 count) override
    {
        const u32 n = m_info.channels;
        u32 done = 0;
        while (done < count)
        {
            float** pcm = nullptr;
            long got = ov_read_float(&m_ovf, &pcm, int(std::min<u32>(count - done, 4096)), nullptr);
            if (got <= 0)
            {
                if (!ov_can_continue_read(got))
                    break;
                continue;
            }
            if (u32(got) > count - done)
                got = long(count - done);

            // Vorbis отдаёт каналы раздельно: собираем кадры уже в порядке
            // OpenAL (5.1 у Vorbis - FL FC FR BL BR LFE).
            if (m_float32)
            {
                float* out = static_cast<float*>(dest) + size_t(done) * n;
                for (long j = 0; j < got; ++j)
                    for (u32 i = 0; i < n; ++i)
                        *out++ = clampr(pcm[m_remap[i]][j], -1.0f, 1.0f); // и денормализованные
            }
            else
            {
                s16* out = static_cast<s16*>(dest) + size_t(done) * n;
                for (long j = 0; j < got; ++j)
                    for (u32 i = 0; i < n; ++i)
                        *out++ = sound_formats::to_s16(pcm[m_remap[i]][j]);
            }
            done += u32(got);
        }
        return done;
    }

    bool seek(u64 frame) override { return ov_pcm_seek(&m_ovf, ogg_int64_t(frame)) == 0; }

    u64 tell() override
    {
        const ogg_int64_t pos = ov_pcm_tell(&m_ovf);
        return pos > 0 ? u64(pos) : 0;
    }

    std::string_view sdk_comment() const override
    {
        const vorbis_comment* ovm = ov_comment(const_cast<OggVorbis_File*>(&m_ovf), -1);
        if (!ovm || !ovm->comments || !ovm->user_comments || ovm->comment_lengths[0] <= 0)
            return {};
        return { ovm->user_comments[0], size_t(ovm->comment_lengths[0]) };
    }
};

class MiniaudioStream final : public SoundStream
{
    IReader* m_file{};
    sound_miniaudio::Decoder* m_decoder{};
    sound_formats::Remap m_remap{ sound_formats::identity_remap() };

public:
    explicit MiniaudioStream(bool float32) : SoundStream(float32) {}
    ~MiniaudioStream() override
    {
        sound_miniaudio::close(m_decoder);
        if (m_file)
            FS.r_close(m_file);
    }

    // Файл переходит потоку при успехе; при неудаче закрывает вызывающий.
    bool open(IReader* file, pcstr path, sound_formats::Container container, bool report)
    {
        sound_miniaudio::Info info;
        pcstr error = nullptr;
        m_decoder = sound_miniaudio::open(file->pointer(), file->length(), container, m_float32, info, error);
        if (!m_decoder)
        {
            Msg("! sound: %s: can't decode (%s)", path, error ? error : "unknown format");
            return false;
        }
        m_file = file;
        m_info.channels = info.channels;
        m_info.sample_rate = info.sample_rate;
        m_info.frames = info.frames;
        if (const auto remap = sound_formats::make_remap(info.layout, info.channels))
            m_remap = *remap;
        else if (report && sound_formats::supported_channels(info.channels))
            Msg("~ sound: %s: unknown layout of %u channels - played as is", path, info.channels);
        return true;
    }

    u32 read(void* dest, u32 count) override
    {
        const u64 got = sound_miniaudio::read(m_decoder, dest, count);
        if (m_float32)
            sound_formats::apply_remap(static_cast<float*>(dest), size_t(got), m_info.channels, m_remap);
        else
            sound_formats::apply_remap(static_cast<s16*>(dest), size_t(got), m_info.channels, m_remap);
        return u32(got);
    }

    bool seek(u64 frame) override { return sound_miniaudio::seek(m_decoder, frame); }
    u64 tell() override { return sound_miniaudio::tell(m_decoder); }
};
} // namespace

SoundStream* open_sound_stream(pcstr path, bool float32, bool report)
{
    IReader* file = FS.r_open(path);
    if (!file || !file->length())
    {
        Msg("! sound: can't open [%s]", path);
        if (file)
            FS.r_close(file);
        return nullptr;
    }

    const auto container = sound_formats::container_from_extension(sound_formats::extension_of(path));
    SoundStream* stream = nullptr;
    if (!container || *container == sound_formats::Container::ogg)
    {
        auto* vorbis = xr_new<VorbisStream>(float32);
        if (vorbis->open(file, path))
            stream = vorbis;
        else
        {
            FS.r_close(file);
            xr_delete(vorbis);
        }
    }
    else
    {
        auto* decoded = xr_new<MiniaudioStream>(float32);
        if (decoded->open(file, path, *container, report))
            stream = decoded;
        else
        {
            FS.r_close(file);
            xr_delete(decoded);
        }
    }
    if (!stream)
        return nullptr;

    const auto& info = stream->info();
    if (!sound_formats::supported_channels(info.channels) || !info.sample_rate || !info.frames)
    {
        Msg("! sound: %s: %u channels, %u Hz, %llu frames - not playable (channels 1, 2, 4, 6, 8)", path,
            info.channels, info.sample_rate, (unsigned long long)info.frames);
        xr_delete(stream);
        return nullptr;
    }
    return stream;
}
