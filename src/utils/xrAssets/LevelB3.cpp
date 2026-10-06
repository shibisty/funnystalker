// net378 (B3.1): см. LevelB3.h.
#include "LevelB3.h"
#include "ShadowMask.h" // net390

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <thread>
#include <tuple>

namespace xray::assets
{
namespace
{
bool proxied_type(u8 type) { return type == VT_NORMAL || type == VT_PROGRESSIVE; }

void put(std::vector<u8>& out, const void* data, size_t size)
{
    const u8* p = static_cast<const u8*>(data);
    out.insert(out.end(), p, p + size);
}

void put_chunk(std::vector<u8>& out, u32 id, const std::vector<u8>& body)
{
    const u32 size = u32(body.size());
    put(out, &id, 4);
    put(out, &size, 4);
    put(out, body.data(), body.size());
}

// net389: уникальная сетка дерева - окно level.geom и строка шейдера.
struct TreeKey
{
    u32 vb, vbase, vcount, ib, ibase, icount, shader;
    bool operator<(const TreeKey& o) const
    {
        return std::tie(vb, vbase, vcount, ib, ibase, icount, shader) <
            std::tie(o.vb, o.vbase, o.vcount, o.ib, o.ibase, o.icount, o.shader);
    }
};

struct TreeMesh
{
    GeomWindow window;
    u32 instances{};
    float max_scale{};
};

std::map<TreeKey, TreeMesh> tree_meshes(const Level& level, const Geometry& geom)
{
    std::map<TreeKey, TreeMesh> out;
    for (const Visual& v : level.visuals)
    {
        SourceWindow s;
        if ((v.type != VT_TREE_ST && v.type != VT_TREE_PM) || !source_window(v, geom, nullptr, s))
            continue;
        const GeomWindow& w = s.window;
        TreeMesh& m = out[{ w.vb, w.vbase, w.vcount, w.ib, w.ibase, w.icount, v.shader }];
        m.window = w;
        ++m.instances;
        m.max_scale = std::max(m.max_scale, tree_scale(v));
    }
    return out;
}

template <typename T>
bool read_pool(Span file, u32 id, size_t element, std::vector<T>& out, std::string& error)
{
    const Span c = find_chunk(file, id);
    u32 n = 0;
    if (!c.data || c.size < 4 || (std::memcpy(&n, c.data, 4), 4 + size_t(n) * element != c.size))
    {
        error = "level.b3: tree chunk " + std::to_string(id) + " missing or size mismatch";
        return false;
    }
    out.resize(size_t(n) * element / sizeof(T));
    std::memcpy(out.data(), c.data + 4, size_t(n) * element);
    return true;
}

struct Slot
{
    bool built{};
    bool failed{};
    SourceWindow source;
    ProxyResult result;
};
} // namespace

LevelB3 build_level_b3(const Level& level, const Geometry& geom, const Geometry* fast, u64 size_level, u64 size_geom,
    u64 size_geomx, const BuildOptions& options, BuildStats& stats)
{
    const auto t0 = std::chrono::steady_clock::now();
    stats = {};
    stats.visuals = u32(level.visuals.size());

    // По видимому - независимо: считаем на потоках в свои ячейки, собираем по порядку (файл один и
    // тот же при любом числе потоков).
    std::vector<Slot> slots(level.visuals.size());
    std::atomic<size_t> next{ 0 };
    const auto work = [&] {
        for (size_t k; (k = next.fetch_add(1)) < slots.size();)
        {
            const Visual& v = level.visuals[k];
            Slot& s = slots[k];
            if (!proxied_type(v.type) || !source_window(v, geom, fast, s.source))
                continue;
            const Geometry& g = s.source.fast ? *fast : geom;
            const GeomWindow& w = s.source.window;
            s.built = build_proxy(g.vb[w.vb], g.ib[w.ib], w, options.proxy, s.result);
            s.failed = !s.built;
        }
    };
    unsigned threads = options.threads ? options.threads : std::max(1u, std::thread::hardware_concurrency());
    threads = std::min<unsigned>(threads, 64);
    std::vector<std::thread> pool;
    for (unsigned i = 1; i < threads; ++i)
        pool.emplace_back(work);
    work();
    for (std::thread& t : pool)
        t.join();

    LevelB3 b3;
    b3.header.version = b3_version;
    b3.header.flags = options.proxy.lock_border ? u32(B3_FLAG_LOCK_BORDER) : 0u;
    b3.header.error = options.proxy.error;
    b3.header.visuals = u32(level.visuals.size());
    b3.header.size_level = size_level;
    b3.header.size_geom = size_geom;
    b3.header.size_geomx = size_geomx;
    for (size_t k = 0; k < slots.size(); ++k)
    {
        const Slot& s = slots[k];
        stats.failed += s.failed;
        if (!s.built)
            continue;
        const GeomWindow& w = s.source.window;
        B3ProxyVisual r{};
        r.visual = u32(k);
        r.source = s.source.fast ? B3_SOURCE_GEOMX : B3_SOURCE_GEOM;
        r.flags = u8(b3.header.flags);
        r.vb = w.vb, r.vbase = w.vbase, r.vcount = w.vcount;
        r.ib = w.ib, r.ibase = w.ibase, r.icount = w.icount;
        r.hash = s.result.hash;
        r.proxy_offset = u32(b3.indices.size());
        r.proxy_count = u32(s.result.indices.size());
        r.error = s.result.error;
        b3.indices.insert(b3.indices.end(), s.result.indices.begin(), s.result.indices.end());
        b3.visuals.push_back(r);

        ++stats.proxied;
        stats.tris += w.icount / 3;
        stats.proxy_tris += r.proxy_count / 3;
        stats.max_error = std::max(stats.max_error, r.error);
        BuildStats::Type& t = stats.by_type[level.visuals[k].type];
        ++t.visuals;
        t.tris += w.icount / 3;
        t.proxy_tris += r.proxy_count / 3;
    }
    // net389 (B3.3): деревья - прокси на уникальную сетку. Сеток ~100 на уровень - без потоков.
    for (const auto& [key, mesh] : tree_meshes(level, geom))
    {
        const GeomWindow& w = mesh.window;
        B3TreeProxy r{};
        r.shader = key.shader;
        r.kind = tree_kind(level.shaders[key.shader]);
        r.vb = w.vb, r.vbase = w.vbase, r.vcount = w.vcount;
        r.ib = w.ib, r.ibase = w.ibase, r.icount = w.icount;
        r.hash = window_hash(geom.vb[w.vb], geom.ib[w.ib], w);
        r.instances = mesh.instances;
        r.max_scale = mesh.max_scale;
        r.index_offset = u32(b3.tree_indices.size());
        BuildStats::Tree& t = stats.trees[r.kind];
        ++t.meshes;
        t.instances += mesh.instances;
        t.tris += u64(mesh.instances) * (w.icount / 3);
        if (r.kind != B3TK_LEAF) // крона - как есть (net391: разрежение карточек сдвигает тень, assets_plan §B3.3)
        {
            // Вершины - в координатах модели: ошибка делится на наибольший масштаб экземпляра. net390: тонкие
            // ветви при 5 см схлопываются (тень пропадает) - ошибка уменьшается, пока маска тени не сойдётся.
            const VertexBuffer& vb = geom.vb[w.vb];
            const std::vector<u16>& ib = geom.ib[w.ib];
            const float steps[] = { 1.f, 0.5f, 0.25f, 0.1f };
            float errors[std::size(steps)];
            for (size_t k = 0; k < std::size(steps); ++k)
                errors[k] = options.proxy.error * steps[k] / mesh.max_scale;
            ShadowFit fit; // net392: подбор вынесен в ShadowMask (то же для частей моделей)
            if (fit_proxy_by_shadow(vb, ib, w, tree_mask_mesh(vb, ib, w, nullptr, 0), options.proxy, errors,
                    std::size(errors), options.tree_shadow_tolerance, options.tree_mask_resolution, fit))
            {
                const ProxyResult& pr = fit.proxy;
                r.index_count = u32(pr.indices.size());
                r.error = pr.error * mesh.max_scale;
                r.shadow_diff = u16(std::min(65535.f, std::round(fit.shadow_diff * 10000.f)));
                b3.tree_indices.insert(b3.tree_indices.end(), pr.indices.begin(), pr.indices.end());
                ++t.proxied;
                t.refined += fit.step > 0;
                t.max_error = std::max(t.max_error, r.error);
                t.max_shadow_diff = std::max(t.max_shadow_diff, fit.shadow_diff);
            }
            stats.failed += !fit.built;
            t.rejected += fit.rejected;
        }
        t.proxy_tris += u64(mesh.instances) * ((r.index_count ? r.index_count : w.icount) / 3);
        b3.trees.push_back(r);
    }
    stats.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return b3;
}

u8 tree_kind(const std::string& shader)
{
    const std::string engine = shader.substr(0, shader.find('/'));
    if (engine.find("leaf_wave") != std::string::npos)
        return B3TK_LEAF;
    if (engine.find("trunk_wave") != std::string::npos)
        return B3TK_TRUNK;
    return B3TK_OPAQUE;
}

std::vector<u8> write_level_b3(const LevelB3& b3)
{
    std::vector<u8> out, body;
    put(body, &b3.header, sizeof(b3.header));
    put_chunk(out, B3_HEADER, body);

    body.clear();
    const u32 visuals = u32(b3.visuals.size());
    put(body, &visuals, 4);
    put(body, b3.visuals.data(), b3.visuals.size() * sizeof(B3ProxyVisual));
    put_chunk(out, B3_PROXY_VISUALS, body);

    body.clear();
    const u32 indices = u32(b3.indices.size());
    put(body, &indices, 4);
    put(body, b3.indices.data(), b3.indices.size() * sizeof(u16));
    put_chunk(out, B3_PROXY_INDICES, body);

    if (!b3.materials.empty()) // net386
    {
        body.clear();
        const u32 materials = u32(b3.materials.size());
        put(body, &materials, 4);
        put(body, b3.materials.data(), b3.materials.size() * sizeof(B3ShaderMaterial));
        put(body, b3.material_names.data(), b3.material_names.size());
        put_chunk(out, B3_SHADER_MATERIALS, body);
    }
    if (!b3.trees.empty()) // net389
    {
        const auto pool = [&](u32 id, const void* data, u32 count, size_t element) {
            body.clear();
            put(body, &count, 4);
            put(body, data, count * element);
            put_chunk(out, id, body);
        };
        pool(B3_TREE_PROXIES, b3.trees.data(), u32(b3.trees.size()), sizeof(B3TreeProxy));
        pool(B3_TREE_INDICES, b3.tree_indices.data(), u32(b3.tree_indices.size()), sizeof(u16));
        pool(B3_TREE_VERTICES, b3.tree_vertices.data(), u32(b3.tree_vertices.size() / b3_tree_vertex_size),
            b3_tree_vertex_size);
    }
    return out;
}

bool read_level_b3(Span file, LevelB3& out, std::string& error)
{
    out = {};
    const Span h = find_chunk(file, B3_HEADER);
    if (!h.data || h.size < sizeof(B3Header))
    {
        error = "level.b3: no header";
        return false;
    }
    std::memcpy(&out.header, h.data, sizeof(B3Header));
    if (out.header.version != b3_version)
    {
        error = "level.b3: version " + std::to_string(out.header.version) + ", expected " + std::to_string(b3_version);
        return false;
    }
    const Span v = find_chunk(file, B3_PROXY_VISUALS);
    const Span i = find_chunk(file, B3_PROXY_INDICES);
    if (!v.data || !i.data || v.size < 4 || i.size < 4)
    {
        error = "level.b3: no proxy chunks";
        return false;
    }
    u32 nv, ni;
    std::memcpy(&nv, v.data, 4);
    std::memcpy(&ni, i.data, 4);
    if (4 + size_t(nv) * sizeof(B3ProxyVisual) != v.size || 4 + size_t(ni) * 2 != i.size)
    {
        error = "level.b3: proxy chunks size mismatch";
        return false;
    }
    out.visuals.resize(nv);
    std::memcpy(out.visuals.data(), v.data + 4, size_t(nv) * sizeof(B3ProxyVisual));
    out.indices.resize(ni);
    std::memcpy(out.indices.data(), i.data + 4, size_t(ni) * 2);
    for (const B3ProxyVisual& r : out.visuals)
        if (u64(r.proxy_offset) + r.proxy_count > ni || r.proxy_count % 3)
        {
            error = "level.b3: proxy window out of pool";
            return false;
        }

    // net386: материалы - необязательный чанк
    if (const Span m = find_chunk(file, B3_SHADER_MATERIALS); m.data)
    {
        u32 nm = 0;
        if (m.size >= 4)
            std::memcpy(&nm, m.data, 4);
        const size_t records = 4 + size_t(nm) * sizeof(B3ShaderMaterial);
        if (m.size < records)
        {
            error = "level.b3: materials chunk size mismatch";
            return false;
        }
        out.materials.resize(nm);
        std::memcpy(out.materials.data(), m.data + 4, size_t(nm) * sizeof(B3ShaderMaterial));
        out.material_names.assign(reinterpret_cast<const char*>(m.data + records), m.size - records);
        for (const B3ShaderMaterial& r : out.materials)
            if (r.texture >= out.material_names.size() ||
                !std::memchr(out.material_names.data() + r.texture, 0, out.material_names.size() - r.texture))
            {
                error = "level.b3: material name out of pool";
                return false;
            }
    }

    // net389: деревья - необязательные чанки 4, 7, 8 (все три или ни одного)
    if (find_chunk(file, B3_TREE_PROXIES).data)
    {
        if (!read_pool(file, B3_TREE_PROXIES, sizeof(B3TreeProxy), out.trees, error) ||
            !read_pool(file, B3_TREE_INDICES, sizeof(u16), out.tree_indices, error) ||
            !read_pool(file, B3_TREE_VERTICES, b3_tree_vertex_size, out.tree_vertices, error))
            return false;
        const u64 vertices = out.tree_vertices.size() / b3_tree_vertex_size;
        for (const B3TreeProxy& r : out.trees)
            if (u64(r.index_offset) + r.index_count > out.tree_indices.size() || r.index_count % 3 ||
                u64(r.vertex_offset) + r.vertex_count > vertices)
            {
                error = "level.b3: tree proxy out of pool";
                return false;
            }
    }
    return true;
}

std::string verify_level_b3(const LevelB3& b3, const Level& level, const Geometry& geom, const Geometry* fast)
{
    // net386: материалы - по записи на строку fsL_SHADERS, кроме зарезервированной [0], по порядку
    if (!b3.materials.empty())
    {
        if (b3.materials.size() + 1 != level.shaders.size())
            return "materials: " + std::to_string(b3.materials.size()) + " records for " +
                std::to_string(level.shaders.size()) + " shaders";
        for (size_t k = 0; k < b3.materials.size(); ++k)
            if (b3.materials[k].shader != k + 1 || b3.materials[k].cls > B3M_OTHER)
                return "materials: record " + std::to_string(k) + " out of order or bad class";
    }
    for (const B3ProxyVisual& r : b3.visuals)
    {
        const std::string at = "visual " + std::to_string(r.visual) + ": ";
        if (r.visual >= level.visuals.size())
            return at + "index out of level";
        SourceWindow s;
        if (!source_window(level.visuals[r.visual], geom, fast, s))
            return at + "no source window";
        const GeomWindow& w = s.window;
        if ((r.source == B3_SOURCE_GEOMX) != s.fast || r.vb != w.vb || r.vbase != w.vbase || r.vcount != w.vcount ||
            r.ib != w.ib || r.ibase != w.ibase || r.icount != w.icount)
            return at + "window differs from the level";
        const Geometry& g = s.fast ? *fast : geom;
        if (window_hash(g.vb[w.vb], g.ib[w.ib], w) != r.hash)
            return at + "hash differs";
        std::vector<bool> referenced(w.vcount);
        for (u32 k = 0; k < w.icount; ++k)
            referenced[g.ib[w.ib][w.ibase + k]] = true;
        for (u32 k = 0; k < r.proxy_count; ++k)
        {
            const u16 i = b3.indices[r.proxy_offset + k];
            if (i >= w.vcount || !referenced[i])
                return at + "proxy index outside source vertices";
        }
        if (r.proxy_count > w.icount)
            return at + "proxy larger than source";
    }

    // net389: деревья - запись на каждую уникальную сетку уровня, по порядку, с тем же числом экземпляров
    if (!b3.trees.empty())
    {
        const auto meshes = tree_meshes(level, geom);
        if (meshes.size() != b3.trees.size())
            return "trees: " + std::to_string(b3.trees.size()) + " records for " + std::to_string(meshes.size()) +
                " meshes";
        size_t k = 0;
        for (const auto& [key, mesh] : meshes)
        {
            const B3TreeProxy& r = b3.trees[k];
            const std::string at = "tree " + std::to_string(k++) + ": ";
            const GeomWindow& w = mesh.window;
            if (r.shader != key.shader || r.vb != w.vb || r.vbase != w.vbase || r.vcount != w.vcount || r.ib != w.ib ||
                r.ibase != w.ibase || r.icount != w.icount || r.instances != mesh.instances)
                return at + "window, shader or instances differ from the level";
            if (window_hash(geom.vb[w.vb], geom.ib[w.ib], w) != r.hash)
                return at + "hash differs";
            if (r.kind != tree_kind(level.shaders[r.shader]))
                return at + "kind differs";
            const bool own = (r.flags & B3TP_OWN_VERTICES) != 0;
            std::vector<bool> referenced(own ? 0 : w.vcount);
            if (!own)
                for (u32 i = 0; i < w.icount; ++i)
                    referenced[geom.ib[w.ib][w.ibase + i]] = true;
            for (u32 i = 0; i < r.index_count; ++i)
            {
                const u16 x = b3.tree_indices[r.index_offset + i];
                if (own ? x >= r.vertex_count : (x >= w.vcount || !referenced[x]))
                    return at + "proxy index outside its vertices";
            }
            if (!own && r.index_count > w.icount)
                return at + "proxy larger than source";
        }
    }
    return {};
}
} // namespace xray::assets
