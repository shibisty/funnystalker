#pragma once
// mm9 (doc/library_plan.md LW3e): текстуры мира библиотеки для рендера.
//
// Декомпилятор кладёт текстуры как есть: DDS со сжатием блоками (DXT1, DXT5, BC7), размером до предела набора (до
// 4096) и часто с одним уровнем. Рендеру нужна картинка не больше заданной стороны, с полной цепочкой уровней и в
// одном из немногих форматов, чтобы текстуры одного размера лежали слоями одного массива. make_texture делает это на
// процессоре, в потоке чтения: блоки исходного уровня раскрываются сразу в уменьшенном виде (при уменьшении в 8 раз
// и больше читается не каждый блок), уровни строятся усреднением 2 x 2 (цвет - с весом по альфе), результат сжимается
// в BC1 (без альфы) или BC3. Файл, в котором нужные уровни уже есть (mm10: их пишет декомпилятор), идёт без всего
// этого - блоками как есть. TextureArrays раздаёт слои массивов.
//
// Только стандартная библиотека. Таблицы BC7 сняты с эталонного декодера пробными блоками; декодеры сверены с ним
// на случайных блоках всех режимов; в тесте движка - готовые образцы (library_texture_test_data.h).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xray::library
{
enum TextureFormat : int
{
    TEX_NONE = 0,
    TEX_BC1 = 1,
    TEX_BC3 = 3,
    TEX_BC5 = 5, // mm21: два числа на точку - наклон нормали (карты рельефа)
    TEX_BC7 = 7,
};

struct Rgba
{
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
};

// Байт в уровне w x h блочного формата.
inline std::size_t bc_bytes(int format, std::uint32_t w, std::uint32_t h)
{
    return static_cast<std::size_t>((w + 3) / 4) * ((h + 3) / 4) * (format == TEX_BC1 ? 8u : 16u);
}

// ---------------------------------------------------------------------------------------------- файл DDS
struct DdsInfo
{
    int format = TEX_NONE;
    std::uint32_t width = 0, height = 0, mips = 0; // уровней, которые целиком есть в файле
    std::size_t data = 0;                          // где начинается уровень 0
};

// Заголовок DDS плоской текстуры в BC1 / BC3 / BC5 / BC7. false - не DDS, другой формат, куб или объём, обрезанный файл.
inline bool read_dds(const std::uint8_t* file, std::size_t size, DdsInfo& out)
{
    out = DdsInfo();
    if (!file || size < 128 || std::memcmp(file, "DDS ", 4) != 0)
        return false;
    const auto u32 = [file](std::size_t at)
    {
        return static_cast<std::uint32_t>(file[at]) |
            (static_cast<std::uint32_t>(file[at + 1]) << 8) |
            (static_cast<std::uint32_t>(file[at + 2]) << 16) |
            (static_cast<std::uint32_t>(file[at + 3]) << 24);
    };
    if (u32(4) != 124 || !(u32(80) & 4u)) // размер заголовка; формат задан кодом FourCC
        return false;
    if (u32(112) & 0x00200000u || u32(112) & 0x0000FE00u) // объём, куб
        return false;
    out.height = u32(12);
    out.width = u32(16);
    out.data = 128;
    std::uint32_t mips = (std::max<std::uint32_t>)(1u, u32(28));
    if (std::memcmp(file + 84, "DXT1", 4) == 0)
        out.format = TEX_BC1;
    else if (std::memcmp(file + 84, "DXT5", 4) == 0)
        out.format = TEX_BC3;
    else if (std::memcmp(file + 84, "ATI2", 4) == 0 || std::memcmp(file + 84, "BC5U", 4) == 0)
        out.format = TEX_BC5;
    else if (std::memcmp(file + 84, "DX10", 4) == 0)
    {
        if (size < 148)
            return false;
        const std::uint32_t dxgi = u32(128);
        out.format = (dxgi == 71 || dxgi == 72) ? TEX_BC1 : (dxgi == 77 || dxgi == 78) ? TEX_BC3 : (dxgi == 82 || dxgi == 83) ? TEX_BC5 : (dxgi == 98 || dxgi == 99) ? TEX_BC7 : TEX_NONE;
        if (u32(132) != 3 || u32(140) > 1) // плоская, не массив
            return false;
        out.data = 148;
    }
    if (out.format == TEX_NONE || !out.width || !out.height || out.width > 16384 || out.height > 16384)
        return false;
    std::size_t at = out.data;
    for (std::uint32_t m = 0; m < mips; ++m)
    {
        const std::size_t bytes = bc_bytes(out.format, (std::max)(1u, out.width >> m), (std::max)(1u, out.height >> m));
        if (at + bytes > size)
            break;
        at += bytes;
        ++out.mips;
        if ((out.width >> m) <= 1 && (out.height >> m) <= 1)
            break;
    }
    return out.mips > 0;
}

// ---------------------------------------------------------------------------------------------- блоки -> точки
namespace bc
{
inline void color565(std::uint32_t c, Rgba& out)
{
    const std::uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    out.r = static_cast<std::uint8_t>((r << 3) | (r >> 2));
    out.g = static_cast<std::uint8_t>((g << 2) | (g >> 4));
    out.b = static_cast<std::uint8_t>((b << 3) | (b >> 2));
    out.a = 255;
}

// Цветная часть BC1 / BC3 (8 байт). four - всегда четыре цвета (BC3); у BC1 при c0 <= c1 четвёртый - прозрачный.
inline void decode_color(const std::uint8_t* s, Rgba out[16], bool four)
{
    const std::uint32_t c0 = static_cast<std::uint32_t>(s[0]) | (static_cast<std::uint32_t>(s[1]) << 8);
    const std::uint32_t c1 = static_cast<std::uint32_t>(s[2]) | (static_cast<std::uint32_t>(s[3]) << 8);
    Rgba p[4];
    color565(c0, p[0]);
    color565(c1, p[1]);
    if (four || c0 > c1)
    {
        p[2].r = static_cast<std::uint8_t>((2 * p[0].r + p[1].r + 1) / 3);
        p[2].g = static_cast<std::uint8_t>((2 * p[0].g + p[1].g + 1) / 3);
        p[2].b = static_cast<std::uint8_t>((2 * p[0].b + p[1].b + 1) / 3);
        p[3].r = static_cast<std::uint8_t>((p[0].r + 2 * p[1].r + 1) / 3);
        p[3].g = static_cast<std::uint8_t>((p[0].g + 2 * p[1].g + 1) / 3);
        p[3].b = static_cast<std::uint8_t>((p[0].b + 2 * p[1].b + 1) / 3);
    }
    else
    {
        p[2].r = static_cast<std::uint8_t>((p[0].r + p[1].r) / 2);
        p[2].g = static_cast<std::uint8_t>((p[0].g + p[1].g) / 2);
        p[2].b = static_cast<std::uint8_t>((p[0].b + p[1].b) / 2);
        p[3].r = p[3].g = p[3].b = p[3].a = 0;
    }
    const std::uint32_t idx = static_cast<std::uint32_t>(s[4]) |
        (static_cast<std::uint32_t>(s[5]) << 8) |
        (static_cast<std::uint32_t>(s[6]) << 16) |
        (static_cast<std::uint32_t>(s[7]) << 24);
    for (int i = 0; i < 16; ++i)
        out[i] = p[(idx >> (2 * i)) & 3u];
}

// Альфа BC3 (8 байт): два опорных значения и 16 индексов по 3 бита.
inline void decode_alpha(const std::uint8_t* s, Rgba out[16])
{
    std::uint32_t a[8];
    a[0] = s[0];
    a[1] = s[1];
    if (a[0] > a[1])
        for (std::uint32_t k = 1; k < 7; ++k)
            a[k + 1] = ((7 - k) * a[0] + k * a[1] + 3) / 7;
    else
    {
        for (std::uint32_t k = 1; k < 5; ++k)
            a[k + 1] = ((5 - k) * a[0] + k * a[1] + 2) / 5;
        a[6] = 0;
        a[7] = 255;
    }
    std::uint64_t idx = 0;
    for (int k = 0; k < 6; ++k)
        idx |= static_cast<std::uint64_t>(s[2 + k]) << (8 * k);
    for (int i = 0; i < 16; ++i)
        out[i].a = static_cast<std::uint8_t>(a[(idx >> (3 * i)) & 7u]);
}

// 2 области: бит i - область точки i
inline constexpr std::uint16_t kBc7Part2[64] = {
    0xCCCC,
    0x8888,
    0xEEEE,
    0xECC8,
    0xC880,
    0xFEEC,
    0xFEC8,
    0xEC80,
    0xC800,
    0xFFEC,
    0xFE80,
    0xE800,
    0xFFE8,
    0xFF00,
    0xFFF0,
    0xF000,
    0xF710,
    0x008E,
    0x7100,
    0x08CE,
    0x008C,
    0x7310,
    0x3100,
    0x8CCE,
    0x088C,
    0x3110,
    0x6666,
    0x366C,
    0x17E8,
    0x0FF0,
    0x718E,
    0x399C,
    0xAAAA,
    0xF0F0,
    0x5A5A,
    0x33CC,
    0x3C3C,
    0x55AA,
    0x9696,
    0xA55A,
    0x73CE,
    0x13C8,
    0x324C,
    0x3BDC,
    0x6996,
    0xC33C,
    0x9966,
    0x0660,
    0x0272,
    0x04E4,
    0x4E40,
    0x2720,
    0xC936,
    0x936C,
    0x39C6,
    0x639C,
    0x9336,
    0x9CC6,
    0x817E,
    0xE718,
    0xCCF0,
    0x0FCC,
    0x7744,
    0xEE22,
};
// 3 области: два бита на точку
inline constexpr std::uint32_t kBc7Part3[64] = {
    0xAA685050,
    0x6A5A5040,
    0x5A5A4200,
    0x5450A0A8,
    0xA5A50000,
    0xA0A05050,
    0x5555A0A0,
    0x5A5A5050,
    0xAA550000,
    0xAA555500,
    0xAAAA5500,
    0x90909090,
    0x94949494,
    0xA4A4A4A4,
    0xA9A59450,
    0x2A0A4250,
    0xA5945040,
    0x0A425054,
    0xA5A5A500,
    0x55A0A0A0,
    0xA8A85454,
    0x6A6A4040,
    0xA4A45000,
    0x1A1A0500,
    0x0050A4A4,
    0xAAA59090,
    0x14696914,
    0x69691400,
    0xA08585A0,
    0xAA821414,
    0x50A4A450,
    0x6A5A0200,
    0xA9A58000,
    0x5090A0A8,
    0xA8A09050,
    0x24242424,
    0x00AA5500,
    0x24924924,
    0x24499224,
    0x50A50A50,
    0x500AA550,
    0xAAAA4444,
    0x66660000,
    0xA5A0A5A0,
    0x50A050A0,
    0x69286928,
    0x44AAAA44,
    0x66666600,
    0xAA444444,
    0x54A854A8,
    0x95809580,
    0x96969600,
    0xA85454A8,
    0x80959580,
    0xAA141414,
    0x96960000,
    0xAAAA1414,
    0xA05050A0,
    0xA0A5A5A0,
    0x96000000,
    0x40804080,
    0xA9A8A9A8,
    0xAAAAAA44,
    0x2A4A5254,
};
// точки с индексом на бит короче (первая точка области 0 - всегда 0)
inline constexpr std::uint8_t kBc7Anchor2[64] = {
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    2,
    8,
    2,
    2,
    8,
    8,
    15,
    2,
    8,
    2,
    2,
    8,
    8,
    2,
    2,
    15,
    15,
    6,
    8,
    2,
    8,
    15,
    15,
    2,
    8,
    2,
    2,
    2,
    15,
    15,
    6,
    6,
    2,
    6,
    8,
    15,
    15,
    2,
    2,
    15,
    15,
    15,
    15,
    15,
    2,
    2,
    15,
};
inline constexpr std::uint8_t kBc7Anchor3a[64] = {
    3,
    3,
    15,
    15,
    8,
    3,
    15,
    15,
    8,
    8,
    6,
    6,
    6,
    5,
    3,
    3,
    3,
    3,
    8,
    15,
    3,
    3,
    6,
    10,
    5,
    8,
    8,
    6,
    8,
    5,
    15,
    15,
    8,
    15,
    3,
    5,
    6,
    10,
    8,
    15,
    15,
    3,
    15,
    5,
    15,
    15,
    15,
    15,
    3,
    15,
    5,
    5,
    5,
    8,
    5,
    10,
    5,
    10,
    8,
    13,
    15,
    12,
    3,
    3,
};
inline constexpr std::uint8_t kBc7Anchor3b[64] = {
    15,
    8,
    8,
    3,
    15,
    15,
    3,
    8,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    8,
    15,
    8,
    15,
    3,
    15,
    8,
    15,
    8,
    3,
    15,
    6,
    10,
    15,
    15,
    10,
    8,
    15,
    3,
    15,
    10,
    10,
    8,
    9,
    10,
    6,
    15,
    8,
    15,
    3,
    6,
    6,
    8,
    15,
    3,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    15,
    3,
    15,
    15,
    8,
};

inline constexpr std::uint8_t kBc7Weight2[4] = { 0, 21, 43, 64 };
inline constexpr std::uint8_t kBc7Weight3[8] = { 0, 9, 18, 27, 37, 46, 55, 64 };
inline constexpr std::uint8_t kBc7Weight4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };

struct Bc7Mode
{
    std::uint8_t subsets, partition_bits, rotation_bits, select_bit, color_bits, alpha_bits, endpoint_pbits, shared_pbits, index_bits, index2_bits;
};

inline constexpr Bc7Mode kBc7Modes[8] = {
    { 3, 4, 0, 0, 4, 0, 1, 0, 3, 0 },
    { 2, 6, 0, 0, 6, 0, 0, 1, 3, 0 },
    { 3, 6, 0, 0, 5, 0, 0, 0, 2, 0 },
    { 2, 6, 0, 0, 7, 0, 1, 0, 2, 0 },
    { 1, 0, 2, 1, 5, 6, 0, 0, 2, 3 },
    { 1, 0, 2, 0, 7, 8, 0, 0, 2, 2 },
    { 1, 0, 0, 0, 7, 7, 1, 0, 4, 0 },
    { 2, 6, 0, 0, 5, 5, 1, 0, 2, 0 },
};

struct BitReader // 128 бит блока, младшие вперёд
{
    std::uint64_t lo = 0, hi = 0;
    unsigned at = 0;

    BitReader(const std::uint8_t* data, unsigned from) : at(from)
    {
        for (unsigned k = 0; k < 8; ++k)
        {
            lo |= static_cast<std::uint64_t>(data[k]) << (8 * k);
            hi |= static_cast<std::uint64_t>(data[8 + k]) << (8 * k);
        }
    }

    std::uint32_t get(unsigned bits) // до 8 бит за раз
    {
        if (!bits)
            return 0;
        std::uint64_t v;
        if (at >= 128)
            v = 0;
        else if (at >= 64)
            v = hi >> (at - 64);
        else
            v = (lo >> at) | (at ? hi << (64 - at) : 0);
        at += bits;
        return static_cast<std::uint32_t>(v & ((1ull << bits) - 1));
    }
};

inline std::uint8_t bc7_weight(unsigned bits, std::uint32_t index)
{
    return bits == 2 ? kBc7Weight2[index & 3u] : bits == 3 ? kBc7Weight3[index & 7u] : kBc7Weight4[index & 15u];
}

inline std::uint8_t bc7_mix(std::uint32_t e0, std::uint32_t e1, std::uint32_t w)
{
    return static_cast<std::uint8_t>(((64u - w) * e0 + w * e1 + 32u) >> 6);
}

// Блок BC7 (16 байт) -> 16 точек.
inline void decode_bc7(const std::uint8_t* s, Rgba out[16])
{
    unsigned mode = 0;
    while (mode < 8 && !((s[0] >> mode) & 1u))
        ++mode;
    if (mode == 8) // запрещённый блок - прозрачный чёрный
    {
        for (int i = 0; i < 16; ++i)
            out[i] = Rgba{ 0, 0, 0, 0 };
        return;
    }
    const Bc7Mode& m = kBc7Modes[mode];
    BitReader bits(s, mode + 1);
    const std::uint32_t partition = bits.get(m.partition_bits);
    const std::uint32_t rotation = bits.get(m.rotation_bits);
    const std::uint32_t select = bits.get(m.select_bit);
    const unsigned ends = m.subsets * 2u;
    std::uint32_t e[6][4];
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned k = 0; k < ends; ++k)
            e[k][c] = bits.get(m.color_bits);
    for (unsigned k = 0; k < ends; ++k)
        e[k][3] = m.alpha_bits ? bits.get(m.alpha_bits) : 255u;
    unsigned color_bits = m.color_bits, alpha_bits = m.alpha_bits;
    if (m.endpoint_pbits || m.shared_pbits)
    {
        std::uint32_t p[6] = { 0, 0, 0, 0, 0, 0 };
        if (m.endpoint_pbits)
            for (unsigned k = 0; k < ends; ++k)
                p[k] = bits.get(1);
        else
            for (unsigned k = 0; k < m.subsets; ++k)
                p[2 * k] = p[2 * k + 1] = bits.get(1);
        for (unsigned k = 0; k < ends; ++k)
        {
            for (unsigned c = 0; c < 3; ++c)
                e[k][c] = (e[k][c] << 1) | p[k];
            if (alpha_bits)
                e[k][3] = (e[k][3] << 1) | p[k];
        }
        ++color_bits;
        if (alpha_bits)
            ++alpha_bits;
    }
    for (unsigned k = 0; k < ends; ++k) // до восьми бит: старшие биты повторяются снизу
    {
        for (unsigned c = 0; c < 3; ++c)
            e[k][c] = ((e[k][c] << (8 - color_bits)) | (e[k][c] >> (2 * color_bits - 8))) & 255u;
        if (alpha_bits)
            e[k][3] = ((e[k][3] << (8 - alpha_bits)) | (e[k][3] >> (2 * alpha_bits - 8))) & 255u;
    }
    std::uint8_t subset[16];
    unsigned anchor[3] = { 0, 99, 99 };
    for (unsigned i = 0; i < 16; ++i)
        subset[i] = m.subsets == 1 ? 0 :
            m.subsets == 2         ? static_cast<std::uint8_t>((kBc7Part2[partition] >> i) & 1u) :
                                     static_cast<std::uint8_t>((kBc7Part3[partition] >> (2 * i)) & 3u);
    if (m.subsets == 2)
        anchor[1] = kBc7Anchor2[partition];
    else if (m.subsets == 3)
    {
        anchor[1] = kBc7Anchor3a[partition];
        anchor[2] = kBc7Anchor3b[partition];
    }
    std::uint32_t i1[16], i2[16];
    for (unsigned i = 0; i < 16; ++i)
    {
        const bool short_one = i == anchor[0] || i == anchor[1] || i == anchor[2];
        i1[i] = bits.get(m.index_bits - (short_one ? 1u : 0u));
    }
    for (unsigned i = 0; i < 16; ++i)
        i2[i] = m.index2_bits ? bits.get(m.index2_bits - (i == 0 ? 1u : 0u)) : 0u;
    for (unsigned i = 0; i < 16; ++i)
    {
        const std::uint32_t* e0 = e[2 * subset[i]];
        const std::uint32_t* e1 = e[2 * subset[i] + 1];
        std::uint32_t wc, wa;
        if (!m.index2_bits)
            wc = wa = bc7_weight(m.index_bits, i1[i]);
        else if (select) // режим 4: цвету - длинные индексы, альфе - короткие
        {
            wc = bc7_weight(m.index2_bits, i2[i]);
            wa = bc7_weight(m.index_bits, i1[i]);
        }
        else
        {
            wc = bc7_weight(m.index_bits, i1[i]);
            wa = bc7_weight(m.index2_bits, i2[i]);
        }
        Rgba px;
        px.r = bc7_mix(e0[0], e1[0], wc);
        px.g = bc7_mix(e0[1], e1[1], wc);
        px.b = bc7_mix(e0[2], e1[2], wc);
        px.a = m.alpha_bits ? bc7_mix(e0[3], e1[3], wa) : 255;
        if (rotation == 1)
            std::swap(px.a, px.r);
        else if (rotation == 2)
            std::swap(px.a, px.g);
        else if (rotation == 3)
            std::swap(px.a, px.b);
        out[i] = px;
    }
}

