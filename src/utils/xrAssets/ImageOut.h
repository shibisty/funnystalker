#pragma once
// net387 (B3.4.3): PNG без сжатия (deflate «stored») - для миниатюр в отчёте инструмента и SDK.
// Только стандартная библиотека.
#include "LevelSource.h"

#include <string>
#include <vector>

namespace xray::assets
{
std::vector<u8> encode_png_rgba(u32 width, u32 height, const u8* rgba);
std::string base64(const std::vector<u8>& bytes);
// net390: zlib (deflate с фиксированными кодами Хаффмана, LZ77 по хешу) - маски и картинки отчётов.
std::vector<u8> zlib_compress(const std::vector<u8>& raw);
// net390: PNG с палитрой (8 бит на пиксель, до 256 цветов 0xRRGGBB), сжатый.
std::vector<u8> encode_png_indexed(u32 width, u32 height, const u8* pixels, const std::vector<u32>& palette);
// Уменьшение вдвое (среднее 2x2), пока большая сторона > max_side: у части текстур нет мипов.
void shrink_rgba(u32& width, u32& height, std::vector<u8>& rgba, u32 max_side);
} // namespace xray::assets
