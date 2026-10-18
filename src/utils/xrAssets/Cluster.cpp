// net881 (GD1): см. Cluster.h.
#include "Cluster.h"
#include "Proxy.h" // window_hash

#include "meshoptimizer/src/meshoptimizer.h"

#include <algorithm>

namespace xray::assets
{
bool cluster_indices(const Visual& v, const GeomWindow& w, u32& index_offset, u32& index_count)
{
    // source_window уже сдвинул окно progressive на самое детальное окно SWI (apply_slide)
    (void)v;
    index_offset = w.ibase;
    index_count = w.icount;
    return index_count % 3 == 0 && index_count > 0;
}

bool build_clusters(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, u32 index_offset,
    u32 index_count, ClusterResult& out)
{
    out = {};
    if (u64(index_offset) + index_count > ib.size() || u64(w.vbase) + w.vcount > vb.count)
        return false;
    std::vector<unsigned> indices(index_count);
    for (u32 k = 0; k < index_count; ++k)
    {
        const u16 i = ib[index_offset + k];
        if (i >= w.vcount)
            return false;
        indices[k] = i;
    }
    std::vector<float> positions(size_t(w.vcount) * 3);
    for (u32 k = 0; k < w.vcount; ++k)
        vertex_position(vb, w.vbase + k, &positions[size_t(k) * 3]);
    out.hash = window_hash(vb, ib, w);

    const size_t max_v = b3_cluster_max_vertices, max_t = b3_cluster_max_triangles;
    const size_t bound = meshopt_buildMeshletsBound(index_count, max_v, max_t);
    std::vector<meshopt_Meshlet> meshlets(bound);
    std::vector<unsigned> mv(index_count);
    std::vector<unsigned char> mt(index_count);
    const size_t n = meshopt_buildMeshlets(meshlets.data(), mv.data(), mt.data(), indices.data(), index_count,
        positions.data(), w.vcount, sizeof(float) * 3, max_v, max_t, 0.25f);
    out.clusters.reserve(n);
    for (size_t c = 0; c < n; ++c)
    {
        const meshopt_Meshlet& m = meshlets[c];
        meshopt_optimizeMeshlet(&mv[m.vertex_offset], &mt[m.triangle_offset], m.triangle_count, m.vertex_count);
        const meshopt_Bounds b = meshopt_computeMeshletBounds(&mv[m.vertex_offset], &mt[m.triangle_offset],
            m.triangle_count, positions.data(), w.vcount, sizeof(float) * 3);
        B3Cluster r{};
        r.sphere[0] = b.center[0], r.sphere[1] = b.center[1], r.sphere[2] = b.center[2], r.sphere[3] = b.radius;
        r.cone_axis[0] = b.cone_axis_s8[0], r.cone_axis[1] = b.cone_axis_s8[1], r.cone_axis[2] = b.cone_axis_s8[2];
        r.cone_cutoff = b.cone_cutoff_s8;
        r.vertex_offset = u32(out.vertices.size());
        r.triangle_offset = u32(out.triangles.size());
        r.vertex_count = u8(m.vertex_count);
        r.triangle_count = u8(m.triangle_count);
        for (unsigned k = 0; k < m.vertex_count; ++k)
            out.vertices.push_back(u16(mv[m.vertex_offset + k]));
        out.triangles.insert(out.triangles.end(), mt.begin() + m.triangle_offset,
            mt.begin() + m.triangle_offset + size_t(m.triangle_count) * 3);
        out.clusters.push_back(r);
    }
    return true;
}
} // namespace xray::assets
