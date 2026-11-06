#pragma once
// net200: декодеры miniaudio (WAV, FLAC, MP3) за узким интерфейсом.
// miniaudio.h включается только в SoundRender_Miniaudio.cpp - единице без
// PCH и без предупреждений; здесь - ни miniaudio, ни движка.
#include <cstddef>
#include <cstdint>

#include "SoundRender_Formats.h"

namespace sound_miniaudio
{
struct Decoder;

struct Info
{
    unsigned channels{};
    unsigned sample_rate{};
    std::uint64_t frames{}; // 0 - длина неизвестна
    sound_formats::Layout layout{};
};

// Декодер поверх памяти файла: память должна жить, пока жив декодер.
// float32 - кадры float [-1, 1], иначе s16. nullptr - не удалось, error -
// строка miniaudio.
[[nodiscard]] Decoder* open(const void* data, std::size_t size, sound_formats::Container container, bool float32,
    Info& info, const char*& error);
void close(Decoder* decoder);

// Возвращают число прочитанных кадров / успех.
std::uint64_t read(Decoder* decoder, void* frames, std::uint64_t count);
bool seek(Decoder* decoder, std::uint64_t frame);
std::uint64_t tell(Decoder* decoder);

// Версия, вшитая в сборку ("0.11.25").
[[nodiscard]] const char* version();
} // namespace sound_miniaudio
