// net385 (B3.4.1): см. TextureSource.h.
#include "TextureSource.h"

#include "Core/xrCore/common/B3Format.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xray::assets
{
namespace
{
u32 rd32(const u8* p)
{
    u32 v;
    std::memcpy(&v, p, 4);
    return v;
}
u16 rd16(const u8* p)
{
    u16 v;
    std::memcpy(&v, p, 2);
    return v;
}
constexpr u32 fourcc(char a, char b, char c, char d)
{
    return u32(u8(a)) | (u32(u8(b)) << 8) | (u32(u8(c)) << 16) | (u32(u8(d)) << 24);
}

constexpr u32 ddpf_alphapixels = 0x1, ddpf_alpha = 0x2, ddpf_fourcc = 0x4, ddpf_rgb = 0x40,
              ddpf_luminance = 0x20000;
constexpr u32 ddscaps2_cubemap = 0x200;
constexpr size_t dds_header_size = 4 + 124; // "DDS " + DDS_HEADER

bool compressed(u8 f) { return f >= B3TF_BC1 && f <= B3TF_BC5; }
u32 block_bytes(u8 f) { return (f == B3TF_BC1 || f == B3TF_BC4) ? 8 : 16; }

size_t mip_size(const DdsInfo& info, u32 w, u32 h)
{
    if (compressed(info.format))
        return size_t(std::max(1u, (w + 3) / 4)) * std::max(1u, (h + 3) / 4) * block_bytes(info.format);
    return size_t(w) * h * info.bpp_bytes;
}

// Канал по маске -> 0..255.
u8 channel(u32 px, u32 mask)
{
    if (!mask)
        return 0;
    u32 shift = 0;
    while (!((mask >> shift) & 1))
        ++shift;
    const u32 m = mask >> shift;
    u32 bits = 0;
    while ((m >> bits) & 1)
        ++bits;
    const u32 v = (px & mask) >> shift;
    if (bits >= 8)
        return u8(v >> (bits - 8));
    return u8((v * 255 + m / 2) / m);
}

void rgb565(u16 c, u8 out[3])
{
    const u32 r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    out[0] = u8((r << 3) | (r >> 2));
    out[1] = u8((g << 2) | (g >> 4));
    out[2] = u8((b << 3) | (b >> 2));
}

// Цвет блока BC1-BC3 в 16 текселей RGBA (альфа 255, кроме режима 3 цветов BC1).
void decode_color(const u8* block, bool bc1, u8 out[16][4])
{
    const u16 c0 = rd16(block), c1 = rd16(block + 2);
    u8 pal[4][4]{};
    rgb565(c0, pal[0]);
    rgb565(c1, pal[1]);
    pal[0][3] = pal[1][3] = pal[2][3] = pal[3][3] = 255;
    if (!bc1 || c0 > c1)
    {
        for (int k = 0; k < 3; ++k)
        {
            pal[2][k] = u8((2 * pal[0][k] + pal[1][k] + 1) / 3);
            pal[3][k] = u8((pal[0][k] + 2 * pal[1][k] + 1) / 3);
        }
    }
    else
    {
        for (int k = 0; k < 3; ++k)
            pal[2][k] = u8((pal[0][k] + pal[1][k]) / 2);
        pal[3][0] = pal[3][1] = pal[3][2] = pal[3][3] = 0;
    }
    const u32 idx = rd32(block + 4);
    for (int i = 0; i < 16; ++i)
        std::memcpy(out[i], pal[(idx >> (2 * i)) & 3], 4);
}

// Блок BC4 (и альфа BC3): 16 значений.
void decode_bc4(const u8* block, u8 out[16])
{
    const u32 a0 = block[0], a1 = block[1];
    u8 pal[8];
    pal[0] = u8(a0);
    pal[1] = u8(a1);
    if (a0 > a1)
        for (u32 i = 1; i < 7; ++i)
            pal[i + 1] = u8(((7 - i) * a0 + i * a1 + 3) / 7);
    else
    {
        for (u32 i = 1; i < 5; ++i)
            pal[i + 1] = u8(((5 - i) * a0 + i * a1 + 2) / 5);
        pal[6] = 0;
        pal[7] = 255;
    }
    u64 bits = 0;
    for (int k = 0; k < 6; ++k)
        bits |= u64(block[2 + k]) << (8 * k);
    for (int i = 0; i < 16; ++i)
        out[i] = pal[(bits >> (3 * i)) & 7];
}

u8 dxgi_to_format(u32 dxgi, bool& alpha, u32& bpp, u32& mr, u32& mg, u32& mb, u32& ma)
{
    alpha = false;
    bpp = 0;
    mr = mg = mb = ma = 0;
    switch (dxgi)
    {
    case 70: case 71: case 72: return B3TF_BC1;
    case 73: case 74: case 75: alpha = true; return B3TF_BC2;
    case 76: case 77: case 78: alpha = true; return B3TF_BC3;
    case 79: case 80: case 81: return B3TF_BC4;
    case 82: case 83: case 84: return B3TF_BC5;
    case 27: case 28: case 29: // R8G8B8A8
        alpha = true, bpp = 4, mr = 0xff, mg = 0xff00, mb = 0xff0000, ma = 0xff000000u;
        return B3TF_RGBA8;
    case 87: case 91: // B8G8R8A8
        alpha = true, bpp = 4, mr = 0xff0000, mg = 0xff00, mb = 0xff, ma = 0xff000000u;
        return B3TF_RGBA8;
    case 88: case 93: // B8G8R8X8
        bpp = 4, mr = 0xff0000, mg = 0xff00, mb = 0xff;
        return B3TF_RGBA8;
    case 61: bpp = 1, mr = mg = mb = 0xff; return B3TF_L8;
    case 65: alpha = true, bpp = 1, ma = 0xff; return B3TF_A8;
    default: return B3TF_UNKNOWN;
    }
}
} // namespace

float srgb_to_linear(u8 v)
{
    static const auto table = [] {
        std::vector<float> t(256);
        for (int i = 0; i < 256; ++i)
        {
            const double c = i / 255.0;
            t[i] = float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
        }
        return t;
    }();
    return table[v];
}

bool parse_dds(Span file, DdsInfo& out, std::string& error)
{
    out = {};
    if (file.size < dds_header_size || rd32(file.data) != fourcc('D', 'D', 'S', ' ') || rd32(file.data + 4) != 124)
    {
        error = "not a DDS";
        return false;
    }
    const u8* h = file.data;
    out.height = rd32(h + 12);
    out.width = rd32(h + 16);
    out.mips = std::max(1u, rd32(h + 28));
    const u32 pf_flags = rd32(h + 80), four = rd32(h + 84), bits = rd32(h + 88);
    out.cube = (rd32(h + 112) & ddscaps2_cubemap) != 0;
    out.data_offset = dds_header_size;
    if (!out.width || !out.height)
    {
        error = "DDS: zero size";
        return false;
    }

    if (pf_flags & ddpf_fourcc)
    {
        switch (four)
        {
        case fourcc('D', 'X', 'T', '1'): out.format = B3TF_BC1; break;
        case fourcc('D', 'X', 'T', '2'):
        case fourcc('D', 'X', 'T', '3'): out.format = B3TF_BC2, out.has_alpha = true; break;
        case fourcc('D', 'X', 'T', '4'):
        case fourcc('D', 'X', 'T', '5'): out.format = B3TF_BC3, out.has_alpha = true; break;
        case fourcc('A', 'T', 'I', '1'):
        case fourcc('B', 'C', '4', 'U'): out.format = B3TF_BC4; break;
        case fourcc('A', 'T', 'I', '2'):
        case fourcc('B', 'C', '5', 'U'): out.format = B3TF_BC5; break;
        case fourcc('D', 'X', '1', '0'):
        {
            if (file.size < dds_header_size + 20)
            {
                error = "DDS: truncated DX10 header";
                return false;
            }
            out.format = dxgi_to_format(rd32(h + dds_header_size), out.has_alpha, out.bpp_bytes, out.mask_r,
                out.mask_g, out.mask_b, out.mask_a);
            out.data_offset += 20;
            break;
        }
        default: break;
        }
    }
    else if (pf_flags & (ddpf_rgb | ddpf_luminance | ddpf_alpha))
    {
        out.bpp_bytes = bits / 8;
        out.mask_r = rd32(h + 92);
        out.mask_g = rd32(h + 96);
        out.mask_b = rd32(h + 100);
        out.mask_a = (pf_flags & (ddpf_alphapixels | ddpf_alpha)) ? rd32(h + 104) : 0;
        out.has_alpha = out.mask_a != 0;
        if (pf_flags & ddpf_rgb)
            out.format = bits == 32 ? B3TF_RGBA8 : (bits == 24 ? B3TF_RGB8 : B3TF_UNKNOWN);
        else if (pf_flags & ddpf_luminance)
        {
            out.mask_g = out.mask_b = out.mask_r;
            out.format = bits == 8 ? B3TF_L8 : (bits == 16 ? B3TF_L8A8 : B3TF_UNKNOWN);
        }
        else
            out.format = bits == 8 ? B3TF_A8 : B3TF_UNKNOWN;
    }
    if (out.format == B3TF_UNKNOWN)
    {
        error = "DDS: unsupported format";
        return false;
    }

    // Вся цепочка основной грани должна поместиться в файл.
    size_t end = out.data_offset;
    for (u32 m = 0, w = out.width, hh = out.height; m < out.mips; ++m, w = std::max(1u, w / 2), hh = std::max(1u, hh / 2))
        end += mip_size(out, w, hh);
    if (end > file.size)
    {
        error = "DDS: truncated data";
        return false;
    }
    return true;
}

u32 dds_pick_mip(const DdsInfo& info, u32 max_side)
{
    u32 w = info.width, h = info.height;
    for (u32 m = 0; m < info.mips; ++m, w = std::max(1u, w / 2), h = std::max(1u, h / 2))
        if (std::max(w, h) <= max_side)
            return m;
    return info.mips - 1;
}

bool dds_mip(Span file, const DdsInfo& info, u32 level, DdsMip& out)
{
    if (level >= info.mips)
        return false;
    size_t offset = info.data_offset;
    u32 w = info.width, h = info.height;
    for (u32 m = 0; m < level; ++m, w = std::max(1u, w / 2), h = std::max(1u, h / 2))
        offset += mip_size(info, w, h);
    const size_t size = mip_size(info, w, h);
    if (offset + size > file.size)
        return false;
    out.width = w;
    out.height = h;
    out.bytes = { file.data + offset, size };
    return true;
}

bool decode_mip(const DdsInfo& info, const DdsMip& mip, std::vector<u8>& rgba, std::string& error)
{
    const u32 w = mip.width, h = mip.height;
    rgba.assign(size_t(w) * h * 4, 0);
    const u8* src = mip.bytes.data;
    if (compressed(info.format))
    {
        const u32 bw = std::max(1u, (w + 3) / 4), bh = std::max(1u, (h + 3) / 4), bs = block_bytes(info.format);
        if (size_t(bw) * bh * bs > mip.bytes.size)
        {
            error = "DDS: mip too small";
            return false;
        }
        for (u32 by = 0; by < bh; ++by)
            for (u32 bx = 0; bx < bw; ++bx)
            {
                const u8* block = src + (size_t(by) * bw + bx) * bs;
                u8 px[16][4];
                switch (info.format)
                {
                case B3TF_BC1: decode_color(block, true, px); break;
                case B3TF_BC2:
                {
                    decode_color(block + 8, false, px);
                    for (int i = 0; i < 16; ++i)
                        px[i][3] = u8(((block[i / 2] >> ((i & 1) * 4)) & 15) * 17);
                    break;
                }
                case B3TF_BC3:
                {
                    decode_color(block + 8, false, px);
                    u8 a[16];
                    decode_bc4(block, a);
                    for (int i = 0; i < 16; ++i)
                        px[i][3] = a[i];
                    break;
                }
                case B3TF_BC4:
                {
                    u8 r[16];
                    decode_bc4(block, r);
                    for (int i = 0; i < 16; ++i)
                        px[i][0] = px[i][1] = px[i][2] = r[i], px[i][3] = 255;
                    break;
                }
                default: // BC5
                {
                    u8 r[16], g[16];
                    decode_bc4(block, r);
                    decode_bc4(block + 8, g);
                    for (int i = 0; i < 16; ++i)
                        px[i][0] = r[i], px[i][1] = g[i], px[i][2] = 0, px[i][3] = 255;
                    break;
                }
                }
                for (u32 y = 0; y < 4; ++y)
                    for (u32 x = 0; x < 4; ++x)
                    {
                        const u32 tx = bx * 4 + x, ty = by * 4 + y;
                        if (tx < w && ty < h)
                            std::memcpy(&rgba[(size_t(ty) * w + tx) * 4], px[y * 4 + x], 4);
                    }
            }
        return true;
    }

    const u32 bpp = info.bpp_bytes;
    if (!bpp || size_t(w) * h * bpp > mip.bytes.size)
    {
        error = "DDS: mip too small";
        return false;
    }
    for (size_t i = 0; i < size_t(w) * h; ++i)
    {
        u32 px = 0;
        std::memcpy(&px, src + i * bpp, bpp);
        u8* o = &rgba[i * 4];
        if (info.format == B3TF_A8)
            o[0] = o[1] = o[2] = 255;
        else
        {
            o[0] = channel(px, info.mask_r);
            o[1] = channel(px, info.mask_g);
            o[2] = channel(px, info.mask_b);
        }
        o[3] = info.mask_a ? channel(px, info.mask_a) : 255;
    }
    return true;
}

bool parse_thm(Span file, ThmInfo& out, std::string& error)
{
    out = {};
    std::vector<Chunk> chunks;
    if (!read_chunks(file, chunks))
    {
        error = "thm: bad chunks";
        return false;
    }
    const auto string_z = [](const Span& s, size_t& pos, std::string& str) {
        if (pos > s.size)
            return false;
        const void* end = std::memchr(s.data + pos, 0, s.size - pos);
        if (!end)
            return false;
        str.assign(reinterpret_cast<const char*>(s.data + pos), static_cast<const u8*>(end) - (s.data + pos));
        pos += str.size() + 1;
        return true;
    };
    bool params = false;
    for (const Chunk& c : chunks)
    {
        const Span& s = c.body;
        switch (c.id)
        {
        case 0x0812: // THM_CHUNK_TEXTUREPARAM
            if (s.size < 32)
                break;
            out.format = rd32(s.data);
            out.flags = rd32(s.data + 4);
            params = true;
            break;
        case 0x0814: // THM_CHUNK_TEXTURE_TYPE
            if (s.size >= 4)
                out.type = rd32(s.data);
            break;
        case 0x0815: // THM_CHUNK_DETAIL_EXT
        {
            size_t pos = 0;
            if (string_z(s, pos, out.detail_name) && pos + 4 <= s.size)
                std::memcpy(&out.detail_scale, s.data + pos, 4);
            break;
        }
        case 0x0816: // THM_CHUNK_MATERIAL
            if (s.size >= 8)
            {
                out.material = rd32(s.data);
                std::memcpy(&out.material_weight, s.data + 4, 4);
            }
            break;
        case 0x0817: // THM_CHUNK_BUMP
            if (s.size >= 8)
            {
                std::memcpy(&out.bump_height, s.data, 4);
                out.bump_mode = rd32(s.data + 4);
                size_t pos = 8;
                string_z(s, pos, out.bump_name);
            }
            break;
        case 0x0818: // THM_CHUNK_EXT_NORMALMAP
        {
            size_t pos = 0;
            string_z(s, pos, out.ext_normal_map);
            break;
        }
        default: break;
        }
    }
    if (!params)
    {
        error = "thm: no texture params";
        return false;
    }
    return true;
}
} // namespace xray::assets
