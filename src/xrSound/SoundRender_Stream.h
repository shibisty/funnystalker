#pragma once
// net200: поток PCM из звукового файла. Раньше источник и эмиттер держали
// OggVorbis_File напрямую; теперь - этот интерфейс, за ним Vorbis (libvorbis)
// или WAV / FLAC / MP3 (miniaudio). Кадры выходят float или s16 (как решил
// источник) и уже в порядке каналов OpenAL (SoundRender_Formats.h).
#include "SoundRender_Formats.h"

#include <string_view>

class SoundStream
{
public:
    struct Info
    {
        u32 channels{};
        u32 sample_rate{};
        u64 frames{};
    };

    virtual ~SoundStream() = default;

    // Читает до count кадров в dest, возвращает сколько прочитано (0 - конец
    // или ошибка).
    virtual u32 read(void* dest, u32 count) = 0;
    virtual bool seek(u64 frame) = 0;
    [[nodiscard]] virtual u64 tell() = 0;

    // SDK-комментарий Vorbis (параметры звука); у остальных форматов нет.
    [[nodiscard]] virtual std::string_view sdk_comment() const { return {}; }

    [[nodiscard]] const Info& info() const { return m_info; }
    [[nodiscard]] bool float32() const { return m_float32; }
    [[nodiscard]] u32 frame_bytes() const { return m_info.channels * (m_float32 ? 4 : 2); }

protected:
    explicit SoundStream(bool float32) : m_float32(float32) {}

    Info m_info{};
    bool m_float32{};
};

// Открыть файл по полному пути. nullptr - файла нет, формат не узнан или
// каналов не 1/2/4/6/8 (в лог - почему). report - ещё и замечания о файле
// (при загрузке источника; эмиттер открывает поток молча). Удалять xr_delete.
[[nodiscard]] SoundStream* open_sound_stream(pcstr path, bool float32, bool report = false);