inline void decode_block(int format, const std::uint8_t* s, Rgba out[16])
{
    if (format == TEX_BC1)
        decode_color(s, out, false);
    else if (format == TEX_BC3)
    {
        decode_color(s + 8, out, true);
        decode_alpha(s, out);
    }
    else if (format == TEX_BC5) // mm21: две половины вида «альфа BC3»: красный и зелёный
    {
        Rgba half[16];
        decode_alpha(s, half);
        for (int i = 0; i < 16; ++i)
        {
            out[i] = Rgba();
            out[i].r = half[i].a;
        }
        decode_alpha(s + 8, half);
        for (int i = 0; i < 16; ++i)
            out[i].g = half[i].a;
    }
    else
        decode_bc7(s, out);
}

// ---------------------------------------------------------------------------------------------- точки -> блоки
inline std::uint32_t to565(int r, int g, int b)
{
    const auto q = [](int v, int levels)
    {
        return static_cast<std::uint32_t>((std::clamp(v, 0, 255) * levels + 127) / 255);
    };
    return (q(r, 31) << 11) | (q(g, 63) << 5) | q(b, 31);
}

// Цветная часть: концы - углы ящика цветов блока (чуть внутрь), индексы - ближайший из четырёх цветов. Какая из
// диагоналей ящика: канал, который меняется в блоке навстречу самому широкому, берётся наоборот.
inline void encode_color(const Rgba px[16], std::uint8_t* out)
{
    int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 }, sum[3] = { 0, 0, 0 };
    for (int i = 0; i < 16; ++i)
    {
        const int c[3] = { px[i].r, px[i].g, px[i].b };
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = (std::min)(lo[k], c[k]);
            hi[k] = (std::max)(hi[k], c[k]);
            sum[k] += c[k];
        }
    }
    int wide = 0;
    for (int k = 1; k < 3; ++k)
        if (hi[k] - lo[k] > hi[wide] - lo[wide])
            wide = k;
    int against[3] = { 0, 0, 0 };
    for (int i = 0; i < 16; ++i)
    {
        const int c[3] = { px[i].r, px[i].g, px[i].b };
        for (int k = 0; k < 3; ++k)
            against[k] += (c[wide] * 16 - sum[wide]) * (c[k] * 16 - sum[k]); // до 16 x 4080 x 4080 - в int помещается
    }
    for (int k = 0; k < 3; ++k)
    {
        const int inset = (hi[k] - lo[k]) / 16;
        lo[k] += inset;
        hi[k] -= inset;
        if (k != wide && against[k] < 0)
            std::swap(lo[k], hi[k]);
    }
    std::uint32_t c0 = to565(hi[0], hi[1], hi[2]), c1 = to565(lo[0], lo[1], lo[2]);
    if (c0 < c1)
        std::swap(c0, c1);
    std::uint32_t idx = 0;
    if (c0 != c1)
    {
        Rgba p[4];
        color565(c0, p[0]);
        color565(c1, p[1]);
        p[2].r = static_cast<std::uint8_t>((2 * p[0].r + p[1].r + 1) / 3);
        p[2].g = static_cast<std::uint8_t>((2 * p[0].g + p[1].g + 1) / 3);
        p[2].b = static_cast<std::uint8_t>((2 * p[0].b + p[1].b + 1) / 3);
        p[3].r = static_cast<std::uint8_t>((p[0].r + 2 * p[1].r + 1) / 3);
        p[3].g = static_cast<std::uint8_t>((p[0].g + 2 * p[1].g + 1) / 3);
        p[3].b = static_cast<std::uint8_t>((p[0].b + 2 * p[1].b + 1) / 3);
        for (int i = 0; i < 16; ++i)
        {
            int best = 0, best_d = 1 << 30;
            for (int k = 0; k < 4; ++k)
            {
                const int dr = px[i].r - p[k].r, dg = px[i].g - p[k].g, db = px[i].b - p[k].b;
                const int d = dr * dr + dg * dg + db * db;
                if (d < best_d)
                {
                    best_d = d;
                    best = k;
                }
            }
            idx |= static_cast<std::uint32_t>(best) << (2 * i);
        }
    }
    out[0] = static_cast<std::uint8_t>(c0);
    out[1] = static_cast<std::uint8_t>(c0 >> 8);
    out[2] = static_cast<std::uint8_t>(c1);
    out[3] = static_cast<std::uint8_t>(c1 >> 8);
    for (int k = 0; k < 4; ++k)
        out[4 + k] = static_cast<std::uint8_t>(idx >> (8 * k));
}

