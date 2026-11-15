// net1082 (VG1b): см. VgFile.h.
#include "VgFile.h"

#include "meshoptimizer/src/meshoptimizer.h"

#include <algorithm>
#include <array>
#include <cfloat>
#if !defined(_WIN32)
#include <unistd.h>
#endif
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace xray::assets
{
namespace
{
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

template <class T>
void put_pool(std::vector<u8>& out, u32 id, const std::vector<T>& v, size_t element)
{
    std::vector<u8> body;
    const u32 n = u32(v.size() * sizeof(T) / element);
    put(body, &n, 4);
    put(body, v.data(), v.size() * sizeof(T));
    put_chunk(out, id, body);
}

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
bool read_pool(const std::map<u32, Span>& c, u32 id, size_t element, std::vector<T>& out, std::string& error)
{
    const auto it = c.find(id);
    u32 n = 0;
    if (it == c.end() || it->second.size < 4 || (std::memcpy(&n, it->second.data, 4), 4 + u64(n) * element != it->second.size))
    {
        error = "level.vg: chunk " + std::to_string(id) + " missing or size mismatch";
        return false;
    }
    out.resize(size_t(n) * element / sizeof(T));
    std::memcpy(out.data(), it->second.data + 4, size_t(n) * element);
    return true;
}
} // namespace

namespace
{
struct Sphere
{
    double c[3]{};
    double r{};
};

// Наименьшая из простых: сфера, содержащая обе.
Sphere merge(const Sphere& a, const Sphere& b)
{
    double d[3] = { b.c[0] - a.c[0], b.c[1] - a.c[1], b.c[2] - a.c[2] };
    const double dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dist + b.r <= a.r)
        return a;
    if (dist + a.r <= b.r)
        return b;
    Sphere o;
    o.r = (dist + a.r + b.r) * 0.5;
    const double t = dist > 0 ? (o.r - a.r) / dist : 0.0;
    for (int k = 0; k < 3; ++k)
        o.c[k] = a.c[k] + d[k] * t;
    return o;
}

// Узел DAG при построении: треугольники (индексы вершин записи), номер кластера в out.clusters.
struct Node
{
    u32 cluster{};
    std::vector<u32> tris;
    Sphere lod;
    float error{};
};
} // namespace

