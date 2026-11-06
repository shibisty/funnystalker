// net378 (B3.1): см. Proxy.h.
#include "Proxy.h"

#include "meshoptimizer/src/meshoptimizer.h"

#include <cstring>

namespace xray::assets
{
namespace
{
void fnv(u32& h, const void* data, size_t size)
{
    const u8* p = static_cast<const u8*>(data);
    for (size_t i = 0; i < size; ++i)
        h = (h ^ p[i]) * 16777619u;
}
} // namespace

u32 window_hash(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w)
{
    u32 h = 2166136261u;
    for (u32 k = 0; k < w.icount; ++k)
    {
        const u16 i = ib[w.ibase + k];
        fnv(h, &i, 2);
        if (i < w.vcount)
        {
            float p[3];
            vertex_position(vb, w.vbase + i, p);
            fnv(h, p, sizeof(p));
        }
    }
    return h;
}

bool build_proxy(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const ProxyOptions& options,
    ProxyResult& out)
{
    out = {};
    out.hash = window_hash(vb, ib, w);
    if (!w.icount)
        return true;

    // 1. Вершины, на которые ссылается окно, - подряд (окно SWI берёт не все вершины буфера).
    std::vector<u32> local(w.vcount, ~0u); // индекс в окне -> плотный
    std::vector<u32> used;                 // плотный -> индекс в окне
    std::vector<u32> indices(w.icount);
    for (u32 k = 0; k < w.icount; ++k)
    {
        const u16 i = ib[w.ibase + k];
        if (i >= w.vcount)
            return false;
        if (local[i] == ~0u)
        {
            local[i] = u32(used.size());
            used.push_back(i);
        }
        indices[k] = local[i];
    }
    std::vector<float> positions(used.size() * 3);
    for (size_t k = 0; k < used.size(); ++k)
        vertex_position(vb, w.vbase + used[k], &positions[k * 3]);

    // 2. Сварка по позиции: швы UV и нормалей - не граница для прокси.
    std::vector<u32> remap(used.size());
    const size_t unique = meshopt_generateVertexRemap(
        remap.data(), indices.data(), indices.size(), positions.data(), used.size(), sizeof(float) * 3);
    std::vector<float> welded(unique * 3);
    meshopt_remapVertexBuffer(welded.data(), positions.data(), used.size(), sizeof(float) * 3, remap.data());
    meshopt_remapIndexBuffer(indices.data(), indices.data(), indices.size(), remap.data());
    std::vector<u32> original(unique, ~0u); // сваренная -> первая исходная (индекс в окне)
    for (size_t k = 0; k < used.size(); ++k)
        if (original[remap[k]] == ~0u)
            original[remap[k]] = used[k];

    // 3. Упрощение: насколько позволяет ошибка (цель по числу - 0).
    unsigned options_mask = meshopt_SimplifyErrorAbsolute;
    if (options.lock_border)
        options_mask |= meshopt_SimplifyLockBorder;
    std::vector<u32> simplified(indices.size());
    float error = 0.f;
    const size_t count = meshopt_simplify(simplified.data(), indices.data(), indices.size(), welded.data(), unique,
        sizeof(float) * 3, 0, options.error, options_mask, &error);

    out.indices.resize(count);
    for (size_t k = 0; k < count; ++k)
        out.indices[k] = u16(original[simplified[k]]);
    out.error = error;
    return true;
}

bool build_lod(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, float error_m,
    std::vector<u16>& out, float& out_error, bool lock_border)
{
    out.clear();
    out_error = 0.f;
    if (!w.icount)
        return true;
    std::vector<u32> local(w.vcount, ~0u);
    std::vector<u32> used;
    std::vector<u32> indices(w.icount);
    for (u32 k = 0; k < w.icount; ++k)
    {
        const u16 i = ib[w.ibase + k];
        if (i >= w.vcount)
            return false;
        if (local[i] == ~0u)
        {
            local[i] = u32(used.size());
            used.push_back(i);
        }
        indices[k] = local[i];
    }
    std::vector<float> positions(used.size() * 3);
    for (size_t k = 0; k < used.size(); ++k)
        vertex_position(vb, w.vbase + used[k], &positions[k * 3]);
    std::vector<u32> simplified(indices.size());
    const size_t count = meshopt_simplify(simplified.data(), indices.data(), indices.size(), positions.data(),
        used.size(), sizeof(float) * 3, 0, error_m,
        meshopt_SimplifyErrorAbsolute | (lock_border ? unsigned(meshopt_SimplifyLockBorder) : 0u),
        &out_error);
    out.resize(count);
    for (size_t k = 0; k < count; ++k)
        out[k] = u16(used[simplified[k]]);
    return true;
}
} // namespace xray::assets
