#pragma once

// mm22 (doc/library_plan.md LW12d): картинка EXR - кадр в линейном свете, как его берут программы монтажа и цветокоррекции.
//
// Самое простое из того, что разрешает формат OpenEXR 2: одна часть, строки сверху вниз, без сжатия, каналы B, G, R половинной
// точности (каналы в файле - по алфавиту). От движка заголовок не зависит.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace xray::library
{
// rgba - по четыре числа половинной точности на точку, строка за строкой; четвёртое в файл не идёт.
inline std::vector<std::uint8_t> exr_file(const std::uint16_t* rgba, std::uint32_t width, std::uint32_t height)
{
    std::vector<std::uint8_t> out;
    const auto number = [&out](std::uint64_t v, int bytes) // младший байт первым
    {
        for (int k = 0; k < bytes; ++k)
            out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
    };
    const auto real = [&number](float v)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, 4);
        number(bits, 4);
    };
    const auto word = [&out](std::string_view s)
    {
        out.insert(out.end(), s.begin(), s.end());
        out.push_back(0);
    };
    const auto attribute = [&](std::string_view name, std::string_view type, std::uint32_t bytes)
    {
        word(name);
        word(type);
        number(bytes, 4);
    };
    const std::size_t line = std::size_t(width) * 3 * 2;
    out.reserve(512 + std::size_t(height) * (line + 16));
    number(20000630, 4); // знак формата
    number(2, 4);        // версия, без особых свойств
    attribute("channels", "chlist", 3 * 18 + 1);
    for (std::string_view channel : { "B", "G", "R" })
    {
        word(channel);
        number(1, 4); // половинная точность
        number(0, 4);
        number(1, 4); // каждая точка своя
        number(1, 4);
    }
    out.push_back(0);
    attribute("compression", "compression", 1);
    out.push_back(0);
    for (std::string_view window : { "dataWindow", "displayWindow" })
    {
        attribute(window, "box2i", 16);
        number(0, 4);
        number(0, 4);
        number(width - 1, 4);
        number(height - 1, 4);
    }
    attribute("lineOrder", "lineOrder", 1);
    out.push_back(0);
    attribute("pixelAspectRatio", "float", 4);
    real(1.f);
    attribute("screenWindowCenter", "v2f", 8);
    real(0.f);
    real(0.f);
    attribute("screenWindowWidth", "float", 4);
    real(1.f);
    out.push_back(0); // конец заголовка
    const std::uint64_t first = out.size() + std::uint64_t(height) * 8;
    for (std::uint32_t y = 0; y < height; ++y) // где какая строка
        number(first + std::uint64_t(y) * (line + 8), 8);
    for (std::uint32_t y = 0; y < height; ++y)
    {
        number(y, 4);
        number(line, 4);
        const std::uint16_t* from = rgba + std::size_t(y) * width * 4;
        for (int channel = 2; channel >= 0; --channel)
            for (std::uint32_t x = 0; x < width; ++x)
                number(from[std::size_t(x) * 4 + channel], 2);
    }
    return out;
}

// Половинная точность -> обычное число.
inline float half_number(std::uint16_t h)
{
    const std::uint32_t sign = std::uint32_t(h & 0x8000u) << 16, power = (h >> 10) & 31u, rest = h & 1023u;
    float v;
    if (power == 0)
    {
        v = static_cast<float>(rest) / 16777216.f; // 2^-24
        return sign ? -v : v;
    }
    const std::uint32_t bits = sign | (power == 31u ? 0x7F800000u : (power + 112u) << 23) | (rest << 13);
    std::memcpy(&v, &bits, 4);
    return v;
}
} // namespace xray::library