bool vg_add_visual(LevelVg& out, const BakedVisual& baked_in, u32 position_offset, const VgVisual& proto, bool build_dag)
{
    // net1084: порядок вершин по локальности (треугольники - пространственно, вершины - по первому использованию):
    // движок рисует кластер 16-битными индексами от базовой вершины (индексы движка - 16 бит), размах номеров вершин
    // кластера должен быть мал
    BakedVisual baked = baked_in;
    if (baked.stride && !baked.indices.empty() && baked.indices.size() % 3 == 0)
    {
        const size_t vc = baked.vertices.size() / baked.stride;
        std::vector<float> pos(vc * 3);
        bool pos_ok = true;
        for (size_t k = 0; k < vc; ++k)
            std::memcpy(&pos[k * 3], baked.vertices.data() + k * baked.stride + position_offset, 12);
        for (u32 i : baked.indices)
            pos_ok = pos_ok && i < vc;
        if (pos_ok)
        {
            std::vector<u32> sorted(baked.indices.size());
            meshopt_spatialSortTriangles(sorted.data(), baked.indices.data(), baked.indices.size(), pos.data(), vc,
                sizeof(float) * 3);
            std::vector<unsigned> remap(vc);
            const size_t used = meshopt_optimizeVertexFetchRemap(remap.data(), sorted.data(), sorted.size(), vc);
            std::vector<u8> nv(used * baked.stride);
            meshopt_remapVertexBuffer(nv.data(), baked.vertices.data(), vc, baked.stride, remap.data());
            meshopt_remapIndexBuffer(baked.indices.data(), sorted.data(), sorted.size(), remap.data());
            baked.vertices = std::move(nv);
        }
    }
    const u32 stride = baked.stride;
    const size_t vcount = stride ? baked.vertices.size() / stride : 0;
    const size_t icount = baked.indices.size();
    if (!icount || icount % 3 || !vcount)
        return false;
    for (u32 i : baked.indices)
        if (i >= vcount)
            return false;
    if (out.vertices.size() + baked.vertices.size() > 0xFFFFFFFFull)
        return false; // чанк u32

    std::vector<float> positions(vcount * 3);
    for (size_t k = 0; k < vcount; ++k)
        std::memcpy(&positions[k * 3], baked.vertices.data() + k * stride + position_offset, 12);

    VgVisual rec = proto;
    rec.stride = stride;
    rec.vertex_offset = u32(out.vertices.size());
    rec.vertex_count = u32(vcount);
    rec.first_index = u32(out.indices.size());
    rec.index_count = u32(icount);
    rec.first_cluster = u32(out.clusters.size());
    const u32 visual_index = u32(out.visuals.size());
    const bool had_dag = !out.dag.empty() || out.clusters.empty();
    build_dag = build_dag && had_dag;
    out.vertices.insert(out.vertices.end(), baked.vertices.begin(), baked.vertices.end());
    out.indices.insert(out.indices.end(), baked.indices.begin(), baked.indices.end());

    const size_t max_v = b3_cluster_max_vertices, max_t = b3_cluster_max_triangles;
    // Индексы -> кластеры; возвращает номера новых узлов (треугольники в records индексах вершин записи).
    const auto split = [&](const std::vector<u32>& indices, u32 level, const Sphere* group, float group_error,
                           std::vector<Node>& nodes) {
        const size_t bound = meshopt_buildMeshletsBound(indices.size(), max_v, max_t);
        std::vector<meshopt_Meshlet> meshlets(bound);
        std::vector<unsigned> mv(indices.size());
        std::vector<unsigned char> mt(indices.size());
        const size_t n = meshopt_buildMeshlets(meshlets.data(), mv.data(), mt.data(), indices.data(), indices.size(),
            positions.data(), vcount, sizeof(float) * 3, max_v, max_t, 0.25f);
        for (size_t c = 0; c < n; ++c)
        {
            const meshopt_Meshlet& m = meshlets[c];
            meshopt_optimizeMeshlet(&mv[m.vertex_offset], &mt[m.triangle_offset], m.triangle_count, m.vertex_count);
            const meshopt_Bounds b = meshopt_computeMeshletBounds(&mv[m.vertex_offset], &mt[m.triangle_offset],
                m.triangle_count, positions.data(), vcount, sizeof(float) * 3);
            B3Cluster r{};
            r.sphere[0] = b.center[0], r.sphere[1] = b.center[1], r.sphere[2] = b.center[2], r.sphere[3] = b.radius;
            r.cone_axis[0] = b.cone_axis_s8[0], r.cone_axis[1] = b.cone_axis_s8[1], r.cone_axis[2] = b.cone_axis_s8[2];
            r.cone_cutoff = b.cone_cutoff_s8;
            r.vertex_offset = u32(out.cluster_vertices.size());
            r.triangle_offset = u32(out.cluster_triangles.size());
            r.vertex_count = u8(m.vertex_count);
            r.triangle_count = u8(m.triangle_count);
            r.visual = visual_index;
            for (unsigned k = 0; k < m.vertex_count; ++k)
                out.cluster_vertices.push_back(mv[m.vertex_offset + k]);
            out.cluster_triangles.insert(out.cluster_triangles.end(), mt.begin() + m.triangle_offset,
                mt.begin() + m.triangle_offset + size_t(m.triangle_count) * 3);
            Node node;
            node.cluster = u32(out.clusters.size());
            node.tris.reserve(size_t(m.triangle_count) * 3);
            for (unsigned k = 0; k < m.triangle_count * 3u; ++k)
                node.tris.push_back(mv[m.vertex_offset + mt[m.triangle_offset + k]]);
            if (group)
            {
                node.lod = *group;
                node.error = group_error;
            }
            else
            {
                node.lod.c[0] = b.center[0], node.lod.c[1] = b.center[1], node.lod.c[2] = b.center[2];
                node.lod.r = b.radius;
            }
            if (build_dag)
            {
                VgClusterDag d{};
                for (int k = 0; k < 3; ++k)
                    d.lod_sphere[k] = float(node.lod.c[k]);
                d.lod_sphere[3] = float(node.lod.r);
                d.error = node.error;
                d.parent_error = FLT_MAX;
                d.level = level;
                out.dag.push_back(d);
            }
            out.clusters.push_back(r);
            nodes.push_back(std::move(node));
        }
    };

    std::vector<Node> nodes;
    split(baked.indices, 0, nullptr, 0.f, nodes);

    if (build_dag)
    {
        for (u32 level = 1; nodes.size() > 1 && level < 40; ++level)
        {
            std::vector<unsigned> all;
            std::vector<unsigned> counts;
            for (const Node& n : nodes)
            {
                all.insert(all.end(), n.tris.begin(), n.tris.end());
                counts.push_back(unsigned(n.tris.size()));
            }
            std::vector<unsigned> part(nodes.size());
            const size_t parts = meshopt_partitionClusters(part.data(), all.data(), all.size(), counts.data(), nodes.size(),
                positions.data(), vcount, sizeof(float) * 3, 4);
            std::vector<std::vector<size_t>> members(parts);
            for (size_t k = 0; k < nodes.size(); ++k)
                members[part[k]].push_back(k);

            std::vector<Node> next;
            for (const std::vector<size_t>& g : members)
            {
                if (g.size() == 1) // одиночка: переходит на следующий уровень как есть, родитель появится позже
                {
                    next.push_back(std::move(nodes[g[0]]));
                    continue;
                }
                std::vector<unsigned> merged;
                Sphere sphere = nodes[g[0]].lod;
                float err = 0.f;
                for (size_t k : g)
                {
                    merged.insert(merged.end(), nodes[k].tris.begin(), nodes[k].tris.end());
                    sphere = merge(sphere, nodes[k].lod);
                    err = std::max(err, nodes[k].error);
                }
                std::vector<unsigned> simplified(merged.size());
                float result_error = 0.f;
                const size_t target = std::max<size_t>(merged.size() / 6, 1) * 3; // половина треугольников
                const size_t got = meshopt_simplify(simplified.data(), merged.data(), merged.size(), positions.data(),
                    vcount, sizeof(float) * 3, target, 1e30f,
                    meshopt_SimplifyLockBorder | meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute, &result_error);
                simplified.resize(got);
                // слабое упрощение не даёт прогресса - группа остаётся корнями
                if (got == 0 || got * 10 > merged.size() * 9)
                {
                    for (size_t k : g)
                        next.push_back(std::move(nodes[k]));
                    continue;
                }
                const float group_error = err + result_error + 1e-6f; // монотонно строго растёт
                Sphere gs = sphere;
                for (size_t k : g)
                {
                    VgClusterDag& d = out.dag[nodes[k].cluster];
                    for (int a = 0; a < 3; ++a)
                        d.parent_sphere[a] = float(gs.c[a]);
                    d.parent_sphere[3] = float(gs.r);
                    d.parent_error = group_error;
                }
                split(simplified, level, &gs, group_error, next);
            }
            if (next.size() >= nodes.size())
            {
                nodes = std::move(next);
                break; // нет сходимости
            }
            nodes = std::move(next);
        }
    }
    // net1093: кластер упрощённого уровня берёт вершины из всей записи - размах номеров может быть >= 65536, а движок
    // рисует кластер 16-битными индексами от базовой вершины. Такому кластеру (<= 128 вершин) дописываются свои копии
    // вершин в конец записи (подряд), номера в его списке заменяются; треугольники кластера - по местным номерам и не
    // меняются. net1094: листья тоже - verify_level_vg сверяет треугольники по содержимому вершин, а не по номерам
    size_t dup_vertices = 0;
    for (u32 c = rec.first_cluster; c < u32(out.clusters.size()); ++c)
    {
        const B3Cluster& cl = out.clusters[c];
        if (!cl.vertex_count)
            continue;
        u32 lo = ~0u, hi = 0;
        for (u32 k = 0; k < cl.vertex_count; ++k)
        {
            const u32 id = out.cluster_vertices[cl.vertex_offset + k];
            lo = std::min(lo, id);
            hi = std::max(hi, id);
        }
        if (hi - lo < 65536u)
            continue;
        for (u32 k = 0; k < cl.vertex_count; ++k)
        {
            u32& id = out.cluster_vertices[cl.vertex_offset + k];
            const u8* src = baked.vertices.data() + size_t(id) * stride;
            out.vertices.insert(out.vertices.end(), src, src + stride);
            id = u32(vcount + dup_vertices++);
        }
    }
    rec.vertex_count = u32(vcount + dup_vertices);
    if (out.vertices.size() > 0xFFFFFFFFull)
        return false;
    rec.cluster_count = u32(out.clusters.size()) - rec.first_cluster;
    out.visuals.push_back(rec);
    return true;
}

