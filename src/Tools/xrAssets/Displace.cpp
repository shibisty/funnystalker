// net1078 (VG0): см. Displace.h.
#include "Displace.h"

#include "LevelMaterials.h"
#include "TextureSource.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>

namespace xray::assets
{
namespace
{
constexpr const char* class_names[8] = { "brick", "concrete", "metal", "tile", "wood", "plaster", "glass", "other" };

std::string trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return s.substr(a, b - a);
}

std::string lower_slash(std::string s)
{
    for (char& c : s)
    {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    }
    return s;
}

struct LtxItem
{
    std::string section, key, value;
};

std::vector<LtxItem> parse_ltx(const std::vector<u8>& bytes)
{
    std::vector<LtxItem> out;
    std::string text(bytes.begin(), bytes.end());
    if (text.size() >= 3 && u8(text[0]) == 0xEF && u8(text[1]) == 0xBB && u8(text[2]) == 0xBF)
        text.erase(0, 3);
    std::string section;
    size_t pos = 0;
    while (pos <= text.size())
    {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos)
            nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        if (const size_t semi = line.find(';'); semi != std::string::npos)
            line.erase(semi);
        line = trim(line);
        if (line.empty())
            continue;
        if (line.front() == '[')
        {
            const size_t e = line.find(']');
            section = lower_slash(line.substr(1, e == std::string::npos ? std::string::npos : e - 1));
            continue;
        }
        LtxItem it;
        it.section = section;
        if (const size_t eq = line.find('='); eq != std::string::npos)
        {
            it.key = lower_slash(trim(line.substr(0, eq)));
            it.value = trim(line.substr(eq + 1));
        }
        else
            it.key = lower_slash(line);
        out.push_back(std::move(it));
    }
    return out;
}

struct PomRules
{
    std::vector<std::pair<std::string, int>> classes;
    std::map<std::string, float> own_depth; // [textures]: имя = глубина
    std::map<std::string, float> autos;     // [auto]: имя карты нормалей = множитель
};

int class_id(const std::string& v)
{
    for (int i = 0; i < 8; ++i)
        if (v.find(class_names[i]) != std::string::npos)
            return i;
    return 7;
}

PomRules load_rules(const ReadFile& read_configs)
{
    PomRules r;
    std::vector<u8> b;
    if (read_configs("dg_pom_materials.ltx", b))
        for (const LtxItem& it : parse_ltx(b))
        {
            if (it.section == "classes" && !it.key.empty())
                r.classes.emplace_back(it.key, class_id(it.value));
            else if (it.section == "textures" && !it.key.empty() && !it.value.empty())
                r.own_depth[it.key] = float(std::atof(it.value.c_str()));
        }
    b.clear();
    if (read_configs("dg_pom_auto.ltx", b))
        for (const LtxItem& it : parse_ltx(b))
            if (it.section == "auto" && !it.key.empty())
                r.autos[it.key] = float(std::atof(it.value.c_str()));
    return r;
}


// Карта высот: <bump>#.dds (альфа), bump - из .thm основной текстуры (как в uber_deffer.cpp: fnameB = fnameA + "#").
VgHeight load_height(const std::string& texture, const ReadFile& read_textures, const ReadFile& read_level,
    unsigned side)
{
    VgHeight h;
    std::vector<u8> thm;
    if (!read_textures(texture + ".thm", thm) && !read_level(texture + ".thm", thm))
        return h;
    ThmInfo info;
    std::string error;
    if (!parse_thm({ thm.data(), thm.size() }, info, error) || info.bump_name.empty())
        return h;
    h.bump = normalize_texture_name(info.bump_name);
    std::vector<u8> dds;
    if (!read_textures(h.bump + "#.dds", dds) && !read_level(h.bump + "#.dds", dds))
        return h;
    DdsInfo di;
    if (!parse_dds({ dds.data(), dds.size() }, di, error))
        return h;
    h.found = true;
    h.full_w = di.width;
    h.full_h = di.height;
    if (!di.has_alpha)
        return h;
    DdsMip mip;
    std::vector<u8> rgba;
    if (!dds_mip({ dds.data(), dds.size() }, di, dds_pick_mip(di, side), mip) || !decode_mip(di, mip, rgba, error))
        return h;
    h.w = mip.width;
    h.h = mip.height;
    h.alpha.resize(rgba.size() / 4);
    u32 hist[256]{};
    size_t n = 0;
    for (size_t i = 3; i < rgba.size(); i += 4, ++n)
    {
        ++hist[rgba[i]];
        h.alpha[n] = rgba[i];
    }
    if (!n)
        return h;
    const auto at = [&](double q) {
        const size_t want = size_t(q * double(n));
        size_t acc = 0;
        for (int v = 0; v < 256; ++v)
        {
            acc += hist[v];
            if (acc > want)
                return v;
        }
        return 255;
    };
    h.spread = float(at(0.95) - at(0.05)) / 255.f;
    return h;
}


