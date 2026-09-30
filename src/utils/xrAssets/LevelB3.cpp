// net378 (B3.1): см. LevelB3.h.
#include "LevelB3.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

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
    stats.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return b3;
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
    return true;
}

std::string verify_level_b3(const LevelB3& b3, const Level& level, const Geometry& geom, const Geometry* fast)
{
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
    return {};
}
} // namespace xray::assets
