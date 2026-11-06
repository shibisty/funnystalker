#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Source.h"

#include "SoundRender_Stream.h" // net200

#include "Core/xrCore/resources/Resources.h" // net911 (RS1): учёт загрузки звука

#include <limits>

#include "Engine/xrEngine/api/engine/ai_sounds.h" // net199: static_assert типов звука

CSoundRender_Source::~CSoundRender_Source() { unload(); }

// net200: поток декодера - Vorbis или WAV / FLAC / MP3 (SoundRender_Stream.h),
// кадры уже в формате источника и в порядке каналов OpenAL.
SoundStream* CSoundRender_Source::open() const
{
    return open_sound_stream(pname.c_str(), m_data_info.format == SoundFormat::Float32);
}

void CSoundRender_Source::close(SoundStream*& stream) const
{
    xr_delete(stream);
}

void CSoundRender_Source::decompress(void* dest, u32 byte_offset, u32 size, SoundStream* stream) const
{
    ZoneScoped;

    u8* out = static_cast<u8*>(dest);
    const u32 frame_bytes = m_data_info.blockAlign;
    u32 done_bytes = 0;
    if (stream && frame_bytes)
    {
        // seek
        const u64 frame = byte_offset / frame_bytes;
        if (stream->tell() != frame)
            stream->seek(frame);

        // decompress
        const u32 want = size / frame_bytes;
        u32 done = 0;
        while (done < want)
        {
            const u32 got = stream->read(out + size_t(done) * frame_bytes, want - done);
            if (!got)
                break;
            done += got;
        }
        done_bytes = done * frame_bytes;
    }
    // Недочитанное (конец файла, битый файл, поток не открылся) - тишина,
    // а не мусор прошлого блока.
    if (done_bytes < size)
        memset(out + done_bytes, 0, size - done_bytes);
}


// net199: файл-спутник <имя>.ltx рядом со звуком, секция [sound]:
// min_dist, max_dist, max_ai_dist, volume, game_type (имя или число).
// Каждое поле - по желанию; заданные важнее ogg-комментария.
// net200: заголовок [sound] можно не писать.
static void load_sidecar(pcstr sound_path, sound_params::Params& params)
{
    string_path fn;
    xr_strcpy(fn, sound_path);
    if (pstr ext = strext(fn))
        *ext = 0;
    xr_strcat(fn, ".ltx");
    if (!FS.exist(fn))
        return;

    // net200: заголовок [sound] не обязателен - файл из одних строк
    // «ключ = значение» читается как секция [sound] (CInifile строки вне
    // секции молча теряет).
    IReader* file = FS.r_open(fn);
    if (!file)
        return;
    xr_string text;
    {
        std::string_view body(static_cast<const char*>(file->pointer()), file->length());
        if (body.starts_with("\xEF\xBB\xBF"))
            body.remove_prefix(3); // BOM
        bool has_section = false;
        bool line_start = true;
        for (const char c : body)
        {
            if (line_start && c == '[')
            {
                has_section = true;
                break;
            }
            if (c == '\n')
                line_start = true;
            else if (c != ' ' && c != '\t' && c != '\r')
                line_start = false; // отступ перед [ - ещё начало строки
        }
        if (!has_section)
            text = "[sound]\n";
        text.append(body);
    }
    FS.r_close(file);

    IReader reader(text.data(), text.size());
    CInifile ini(&reader, fn);
    if (!ini.section_exist("sound"))
    {
        Msg("! sound: %s: no [sound] section - ignored", fn);
        return;
    }
    sound_params::Params own;
    const auto read_float = [&](pcstr key, std::optional<float>& value) {
        if (ini.line_exist("sound", key))
            value = ini.r_float("sound", key);
    };
    read_float("min_dist", own.min_dist);
    read_float("max_dist", own.max_dist);
    read_float("max_ai_dist", own.max_ai_dist);
    read_float("volume", own.volume);
    if (ini.line_exist("sound", "game_type"))
    {
        pcstr name = ini.r_string("sound", "game_type");
        if (const std::optional<u32> game_type = sound_params::game_type_from_name(name ? name : ""))
            own.game_type = *game_type;
        else
            Msg("! sound: %s: unknown game_type [%s] - ignored", fn, name ? name : "");
    }
    params.overlay(own);
}

// net199: биты типа звука в SoundRender_Params.h - те же, что ESoundTypes.
static_assert(sound_params::type::weapon == SOUND_TYPE_WEAPON);
static_assert(sound_params::type::monster == SOUND_TYPE_MONSTER);
static_assert(sound_params::type::item == SOUND_TYPE_ITEM);
static_assert(sound_params::type::world == SOUND_TYPE_WORLD);
static_assert(sound_params::type::anomaly == SOUND_TYPE_ANOMALY);
static_assert((sound_params::type::weapon | sound_params::type::shooting) == SOUND_TYPE_WEAPON_SHOOTING);
static_assert((sound_params::type::monster | sound_params::type::talking) == SOUND_TYPE_MONSTER_TALKING);
static_assert((sound_params::type::world | sound_params::type::ambient) == SOUND_TYPE_WORLD_AMBIENT);
static_assert((sound_params::type::item | sound_params::type::using_) == SOUND_TYPE_ITEM_USING);