void add(VgBucket& b, u64 src, u64 dense)
{
    ++b.visuals;
    b.src_tris += src;
    b.dense_tris += dense;
}
} // namespace

// net1079: разброс высот (p95 - p5, 0..1) в uv-следе треугольника; след больше текстуры - разброс всей карты.
float vg_local_spread(const VgHeight& h, const float uv[3][2])
{
    if (h.alpha.empty() || !h.w || !h.h)
        return h.spread;
    float lo[2] = { std::min({ uv[0][0], uv[1][0], uv[2][0] }), std::min({ uv[0][1], uv[1][1], uv[2][1] }) };
    float hi[2] = { std::max({ uv[0][0], uv[1][0], uv[2][0] }), std::max({ uv[0][1], uv[1][1], uv[2][1] }) };
    if (hi[0] - lo[0] >= 1.f || hi[1] - lo[1] >= 1.f)
        return h.spread;
    constexpr int N = 8;
    u8 samples[N * N];
    int count = 0;
    const double d = (double(uv[1][1]) - uv[2][1]) * (uv[0][0] - uv[2][0]) + (double(uv[2][0]) - uv[1][0]) * (uv[0][1] - uv[2][1]);
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i)
        {
            const float u = lo[0] + (hi[0] - lo[0]) * (float(i) + 0.5f) / N;
            const float v = lo[1] + (hi[1] - lo[1]) * (float(j) + 0.5f) / N;
            if (std::fabs(d) > 1e-12)
            {
                const double a = ((double(uv[1][1]) - uv[2][1]) * (u - uv[2][0]) + (double(uv[2][0]) - uv[1][0]) * (v - uv[2][1])) / d;
                const double b = ((double(uv[2][1]) - uv[0][1]) * (u - uv[2][0]) + (double(uv[0][0]) - uv[2][0]) * (v - uv[2][1])) / d;
                if (a < 0.0 || b < 0.0 || a + b > 1.0)
                    continue;
            }
            const float fu = u - std::floor(u), fv = v - std::floor(v);
            const u32 x = std::min<u32>(u32(fu * float(h.w)), h.w - 1), y = std::min<u32>(u32(fv * float(h.h)), h.h - 1);
            samples[count++] = h.alpha[size_t(y) * h.w + x];
        }
    if (count < 2)
        return h.spread;
    std::sort(samples, samples + count);
    return float(samples[std::min(count - 1, int(0.95f * float(count)))] - samples[int(0.05f * float(count))]) / 255.f;
}

VgMaterials vg_load_materials(const Level& level, const ReadFile& read_textures, const ReadFile& read_level,
    const ReadFile& read_configs, const VgOptions& o)
{
    VgMaterials out;
    const PomRules rules = load_rules(read_configs);
    std::vector<VgSlot>& slots = out.slots;
    slots.resize(level.shaders.size());
    for (size_t i = 1; i < level.shaders.size(); ++i)
    {
        const ShaderString ss = split_shader_string(level.shaders[i]);
        VgSlot& s = slots[i];
        s.cls = classify_shader(ss.engine);
        s.texture = ss.texture;
        if (s.cls != B3M_OPAQUE || s.texture.empty())
            continue;
        const std::string t = lower_slash(s.texture);
        for (const auto& [key, id] : rules.classes)
            if (t.find(key) != std::string::npos)
            {
                s.pom_cls = id;
                break;
            }
        s.height = load_height(t, read_textures, read_level, o.height_side);
        float depth = o.depth[s.pom_cls];
        if (auto it = rules.autos.find(s.height.bump); it != rules.autos.end())
            depth *= it->second;
        if (auto it = rules.own_depth.find(t); it != rules.own_depth.end())
            depth = it->second;
        s.depth = depth;
        s.opaque_bump = s.height.found;
        if (!s.height.found)
            ++out.missing_height;
    }
    return out;
}