bool vg_append_local(LevelVg& out, const LevelVg& local)
{
    if (local.visuals.size() != 1)
        return false;
    if (out.vertices.size() + local.vertices.size() > 0xFFFFFFFFull)
        return false; // чанк u32
    const u32 vertex_bytes = u32(out.vertices.size());
    const u32 first_index = u32(out.indices.size());
    const u32 first_cluster = u32(out.clusters.size());
    const u32 cluster_vertex_base = u32(out.cluster_vertices.size());
    const u32 cluster_triangle_base = u32(out.cluster_triangles.size());
    const u32 visual_index = u32(out.visuals.size());
    out.vertices.insert(out.vertices.end(), local.vertices.begin(), local.vertices.end());
    out.indices.insert(out.indices.end(), local.indices.begin(), local.indices.end());
    out.cluster_vertices.insert(out.cluster_vertices.end(), local.cluster_vertices.begin(), local.cluster_vertices.end());
    out.cluster_triangles.insert(out.cluster_triangles.end(), local.cluster_triangles.begin(), local.cluster_triangles.end());
    out.dag.insert(out.dag.end(), local.dag.begin(), local.dag.end());
    for (B3Cluster c : local.clusters)
    {
        c.vertex_offset += cluster_vertex_base;
        c.triangle_offset += cluster_triangle_base;
        c.visual = visual_index;
        out.clusters.push_back(c);
    }
    VgVisual rec = local.visuals[0];
    rec.vertex_offset += vertex_bytes;
    rec.first_index += first_index;
    rec.first_cluster += first_cluster;
    out.visuals.push_back(rec);
    return true;
}

