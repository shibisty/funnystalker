// net378 (B3.1): см. LevelSource.h.
#include "LevelSource.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xray::assets
{
namespace
{
// Чтение по месту без выравнивания; за границу - false.
struct Cursor
{
    Span s;
    size_t pos{};
    bool ok{ true };

    template <typename T>
    T get()
    {
        T v{};
        if (!ok || pos + sizeof(T) > s.size)
        {
            ok = false;
            return v;
        }
        std::memcpy(&v, s.data + pos, sizeof(T));
        pos += sizeof(T);
        return v;
    }
    void skip(size_t n)
    {
        if (!ok || pos + n > s.size)
            ok = false;
        else
            pos += n;
    }
    std::string string_z()
    {
        if (!ok)
            return {};
        const u8* begin = s.data + pos;
        const void* end = std::memchr(begin, 0, s.size - pos);
        if (!end)
        {
            ok = false;
            return {};
        }
        std::string r(reinterpret_cast<const char*>(begin), static_cast<const u8*>(end) - begin);
        pos += r.size() + 1;
        return r;
    }
};

// Размеры D3DDECLTYPE (FLOAT1 .. FLOAT16_4, UNUSED).
constexpr u32 decl_type_size[18] = { 4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0 };
constexpr u8 decl_float3 = 2;
constexpr u8 decl_usage_position = 0;
constexpr u8 decl_usage_texcoord = 5; // net390

GeomWindow read_window(Span s)
{
    Cursor c{ s };
    GeomWindow w;
    w.vb = c.get<u32>();
    w.vbase = c.get<u32>();
    w.vcount = c.get<u32>();
    w.ib = c.get<u32>();
    w.ibase = c.get<u32>();
    w.icount = c.get<u32>();
    w.valid = c.ok;
    return w;
}

bool read_swi(Span s, std::vector<SlideWindow>& out)
{
    Cursor c{ s };
    c.skip(16); // reserved[4]
    const u32 count = c.get<u32>();
    if (!c.ok || size_t(count) * 8 > s.size - c.pos)
        return false;
    out.resize(count);
    for (SlideWindow& w : out)
    {
        w.offset = c.get<u32>();
        w.tris = c.get<u16>();
        w.verts = c.get<u16>();
    }
    return c.ok;
}

bool window_fits(const GeomWindow& w, const Geometry& g)
{
    if (!w.valid || w.vb >= g.vb.size() || w.ib >= g.ib.size())
        return false;
    return u64(w.vbase) + w.vcount <= g.vb[w.vb].count && u64(w.ibase) + w.icount <= g.ib[w.ib].size() &&
        w.icount % 3 == 0;
}

GeomWindow apply_slide(GeomWindow w, const SlideWindow& sw)
{
    w.ibase += sw.offset;
    w.icount = u32(sw.tris) * 3;
    w.vcount = std::min<u32>(w.vcount, sw.verts ? sw.verts : w.vcount);
    return w;
}
} // namespace

bool read_chunks(Span s, std::vector<Chunk>& out)
{
    size_t pos = 0;
    while (pos + 8 <= s.size)
    {
        u32 id, size;
        std::memcpy(&id, s.data + pos, 4);
        std::memcpy(&size, s.data + pos + 4, 4);
        if (pos + 8 + size > s.size)
            return false;
        out.push_back({ id, { s.data + pos + 8, size } });
        pos += 8 + size_t(size);
    }
    return pos == s.size;
}

Span find_chunk(Span s, u32 id)
{
    size_t pos = 0;
    while (pos + 8 <= s.size)
    {
        u32 cid, size;
        std::memcpy(&cid, s.data + pos, 4);
        std::memcpy(&size, s.data + pos + 4, 4);
        if (pos + 8 + size > s.size)
            return {};
        if (cid == id)
            return { s.data + pos + 8, size };
        pos += 8 + size_t(size);
    }
    return {};
}

bool parse_level(Span file, Level& out, std::string& error)
{
    out = {};
    // шейдеры
    if (const Span sh = find_chunk(file, 2); sh.data)
    {
        Cursor c{ sh };
        const u32 count = c.get<u32>();
        for (u32 i = 0; i < count && c.ok; ++i)
            out.shaders.push_back(c.string_z());
        if (!c.ok)
        {
            error = "level: fsL_SHADERS truncated";
            return false;
        }
    }
    // видимые
    const Span vis = find_chunk(file, 3);
    if (!vis.data)
    {
        error = "level: no fsL_VISUALS";
        return false;
    }
    std::vector<Chunk> items;
    if (!read_chunks(vis, items))
    {
        error = "level: fsL_VISUALS truncated";
        return false;
    }
    out.visuals.resize(items.size());
    for (size_t k = 0; k < items.size(); ++k)
    {
        const Chunk& item = items[k];
        if (item.id != k)
        {
            error = "level: visual chunks are not sequential";
            return false;
        }
        Visual& v = out.visuals[k];
        v.index = u32(k);
        if (const Span h = find_chunk(item.body, 1); h.data) // OGF_HEADER
        {
            Cursor c{ h };
            c.get<u8>(); // format_version
            v.type = c.get<u8>();
            v.shader = c.get<u16>();
            for (float& f : v.box)
                f = c.get<float>();
            for (float& f : v.sphere)
                f = c.get<float>();
            if (!c.ok)
            {
                error = "level: visual header truncated";
                return false;
            }
        }
        if (const Span g = find_chunk(item.body, 21); g.data) // OGF_GCONTAINER
            v.geom = read_window(g);
        if (const Span fp = find_chunk(item.body, 22); fp.data) // OGF_FASTPATH
        {
            if (const Span g = find_chunk(fp, 21); g.data)
                v.fast = read_window(g);
            if (const Span s = find_chunk(fp, 6); s.data && !read_swi(s, v.fast_swi))
            {
                error = "level: fast SWI truncated";
                return false;
            }
        }
        if (const Span s = find_chunk(item.body, 6); s.data && !read_swi(s, v.swi)) // OGF_SWIDATA
        {
            error = "level: SWI truncated";
            return false;
        }
        if (const Span s = find_chunk(item.body, 20); s.data && s.size >= 4) // OGF_SWICONTAINER
            std::memcpy(&v.swi_container, s.data, 4);
        if (const Span t = find_chunk(item.body, 12); t.data && t.size >= sizeof(v.tree_xform)) // OGF_TREEDEF2
        {
            std::memcpy(v.tree_xform, t.data, sizeof(v.tree_xform));
            v.has_tree_xform = true;
        }
        if (const Span s = find_chunk(item.body, 10); s.data) // OGF_CHILDREN_L
        {
            Cursor c{ s };
            const u32 count = c.get<u32>();
            for (u32 i = 0; i < count && c.ok; ++i)
                v.children.push_back(c.get<u32>());
            if (!c.ok)
            {
                error = "level: children truncated";
                return false;
            }
        }
    }
    // секторы: корневой видимый каждого
    if (const Span sec = find_chunk(file, 8); sec.data)
    {
        std::vector<Chunk> sectors;
        if (!read_chunks(sec, sectors))
        {
            error = "level: fsL_SECTORS truncated";
            return false;
        }
        for (const Chunk& s : sectors)
            if (const Span root = find_chunk(s.body, 2); root.data && root.size >= 4)
            {
                u32 r;
                std::memcpy(&r, root.data, 4);
                out.sector_roots.push_back(r);
            }
    }
    return true;
}

bool parse_geometry(Span file, Geometry& out, std::string& error)
{
    out = {};
    const Span vb = find_chunk(file, 9); // fsL_VB
    const Span ib = find_chunk(file, 10); // fsL_IB
    if (!vb.data || !ib.data)
    {
        error = "geom: no fsL_VB / fsL_IB";
        return false;
    }
    {
        Cursor c{ vb };
        const u32 count = c.get<u32>();
        for (u32 i = 0; i < count && c.ok; ++i)
        {
            VertexBuffer b;
            bool has_position = false;
            for (;;)
            {
                const u16 stream = c.get<u16>();
                const u16 offset = c.get<u16>();
                const u8 type = c.get<u8>();
                c.get<u8>(); // method
                const u8 usage = c.get<u8>();
                const u8 usage_index = c.get<u8>();
                if (!c.ok || stream == 0xFF)
                    break;
                if (type < 18)
                    b.stride = std::max(b.stride, u32(offset) + decl_type_size[type]);
                b.elements.push_back({ offset, type, usage, usage_index }); // net1080
                if (usage == decl_usage_position && usage_index == 0 && type == decl_float3)
                {
                    b.position_offset = offset;
                    has_position = true;
                }
                if (usage == decl_usage_texcoord && usage_index == 0) // net390
                {
                    b.uv_offset = offset;
                    b.uv_type = type;
                }
            }
            b.count = c.get<u32>();
            if (!c.ok || !has_position || !b.stride)
            {
                error = "geom: bad vertex declaration";
                return false;
            }
            b.data = vb.data + c.pos;
            c.skip(size_t(b.count) * b.stride);
            out.vb.push_back(b);
        }
        if (!c.ok)
        {
            error = "geom: fsL_VB truncated";
            return false;
        }
    }
    {
        Cursor c{ ib };
        const u32 count = c.get<u32>();
        for (u32 i = 0; i < count && c.ok; ++i)
        {
            const u32 n = c.get<u32>();
            if (!c.ok || size_t(n) * 2 > ib.size - c.pos)
            {
                c.ok = false;
                break;
            }
            std::vector<u16>& indices = out.ib.emplace_back(n);
            std::memcpy(indices.data(), ib.data + c.pos, size_t(n) * 2);
            c.skip(size_t(n) * 2);
        }
        if (!c.ok)
        {
            error = "geom: fsL_IB truncated";
            return false;
        }
    }
    if (const Span sw = find_chunk(file, 11); sw.data) // fsL_SWIS
    {
        Cursor c{ sw };
        const u32 count = c.get<u32>();
        for (u32 i = 0; i < count && c.ok; ++i)
        {
            c.skip(16);
            const u32 n = c.get<u32>();
            std::vector<SlideWindow>& list = out.swis.emplace_back(n);
            for (SlideWindow& w : list)
            {
                w.offset = c.get<u32>();
                w.tris = c.get<u16>();
                w.verts = c.get<u16>();
            }
        }
        if (!c.ok)
        {
            error = "geom: fsL_SWIS truncated";
            return false;
        }
    }
    return true;
}

void vertex_position(const VertexBuffer& vb, u32 i, float out[3])
{
    std::memcpy(out, vb.data + size_t(i) * vb.stride + vb.position_offset, 12);
}

bool vertex_uv(const VertexBuffer& vb, u32 i, float short_scale, float out[2])
{
    const u8* p = vb.data + size_t(i) * vb.stride + vb.uv_offset;
    switch (vb.uv_type)
    {
    case 1: // FLOAT2
        std::memcpy(out, p, 8);
        return true;
    case 6: // SHORT2
    case 7: // SHORT4
    {
        std::int16_t s[2];
        std::memcpy(s, p, 4);
        out[0] = s[0] * short_scale;
        out[1] = s[1] * short_scale;
        return true;
    }
    default:
        return false;
    }
}

float tree_scale(const Visual& v)
{
    if (!v.has_tree_xform)
        return 1.f;
    float s = 0.f;
    for (int row = 0; row < 3; ++row)
    {
        const float* r = v.tree_xform + row * 4;
        s = std::max(s, std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]));
    }
    return s > 0.f ? s : 1.f;
}

bool source_window(const Visual& v, const Geometry& geom, const Geometry* fast, SourceWindow& out)
{
    out = {};
    if (fast && v.fast.valid)
    {
        GeomWindow w = v.fast;
        if (v.type == VT_PROGRESSIVE && !v.fast_swi.empty())
            w = apply_slide(w, v.fast_swi.front());
        if (window_fits(w, *fast))
        {
            out.window = w;
            out.fast = true;
            return true;
        }
    }
    if (!v.geom.valid)
        return false;
    GeomWindow w = v.geom;
    if (v.type == VT_PROGRESSIVE && !v.swi.empty())
        w = apply_slide(w, v.swi.front());
    else if (v.type == VT_TREE_PM && v.swi_container < geom.swis.size() && !geom.swis[v.swi_container].empty())
        w = apply_slide(w, geom.swis[v.swi_container].front());
    if (!window_fits(w, geom))
        return false;
    out.window = w;
    return true;
}
} // namespace xray::assets