VgStats vg_census(const Level& level, const Geometry& geom, const ReadFile& read_textures, const ReadFile& read_level,
    const ReadFile& read_configs, const VgOptions& o)
{
    const auto t0 = std::chrono::steady_clock::now();
    VgStats st;
    VgMaterials mats = vg_load_materials(level, read_textures, read_level, read_configs, o);
    st.missing_height = mats.missing_height;
    const std::vector<VgSlot>& slots = mats.slots;

    std::map<std::string, VgTexture> by_texture;
    const double dense_cap = double(o.max_factor) * double(o.max_factor);

    for (const Visual& v : level.visuals)
    {
        if (v.type != VT_NORMAL && v.type != VT_PROGRESSIVE)
            continue;
        SourceWindow sw;
        if (!source_window(v, geom, nullptr, sw) || !sw.window.valid || v.shader >= slots.size())
            continue;
        const GeomWindow& w = sw.window;
        const VertexBuffer& vb = geom.vb[w.vb];
        const std::vector<u16>& ib = geom.ib[w.ib];
        const VgSlot& s = slots[v.shader];
        const u64 src = w.icount / 3;

        if (s.cls == B3M_TERRAIN)
        {
            add(st.terrain, src, src);
            continue;
        }
        if (s.cls != B3M_OPAQUE)
        {
            add(st.other, src, src);
            continue;
        }
        if (!s.opaque_bump)
        {
            add(st.no_height, src, src);
            continue;
        }

        u64 dense = 0;
        bool relief = false;
        float max_disp = 0.f;
        for (u32 k = 0; k + 2 < w.icount; k += 3)
        {
            u32 idx[3] = { ib[w.ibase + k], ib[w.ibase + k + 1], ib[w.ibase + k + 2] };
            if (idx[0] >= w.vcount || idx[1] >= w.vcount || idx[2] >= w.vcount)
            {
                ++dense;
                continue;
            }
            float p[3][3], uv[3][2];
            bool has_uv = true;
            for (int c = 0; c < 3; ++c)
            {
                vertex_position(vb, w.vbase + idx[c], p[c]);
                has_uv = has_uv && vertex_uv(vb, w.vbase + idx[c], 1.f / 1024.f, uv[c]);
            }
            const auto len3 = [](const float* a, const float* b) {
                const double x = double(a[0]) - b[0], y = double(a[1]) - b[1], z = double(a[2]) - b[2];
                return std::sqrt(x * x + y * y + z * z);
            };
            const double l01 = len3(p[0], p[1]), l12 = len3(p[1], p[2]), l20 = len3(p[2], p[0]);
            const double e1[3] = { double(p[1][0]) - p[0][0], double(p[1][1]) - p[0][1], double(p[1][2]) - p[0][2] };
            const double e2[3] = { double(p[2][0]) - p[0][0], double(p[2][1]) - p[0][1], double(p[2][2]) - p[0][2] };
            const double cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2],
                         cz = e1[0] * e2[1] - e1[1] * e2[0];
            const double area = 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
            double wpu = 1.0;
            if (has_uv)
            {
                const auto uvlen = [&](int a, int b) {
                    const double x = double(uv[a][0]) - uv[b][0], y = double(uv[a][1]) - uv[b][1];
                    return std::max(std::sqrt(x * x + y * y), 1e-5);
                };
                wpu = (l01 / uvlen(0, 1) + l12 / uvlen(1, 2) + l20 / uvlen(2, 0)) / 3.0;
            }
            // dg_pom_tess_disp: h * 0.0156 * r_pom_scale * глубина класса * min(wpu, 50) * gain; h - 0..1 по карте.
            // net1079: h - разброс карты в следе треугольника, ребро не мельче min_edge_texels текселей карты
            const float spread = has_uv ? vg_local_spread(s.height, uv) : s.height.spread;
            float disp = spread * 0.0156f * o.scale * s.depth * float(std::min(wpu, 50.0)) * o.gain;
            if (o.cap_m > 0.f)
                disp = std::min(disp, o.cap_m);
            const double texel_m = wpu / double(std::max<u32>(std::max(s.height.full_w, s.height.full_h), 1u));
            const double edge = std::max(double(o.edge_m), double(o.min_edge_texels) * texel_m);
            u64 d_tri = 1;
            if (disp >= o.relief_min_m)
            {
                relief = true;
                max_disp = std::max(max_disp, disp);
                d_tri = u64(std::clamp(std::llround(area / (0.4330127 * edge * edge)), 1ll, llround(dense_cap)));
            }
            dense += d_tri;
            const int bin = disp < 0.002f ? 0 : disp < 0.005f ? 1 : disp < 0.01f ? 2 : disp < 0.02f ? 3 : disp < o.cap_m - 1e-6f ? 4 : 5;
            ++st.bin_src[bin];
            st.bin_dense[bin] += d_tri;
        }
        add(relief ? st.relief : st.flat, src, dense);

        VgTexture& t = by_texture[s.texture];
        if (t.texture.empty())
        {
            t.texture = s.texture;
            t.cls = class_names[s.pom_cls];
            t.depth = s.depth;
            t.spread = s.height.spread;
        }
        t.relief = t.relief || relief;
        t.max_disp_m = std::max(t.max_disp_m, max_disp);
        ++t.b.visuals;
        t.b.src_tris += src;
        t.b.dense_tris += dense;
    }

    for (auto& [name, t] : by_texture)
        st.textures.push_back(std::move(t));
    std::sort(st.textures.begin(), st.textures.end(),
        [](const VgTexture& a, const VgTexture& b) { return a.b.dense_tris > b.b.dense_tris; });
    st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return st;
}
} // namespace xray::assets