// Альфа BC3: концы - наибольшее и наименьшее значение, восемь ступеней.
inline void encode_alpha(const Rgba px[16], std::uint8_t* out)
{
    std::uint32_t lo = 255, hi = 0;
    for (int i = 0; i < 16; ++i)
    {
        lo = (std::min<std::uint32_t>)(lo, px[i].a);
        hi = (std::max<std::uint32_t>)(hi, px[i].a);
    }
    std::uint64_t idx = 0;
    if (hi != lo)
    {
        std::uint32_t a[8];
        a[0] = hi;
        a[1] = lo;
        for (std::uint32_t k = 1; k < 7; ++k)
            a[k + 1] = ((7 - k) * hi + k * lo + 3) / 7;
        for (int i = 0; i < 16; ++i)
        {
            std::uint32_t best = 0, best_d = 1000;
            for (std::uint32_t k = 0; k < 8; ++k)
            {
                const std::uint32_t d = a[k] > px[i].a ? a[k] - px[i].a : px[i].a - a[k];
                if (d < best_d)
                {
                    best_d = d;
                    best = k;
                }
            }
            idx |= static_cast<std::uint64_t>(best) << (3 * i);
        }
    }
    out[0] = static_cast<std::uint8_t>(hi);
    out[1] = static_cast<std::uint8_t>(lo);
    for (int k = 0; k < 6; ++k)
        out[2 + k] = static_cast<std::uint8_t>(idx >> (8 * k));
}
} // namespace bc

