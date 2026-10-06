// net392 (B3.5.1): см. OgfSource.h.
#include "OgfSource.h"

#include <cstring>

namespace xray::assets
{
namespace
{
constexpr u32 ogf_header = 1, ogf_texture = 2, ogf_vertices = 3, ogf_indices = 4, ogf_swidata = 6, ogf_children = 9;
constexpr u32 skeleton_type = 0x12071980u; // OGF_VERTEXFORMAT_FVF_1L; 2L = x2, 3L = x4, 4L = x5, NL = x3

// Формат вершин: шаг, смещение позиции и UV (FLOAT2). false - неизвестный.
bool vertex_layout(u32 type, u32& stride, u32& position, u32& uv)
{
    switch (type)
    {
    case 1:
    case skeleton_type: // vertBoned1W: P N T B u v matrix
        stride = 60, position = 0, uv = 48;
        return true;
    case 2:
    case 2 * skeleton_type: // vertBoned2W: m0 m1 P N T B w u v
        stride = 64, position = 4, uv = 56;
        return true;
    case 3:
    case 4 * skeleton_type: // vertBoned3W: m[3] P N T B w[2] u v
        stride = 70, position = 6, uv = 62;
        return true;
    case 4:
    case 5 * skeleton_type: // vertBoned4W: m[4] P N T B w[3] u v
        stride = 76, position = 8, uv = 68;
        return true;
    default:
        break;
    }
    // FVF (статичные OGF, FVisual): XYZ, нормаль, цвета, затем пары UV
    constexpr u32 xyz = 0x002, normal = 0x010, diffuse = 0x040, specular = 0x080, known = 0x00E | normal | diffuse | specular | 0xF00;
    if ((type & 0x00E) != xyz || (type & ~known))
        return false;
    position = 0;
    stride = 12 + ((type & normal) ? 12 : 0) + ((type & diffuse) ? 4 : 0) + ((type & specular) ? 4 : 0);
    uv = stride;
    const u32 tex = (type >> 8) & 0xF;
    if (!tex)
        return false; // без UV - маска без альфы, но и материала нет: не берём
    stride += tex * 8;
    return true;
}

bool parse_visual(Span body, std::vector<OgfPart>& parts, u32& skipped, std::string& error, int depth)
{
    if (depth > 8)
    {
        error = "ogf: children nested too deep";
        return false;
    }
    std::vector<Chunk> chunks;
    if (!read_chunks(body, chunks))
    {
        error = "ogf: chunk truncated";
        return false;
    }
    const auto find = [&](u32 id) {
        for (const Chunk& c : chunks)
            if ((c.id & 0x7FFFFFFFu) == id)
                return c.body;
        return Span{};
    };
    const Span header = find(ogf_header), vertices = find(ogf_vertices), indices = find(ogf_indices);
    if (vertices.data && indices.data)
    {
        OgfPart p;
        if (header.data && header.size >= 2)
            p.type = header.data[1];
        u32 vtype = 0, vcount = 0, stride = 0, position = 0, uv = 0, icount = 0;
        if (vertices.size < 8 || indices.size < 4)
        {
            error = "ogf: vertices / indices truncated";
            return false;
        }
        std::memcpy(&vtype, vertices.data, 4);
        std::memcpy(&vcount, vertices.data + 4, 4);
        std::memcpy(&icount, indices.data, 4);
        if (!vertex_layout(vtype, stride, position, uv))
            ++skipped;
        else
        {
            if (8 + size_t(vcount) * stride > vertices.size || 4 + size_t(icount) * 2 > indices.size || icount % 3)
            {
                error = "ogf: vertices / indices truncated";
                return false;
            }
            p.vb.count = vcount;
            p.vb.stride = stride;
            p.vb.position_offset = position;
            p.vb.uv_offset = uv;
            p.vb.uv_type = 1; // FLOAT2
            p.vb.data = vertices.data + 8;
            p.indices.resize(icount);
            std::memcpy(p.indices.data(), indices.data + 4, size_t(icount) * 2);
            p.window = { 0, 0, vcount, 0, 0, icount, true };
            p.lowest_tris = icount / 3;
            if (const Span swi = find(ogf_swidata); swi.data && swi.size >= 20)
            {
                u32 count = 0;
                std::memcpy(&count, swi.data + 16, 4);
                if (count && 20 + size_t(count) * 8 <= swi.size)
                {
                    u32 offset = 0;
                    u16 tris = 0, lowest = 0;
                    std::memcpy(&offset, swi.data + 20, 4);
                    std::memcpy(&tris, swi.data + 24, 2);
                    std::memcpy(&lowest, swi.data + 20 + size_t(count - 1) * 8 + 4, 2);
                    if (u64(offset) + u64(tris) * 3 > icount)
                    {
                        error = "ogf: SWI out of indices";
                        return false;
                    }
                    p.window.ibase = offset;
                    p.window.icount = u32(tris) * 3;
                    p.swi_count = count;
                    p.lowest_tris = lowest;
                }
            }
            for (u32 i = 0; i < p.window.icount; ++i)
                if (p.indices[p.window.ibase + i] >= vcount)
                {
                    error = "ogf: index out of vertices";
                    return false;
                }
            if (const Span t = find(ogf_texture); t.data && t.size)
            {
                const char* s = reinterpret_cast<const char*>(t.data);
                const size_t n = strnlen(s, t.size);
                p.texture.assign(s, n);
                if (n + 1 < t.size)
                    p.shader.assign(s + n + 1, strnlen(s + n + 1, t.size - n - 1));
            }
            parts.push_back(std::move(p));
        }
    }
    if (const Span kids = find(ogf_children); kids.data)
    {
        std::vector<Chunk> children;
        if (!read_chunks(kids, children))
        {
            error = "ogf: children truncated";
            return false;
        }
        for (const Chunk& c : children)
            if (!parse_visual(c.body, parts, skipped, error, depth + 1))
                return false;
    }
    return true;
}
} // namespace

bool parse_ogf(Span file, std::vector<OgfPart>& parts, u32& skipped, std::string& error)
{
    parts.clear();
    skipped = 0;
    return parse_visual(file, parts, skipped, error, 0);
}

std::string normalize_model_name(std::string name)
{
    for (char& c : name)
    {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    }
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".ogf") == 0)
        name.resize(name.size() - 4);
    return name;
}
} // namespace xray::assets
