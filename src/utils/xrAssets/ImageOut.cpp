// net387 (B3.4.3): см. ImageOut.h.
#include "ImageOut.h"

#include <algorithm>
#include <cstdint>

namespace xray::assets
{
namespace
{
u32 crc32(const u8* p, size_t n, u32 crc = 0)
{
    static const auto table = [] {
        std::vector<u32> t(256);
        for (u32 i = 0; i < 256; ++i)
        {
            u32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (size_t i = 0; i < n; ++i)
        crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

void be32(std::vector<u8>& out, u32 v)
{
    out.push_back(u8(v >> 24));
    out.push_back(u8(v >> 16));
    out.push_back(u8(v >> 8));
    out.push_back(u8(v));
}

void chunk(std::vector<u8>& out, const char type[4], const std::vector<u8>& data)
{
    be32(out, u32(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    be32(out, crc32(out.data() + start, out.size() - start));
}

u32 adler32(const std::vector<u8>& raw)
{
    u32 a = 1, b = 0;
    for (u8 c : raw)
        a = (a + c) % 65521, b = (b + a) % 65521;
    return (b << 16) | a;
}

// net390: поток битов deflate (младшие биты - первыми; коды Хаффмана - старшим битом вперёд).
struct BitWriter
{
    std::vector<u8>& out;
    u32 acc{};
    int count{};
    void bits(u32 v, int n)
    {
        acc |= v << count;
        count += n;
        while (count >= 8)
        {
            out.push_back(u8(acc));
            acc >>= 8;
            count -= 8;
        }
    }
    void code(u32 c, int n) // код Хаффмана: в поток - в обратном порядке битов
    {
        u32 r = 0;
        for (int i = 0; i < n; ++i)
            r |= ((c >> i) & 1u) << (n - 1 - i);
        bits(r, n);
    }
    void flush()
    {
        if (count)
            out.push_back(u8(acc));
        acc = 0;
        count = 0;
    }
};

void fixed_symbol(BitWriter& w, u32 s) // литерал / длина 0..287 фиксированными кодами (RFC 1951, 3.2.6)
{
    if (s < 144)
        w.code(0x30 + s, 8);
    else if (s < 256)
        w.code(0x190 + s - 144, 9);
    else if (s < 280)
        w.code(s - 256, 7);
    else
        w.code(0xC0 + s - 280, 8);
}

constexpr u16 len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99,
    115, 131, 163, 195, 227, 258 };
constexpr u8 len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
constexpr u16 dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025,
    1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
constexpr u8 dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12,
    12, 13, 13 };
} // namespace

std::vector<u8> encode_png_rgba(u32 width, u32 height, const u8* rgba)
{
    // Сырые строки: байт фильтра 0 + RGBA.
    std::vector<u8> raw;
    raw.reserve(size_t(height) * (1 + size_t(width) * 4));
    for (u32 y = 0; y < height; ++y)
    {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + size_t(y) * width * 4, rgba + size_t(y + 1) * width * 4);
    }
    // zlib: заголовок, блоки deflate без сжатия (<= 65535 байт), Adler-32.
    std::vector<u8> z{ 0x78, 0x01 };
    size_t pos = 0;
    do
    {
        const size_t len = std::min<size_t>(65535, raw.size() - pos);
        const bool last = pos + len == raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(u8(len));
        z.push_back(u8(len >> 8));
        z.push_back(u8(~len));
        z.push_back(u8(~len >> 8));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + len);
        pos += len;
    } while (pos < raw.size());
    u32 a = 1, b = 0;
    for (u8 c : raw)
        a = (a + c) % 65521, b = (b + a) % 65521;
    be32(z, (b << 16) | a);

    std::vector<u8> out{ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    std::vector<u8> ihdr;
    be32(ihdr, width);
    be32(ihdr, height);
    ihdr.insert(ihdr.end(), { 8, 6, 0, 0, 0 }); // 8 бит, RGBA, deflate, фильтр 0, без чересстрочности
    chunk(out, "IHDR", ihdr);
    chunk(out, "IDAT", z);
    chunk(out, "IEND", {});
    return out;
}

void shrink_rgba(u32& width, u32& height, std::vector<u8>& rgba, u32 max_side)
{
    while (std::max(width, height) > std::max(1u, max_side))
    {
        const u32 w = std::max(1u, width / 2), h = std::max(1u, height / 2);
        std::vector<u8> out(size_t(w) * h * 4);
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x)
                for (u32 c = 0; c < 4; ++c)
                {
                    u32 sum = 0;
                    for (u32 dy = 0; dy < 2; ++dy)
                        for (u32 dx = 0; dx < 2; ++dx)
                        {
                            const u32 sx = std::min(width - 1, x * 2 + dx), sy = std::min(height - 1, y * 2 + dy);
                            sum += rgba[(size_t(sy) * width + sx) * 4 + c];
                        }
                    out[(size_t(y) * w + x) * 4 + c] = u8((sum + 2) / 4);
                }
        rgba.swap(out);
        width = w;
        height = h;
    }
}

std::vector<u8> zlib_compress(const std::vector<u8>& raw)
{
    std::vector<u8> out{ 0x78, 0x01 };
    BitWriter w{ out };
    w.bits(1, 1); // последний блок
    w.bits(1, 2); // фиксированные коды
    constexpr size_t window = 32768, max_len = 258, chain = 32;
    constexpr u32 hash_size = 1u << 15;
    std::vector<std::int64_t> head(hash_size, -1), prev(raw.size(), -1);
    const auto hash = [&](size_t i) { return ((u32(raw[i]) << 10) ^ (u32(raw[i + 1]) << 5) ^ raw[i + 2]) & (hash_size - 1); };
    const auto insert = [&](size_t i) {
        if (i + 2 < raw.size())
        {
            const u32 h = hash(i);
            prev[i] = head[h];
            head[h] = std::int64_t(i);
        }
    };
    size_t i = 0;
    while (i < raw.size())
    {
        size_t best = 0, best_dist = 0;
        if (i + 2 < raw.size())
        {
            std::int64_t j = head[hash(i)];
            for (size_t k = 0; k < chain && j >= 0 && i - size_t(j) <= window; ++k, j = prev[size_t(j)])
            {
                size_t n = 0;
                const size_t limit = std::min(max_len, raw.size() - i);
                while (n < limit && raw[size_t(j) + n] == raw[i + n])
                    ++n;
                if (n > best)
                {
                    best = n;
                    best_dist = i - size_t(j);
                    if (n == limit)
                        break;
                }
            }
        }
        if (best >= 3)
        {
            size_t lc = 28;
            while (len_base[lc] > best)
                --lc;
            fixed_symbol(w, u32(257 + lc));
            w.bits(u32(best - len_base[lc]), len_extra[lc]);
            size_t dc = 29;
            while (dist_base[dc] > best_dist)
                --dc;
            w.code(u32(dc), 5);
            w.bits(u32(best_dist - dist_base[dc]), dist_extra[dc]);
            for (size_t k = 0; k < best; ++k)
                insert(i + k);
            i += best;
        }
        else
        {
            fixed_symbol(w, raw[i]);
            insert(i);
            ++i;
        }
    }
    fixed_symbol(w, 256); // конец блока
    w.flush();
    be32(out, adler32(raw));
    return out;
}

std::vector<u8> encode_png_indexed(u32 width, u32 height, const u8* pixels, const std::vector<u32>& palette)
{
    std::vector<u8> raw;
    raw.reserve(size_t(height) * (1 + width));
    for (u32 y = 0; y < height; ++y)
    {
        raw.push_back(0);
        raw.insert(raw.end(), pixels + size_t(y) * width, pixels + size_t(y + 1) * width);
    }
    std::vector<u8> out{ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    std::vector<u8> ihdr, plte;
    be32(ihdr, width);
    be32(ihdr, height);
    ihdr.insert(ihdr.end(), { 8, 3, 0, 0, 0 }); // 8 бит, палитра
    for (u32 c : palette)
        plte.insert(plte.end(), { u8(c >> 16), u8(c >> 8), u8(c) });
    chunk(out, "IHDR", ihdr);
    chunk(out, "PLTE", plte);
    chunk(out, "IDAT", zlib_compress(raw));
    chunk(out, "IEND", {});
    return out;
}

std::string base64(const std::vector<u8>& bytes)
{
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t i = 0; i < bytes.size(); i += 3)
    {
        const u32 v = (u32(bytes[i]) << 16) | (i + 1 < bytes.size() ? u32(bytes[i + 1]) << 8 : 0) |
            (i + 2 < bytes.size() ? u32(bytes[i + 2]) : 0);
        out.push_back(abc[(v >> 18) & 63]);
        out.push_back(abc[(v >> 12) & 63]);
        out.push_back(i + 1 < bytes.size() ? abc[(v >> 6) & 63] : '=');
        out.push_back(i + 2 < bytes.size() ? abc[v & 63] : '=');
    }
    return out;
}
} // namespace xray::assets