// ---------------------------------------------------------------------------------------------- картинка рендеру
struct TextureImage
{
    int format = TEX_NONE; // TEX_BC1, TEX_BC3 или TEX_BC5; TEX_BC7 - когда уровни взяты из файла как есть
    std::uint32_t width = 0, height = 0;
    bool alpha = false;
    std::uint32_t full = 0; // mm24: наибольшая сторона картинки в файле - крупнее этого её не бывает
    std::vector<std::vector<std::uint8_t>> mips; // блоки уровней, от большого к малому

    std::uint64_t bytes() const
    {
        std::uint64_t n = 0;
        for (const std::vector<std::uint8_t>& m : mips)
            n += m.size();
        return n;
    }
};

// Уровень точек -> блоки формата (w и h кратны 4).
inline void encode_level(int format, const std::vector<Rgba>& px, std::uint32_t w, std::uint32_t h, std::vector<std::uint8_t>& out)
{
    const std::uint32_t bw = w / 4, bh = h / 4;
    const std::size_t block = format == TEX_BC1 ? 8 : 16;
    out.assign(static_cast<std::size_t>(bw) * bh * block, 0);
    Rgba cell[16];
    for (std::uint32_t by = 0; by < bh; ++by)
        for (std::uint32_t bx = 0; bx < bw; ++bx)
        {
            for (std::uint32_t y = 0; y < 4; ++y)
                for (std::uint32_t x = 0; x < 4; ++x)
                    cell[y * 4 + x] = px[static_cast<std::size_t>(by * 4 + y) * w + bx * 4 + x];
            std::uint8_t* dst = out.data() + (static_cast<std::size_t>(by) * bw + bx) * block;
            if (format == TEX_BC1)
                bc::encode_color(cell, dst);
            else if (format == TEX_BC5)
            {
                Rgba half[16];
                for (int i = 0; i < 16; ++i)
                    half[i].a = cell[i].r;
                bc::encode_alpha(half, dst);
                for (int i = 0; i < 16; ++i)
                    half[i].a = cell[i].g;
                bc::encode_alpha(half, dst + 8);
            }
            else
            {
                bc::encode_alpha(cell, dst);
                bc::encode_color(cell, dst + 8);
            }
        }
}

