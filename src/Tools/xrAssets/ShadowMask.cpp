// net390 (B3.3.2): см. ShadowMask.h.
#include "ShadowMask.h"

#include <algorithm>
#include <cmath>

namespace xray::assets
{
namespace
{
float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void cross3(const float* a, const float* b, float* r)
{
    r[0] = a[1] * b[2] - a[2] * b[1];
    r[1] = a[2] * b[0] - a[0] * b[2];
    r[2] = a[0] * b[1] - a[1] * b[0];
}

void normalize3(float* a)
{
    const float l = std::sqrt(dot3(a, a));
    if (l > 0.f)
        a[0] /= l, a[1] /= l, a[2] /= l;
}

u8 sample_alpha(const AlphaMap& a, float u, float v)
{
    const float fu = u - std::floor(u), fv = v - std::floor(v);
    const u32 x = std::min(a.width - 1, u32(fu * float(a.width)));
    const u32 y = std::min(a.height - 1, u32(fv * float(a.height)));
    return a.alpha[size_t(y) * a.width + x];
}
} // namespace

AlphaMap alpha_from_rgba(u32 width, u32 height, const std::vector<u8>& rgba)
{
    AlphaMap a;
    a.width = width;
    a.height = height;
    a.alpha.resize(size_t(width) * height);
    for (size_t i = 0; i < a.alpha.size(); ++i)
        a.alpha[i] = rgba[i * 4 + 3];
    return a;
}

MaskMesh tree_mask_mesh(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const u16* indices,
    u32 index_count)
{
    return mask_mesh(vb, ib, w, indices, index_count, 1.f / 2048.f);
}

MaskMesh mask_mesh(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const u16* indices,
    u32 index_count, float uv_short_scale)
{
    MaskMesh m;
    m.positions.resize(size_t(w.vcount) * 3);
    m.uvs.resize(size_t(w.vcount) * 2);
    bool has_uv = true;
    for (u32 i = 0; i < w.vcount; ++i)
    {
        vertex_position(vb, w.vbase + i, &m.positions[size_t(i) * 3]);
        has_uv = has_uv && vertex_uv(vb, w.vbase + i, uv_short_scale, &m.uvs[size_t(i) * 2]);
    }
    if (!has_uv)
        m.uvs.clear();
    if (!indices)
    {
        indices = ib.data() + w.ibase;
        index_count = w.icount;
    }
    m.indices.assign(indices, indices + index_count);
    return m;
}

MaskFrame mask_frame(const MaskMesh& m, const float dir[3], u32 resolution)
{
    MaskFrame f;
    float d[3] = { dir[0], dir[1], dir[2] };
    normalize3(d);
    const float up[3] = { 0.f, 1.f, 0.f }, side[3] = { 1.f, 0.f, 0.f };
    cross3(d, std::fabs(d[1]) > 0.99f ? side : up, f.axis_u);
    normalize3(f.axis_u);
    cross3(f.axis_u, d, f.axis_v);
    float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
    for (u32 i : m.indices)
    {
        const float* p = &m.positions[size_t(i) * 3];
        const float u = dot3(p, f.axis_u), v = dot3(p, f.axis_v);
        lo[0] = std::min(lo[0], u), hi[0] = std::max(hi[0], u);
        lo[1] = std::min(lo[1], v), hi[1] = std::max(hi[1], v);
    }
    if (m.indices.empty())
        lo[0] = lo[1] = 0.f, hi[0] = hi[1] = 1.f;
    resolution = std::max(8u, resolution);
    f.texel = std::max(std::max(hi[0] - lo[0], hi[1] - lo[1]), 1e-4f) / float(resolution - 2);
    f.u0 = lo[0] - f.texel; // поле в один пиксель
    f.v0 = lo[1] - f.texel;
    f.width = std::min(resolution, u32(std::ceil((hi[0] - lo[0]) / f.texel)) + 2);
    f.height = std::min(resolution, u32(std::ceil((hi[1] - lo[1]) / f.texel)) + 2);
    return f;
}

void rasterize_mask(const MaskFrame& f, const MaskMesh& m, std::vector<u8>& mask)
{
    mask.assign(size_t(f.width) * f.height, 0);
    const bool alpha = m.alpha && !m.alpha->alpha.empty() && !m.uvs.empty();
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3)
    {
        float x[3], y[3], tu[3], tv[3];
        for (int k = 0; k < 3; ++k)
        {
            const u32 i = m.indices[t + k];
            const float* p = &m.positions[size_t(i) * 3];
            x[k] = (dot3(p, f.axis_u) - f.u0) / f.texel;
            y[k] = (dot3(p, f.axis_v) - f.v0) / f.texel;
            if (alpha)
                tu[k] = m.uvs[size_t(i) * 2], tv[k] = m.uvs[size_t(i) * 2 + 1];
        }
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (std::fabs(area) < 1e-12f)
            continue; // ребром к свету
        const int x0 = std::max(0, int(std::floor(std::min({ x[0], x[1], x[2] }))));
        const int x1 = std::min(int(f.width) - 1, int(std::ceil(std::max({ x[0], x[1], x[2] }))));
        const int y0 = std::max(0, int(std::floor(std::min({ y[0], y[1], y[2] }))));
        const int y1 = std::min(int(f.height) - 1, int(std::ceil(std::max({ y[0], y[1], y[2] }))));
        const float inv = 1.f / area;
        for (int py = y0; py <= y1; ++py)
            for (int px = x0; px <= x1; ++px)
            {
                u8& out = mask[size_t(py) * f.width + px];
                if (out)
                    continue;
                const float cx = float(px) + 0.5f, cy = float(py) + 0.5f;
                // барицентрические (обе стороны треугольника - тень без отсечения граней)
                const float w0 = ((x[1] - cx) * (y[2] - cy) - (x[2] - cx) * (y[1] - cy)) * inv;
                const float w1 = ((x[2] - cx) * (y[0] - cy) - (x[0] - cx) * (y[2] - cy)) * inv;
                const float w2 = 1.f - w0 - w1;
                if (w0 < 0.f || w1 < 0.f || w2 < 0.f)
                    continue;
                if (alpha &&
                    sample_alpha(*m.alpha, w0 * tu[0] + w1 * tu[1] + w2 * tu[2], w0 * tv[0] + w1 * tv[1] + w2 * tv[2]) <
                        m.alpha_ref)
                    continue;
                out = 1;
            }
    }
}