std::vector<u8> write_level_vg(const LevelVg& vg)
{
    std::vector<u8> out, body;
    put(body, &vg.header, sizeof(vg.header));
    put_chunk(out, VG_HEADER, body);
    put_pool(out, VG_VISUALS, vg.visuals, sizeof(VgVisual));
    {
        // вершины: u32 общее число байт / 1 не годится (stride у записей разный) - пишем байты, счёт - в байтах
        body.clear();
        const u32 n = u32(vg.vertices.size());
        put(body, &n, 4);
        put(body, vg.vertices.data(), vg.vertices.size());
        put_chunk(out, VG_VERTICES, body);
    }
    put_pool(out, VG_INDICES, vg.indices, sizeof(u32));
    put_pool(out, VG_CLUSTERS, vg.clusters, sizeof(B3Cluster));
    put_pool(out, VG_CLUSTER_VERTICES, vg.cluster_vertices, sizeof(u32));
    put_pool(out, VG_CLUSTER_TRIANGLES, vg.cluster_triangles, 1);
    if (!vg.dag.empty())
        put_pool(out, VG_CLUSTER_DAG, vg.dag, sizeof(VgClusterDag));
    return out;
}

bool write_level_vg_file(const LevelVg& vg, const char* path)
{
    FILE* f = std::fopen(path, "wb");
    if (!f)
        return false;
    bool ok = true;
    // порциями с сбросом на диск: страницы записи на подмонтированной папке копятся в памяти VM и убивают процесс
    size_t since_sync = 0;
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
    const auto chunk = [&](u32 id, u32 count, const void* d, size_t bytes) {
        const u32 size = u32(4 + bytes);
        raw(&id, 4);
        raw(&size, 4);
        raw(&count, 4);
        raw(d, bytes);
    };
    {
        const u32 id = VG_HEADER, size = sizeof(VgHeader);
        raw(&id, 4);
        raw(&size, 4);
        raw(&vg.header, sizeof(VgHeader));
    }
    chunk(VG_VISUALS, u32(vg.visuals.size()), vg.visuals.data(), vg.visuals.size() * sizeof(VgVisual));
    chunk(VG_VERTICES, u32(vg.vertices.size()), vg.vertices.data(), vg.vertices.size());
    chunk(VG_INDICES, u32(vg.indices.size()), vg.indices.data(), vg.indices.size() * 4);
    chunk(VG_CLUSTERS, u32(vg.clusters.size()), vg.clusters.data(), vg.clusters.size() * sizeof(B3Cluster));
    chunk(VG_CLUSTER_VERTICES, u32(vg.cluster_vertices.size()), vg.cluster_vertices.data(), vg.cluster_vertices.size() * 4);
    chunk(VG_CLUSTER_TRIANGLES, u32(vg.cluster_triangles.size()), vg.cluster_triangles.data(), vg.cluster_triangles.size());
    if (!vg.dag.empty())
        chunk(VG_CLUSTER_DAG, u32(vg.dag.size()), vg.dag.data(), vg.dag.size() * sizeof(VgClusterDag));
    ok = std::fclose(f) == 0 && ok;
    return ok;
}