// Вдвое меньший уровень: среднее 2 x 2, цвет - с весом по альфе (прозрачные точки не красят край).
inline void halve(const std::vector<Rgba>& src, std::uint32_t w, std::uint32_t h, std::vector<Rgba>& dst)
{
    const std::uint32_t ow = w / 2, oh = h / 2;
    dst.resize(static_cast<std::size_t>(ow) * oh);
    for (std::uint32_t y = 0; y < oh; ++y)
        for (std::uint32_t x = 0; x < ow; ++x)
        {
            std::uint32_t r = 0, g = 0, b = 0, a = 0, pr = 0, pg = 0, pb = 0;
            for (std::uint32_t k = 0; k < 4; ++k)
            {
                const Rgba& p = src[static_cast<std::size_t>(y * 2 + (k >> 1)) * w + x * 2 + (k & 1u)];
                r += static_cast<std::uint32_t>(p.r) * p.a;
                g += static_cast<std::uint32_t>(p.g) * p.a;
                b += static_cast<std::uint32_t>(p.b) * p.a;
                a += p.a;
                pr += p.r;
                pg += p.g;
                pb += p.b;
            }
            Rgba& o = dst[static_cast<std::size_t>(y) * ow + x];
            if (a)
            {
                o.r = static_cast<std::uint8_t>((r + a / 2) / a);
                o.g = static_cast<std::uint8_t>((g + a / 2) / a);
                o.b = static_cast<std::uint8_t>((b + a / 2) / a);
            }
            else
            {
                o.r = static_cast<std::uint8_t>((pr + 2) / 4);
                o.g = static_cast<std::uint8_t>((pg + 2) / 4);
                o.b = static_cast<std::uint8_t>((pb + 2) / 4);
            }
            o.a = static_cast<std::uint8_t>((a + 2) / 4);
        }
}

