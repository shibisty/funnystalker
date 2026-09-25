#pragma once

#include "SoundRender_Params.h" // net199

class SoundStream; // net200: SoundRender_Stream.h

enum class SoundFormat : u8
{
    Unknown,
    PCM,
    Float32,
};

struct SoundDataInfo
{
    SoundFormat format{};
    u16         channels{};       // number of channels (i.e. mono, stereo...)
    u32         samplesPerSec{};  // sample rate
    u32         avgBytesPerSec{}; // for buffer estimation
    u16         blockAlign{};     // block size of data
    u16         bitsPerSample{};  // number of bits per sample of mono data
    u32         bytesPerBuffer{}; // target buffer size
};


class XRSOUND_API CSoundRender_Source final : public CSound_source
{
    shared_str pname;
    shared_str fname;

    float fTimeTotal{};
    u32 dwBytesTotal{};

    SoundDataInfo m_data_info{};
    // net199: параметры геймплея из файла - спутник <имя>.ltx поверх
    // ogg-комментария; незаданные поля - умолчания по типу звука при запуске
    // (SoundRender_Params.h).
    sound_params::Params m_params{};

public:
    // net200: уже сказали в лог, что многоканальный звук просили как 3D.
    mutable bool m_warned_3d{};

private:
    bool LoadWave(pcstr name);

public:
    CSoundRender_Source() noexcept = default;
    ~CSoundRender_Source() override;

    CSoundRender_Source(const CSoundRender_Source&) = delete;
    CSoundRender_Source(CSoundRender_Source&&) noexcept = default;

    CSoundRender_Source& operator=(const CSoundRender_Source&) = delete;
    CSoundRender_Source& operator=(CSoundRender_Source&&) noexcept = default;

    bool load(pcstr name);
    void unload();

    // net200: поток декодера любого формата; nullptr - не открылся (тишина).
    SoundStream* open() const;
    void close(SoundStream*& stream) const;

    void decompress(void* dest, u32 byte_offset, u32 size, SoundStream* stream) const;

    [[nodiscard]] const auto& data_info() const { return m_data_info; }
    [[nodiscard]] const auto& params() const { return m_params; }

    [[nodiscard]] pcstr file_name() const override { return fname.c_str(); }

    [[nodiscard]] float length_sec() const override { return fTimeTotal; }
    [[nodiscard]] u32 bytes_total() const override { return dwBytesTotal; }

    [[nodiscard]] u16 channels_num() const override { return data_info().channels; }
    [[nodiscard]] u32 game_type() const override { return m_params.game_type.value_or(0); }
};
