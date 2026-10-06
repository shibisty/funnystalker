// net392 (B3.5.1): см. MeshesB3.h.
#include "MeshesB3.h"
#include "ShadowMask.h"
#include "TextureSource.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <thread>

namespace xray::assets
{
namespace
{
struct PartResult
{
    B3MeshPart record{};
    std::string texture, shader;
    std::vector<u16> proxy;
    bool refined{}, rejected{};
};

struct ModelSlot
{
    bool failed{};
    std::string error;
    u32 skipped{};
    std::vector<PartResult> parts;
    u64 lowest_tris{};
};

const AlphaMap* alpha_for(const ReadFile& read, const std::string& texture,
    std::map<std::string, std::unique_ptr<AlphaMap>>& cache)
{
    auto [it, fresh] = cache.try_emplace(texture);
    if (fresh)
    {
        std::vector<u8> dds, rgba;
        DdsInfo info;
        DdsMip mip;
        std::string error;
        if (read(texture + ".dds", dds) && parse_dds({ dds.data(), dds.size() }, info, error) &&
            dds_mip({ dds.data(), dds.size() }, info, dds_pick_mip(info, 256), mip) && decode_mip(info, mip, rgba, error))
            it->second = std::make_unique<AlphaMap>(alpha_from_rgba(mip.width, mip.height, rgba));
    }
    return it->second.get();
}

void build_model(const std::string& name, const ReadFile& read_meshes, const ReadFile& read_textures,
    const MeshesOptions& options, std::map<std::string, std::unique_ptr<AlphaMap>>& alpha_cache, ModelSlot& slot)
{
    std::vector<u8> bytes;
    if (!read_meshes(name + ".ogf", bytes))
    {
        slot.failed = true;
        slot.error = "can't read";
        return;
    }
    std::vector<OgfPart> parts;
    if (!parse_ogf({ bytes.data(), bytes.size() }, parts, slot.skipped, slot.error))
    {
        slot.failed = true;
        return;
    }
    for (size_t k = 0; k < parts.size() && k < 65536; ++k)
    {
        const OgfPart& p = parts[k];
        PartResult r;
        r.texture = normalize_texture_name(p.texture);
        r.shader = normalize_texture_name(p.shader);
        B3MeshPart& rec = r.record;
        rec.part = u16(k);
        rec.type = p.type;
        rec.flags = p.swi_count ? u8(B3MP_SWI) : u8(0);
        rec.vcount = p.window.vcount;
        rec.ibase = p.window.ibase;
        rec.icount = p.window.icount;
        rec.hash = window_hash(p.vb, p.indices, p.window);
        slot.lowest_tris += p.lowest_tris;
        MaskMesh source = mask_mesh(p.vb, p.indices, p.window, nullptr, 0, 1.f);
        if (r.shader.find("aref") != std::string::npos && !r.texture.empty())
        {
            source.alpha = alpha_for(read_textures, r.texture, alpha_cache);
            rec.flags |= B3MP_ALPHA_TEST;
        }
        ShadowFit fit;
        if (fit_proxy_by_shadow(p.vb, p.indices, p.window, source, ProxyOptions{}, options.errors,
                std::size(options.errors), options.shadow_tolerance, options.mask_resolution, fit))
        {
            r.proxy = std::move(fit.proxy.indices);
            rec.error = fit.proxy.error;
            rec.shadow_diff = u16(std::min(65535.f, std::round(fit.shadow_diff * 10000.f)));
            r.refined = fit.step > 0;
        }
        else
        {
            rec.flags |= B3MP_NO_PROXY;
            r.rejected = fit.rejected;
        }
        slot.parts.push_back(std::move(r));
    }
}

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
} // namespace

MeshesB3 build_meshes_b3(const std::vector<std::string>& models, const ReadFile& read_meshes,
    const ReadFile& read_textures, const MeshesOptions& options, MeshesStats& stats)
{
    const auto t0 = std::chrono::steady_clock::now();
    stats = {};
    std::vector<std::string> sorted = models;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    std::vector<ModelSlot> slots(sorted.size());
    std::atomic<size_t> next{ 0 };
    const auto work = [&] {
        std::map<std::string, std::unique_ptr<AlphaMap>> alpha_cache; // свой у потока
        for (size_t k; (k = next.fetch_add(1)) < slots.size();)
            build_model(sorted[k], read_meshes, read_textures, options, alpha_cache, slots[k]);
    };
    unsigned threads = options.threads ? options.threads : std::max(1u, std::thread::hardware_concurrency());
    threads = std::min<unsigned>(threads, 64);
    std::vector<std::thread> pool;
    for (unsigned i = 1; i < threads; ++i)
        pool.emplace_back(work);
    work();
    for (std::thread& t : pool)
        t.join();

    MeshesB3 b3;
    std::map<std::string, u32> pooled;
    const auto name = [&](const std::string& s) {
        auto [it, fresh] = pooled.try_emplace(s, u32(b3.names.size()));
        if (fresh)
            b3.names.append(s).push_back('\0');
        return it->second;
    };
    for (size_t k = 0; k < slots.size(); ++k)
    {
        ModelSlot& s = slots[k];
        stats.skipped += s.skipped;
        if (s.failed)
        {
            ++stats.failed;
            if (stats.errors.size() < 32)
                stats.errors.push_back(sorted[k] + ": " + s.error);
            continue;
        }
        ++stats.models;
        stats.lowest_tris += s.lowest_tris;
        const u32 model = name(sorted[k]);
        for (PartResult& r : s.parts)
        {
            B3MeshPart rec = r.record;
            rec.model = model;
            rec.texture = name(r.texture);
            rec.shader = name(r.shader);
            rec.index_offset = u32(b3.indices.size());
            rec.index_count = u32(r.proxy.size());
            b3.indices.insert(b3.indices.end(), r.proxy.begin(), r.proxy.end());
            b3.parts.push_back(rec);
            ++stats.parts;
            stats.tris += rec.icount / 3;
            stats.proxy_tris += (rec.index_count ? rec.index_count : rec.icount) / 3;
            stats.proxied += rec.index_count != 0;
            stats.refined += r.refined;
            stats.rejected += r.rejected;
        }
    }
    b3.header.version = b3_meshes_version;
    b3.header.models = stats.models;
    b3.header.parts = u32(b3.parts.size());
    b3.header.shadow_tolerance = options.shadow_tolerance;
    stats.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return b3;
}

std::vector<u8> write_meshes_b3(const MeshesB3& b3)
{
    std::vector<u8> out, body;
    put(body, &b3.header, sizeof(b3.header));
    put_chunk(out, B3MS_HEADER, body);
    body.clear();
    const u32 parts = u32(b3.parts.size());
    put(body, &parts, 4);
    put(body, b3.parts.data(), b3.parts.size() * sizeof(B3MeshPart));
    put_chunk(out, B3MS_PARTS, body);
    body.clear();
    const u32 indices = u32(b3.indices.size());
    put(body, &indices, 4);
    put(body, b3.indices.data(), b3.indices.size() * sizeof(u16));
    put_chunk(out, B3MS_INDICES, body);
    body.assign(b3.names.begin(), b3.names.end());
    put_chunk(out, B3MS_NAMES, body);
    return out;
}

bool read_meshes_b3(Span file, MeshesB3& out, std::string& error)
{
    out = {};
    const Span h = find_chunk(file, B3MS_HEADER), p = find_chunk(file, B3MS_PARTS), i = find_chunk(file, B3MS_INDICES),
               n = find_chunk(file, B3MS_NAMES);
    if (!h.data || h.size < sizeof(B3MeshesHeader) || !p.data || p.size < 4 || !i.data || i.size < 4 || !n.data)
    {
        error = "meshes.b3: missing chunks";
        return false;
    }
    std::memcpy(&out.header, h.data, sizeof(B3MeshesHeader));
    if (out.header.version != b3_meshes_version)
    {
        error = "meshes.b3: version " + std::to_string(out.header.version) + ", expected " +
            std::to_string(b3_meshes_version);
        return false;
    }
    u32 np = 0, ni = 0;
    std::memcpy(&np, p.data, 4);
    std::memcpy(&ni, i.data, 4);
    if (4 + size_t(np) * sizeof(B3MeshPart) != p.size || 4 + size_t(ni) * 2 != i.size)
    {
        error = "meshes.b3: size mismatch";
        return false;
    }
    out.parts.resize(np);
    std::memcpy(out.parts.data(), p.data + 4, size_t(np) * sizeof(B3MeshPart));
    out.indices.resize(ni);
    std::memcpy(out.indices.data(), i.data + 4, size_t(ni) * 2);
    out.names.assign(reinterpret_cast<const char*>(n.data), n.size);
    const auto name_ok = [&](u32 o) { return o < out.names.size() && std::memchr(out.names.data() + o, 0, out.names.size() - o); };
    for (const B3MeshPart& r : out.parts)
        if (!name_ok(r.model) || !name_ok(r.texture) || !name_ok(r.shader) ||
            u64(r.index_offset) + r.index_count > ni || r.index_count % 3)
        {
            error = "meshes.b3: record out of pools";
            return false;
        }
    return true;
}

const char* mesh_name(const MeshesB3& b3, u32 offset)
{
    return offset < b3.names.size() ? b3.names.c_str() + offset : "";
}

const B3MeshPart* find_mesh_part(const MeshesB3& b3, const std::string& model, u32 part)
{
    const auto less = [&](const B3MeshPart& r, const std::pair<const std::string*, u32>& key) {
        const int c = std::strcmp(mesh_name(b3, r.model), key.first->c_str());
        return c < 0 || (c == 0 && r.part < key.second);
    };
    const auto it = std::lower_bound(b3.parts.begin(), b3.parts.end(), std::make_pair(&model, part), less);
    if (it == b3.parts.end() || model != mesh_name(b3, it->model) || it->part != part)
        return nullptr;
    return &*it;
}

std::string verify_meshes_b3(const MeshesB3& b3, const ReadFile& read_meshes)
{
    std::vector<OgfPart> parts;
    std::vector<u8> bytes;
    std::string current;
    for (size_t k = 0; k < b3.parts.size(); ++k)
    {
        const B3MeshPart& r = b3.parts[k];
        const std::string model = mesh_name(b3, r.model);
        const std::string at = model + " part " + std::to_string(r.part) + ": ";
        if (k && (std::strcmp(mesh_name(b3, b3.parts[k - 1].model), model.c_str()) > 0 ||
                     (b3.parts[k - 1].model == r.model && b3.parts[k - 1].part >= r.part)))
            return at + "records out of order";
        if (model != current)
        {
            current = model;
            u32 skipped = 0;
            std::string error;
            if (!read_meshes(model + ".ogf", bytes) || !parse_ogf({ bytes.data(), bytes.size() }, parts, skipped, error))
                return at + "can't read the model " + error;
        }
        if (r.part >= parts.size())
            return at + "no such part";
        const OgfPart& p = parts[r.part];
        if (p.window.vcount != r.vcount || p.window.ibase != r.ibase || p.window.icount != r.icount ||
            window_hash(p.vb, p.indices, p.window) != r.hash)
            return at + "window or hash differs from the model";
        if (r.index_count > r.icount)
            return at + "proxy larger than source";
        for (u32 i = 0; i < r.index_count; ++i)
            if (b3.indices[r.index_offset + i] >= r.vcount)
                return at + "proxy index outside vertices";
    }
    return {};
}
} // namespace xray::assets