// Уровень файла -> точки, уменьшенные в reduce раз (1, 2, 4, 8, 16...): при 1 - все точки блоков, при 2 - среднее
// четвертей блока, при 4 - среднее блока, дальше - среднее каждого (reduce / 4)-го блока по каждой оси.
inline void decode_reduced(int format, const std::uint8_t* data, std::uint32_t w, std::uint32_t h, std::uint32_t reduce, std::vector<Rgba>& out,
    std::uint32_t& ow, std::uint32_t& oh)
{
    const std::uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
    const std::size_t block = format == TEX_BC1 ? 8 : 16;
    const std::uint32_t step = reduce >= 8 ? reduce / 4 : 1, per = reduce == 1 ? 4 : reduce == 2 ? 2 : 1;
    const std::uint32_t nx = (std::max)(1u, bw / step), ny = (std::max)(1u, bh / step);
    ow = nx * per;
    oh = ny * per;
    out.assign(static_cast<std::size_t>(ow) * oh, Rgba());
    Rgba cell[16];
    for (std::uint32_t y = 0; y < ny; ++y)
        for (std::uint32_t x = 0; x < nx; ++x)
        {
            const std::uint32_t bx = (std::min)(bw - 1, x * step + step / 2), by = (std::min)(bh - 1, y * step + step / 2);
            bc::decode_block(format, data + (static_cast<std::size_t>(by) * bw + bx) * block, cell);
            if (per == 4)
            {
                for (std::uint32_t k = 0; k < 16; ++k)
                    out[static_cast<std::size_t>(y * 4 + (k >> 2)) * ow + x * 4 + (k & 3u)] = cell[k];
                continue;
            }
            for (std::uint32_t q = 0; q < per * per; ++q) // per 2: четверти блока; per 1: блок целиком
            {
                const std::uint32_t qx = q % per, qy = q / per, span = 4 / per;
                std::uint32_t r = 0, g = 0, b = 0, a = 0, pr = 0, pg = 0, pb = 0;
                for (std::uint32_t v = 0; v < span; ++v)
                    for (std::uint32_t u = 0; u < span; ++u)
                    {
                        const Rgba& p = cell[(qy * span + v) * 4 + qx * span + u];
                        r += static_cast<std::uint32_t>(p.r) * p.a;
                        g += static_cast<std::uint32_t>(p.g) * p.a;
                        b += static_cast<std::uint32_t>(p.b) * p.a;
                        a += p.a;
                        pr += p.r;
                        pg += p.g;
                        pb += p.b;
                    }
                const std::uint32_t n = span * span;
                Rgba& o = out[static_cast<std::size_t>(y * per + qy) * ow + x * per + qx];
                if (a)
                {
                    o.r = static_cast<std::uint8_t>((r + a / 2) / a);
                    o.g = static_cast<std::uint8_t>((g + a / 2) / a);
                    o.b = static_cast<std::uint8_t>((b + a / 2) / a);
                }
                else
                {
                    o.r = static_cast<std::uint8_t>((pr + n / 2) / n);
                    o.g = static_cast<std::uint8_t>((pg + n / 2) / n);
                    o.b = static_cast<std::uint8_t>((pb + n / 2) / n);
                }
                o.a = static_cast<std::uint8_t>((a + n / 2) / n);
            }
        }
}

// Растянуть до размеров, кратных 4 (и не меньше 4), повторяя край.
inline void pad4(std::vector<Rgba>& px, std::uint32_t& w, std::uint32_t& h)
{
    const std::uint32_t nw = (std::max)(4u, (w + 3) / 4 * 4), nh = (std::max)(4u, (h + 3) / 4 * 4);
    if (nw == w && nh == h)
        return;
    std::vector<Rgba> out(static_cast<std::size_t>(nw) * nh);
    for (std::uint32_t y = 0; y < nh; ++y)
        for (std::uint32_t x = 0; x < nw; ++x)
            out[static_cast<std::size_t>(y) * nw + x] = px[static_cast<std::size_t>((std::min)(y, h - 1)) * w + (std::min)(x, w - 1)];
    px.swap(out);
    w = nw;
    h = nh;
}

// Доля точек уровня, которые проходят вырезание по альфе с порогом ref, если альфу умножить на scale.
inline double alpha_coverage(const std::vector<Rgba>& px, std::uint32_t ref, double scale)
{
    if (px.empty())
        return 0.0;
    std::size_t n = 0;
    for (const Rgba& p : px)
        n += static_cast<double>(p.a) * scale >= static_cast<double>(ref) ? 1u : 0u;
    return static_cast<double>(n) / static_cast<double>(px.size());
}

// Мелкие уровни вырезаемой текстуры меняют густоту: альфа усредняется и уходит под порог (листва издали - голые
// ветки) или, наоборот, вся оказывается над ним (сплошные пятна). Альфа уровня умножается на наименьшее число
// (от 1/16 до 16), при котором вырезание оставляет не меньше точек, чем на уровне 0.
inline void keep_coverage(std::vector<Rgba>& px, std::uint32_t ref, double want)
{
    if (want <= 0.0)
        return;
    double lo = 1.0 / 16.0, hi = 16.0;
    if (alpha_coverage(px, ref, hi) >= want) // иначе и наибольшего мало (у уровня почти нет альфы) - сколько можем
        for (int k = 0; k < 16; ++k)
        {
            const double mid = std::sqrt(lo * hi);
            (alpha_coverage(px, ref, mid) >= want ? hi : lo) = mid;
        }
    for (Rgba& p : px)
        p.a = static_cast<std::uint8_t>((std::min)(255.0, static_cast<double>(p.a) * hi + 0.5));
}

// Сколько уровней у картинки w x h: пока обе стороны делятся пополам и остаются кратны 4.
inline std::uint32_t chain_levels(std::uint32_t w, std::uint32_t h)
{
    std::uint32_t n = 1;
    while (w >= 8 && h >= 8 && (w / 2) % 4 == 0 && (h / 2) % 4 == 0)
    {
        w /= 2;
        h /= 2;
        ++n;
    }
    return n;
}