MaskDiff compare_masks(const MaskFrame& f, const std::vector<u8>& source, const std::vector<u8>& proxy, u32 block)
{
    MaskDiff d;
    for (size_t i = 0; i < source.size() && i < proxy.size(); ++i)
    {
        d.source += source[i] != 0;
        d.proxy += proxy[i] != 0;
        d.both += source[i] && proxy[i];
    }
    if (!d.source)
        return d;
    d.hard = float(d.source + d.proxy - 2 * d.both) / float(d.source);
    d.coverage = float(d.proxy) / float(d.source);
    block = std::max(1u, block);
    double diff = 0, sum = 0;
    for (u32 by = 0; by < f.height; by += block)
        for (u32 bx = 0; bx < f.width; bx += block)
        {
            int s = 0, p = 0;
            for (u32 y = by; y < std::min(f.height, by + block); ++y)
                for (u32 x = bx; x < std::min(f.width, bx + block); ++x)
                {
                    s += source[size_t(y) * f.width + x] != 0;
                    p += proxy[size_t(y) * f.width + x] != 0;
                }
            diff += std::abs(s - p);
            sum += s;
        }
    d.soft = sum > 0 ? float(diff / sum) : 0.f;
    return d;
}

bool fit_proxy_by_shadow(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const MaskMesh& source,
    const ProxyOptions& base, const float* errors, size_t error_count, float tolerance, u32 resolution, ShadowFit& out)
{
    out = {};
    std::vector<MaskFrame> frames;
    std::vector<std::vector<u8>> masks;
    for (const auto& d : sun_directions())
    {
        frames.push_back(mask_frame(source, d.data(), resolution));
        rasterize_mask(frames.back(), source, masks.emplace_back());
    }
    std::vector<u8> mp;
    for (size_t step = 0; step < error_count; ++step)
    {
        ProxyOptions po = base;
        po.error = errors[step];
        ProxyResult pr;
        if (!build_proxy(vb, ib, w, po, pr))
        {
            out.built = false;
            return false;
        }
        if (pr.indices.size() >= w.icount)
            return false; // упрощать нечего
        MaskMesh proxied = source;
        proxied.indices.assign(pr.indices.begin(), pr.indices.end());
        float diff = 0.f;
        for (size_t k = 0; k < frames.size(); ++k)
        {
            rasterize_mask(frames[k], proxied, mp);
            diff = std::max(diff, compare_masks(frames[k], masks[k], mp, std::max(1u, resolution / 32)).soft);
        }
        if (diff <= tolerance)
        {
            out.proxy = std::move(pr);
            out.shadow_diff = diff;
            out.step = u32(step);
            return true;
        }
    }
    out.rejected = true;
    return false;
}

std::vector<std::array<float, 3>> sun_directions()
{
    std::vector<std::array<float, 3>> out;
    const float pi = 3.14159265f;
    const float elevation[3] = { 35.f, 60.f, 85.f }, azimuth[3] = { 0.f, 120.f, 240.f };
    for (int k = 0; k < 3; ++k)
    {
        const float e = elevation[k] * pi / 180.f, a = azimuth[k] * pi / 180.f;
        out.push_back({ -std::cos(e) * std::cos(a), -std::sin(e), -std::cos(e) * std::sin(a) });
    }
    return out;
}
} // namespace xray::assets
