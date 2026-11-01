// net1095 (VG5): см. VgPaged.h.
#include "VgPaged.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>
#include <unordered_set>
#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace xray::assets
{
namespace
{
// Предел страницы: вершины (после слияния одинаковых) и кластеры. Группа DAG на странице целиком.
constexpr u32 kMaxPageVertices = 2048;
constexpr u32 kMaxPageClusters = 32;

using Key = std::array<float, 5>; // сфера + ошибка: ключ группы (у родителя - lod, у детей - parent)

Key key_of(const float s[4], float e)
{
    return { s[0], s[1], s[2], s[3], e };
}

u64 fnv64(const u8* p, size_t n)
{
    u64 h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

u32 fold(u32 d, u64 h)
{
    d = (d ^ u32(h)) * 16777619u;
    return (d ^ u32(h >> 32)) * 16777619u;
}

constexpr u32 kDigestInit = 2166136261u;

u64 align4(u64 v)
{
    return (v + 3) & ~3ull;
}

#if defined(_WIN32)
long long tell64(FILE* f) { return _ftelli64(f); }
int seek64(FILE* f, long long p, int whence) { return _fseeki64(f, p, whence); }
#else
long long tell64(FILE* f) { return ftello(f); }
int seek64(FILE* f, long long p, int whence) { return fseeko(f, p, whence); }
#endif

struct Unit
{
    std::vector<u32> clusters; // номера в записи
    u32 gid{ vg_no_group };
    bool root{};
};

std::map<u32, Span> chunks(Span file)
{
    std::map<u32, Span> m;
    size_t p = 0;
    while (p + 8 <= file.size)
    {
        u32 id, size;
        std::memcpy(&id, file.data + p, 4);
        std::memcpy(&size, file.data + p + 4, 4);
        p += 8;
        if (size > file.size - p)
            break;
        m[id] = { file.data + p, size };
        p += size;
    }
    return m;
}

template <class T>
bool read_table(const std::map<u32, Span>& c, u32 id, std::vector<T>& out, std::string& error)
{
    const auto it = c.find(id);
    u32 n = 0;
    if (it == c.end() || it->second.size < 4 || (std::memcpy(&n, it->second.data, 4), 4 + u64(n) * sizeof(T) != it->second.size))
    {
        error = "level.vg: chunk " + std::to_string(id) + " missing or size mismatch";
        return false;
    }
    out.resize(n);
    std::memcpy(out.data(), it->second.data + 4, size_t(n) * sizeof(T));
    return true;
}
} // namespace

u32 level_vg_version(Span file)
{
    const std::map<u32, Span> c = chunks(file);
    const auto h = c.find(VG_HEADER);
    if (h == c.end() || h->second.size < sizeof(VgHeader))
        return 0;
    VgHeader hd;
    std::memcpy(&hd, h->second.data, sizeof(hd));
    return hd.magic == vg_magic ? hd.version : 0;
}

bool write_level_vg_paged_file(const LevelVg& vg, const char* path, PagedStats& stats, std::string& error)
{
    stats = {};
    FILE* f = std::fopen(path, "wb");
    if (!f)
    {
        error = std::string("cannot open ") + path;
        return false;
    }
    bool ok = true;
    size_t since_sync = 0;
    // порциями с сбросом на диск (страницы записи подмонтированной папки копятся в памяти VM)
    const auto raw = [&](const void* d, size_t n) {
        const u8* p = static_cast<const u8*>(d);
        while (ok && n)
        {
            const size_t k = std::min<size_t>(n, 16u << 20);
            ok = std::fwrite(p, 1, k, f) == k;
            p += k;
            n -= k;
            since_sync += k;
            if (since_sync >= (64u << 20))
            {
                std::fflush(f);
#if !defined(_WIN32)
                fsync(fileno(f));
#endif
                since_sync = 0;
            }
        }
    };
    const auto table = [&](u32 id, u32 count, const void* d, size_t bytes) {
        const u32 size = u32(4 + bytes);
        raw(&id, 4);
        raw(&size, 4);
        raw(&count, 4);
        raw(d, bytes);
    };

    VgHeader h = vg.header;
    h.version = vg_version_paged;
    {
        const u32 id = VG_HEADER, size = sizeof(VgHeader);
        raw(&id, 4);
        raw(&size, 4);
        raw(&h, sizeof(h));
    }
    const u32 page_chunk_id = VG2_PAGE_DATA;
    raw(&page_chunk_id, 4);
    const long long size_pos = tell64(f);
    const u32 zero = 0;
    raw(&zero, 4);

    std::vector<VgVisual> visuals = vg.visuals;
    std::vector<VgPageCluster> clusters;
    std::vector<u32> groups;
    std::vector<VgPage> pages;
    u64 data_bytes = 0;
    const bool has_dag = !vg.dag.empty();

    for (u32 r = 0; r < u32(vg.visuals.size()) && ok; ++r)
    {
        const VgVisual& rec = vg.visuals[r];
        const u32 n = rec.cluster_count, base = rec.first_cluster;
        const u32 stride = rec.stride;
        if (u64(base) + n > vg.clusters.size() || !stride || !n)
        {
            error = "record " + std::to_string(r) + ": bad cluster range";
            ok = false;
            break;
        }
        std::vector<VgClusterDag> D(n);
        for (u32 i = 0; i < n; ++i)
        {
            if (has_dag)
                D[i] = vg.dag[base + i];
            else
            {
                const B3Cluster& c = vg.clusters[base + i];
                std::memcpy(D[i].lod_sphere, c.sphere, 16);
                D[i].error = 0.f;
                D[i].parent_error = FLT_MAX;
                D[i].level = 0;
            }
        }
        // группы: дети с одним ключом родителя; корни отдельно
        std::map<Key, u32> group_local;
        std::vector<Unit> units;
        std::vector<u32> roots;
        for (u32 i = 0; i < n; ++i)
        {
            if (D[i].parent_error == FLT_MAX)
            {
                roots.push_back(i);
                continue;
            }
            const Key k = key_of(D[i].parent_sphere, D[i].parent_error);
            const auto it = group_local.find(k);
            if (it == group_local.end())
            {
                group_local[k] = u32(units.size());
                units.push_back(Unit{ { i }, 0, false });
            }
            else
                units[it->second].clusters.push_back(i);
        }
        const u32 group_base = u32(groups.size());
        for (u32 k = 0; k < u32(units.size()); ++k)
        {
            units[k].gid = group_base + k;
            groups.push_back(vg_no_group);
        }
        for (u32 i : roots)
            units.push_back(Unit{ { i }, vg_no_group, true });
        const auto group_in = [&](u32 i) -> u32 {
            if (!(D[i].error > 0.f))
                return vg_no_group;
            const auto it = group_local.find(key_of(D[i].lod_sphere, D[i].error));
            return it == group_local.end() ? vg_no_group : group_base + it->second;
        };

        visuals[r].vertex_offset = 0;
        visuals[r].first_index = 0;
        visuals[r].first_cluster = u32(clusters.size());

        struct Cur
        {
            std::vector<u32> clusters, gids, vlist;
            std::unordered_map<u32, u16> vmap;
            u32 icount{};
            bool root{};
        } cur;
        const u8* vbase = vg.vertices.data() + rec.vertex_offset;

        const auto flush = [&]() -> bool {
            if (cur.clusters.empty())
                return true;
            const u32 pi = u32(pages.size());
            VgPage pg{};
            pg.offset = data_bytes;
            pg.vertex_count = u32(cur.vlist.size());
            pg.index_count = cur.icount;
            pg.first_cluster = u32(clusters.size());
            pg.cluster_count = u32(cur.clusters.size());
            pg.record = r;
            pg.flags = cur.root ? vg_page_root : 0u;
            const u64 vb = align4(u64(cur.vlist.size()) * stride), ib = align4(u64(cur.icount) * 2);
            pg.bytes = u32(vb + ib);
            std::vector<u8> blob(size_t(vb + ib), 0);
            std::vector<u64> vh(cur.vlist.size());
            for (size_t k = 0; k < cur.vlist.size(); ++k)
            {
                const u8* src = vbase + size_t(cur.vlist[k]) * stride;
                std::memcpy(blob.data() + k * stride, src, stride);
                vh[k] = fnv64(src, stride);
            }
            u16* idx = reinterpret_cast<u16*>(blob.data() + vb);
            u32 at = 0;
            for (u32 c : cur.clusters)
            {
                const B3Cluster& cl = vg.clusters[base + c];
                VgPageCluster out{};
                std::memcpy(out.sphere, cl.sphere, 16);
                std::memcpy(out.cone_axis, cl.cone_axis, 3);
                out.cone_cutoff = cl.cone_cutoff;
                std::memcpy(out.lod_sphere, D[c].lod_sphere, 16);
                out.error = D[c].error;
                std::memcpy(out.parent_sphere, D[c].parent_sphere, 16);
                out.parent_error = D[c].parent_error;
                out.level = D[c].level;
                out.record = r;
                out.group_in = group_in(c);
                out.page = pi;
                out.first_index = at;
                out.index_count = u32(cl.triangle_count) * 3;
                u32 digest = kDigestInit;
                for (u32 k = 0; k < out.index_count; ++k)
                {
                    const u32 vid = vg.cluster_vertices[cl.vertex_offset + vg.cluster_triangles[cl.triangle_offset + k]];
                    const u16 pv = cur.vmap.at(vid);
                    idx[at++] = pv;
                    digest = fold(digest, vh[pv]);
                }
                out.digest = digest;
                clusters.push_back(out);
            }
            for (u32 g : cur.gids)
                groups[g] = pi;
            raw(blob.data(), blob.size());
            data_bytes += blob.size();
            stats.max_page_bytes = std::max<u32>(stats.max_page_bytes, pg.bytes);
            stats.max_page_vertices = std::max(stats.max_page_vertices, pg.vertex_count);
            stats.max_page_indices = std::max(stats.max_page_indices, pg.index_count);
            if (cur.root)
            {
                ++stats.root_pages;
                stats.root_bytes += pg.bytes;
            }
            pages.push_back(pg);
            cur = Cur{};
            return ok;
        };

        for (const Unit& u : units)
        {
            std::unordered_set<u32> fresh;
            for (u32 c : u.clusters)
            {
                const B3Cluster& cl = vg.clusters[base + c];
                if (!cl.vertex_count || u64(cl.vertex_offset) + cl.vertex_count > vg.cluster_vertices.size() ||
                    u64(cl.triangle_offset) + u64(cl.triangle_count) * 3 > vg.cluster_triangles.size())
                {
                    error = "record " + std::to_string(r) + ": bad cluster " + std::to_string(c);
                    ok = false;
                    break;
                }
                for (u32 k = 0; k < cl.vertex_count; ++k)
                {
                    const u32 vid = vg.cluster_vertices[cl.vertex_offset + k];
                    if (vid >= rec.vertex_count)
                    {
                        error = "record " + std::to_string(r) + ": cluster vertex outside record";
                        ok = false;
                        break;
                    }
                    if (!cur.vmap.count(vid))
                        fresh.insert(vid);
                }
            }
            if (!ok)
                break;
            if (!cur.clusters.empty() &&
                (cur.root != u.root || cur.vmap.size() + fresh.size() > kMaxPageVertices ||
                    cur.clusters.size() + u.clusters.size() > kMaxPageClusters))
                if (!flush())
                    break;
            cur.root = u.root;
            for (u32 c : u.clusters)
            {
                const B3Cluster& cl = vg.clusters[base + c];
                for (u32 k = 0; k < cl.vertex_count; ++k)
                {
                    const u32 vid = vg.cluster_vertices[cl.vertex_offset + k];
                    if (!cur.vmap.count(vid))
                    {
                        if (cur.vlist.size() >= 65535)
                        {
                            error = "record " + std::to_string(r) + ": page over 65535 vertices";
                            ok = false;
                            break;
                        }
                        cur.vmap[vid] = u16(cur.vlist.size());
                        cur.vlist.push_back(vid);
                    }
                }
                cur.clusters.push_back(c);
                cur.icount += u32(cl.triangle_count) * 3;
            }
            if (u.gid != vg_no_group)
                cur.gids.push_back(u.gid);
            if (!ok)
                break;
        }
        if (ok)
            ok = flush();
    }
    stats.pages = u32(pages.size());
    stats.groups = u32(groups.size());
    stats.clusters = u32(clusters.size());
    stats.data_bytes = data_bytes;
    if (ok && data_bytes > 0xFFFFFFFFull)
    {
        error = "page data over 4 GB";
        ok = false;
    }
    if (ok && std::any_of(groups.begin(), groups.end(), [](u32 g) { return g == vg_no_group; }))
    {
        error = "group without page";
        ok = false;
    }
    if (ok)
    {
        // размер чанка страниц
        std::fflush(f);
        const long long end = tell64(f);
        const u32 sz = u32(data_bytes);
        ok = seek64(f, size_pos, SEEK_SET) == 0 && std::fwrite(&sz, 4, 1, f) == 1 && seek64(f, end, SEEK_SET) == 0;
        if (!ok)
            error = "cannot patch page chunk size";
    }
    if (ok)
    {
        VgInfo2 info{};
        info.pages = stats.pages;
        info.groups = stats.groups;
        info.clusters = stats.clusters;
        info.root_pages = stats.root_pages;
        info.page_data_bytes = data_bytes;
        info.root_bytes = stats.root_bytes;
        info.max_page_bytes = stats.max_page_bytes;
        info.max_page_vertices = stats.max_page_vertices;
        info.max_page_indices = stats.max_page_indices;
        const u32 id = VG2_INFO, size = sizeof(VgInfo2);
        raw(&id, 4);
        raw(&size, 4);
        raw(&info, sizeof(info));
        table(VG_VISUALS, u32(visuals.size()), visuals.data(), visuals.size() * sizeof(VgVisual));
        table(VG2_CLUSTERS, u32(clusters.size()), clusters.data(), clusters.size() * sizeof(VgPageCluster));
        table(VG2_GROUPS, u32(groups.size()), groups.data(), groups.size() * 4);
        table(VG2_PAGES, u32(pages.size()), pages.data(), pages.size() * sizeof(VgPage));
    }
    ok = std::fclose(f) == 0 && ok;
    if (!ok && error.empty())
        error = "write failed";
    return ok;
}

bool read_level_vg_paged(Span file, LevelVgPaged& out, std::string& error)
{
    out = {};
    const std::map<u32, Span> c = chunks(file);
    const auto h = c.find(VG_HEADER);
    if (h == c.end() || h->second.size < sizeof(VgHeader))
    {
        error = "level.vg: no header";
        return false;
    }
    std::memcpy(&out.header, h->second.data, sizeof(VgHeader));
    if (out.header.magic != vg_magic || out.header.version != vg_version_paged)
    {
        error = "level.vg: not a paged (version 2) file";
        return false;
    }
    const auto info = c.find(VG2_INFO);
    const auto data = c.find(VG2_PAGE_DATA);
    if (info == c.end() || info->second.size != sizeof(VgInfo2) || data == c.end())
    {
        error = "level.vg: no info or page data";
        return false;
    }
    std::memcpy(&out.info, info->second.data, sizeof(VgInfo2));
    out.page_data = data->second;
    return read_table(c, VG_VISUALS, out.visuals, error) && read_table(c, VG2_CLUSTERS, out.clusters, error) &&
        read_table(c, VG2_GROUPS, out.groups, error) && read_table(c, VG2_PAGES, out.pages, error);
}

bool verify_level_vg_paged(const LevelVgPaged& vg, std::string& error)
{
    const auto fail = [&](const std::string& s) {
        error = s;
        return false;
    };
    if (vg.header.visuals != vg.visuals.size())
        return fail("header visuals != records");
    if (vg.info.pages != vg.pages.size() || vg.info.groups != vg.groups.size() || vg.info.clusters != vg.clusters.size() ||
        vg.info.page_data_bytes != vg.page_data.size)
        return fail("info does not match tables");
    // записи: диапазоны кластеров подряд, по возрастанию visual
    u32 next_cluster = 0, prev_visual = 0;
    for (size_t r = 0; r < vg.visuals.size(); ++r)
    {
        const VgVisual& v = vg.visuals[r];
        if (r && v.visual <= prev_visual)
            return fail("visual records not ascending");
        prev_visual = v.visual;
        if (v.first_cluster != next_cluster || u64(v.first_cluster) + v.cluster_count > vg.clusters.size() || !v.stride)
            return fail("record " + std::to_string(r) + ": clusters not contiguous");
        next_cluster += v.cluster_count;
    }
    if (next_cluster != vg.clusters.size())
        return fail("clusters outside records");

    u64 leaf_tris = 0;
    u32 next_page_cluster = 0;
    u64 next_offset = 0;
    for (size_t pi = 0; pi < vg.pages.size(); ++pi)
    {
        const VgPage& pg = vg.pages[pi];
        const std::string where = "page " + std::to_string(pi);
        if (pg.record >= vg.visuals.size())
            return fail(where + ": bad record");
        const VgVisual& rec = vg.visuals[pg.record];
        const u64 vb = align4(u64(pg.vertex_count) * rec.stride), ib = align4(u64(pg.index_count) * 2);
        if (pg.offset != next_offset || pg.bytes != vb + ib || pg.offset + pg.bytes > vg.page_data.size)
            return fail(where + ": bad offset or size");
        next_offset += pg.bytes;
        if (pg.first_cluster != next_page_cluster || u64(pg.first_cluster) + pg.cluster_count > vg.clusters.size() ||
            pg.first_cluster < rec.first_cluster || pg.first_cluster + pg.cluster_count > rec.first_cluster + rec.cluster_count)
            return fail(where + ": bad cluster range");
        next_page_cluster += pg.cluster_count;
        if (pg.vertex_count > 65535)
            return fail(where + ": over 65535 vertices");
        const u8* blob = vg.page_data.data + pg.offset;
        std::vector<u64> vh(pg.vertex_count);
        for (u32 k = 0; k < pg.vertex_count; ++k)
            vh[k] = fnv64(blob + size_t(k) * rec.stride, rec.stride);
        const u16* idx = reinterpret_cast<const u16*>(blob + vb);
        u32 at = 0;
        const bool root_page = (pg.flags & vg_page_root) != 0;
        for (u32 k = 0; k < pg.cluster_count; ++k)
        {
            const VgPageCluster& cl = vg.clusters[pg.first_cluster + k];
            if (cl.page != pi || cl.record != pg.record || cl.first_index != at || cl.index_count % 3 || !cl.index_count ||
                u64(cl.first_index) + cl.index_count > pg.index_count)
                return fail(where + ": bad cluster " + std::to_string(pg.first_cluster + k));
            u32 digest = kDigestInit;
            for (u32 q = 0; q < cl.index_count; ++q)
            {
                if (idx[at + q] >= pg.vertex_count)
                    return fail(where + ": index outside vertices");
                digest = fold(digest, vh[idx[at + q]]);
            }
            if (digest != cl.digest)
                return fail(where + ": cluster " + std::to_string(pg.first_cluster + k) + " content digest differs");
            at += cl.index_count;
            if ((cl.parent_error == FLT_MAX) != root_page)
                return fail(where + ": root flag does not match cluster " + std::to_string(pg.first_cluster + k));
            if (!(cl.parent_error >= cl.error) || !(cl.error >= 0.f) ||
                (cl.parent_error != FLT_MAX && cl.parent_sphere[3] + 1e-3f < cl.lod_sphere[3]))
                return fail("cluster " + std::to_string(pg.first_cluster + k) + ": dag not monotonic");
            if (cl.level == 0)
                leaf_tris += cl.index_count / 3;
        }
        if (at != pg.index_count)
            return fail(where + ": index count differs from clusters");
    }
    if (next_page_cluster != vg.clusters.size() || next_offset != vg.page_data.size)
        return fail("pages do not cover clusters / page data");
    if (leaf_tris != vg.header.triangles)
        return fail("header triangles != leaf triangles");

    // граф: родительский ключ каждого кластера должен иметь производителя; дети кластера - на странице его группы
    std::map<Key, u32> parent_page;   // ключ группы -> страница, где лежат её дети
    for (const VgPageCluster& cl : vg.clusters)
    {
        if (cl.parent_error != FLT_MAX)
        {
            const Key k = key_of(cl.parent_sphere, cl.parent_error);
            const auto it = parent_page.find(k);
            if (it != parent_page.end() && it->second != cl.page)
                return fail("children of one group lie on different pages");
            parent_page[k] = cl.page;
        }
    }
    for (size_t i = 0; i < vg.clusters.size(); ++i)
    {
        const VgPageCluster& cl = vg.clusters[i];
        if (cl.group_in == vg_no_group)
        {
            if (cl.error > 0.f && parent_page.count(key_of(cl.lod_sphere, cl.error)))
                return fail("cluster " + std::to_string(i) + ": has children but no group");
            continue;
        }
        if (cl.group_in >= vg.groups.size())
            return fail("cluster " + std::to_string(i) + ": group out of range");
        const auto it = parent_page.find(key_of(cl.lod_sphere, cl.error));
        if (it == parent_page.end() || it->second != vg.groups[cl.group_in])
            return fail("cluster " + std::to_string(i) + ": children are not on the page of its group");
    }
    return true;
}
} // namespace xray::assets