// Файл текстуры -> картинка рендеру: не больше side по большей стороне, с полной цепочкой уровней (chain_levels).
//
// Если в файле есть свои уровни от нужного размера до конца цепочки - они берутся как есть, блоками (формат файла,
// BC7 в том числе): ни раскрытия, ни сжатия. Иначе (у файла один уровень или цепочка коротка) картинка делается
// здесь: уровень файла раскрывается сразу уменьшенным, уровни строятся усреднением, альфа мелких уровней
// выравнивается по покрытию при пороге alpha_ref (keep_coverage), результат - BC1 без альфы или BC3 с ней; из BC5
// (рельеф, mm21) - снова BC5.
// false - файл не подходит (error говорит чем).
// height (mm13): альфа картинки - не прозрачность, а высота (текстуры слоёв земли): всегда BC3 (чтобы все такие
// картинки одного размера легли в один массив), покрытие альфы по уровням не подгоняется; уровни файла берутся, только
// если он сам BC3 (mm18).
inline bool make_texture(const std::uint8_t* file, std::size_t size, std::uint32_t side, TextureImage& out, std::string& error, std::uint32_t alpha_ref = 90,
    bool height = false)
{
    out = TextureImage();
    DdsInfo dds;
    if (!read_dds(file, size, dds))
    {
        error = "not a DDS in BC1, BC3, BC5 or BC7";
        return false;
    }
    side = (std::max)(4u, side);
    out.full = (std::max)(dds.width, dds.height);
    // свои уровни файла: первый, который не больше side, и все за ним до конца цепочки
    if (!height || dds.format == TEX_BC3)
    {
        std::uint32_t first = 0;
        std::size_t from = dds.data;
        while (first < dds.mips && (std::max)(dds.width >> first, dds.height >> first) > side)
        {
            from += bc_bytes(dds.format, (std::max)(1u, dds.width >> first), (std::max)(1u, dds.height >> first));
            ++first;
        }
        if (first < dds.mips)
        {
            const std::uint32_t w0 = dds.width >> first, h0 = dds.height >> first;
            const std::uint32_t need = chain_levels(w0, h0);
            if (w0 >= 4 && h0 >= 4 && w0 % 4 == 0 && h0 % 4 == 0 && first + need <= dds.mips)
            {
                out.format = dds.format;
                out.width = w0;
                out.height = h0;
                out.alpha = dds.format != TEX_BC1 && dds.format != TEX_BC5; // не раскрывали - считаем, что есть
                for (std::uint32_t k = 0; k < need; ++k)
                {
                    const std::size_t bytes = bc_bytes(dds.format, w0 >> k, h0 >> k);
                    out.mips.emplace_back(file + from, file + from + bytes);
                    from += bytes;
                }
                return true;
            }
        }
    }
    std::uint32_t m = 0; // самый мелкий уровень файла, который ещё не меньше нужного
    std::size_t at = dds.data;
    while (m + 1 < dds.mips && (std::max)(dds.width >> (m + 1), dds.height >> (m + 1)) >= side)
    {
        at += bc_bytes(dds.format, (std::max)(1u, dds.width >> m), (std::max)(1u, dds.height >> m));
        ++m;
    }
    const std::uint32_t sw = (std::max)(1u, dds.width >> m), sh = (std::max)(1u, dds.height >> m);
    std::uint32_t reduce = 1;
    while ((std::max)(sw, sh) / reduce > side)
        reduce *= 2;
    std::vector<Rgba> px, next, scaled;
    std::uint32_t w = 0, h = 0;
    decode_reduced(dds.format, file + at, sw, sh, reduce, px, w, h);
    pad4(px, w, h);
    for (const Rgba& p : px)
        if (p.a < 250)
        {
            out.alpha = true;
            break;
        }
    out.alpha = out.alpha || height;
    out.format = out.alpha ? TEX_BC3 : (dds.format == TEX_BC5 ? TEX_BC5 : TEX_BC1);
    out.width = w;
    out.height = h;
    const double covered = (out.alpha && !height) ? alpha_coverage(px, alpha_ref, 1.0) : 0.0;
    for (;;)
    {
        out.mips.emplace_back();
        if (out.alpha && out.mips.size() > 1 && covered > 0.0 && covered < 1.0)
        {
            scaled = px;
            keep_coverage(scaled, alpha_ref, covered);
            encode_level(out.format, scaled, w, h, out.mips.back());
        }
        else
            encode_level(out.format, px, w, h, out.mips.back());
        if (w < 8 || h < 8 || (w / 2) % 4 || (h / 2) % 4)
            break;
        halve(px, w, h, next);
        px.swap(next);
        w /= 2;
        h /= 2;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------- массивы текстур
// Текстуры одного формата и размера лежат слоями одного массива. Массивы одного вида заводятся по мере надобности:
// первый - на 8 слоёв, каждый следующий вдвое больше, но не больше 256 слоёв и chunk байт. Номер массива - тот, что
// уходит в поток (Stream::tex_loaded) и приходит обратно в проходах кадра (DrawRun::texture_array).
class TextureArrays
{
public:
    struct Array
    {
        int format = TEX_NONE;
        std::uint32_t width = 0, height = 0, mips = 0, layers = 0, used = 0; // layers 0 (mm24) - номер свободен
        std::uint64_t layer_bytes = 0;
        std::vector<int> owner; // текстура слоя, -1 - свободен
        int group = 0;          // mm13: не 0 - свой массив группы (слои земли): в общие он не идёт и другие в него не идут
    };

    std::uint64_t budget = 1024ull << 20; // сколько байт массивов можно завести
    std::uint64_t chunk = 48ull << 20;    // предел одного массива
    std::uint64_t least = 0;              // mm24: мелкие слои заводятся помногу сразу - до стольких байт на массив (до 64 слоёв)

    const std::vector<Array>& arrays() const
    {
        return m_arrays;
    }

    std::uint64_t bytes() const
    {
        return m_bytes;
    }

    std::size_t textures() const
    {
        return m_where.size();
    }

    // Место текстуре. created - массив только что заведён (рендер должен создать его на видеокарте до записи).
    // false - бюджет исчерпан или текстура уже лежит.
    // group (mm13): не 0 - текстура группы: у группы один массив на reserve слоёв, заводится по первой картинке; false
    // - картинка другого вида, чем у массива группы, или в нём нет места.
    // replace (mm24): текстура может уже лежать - другим размером: новой находится место, прежнее освобождается; не нашлось -
    // прежняя остаётся.
    // Опустевшие массивы уступают память новым; их номера заново раздаются, а ушедшие называет take_dropped.
    bool place(int texture, const TextureImage& image, int& array, int& layer, bool& created, int group = 0, std::uint32_t reserve = 0,
        bool replace = false)
    {
        created = false;
        if (image.mips.empty() || (!replace && m_where.count(texture)))
            return false;
        const std::uint32_t mips = static_cast<std::uint32_t>(image.mips.size());
        std::uint32_t same = 0;
        for (std::size_t k = 0; k < m_arrays.size(); ++k)
        {
            Array& a = m_arrays[k];
            if (a.group != group || !a.layers)
                continue;
            if (a.format != image.format || a.width != image.width || a.height != image.height || a.mips != mips)
            {
                if (group)
                    return false;
                continue;
            }
            ++same;
            if (a.used == a.layers)
                continue;
            for (std::uint32_t l = 0; l < a.layers; ++l)
                if (a.owner[l] < 0)
                {
                    release(texture);
                    a.owner[l] = texture;
                    ++a.used;
                    array = static_cast<int>(k);
                    layer = static_cast<int>(l);
                    m_where[texture] = { array, layer };
                    return true;
                }
        }
        Array a;
        a.format = image.format;
        a.width = image.width;
        a.height = image.height;
        a.mips = mips;
        a.layer_bytes = image.bytes();
        if (group && same)
            return false; // массив группы полон
        a.group = group;
        std::uint64_t layers = group ? (std::max<std::uint64_t>)(reserve, 1u) : 8ull << (std::min<std::uint32_t>)(same, 5u);
        while (!group && layers < 64 && layers * 2 * a.layer_bytes <= least)
            layers *= 2;
        while (!group && layers > 1 && layers * a.layer_bytes > chunk) // mm24: и меньше восьми - слой 4096 точек это 22 МБ
            layers /= 2;
        for (std::size_t k = 0; k < m_arrays.size() && m_bytes + layers * a.layer_bytes > budget; ++k)
            if (m_arrays[k].layers && !m_arrays[k].used && !m_arrays[k].group)
                drop_array(k);
        while (!group && layers > 1 && m_bytes + layers * a.layer_bytes > budget)
            layers /= 2;
        if (m_bytes + layers * a.layer_bytes > budget)
            return false;
        release(texture);
        a.layers = static_cast<std::uint32_t>(layers);
        a.owner.assign(a.layers, -1);
        a.owner[0] = texture;
        a.used = 1;
        m_bytes += layers * a.layer_bytes;
        std::size_t at = 0;
        while (at < m_arrays.size() && m_arrays[at].layers)
            ++at;
        if (at == m_arrays.size())
            m_arrays.push_back(std::move(a));
        else
        {
            m_arrays[at] = std::move(a);
            m_dropped.erase(std::remove(m_dropped.begin(), m_dropped.end(), static_cast<int>(at)), m_dropped.end());
        }
        array = static_cast<int>(at);
        layer = 0;
        m_where[texture] = { array, layer };
        created = true;
        return true;
    }

    // Слой свободен (массив остаётся). false - такой текстуры не было.
    bool release(int texture)
    {
        const auto it = m_where.find(texture);
        if (it == m_where.end())
            return false;
        Array& a = m_arrays[static_cast<std::size_t>(it->second.first)];
        a.owner[static_cast<std::size_t>(it->second.second)] = -1;
        --a.used;
        m_where.erase(it);
        return true;
    }

    // mm24: номера массивов, которых больше нет (и никто их ещё не занял), - рендеру, чтобы отпустил память.
    std::vector<int> take_dropped()
    {
        std::vector<int> out;
        out.swap(m_dropped);
        return out;
    }

    // mm24: кого отпустить, чтобы картинке нашлось место: idle(текстура) - насколько давно она никому не нужна, меньше нуля -
    // нужна. Сперва - слой в массиве того же вида, затем целые массивы без единой нужной; дольше всех простаивающие первыми.
    // Пусто - так места не найти.
    template <class Idle>
    std::vector<int> room(const TextureImage& image, const Idle& idle) const
    {
        std::vector<int> out;
        const std::uint32_t mips = static_cast<std::uint32_t>(image.mips.size());
        std::int64_t oldest = -1;
        struct Whole
        {
            std::int64_t age;
            std::size_t at;
        };
        std::vector<Whole> whole;
        for (std::size_t k = 0; k < m_arrays.size(); ++k)
        {
            const Array& a = m_arrays[k];
            if (a.group || !a.layers || !a.used)
                continue;
            const bool same = a.format == image.format && a.width == image.width && a.height == image.height && a.mips == mips;
            std::int64_t least_age = (std::numeric_limits<std::int64_t>::max)();
            for (const int t : a.owner)
                if (t >= 0)
                {
                    const std::int64_t age = idle(t);
                    least_age = (std::min)(least_age, age);
                    if (same && age > oldest)
                    {
                        oldest = age;
                        out.assign(1, t);
                    }
                }
            if (least_age >= 0)
                whole.push_back({ least_age, k });
        }
        if (oldest >= 0)
            return out;
        out.clear();
        std::stable_sort(whole.begin(), whole.end(), [](const Whole& a, const Whole& b) { return a.age > b.age; });
        std::uint64_t freed = 0;
        for (const Whole& w : whole)
        {
            const Array& a = m_arrays[w.at];
            for (const int t : a.owner)
                if (t >= 0)
                    out.push_back(t);
            freed += a.layers * a.layer_bytes;
            if (m_bytes - freed + image.bytes() <= budget)
                return out;
        }
        out.clear();
        return out;
    }

    void clear()
    {
        m_arrays.clear();
        m_where.clear();
        m_dropped.clear();
        m_bytes = 0;
    }

private:
    void drop_array(std::size_t k)
    {
        Array& a = m_arrays[k];
        m_bytes -= a.layers * a.layer_bytes;
        a = Array();
        m_dropped.push_back(static_cast<int>(k));
    }

    std::vector<Array> m_arrays;
    std::vector<int> m_dropped;
    std::unordered_map<int, std::pair<int, int>> m_where;
    std::uint64_t m_bytes = 0;
};
} // namespace xray::library
