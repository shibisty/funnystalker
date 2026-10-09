// net386 (B3.4.2): см. LevelMaterials.h.
#include "LevelMaterials.h"

#include <cstring>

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

const char* material_texture(const LevelB3& b3, const B3ShaderMaterial& m)
{
    return m.texture < b3.material_names.size() ? b3.material_names.c_str() + m.texture : "";
}
} // namespace xray::assets
