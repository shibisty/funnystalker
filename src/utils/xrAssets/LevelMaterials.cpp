// net386 (B3.4.2): см. LevelMaterials.h.
#include "LevelMaterials.h"

#include <cstring>
#include <algorithm> // net952
#include <cmath>
#include "TextureSource.h"

namespace xray::assets
{
namespace
{
bool starts_with(const std::string& s, const char* head) { return s.compare(0, std::strlen(head), head) == 0; }
bool ends_with(const std::string& s, const char* tail)
{
    const size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

struct Resolved
{
    bool found{};
    u8 flags{};
    float albedo[3]{ 0.18f, 0.18f, 0.18f }; // средний серый (линейный), если текстуры нет
    float opacity{ 1.f };
    float roughness{ 1.f };
    float metalness{};
    u32 hash{};
};

// Текстура по исходнику: .dds из gamedata/textures или из папки уровня, .thm и bump - из textures.
bool resolve_from_source(const std::string& name, const ReadFile& read_textures, const ReadFile& read_level,
    unsigned max_side, Resolved& out)
{
    std::vector<u8> dds, thm, bump;
    bool level_local = false;
    if (!read_textures(name + ".dds", dds))
    {
        if (!read_level(name + ".dds", dds))
            return false;
        level_local = true;
    }
    read_textures(name + ".thm", thm);
    bool bump_missing = false;
    if (!thm.empty())
    {
        ThmInfo info;
        std::string error;
        if (parse_thm({ thm.data(), thm.size() }, info, error) && !info.bump_name.empty())
        {
            const std::string b = normalize_texture_name(info.bump_name);
            if (!read_textures(b + ".dds", bump) && !read_level(b + ".dds", bump))
                bump_missing = true;
        }
    }
    B3Texture t;
    std::string error;
    if (!compute_texture(name, { dds.data(), dds.size() }, thm.empty() ? Span{} : Span{ thm.data(), thm.size() },
            bump.empty() ? Span{} : Span{ bump.data(), bump.size() }, bump_missing, max_side, t, error))
        return false;
    out.found = true;
    out.flags = u8(B3M_FROM_SOURCE | (level_local ? B3M_LEVEL_TEXTURE : 0));
    std::memcpy(out.albedo, t.albedo, sizeof(out.albedo));
    out.opacity = t.opacity;
    out.roughness = t.roughness;
    out.metalness = t.metalness;
    out.hash = t.hash;
    return true;
}
} // namespace

u8 classify_shader(const std::string& e)
{
    if (starts_with(e, "levels\\"))
        return B3M_TERRAIN;
    if (e == "flora\\leaf_wave")
        return B3M_FOLIAGE;
    if (e == "selflight")
        return B3M_EMISSIVE;
    if (e == "details\\lod")
        return B3M_LOD;
    if (starts_with(e, "effects\\water"))
        return B3M_WATER;
    if (starts_with(e, "effects\\wallmark"))
        return B3M_DECAL;
    if (e == "effects\\glow")
        return B3M_GLOW;
    if (e == "effects\\lightplanes")
        return B3M_LIGHT_PLANE;
    if (starts_with(e, "def_shaders\\def_aref"))
        return B3M_ALPHA_TEST;
    if (starts_with(e, "def_shaders\\def_trans") || e == "def_shaders\\def_objects_lod_trans")
        return B3M_BLEND;
    if (e == "default" || e == "flora\\trunk_wave" || starts_with(e, "def_shaders\\def_"))
        return B3M_OPAQUE;
    return B3M_OTHER;
}

ShaderString split_shader_string(const std::string& s)
{
    ShaderString r;
    const size_t slash = s.find('/');
    r.engine = normalize_texture_name(s.substr(0, slash)); // тот же нижний регистр и '\\'
    if (slash == std::string::npos)
        return r;
    size_t pos = slash + 1;
    while (pos <= s.size())
    {
        size_t comma = s.find(',', pos);
        if (comma == std::string::npos)
            comma = s.size();
        const std::string t = s.substr(pos, comma - pos);
        if (starts_with(t, "lmap#"))
            r.lightmap = true;
        else if (!t.empty() && t[0] != '$' && r.texture.empty())
            r.texture = normalize_texture_name(t);
        pos = comma + 1;
    }
    return r;
}

void build_level_materials(const Level& level, const TexturesB3* textures, const ReadFile& read_textures,
    const ReadFile& read_level, unsigned max_side, LevelB3& b3, MaterialStats& stats)
{
    stats = {};
    b3.materials.clear();
    b3.material_names.clear();
    std::map<std::string, Resolved> cache;
    std::map<std::string, u32> name_offset;
    for (size_t k = 1; k < level.shaders.size(); ++k)
    {
        const ShaderString s = split_shader_string(level.shaders[k]);
        B3ShaderMaterial m{};
        m.shader = u32(k);
        m.cls = classify_shader(s.engine);
        if (s.lightmap)
            m.flags |= B3M_LIGHTMAP;
        if (s.engine == "def_shaders\\def_vertex" || ends_with(s.engine, "_v"))
            m.flags |= B3M_VERTEX_LIT;

        auto it = cache.find(s.texture);
        if (it == cache.end())
        {
            Resolved r;
            if (!s.texture.empty())
            {
                if (const B3Texture* t = textures ? find_texture(*textures, s.texture) : nullptr)
                {
                    r.found = true;
                    std::memcpy(r.albedo, t->albedo, sizeof(r.albedo));
                    r.opacity = t->opacity;
                    r.roughness = t->roughness;
                    r.metalness = t->metalness;
                    r.hash = t->hash;
                }
                else
                    resolve_from_source(s.texture, read_textures, read_level, max_side, r);
            }
            if (!r.found)
                r.flags = B3M_TEXTURE_MISSING;
            it = cache.emplace(s.texture, r).first;
        }
        const Resolved& r = it->second;
        m.flags |= r.flags;
        std::memcpy(m.albedo, r.albedo, sizeof(m.albedo));
        m.opacity = r.opacity;
        m.roughness = r.roughness;
        m.metalness = r.metalness;
        m.texture_hash = r.hash;

        const auto [off, added] = name_offset.emplace(s.texture, u32(b3.material_names.size()));
        if (added)
        {
            b3.material_names += s.texture;
            b3.material_names.push_back('\0');
        }
        m.texture = off->second;
        b3.materials.push_back(m);

        ++stats.shaders;
        ++stats.by_class[m.cls];
        if (m.flags & B3M_TEXTURE_MISSING)
        {
            ++stats.missing;
            if (stats.missing_names.size() < 16)
                stats.missing_names.push_back(level.shaders[k]);
        }
        else if (m.flags & B3M_LEVEL_TEXTURE)
            ++stats.level_local;
        else if (m.flags & B3M_FROM_SOURCE)
            ++stats.from_source;
        else
            ++stats.from_b3;
    }
}

std::vector<u8> build_level_heightmap(const Level& level, const Geometry& geom, const ReadFile& read_textures,
    const ReadFile& read_level, float cell, HeightmapStats& stats, std::vector<u8>* preview_rgba)
{
    stats = {};
    stats.cell = cell;
    struct Tex
    {
        u32 w{}, h{};
        std::vector<u8> rgba;
    };
    std::map<std::string, Tex> textures;
    const auto texture = [&](const std::string& name) -> const Tex* {
        auto it = textures.find(name);
        if (it != textures.end())
            return it->second.rgba.empty() ? nullptr : &it->second;
        Tex& t = textures[name];
        std::vector<u8> dds;
        if (!read_level(name + ".dds", dds) && !read_textures(name + ".dds", dds))
            return nullptr;
        DdsInfo info;
        DdsMip mip;
        std::string error;
        if (!parse_dds({ dds.data(), dds.size() }, info, error) ||
            !dds_mip({ dds.data(), dds.size() }, info, dds_pick_mip(info, 1024), mip) || !decode_mip(info, mip, t.rgba, error))
        {
            t.rgba.clear();
            return nullptr;
        }
        t.w = mip.width;
        t.h = mip.height;
        if (stats.texture.empty())
            stats.texture = name;
        return &t;
    };
    // 1. Треугольники террейна и границы
    struct Tri
    {
        float p[3][3];
        float uv[3][2];
        const Tex* tex;
    };
    std::vector<Tri> tris;
    float bmin[3] = { 1e30f, 1e30f, 1e30f }, bmax[3] = { -1e30f, -1e30f, -1e30f };
    for (const Visual& v : level.visuals)
    {
        if (v.shader >= level.shaders.size() || (v.type != VT_NORMAL && v.type != VT_PROGRESSIVE))
            continue;
        const ShaderString s = split_shader_string(level.shaders[v.shader]);
        if (classify_shader(s.engine) != B3M_TERRAIN)
            continue;
        SourceWindow sw;
        if (!source_window(v, geom, nullptr, sw))
            continue;
        const GeomWindow& w = sw.window;
        const VertexBuffer& vb = geom.vb[w.vb];
        const std::vector<u16>& ib = geom.ib[w.ib];
        const Tex* tex = s.texture.empty() ? nullptr : texture(s.texture);
        for (u32 k = 0; k + 2 < w.icount; k += 3)
        {
            Tri t{};
            bool ok = true;
            for (int j = 0; j < 3 && ok; ++j)
            {
                const u16 i = ib[w.ibase + k + j];
                ok = i < w.vcount;
                if (!ok)
                    break;
                vertex_position(vb, w.vbase + i, t.p[j]);
                if (!vertex_uv(vb, w.vbase + i, 1.f, t.uv[j]))
                    t.uv[j][0] = t.uv[j][1] = 0.f;
                for (int a = 0; a < 3; ++a)
                {
                    bmin[a] = std::min(bmin[a], t.p[j][a]);
                    bmax[a] = std::max(bmax[a], t.p[j][a]);
                }
            }
            if (!ok)
                continue;
            t.tex = tex;
            tris.push_back(t);
        }
    }
    stats.terrain_tris = u32(tris.size());
    if (tris.empty())
        return {};
    // net953: uv террейна по вершине - не годится (прогон net952: цвет шумом - SHORT2 без масштаба / плитка), текстура
    // террейна натянута на весь уровень: uv = a·x + b·z + c - наименьшими квадратами по вершинам, затем в [0, 1] по
    // углам границ (масштаб и сдвиг uv не важны)
    double S[3][3]{}, Su[3]{}, Sv[3]{};
    for (const Tri& t : tris)
        for (int j = 0; j < 3; ++j)
        {
            const double r[3] = { t.p[j][0], t.p[j][2], 1.0 };
            for (int a = 0; a < 3; ++a)
            {
                for (int b = 0; b < 3; ++b)
                    S[a][b] += r[a] * r[b];
                Su[a] += r[a] * t.uv[j][0];
                Sv[a] += r[a] * t.uv[j][1];
            }
        }
    const auto solve = [&](const double rhs[3], double out[3]) {
        const double d = S[0][0] * (S[1][1] * S[2][2] - S[1][2] * S[2][1]) - S[0][1] * (S[1][0] * S[2][2] - S[1][2] * S[2][0]) +
            S[0][2] * (S[1][0] * S[2][1] - S[1][1] * S[2][0]);
        if (std::fabs(d) < 1e-12)
            return false;
        for (int k = 0; k < 3; ++k)
        {
            double m[3][3];
            std::memcpy(m, S, sizeof(m));
            for (int a = 0; a < 3; ++a)
                m[a][k] = rhs[a];
            out[k] = (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                         m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])) / d;
        }
        return true;
    };
    double fu[3]{}, fv[3]{};
    const bool fitted = solve(Su, fu) && solve(Sv, fv);
    double umin = 1e30, umax = -1e30, vmin = 1e30, vmax = -1e30;
    for (int c = 0; c < 4; ++c)
    {
        const double x = (c & 1) ? bmax[0] : bmin[0], z = (c & 2) ? bmax[2] : bmin[2];
        const double u = fu[0] * x + fu[1] * z + fu[2], v = fv[0] * x + fv[1] * z + fv[2];
        umin = std::min(umin, u), umax = std::max(umax, u), vmin = std::min(vmin, v), vmax = std::max(vmax, v);
    }
    if (umin >= -0.05 && umax <= 1.05 && vmin >= -0.05 && vmax <= 1.05) // uv уже в [0, 1] - текстура может быть шире границ
        umin = vmin = 0.0, umax = vmax = 1.0;
    const Tex* gtex = nullptr;
    for (const Tri& t : tris)
        if (t.tex)
        {
            gtex = t.tex;
            break;
        }
    // 2. Сетка: наибольшая высота в центре клетки, цвет - по uv той же точки
    const u32 W = u32(std::ceil((bmax[0] - bmin[0]) / cell)) + 1, H = u32(std::ceil((bmax[2] - bmin[2]) / cell)) + 1;
    std::vector<float> height(size_t(W) * H, -1e30f);
    std::vector<u32> color(size_t(W) * H, 0u);
    for (const Tri& t : tris)
    {
        const float xmin = std::min({ t.p[0][0], t.p[1][0], t.p[2][0] }), xmax = std::max({ t.p[0][0], t.p[1][0], t.p[2][0] });
        const float zmin = std::min({ t.p[0][2], t.p[1][2], t.p[2][2] }), zmax = std::max({ t.p[0][2], t.p[1][2], t.p[2][2] });
        const int cx0 = std::max(0, int(std::ceil((xmin - bmin[0]) / cell - 0.5f)));
        const int cx1 = std::min(int(W) - 1, int(std::floor((xmax - bmin[0]) / cell - 0.5f)));
        const int cz0 = std::max(0, int(std::ceil((zmin - bmin[2]) / cell - 0.5f)));
        const int cz1 = std::min(int(H) - 1, int(std::floor((zmax - bmin[2]) / cell - 0.5f)));
        const float ax = t.p[0][0], az = t.p[0][2];
        const float e1x = t.p[1][0] - ax, e1z = t.p[1][2] - az, e2x = t.p[2][0] - ax, e2z = t.p[2][2] - az;
        const float det = e1x * e2z - e2x * e1z;
        if (std::fabs(det) < 1e-8f)
            continue;
        for (int cz = cz0; cz <= cz1; ++cz)
            for (int cx = cx0; cx <= cx1; ++cx)
            {
                const float px = bmin[0] + (float(cx) + 0.5f) * cell - ax, pz = bmin[2] + (float(cz) + 0.5f) * cell - az;
                const float b1 = (px * e2z - e2x * pz) / det, b2 = (e1x * pz - px * e1z) / det, b0 = 1.f - b1 - b2;
                if (b0 < -1e-4f || b1 < -1e-4f || b2 < -1e-4f)
                    continue;
                const float y = b0 * t.p[0][1] + b1 * t.p[1][1] + b2 * t.p[2][1];
                const size_t c = size_t(cz) * W + cx;
                if (y <= height[c])
                    continue;
                height[c] = y;
                u32 rgba = 0xFF808080u;
                if (gtex && fitted && umax > umin && vmax > vmin)
                {
                    const double wx = px + ax, wz = pz + az;
                    const float u = float(std::clamp((fu[0] * wx + fu[1] * wz + fu[2] - umin) / (umax - umin), 0.0, 1.0));
                    const float v = float(std::clamp((fv[0] * wx + fv[1] * wz + fv[2] - vmin) / (vmax - vmin), 0.0, 1.0));
                    const u32 tx = std::min(gtex->w - 1, u32(u * gtex->w)), ty = std::min(gtex->h - 1, u32(v * gtex->h));
                    const u8* q = &gtex->rgba[(size_t(ty) * gtex->w + tx) * 4];
                    rgba = u32(q[0]) | (u32(q[1]) << 8) | (u32(q[2]) << 16) | 0xFF000000u;
                }
                color[c] = rgba;
            }
    }
    float hmin = 1e30f, hmax = -1e30f;
    for (float y : height)
        if (y > -1e29f)
        {
            hmin = std::min(hmin, y);
            hmax = std::max(hmax, y);
            ++stats.covered;
        }
    if (!stats.covered)
        return {};
    if (hmax - hmin < 0.01f)
        hmax = hmin + 0.01f;
    B3Heightmap hdr{};
    hdr.x0 = bmin[0];
    hdr.z0 = bmin[2];
    hdr.cell = cell;
    hdr.w = W;
    hdr.h = H;
    hdr.hmin = hmin;
    hdr.hmax = hmax;
    hdr.covered = stats.covered;
    std::vector<u8> out(sizeof(hdr) + size_t(W) * H * (2 + 4));
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    u16* hq = reinterpret_cast<u16*>(out.data() + sizeof(hdr));
    for (size_t c = 0; c < height.size(); ++c)
        hq[c] = height[c] > -1e29f ? u16(std::lround((height[c] - hmin) / (hmax - hmin) * 65534.f)) : u16(0xFFFF);
    std::memcpy(out.data() + sizeof(hdr) + size_t(W) * H * 2, color.data(), color.size() * 4);
    stats.w = W;
    stats.h = H;
    stats.hmin = hmin;
    stats.hmax = hmax;
    if (preview_rgba)
    {
        // слева - цвет, справа - высота (серым), строки сверху вниз - от дальнего z
        preview_rgba->assign(size_t(W) * 2 * H * 4, 0);
        for (u32 z = 0; z < H; ++z)
            for (u32 x = 0; x < W; ++x)
            {
                const size_t c = size_t(z) * W + x;
                u8* a = &(*preview_rgba)[((size_t(H - 1 - z) * W * 2) + x) * 4];
                u8* b = a + size_t(W) * 4;
                std::memcpy(a, &color[c], 4);
                const u8 g = height[c] > -1e29f ? u8(std::lround((height[c] - hmin) / (hmax - hmin) * 255.f)) : 0;
                b[0] = b[1] = b[2] = g;
                b[3] = 255;
            }
    }
    return out;
}

const char* material_texture(const LevelB3& b3, const B3ShaderMaterial& m)
{
    return m.texture < b3.material_names.size() ? b3.material_names.c_str() + m.texture : "";
}
} // namespace xray::assets