bool read_level_vg(Span file, LevelVg& out, std::string& error)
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
    if (out.header.magic != vg_magic || out.header.version != vg_version)
    {
        error = "level.vg: unknown magic or version";
        return false;
    }
    if (c.count(VG_CLUSTER_DAG) && !read_pool(c, VG_CLUSTER_DAG, sizeof(VgClusterDag), out.dag, error))
        return false;
    return read_pool(c, VG_VISUALS, sizeof(VgVisual), out.visuals, error) &&
        read_pool(c, VG_VERTICES, 1, out.vertices, error) && read_pool(c, VG_INDICES, 4, out.indices, error) &&
        read_pool(c, VG_CLUSTERS, sizeof(B3Cluster), out.clusters, error) &&
        read_pool(c, VG_CLUSTER_VERTICES, 4, out.cluster_vertices, error) &&
        read_pool(c, VG_CLUSTER_TRIANGLES, 1, out.cluster_triangles, error);
}

void vg_span_stats(const LevelVg& vg, u32& max_span, u64& over, u32& records_over)
{
    max_span = 0;
    over = 0;
    records_over = 0;
    for (const VgVisual& v : vg.visuals)
    {
        bool bad = false;
        for (u32 c = 0; c < v.cluster_count; ++c)
        {
            const B3Cluster& cl = vg.clusters[v.first_cluster + c];
            if (u64(cl.vertex_offset) + cl.vertex_count > vg.cluster_vertices.size() || !cl.vertex_count)
                continue;
            u32 lo = ~0u, hi = 0;
            for (u32 k = 0; k < cl.vertex_count; ++k)
            {
                const u32 id = vg.cluster_vertices[cl.vertex_offset + k];
                lo = std::min(lo, id);
                hi = std::max(hi, id);
            }
            const u32 span = hi - lo;
            max_span = std::max(max_span, span);
            if (span >= 65536u)
            {
                ++over;
                bad = true;
            }
        }
        records_over += bad;
    }
}