bool CSoundRender_Source::LoadWave(pcstr pName)
{
    ZoneScoped;

    pname = pName;

    const bool float32 = SoundRender->supports_float_pcm;
    SoundStream* stream = open_sound_stream(pName, float32, true);
    if (!stream)
        return false;

    const SoundStream::Info& si = stream->info();
    // net200: 4, 6 и 8 каналов - если их принимает устройство (AL_EXT_MCFORMATS).
    if (!SoundRender->plays_channels(si.channels))
    {
        Msg("! sound: %s: %u channels - the sound device can't play it", pName, si.channels);
        xr_delete(stream);
        return false;
    }

    m_data_info = {};

    m_data_info.samplesPerSec = si.sample_rate;
    m_data_info.channels = u16(si.channels);

    if (float32)
    {
        m_data_info.format = SoundFormat::Float32;
        m_data_info.bitsPerSample = 32;
    }
    else
    {
        m_data_info.format = SoundFormat::PCM;
        m_data_info.bitsPerSample = 16;
    }

    m_data_info.blockAlign = m_data_info.bitsPerSample / 8 * m_data_info.channels;
    m_data_info.avgBytesPerSec = m_data_info.samplesPerSec * m_data_info.blockAlign;
    m_data_info.bytesPerBuffer = sdef_target_block * m_data_info.avgBytesPerSec / 1000;

    // Курсоры эмиттера - u32 байт: 7.1 float 44.1 кГц - это ~48 минут.
    const u64 bytes_total = si.frames * m_data_info.blockAlign;
    if (bytes_total > u64(std::numeric_limits<u32>::max()))
    {
        Msg("! sound: %s: too long (%llu bytes of PCM, max 4 GB)", pName, (unsigned long long)bytes_total);
        xr_delete(stream);
        return false;
    }
    dwBytesTotal = u32(bytes_total);
    fTimeTotal = dwBytesTotal / float(m_data_info.avgBytesPerSec);

    // net199: параметры геймплея - спутник <имя>.ltx поверх ogg-комментария;
    // нет ни того ни другого - звук всё равно играет, с умолчаниями своего
    // типа (SoundRender_Params.h). net200: у WAV / FLAC / MP3 комментария нет.
    m_params = {};
    const std::string_view comment = stream->sdk_comment();
    if (!comment.empty())
    {
        if (!sound_params::parse_ogg_comment(comment.data(), comment.size(), m_params))
        {
#ifndef MASTER_GOLD
            Msg("~ sound: %s: ogg-comment is not an SDK one or is broken - ignored", pName);
#endif
        }
    }
    load_sidecar(pName, m_params);

    xr_delete(stream);
    return true;
}

// net200: файл звука по имени без расширения - первый существующий из
// .wav, .flac, .mp3, .ogg (sound_formats::extensions). Расширение в имени
// отбрасывается, как и раньше. Не нашёлся - в fn путь с .ogg (для лога).
static bool find_sound_file(string_path& fn, pcstr name, bool level_first)
{
    string_path N;
    xr_strcpy(N, name);
#ifdef XR_PLATFORM_WINDOWS
    xr_strlwr(N);
#endif
    if (strext(N))
        *strext(N) = 0;

    for (const std::string_view ext : sound_formats::extensions)
    {
        string16 e;
        xr_strcpy(e, ext.data());
        if (level_first && FS.exist(fn, "$level$", N, e))
            return true;
        if (FS.exist(fn, "$game_sounds$", N, e))
            return true;
    }
    FS.update_path(fn, "$game_sounds$", N);
    xr_strcat(fn, ".ogg");
    return false;
}

bool sound_file_exist(string_path& fn, pcstr name)
{
    return find_sound_file(fn, name, false);
}

bool CSoundRender_Source::load(pcstr name)
{
    xray::resources::LoadScope res_scope(xray::resources::Kind::sound, name); // net911 (RS1)
    string_path fn, N;
    xr_strcpy(N, name);
#ifdef XR_PLATFORM_WINDOWS
    xr_strlwr(N);
#endif

    if (strext(N))
        *strext(N) = 0;

    fname = N;

    if (!find_sound_file(fn, N, true))
    {
#ifndef MASTER_GOLD
        Msg("~ %s: Can't find sound '%s'", __FUNCTION__, name);
#endif
        res_scope.fail();
#ifdef _EDITOR
        FS.update_path(fn, "$game_sounds$", "$no_sound.ogg");
        if (!FS.exist(fn))
            return false;
#else
        return false;
#endif
    }

    const bool ok = LoadWave(fn);
    if (ok)
        res_scope.bytes(dwBytesTotal);
    else
        res_scope.fail();
    return ok;
}

void CSoundRender_Source::unload()
{
    fTimeTotal = 0.0f;
    dwBytesTotal = 0;
}