bool verify_level_vg(const LevelVg& vg, std::string& error)
{
    if (vg.header.visuals != vg.visuals.size())
    {
        error = "header visuals != records";
        return false;
    }
    if (!vg.dag.empty() && vg.dag.size() != vg.clusters.size())
    {
        error = "dag entries != clusters";
        return false;
    }
    u64 tris = 0;
    u32 prev_visual = 0;
    for (size_t r = 0; r < vg.visuals.size(); ++r)
    {
        const VgVisual& v = vg.visuals[r];
        if (r && v.visual <= prev_visual)
        {
            error = "visual records not ascending";
            return false;
        }
        prev_visual = v.visual;
        if (!v.stride || u64(v.vertex_offset) + u64(v.vertex_count) * v.stride > vg.vertices.size() ||
            u64(v.first_index) + v.index_count > vg.indices.size() || v.index_count % 3 ||
            u64(v.first_cluster) + v.cluster_count > vg.clusters.size())
        {
            error = "record " + std::to_string(r) + " outside pools";
            return false;
        }
        for (u32 k = 0; k < v.index_count; ++k)
            if (vg.indices[v.first_index + k] >= v.vertex_count)
            {
                error = "record " + std::to_string(r) + ": index outside vertices";
                return false;
            }
        // net1094: вершины сверяются по содержимому (хеш байтов) - копии вершин кластеров (net1093) равны оригиналам
        std::vector<u64> vh(v.vertex_count);
        for (u32 k = 0; k < v.vertex_count; ++k)
        {
            u64 h = 1469598103934665603ull;
            const u8* p = vg.vertices.data() + size_t(v.vertex_offset) + size_t(k) * v.stride;
            for (u32 q = 0; q < v.stride; ++q)
                h = (h ^ p[q]) * 1099511628211ull;
            vh[k] = h;
        }
        // треугольники кластеров (по вершинам записи) должны давать то же множество, что индексы записи
        std::vector<std::array<u64, 3>> a, b;
        a.reserve(v.index_count / 3);
        b.reserve(v.index_count / 3);
        for (u32 k = 0; k < v.index_count; k += 3)
        {
            std::array<u64, 3> t = { vh[vg.indices[v.first_index + k]], vh[vg.indices[v.first_index + k + 1]], vh[vg.indices[v.first_index + k + 2]] };
            std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
            a.push_back(t);
        }
        for (u32 c = 0; c < v.cluster_count; ++c)
        {
            const B3Cluster& cl = vg.clusters[v.first_cluster + c];
            bool leaf = true;
            if (!vg.dag.empty())
            {
                const VgClusterDag& d = vg.dag[v.first_cluster + c];
                if (!(d.parent_error >= d.error) || !(d.error >= 0.f) ||
                    (d.parent_error != FLT_MAX && d.parent_sphere[3] + 1e-3f < d.lod_sphere[3]))
                {
                    error = "record " + std::to_string(r) + ": dag not monotonic at cluster " + std::to_string(c);
                    return false;
                }
                leaf = d.level == 0; // у упрощённых кластеров треугольники иные - в сверку с индексами не идут
            }
            if (cl.visual != r || cl.vertex_count > b3_cluster_max_vertices || cl.triangle_count > b3_cluster_max_triangles ||
                u64(cl.vertex_offset) + cl.vertex_count > vg.cluster_vertices.size() ||
                u64(cl.triangle_offset) + u64(cl.triangle_count) * 3 > vg.cluster_triangles.size())
            {
                error = "record " + std::to_string(r) + ": bad cluster " + std::to_string(c);
                return false;
            }
            for (u32 k = 0; k < cl.triangle_count; ++k)
            {
                std::array<u64, 3> t;
                for (int e = 0; e < 3; ++e)
                {
                    const u8 li = vg.cluster_triangles[cl.triangle_offset + k * 3 + e];
                    if (li >= cl.vertex_count)
                    {
                        error = "record " + std::to_string(r) + ": cluster triangle outside cluster vertices";
                        return false;
                    }
                    const u32 vid = vg.cluster_vertices[cl.vertex_offset + li];
                    if (vid >= v.vertex_count)
                    {
                        error = "record " + std::to_string(r) + ": cluster vertex outside record";
                        return false;
                    }
                    t[e] = vh[vid];
                }
                std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
                if (leaf)
                    b.push_back(t);
            }
        }
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        if (a != b)
        {
            error = "record " + std::to_string(r) + ": cluster triangles differ from indices";
            return false;
        }
        tris += v.index_count / 3;
    }
    if (tris != vg.header.triangles)
    {
        error = "header triangles != records";
        return false;
    }
    return true;
}
} // namespace xray::assets
