// net1080 (VG1b): см. Bake.h.
#include "Bake.h"

#include "meshoptimizer/src/meshoptimizer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace xray::assets
{
namespace
{
using Vec3 = std::array<double, 3>;

Vec3 sub(const Vec3& a, const Vec3& b) { return { a[0] - b[0], a[1] - b[1], a[2] - b[2] }; }
Vec3 cross(const Vec3& a, const Vec3& b)
{
    return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
}
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double length(const Vec3& a) { return std::sqrt(dot(a, a)); }

Vec3 position_of(const VertexBuffer& vb, u32 i)
{
    float p[3];
    vertex_position(vb, i, p);
    return { p[0], p[1], p[2] };
}

constexpr u8 usage_normal = 3, usage_tangent = 6, usage_binormal = 7;

// Нормаль вершины (D3DCOLOR: xyz = байты 2, 1, 0 - как unpack_D3DCOLOR в шейдере) в -1..1.
bool vertex_normal(const VertexBuffer& vb, u32 i, Vec3& out)
{
    for (const VertexElement& e : vb.elements)
        if (e.usage == usage_normal && e.usage_index == 0 && e.type == 4)
        {
            const u8* p = vb.data + size_t(i) * vb.stride + e.offset;
            out = { p[2] / 255.0 * 2.0 - 1.0, p[1] / 255.0 * 2.0 - 1.0, p[0] / 255.0 * 2.0 - 1.0 };
            const double l = length(out);
            if (l > 1e-6)
            {
                out = { out[0] / l, out[1] / l, out[2] / l };
                return true;
            }
        }
    return false;
}

// Вершина в барицентрах (a, b, c) треугольника из вершин ia, ib, ic буфера: интерполяция по элементам объявления.
void interpolate(const VertexBuffer& vb, const u32 idx[3], const double bary[3], u8* out)
{
    const u8* src[3] = { vb.data + size_t(idx[0]) * vb.stride, vb.data + size_t(idx[1]) * vb.stride,
        vb.data + size_t(idx[2]) * vb.stride };
    std::memcpy(out, src[0], vb.stride); // что не интерполируется - от первой
    const auto lerp_bytes = [&](u32 off, int n) {
        for (int k = 0; k < n; ++k)
        {
            const double v = bary[0] * src[0][off + k] + bary[1] * src[1][off + k] + bary[2] * src[2][off + k];
            out[off + k] = u8(std::clamp(std::lround(v), 0l, 255l));
        }
    };
    const auto lerp_shorts = [&](u32 off, int n) {
        for (int k = 0; k < n; ++k)
        {
            std::int16_t s[3];
            for (int c = 0; c < 3; ++c)
                std::memcpy(&s[c], src[c] + off + k * 2, 2);
            const double v = bary[0] * s[0] + bary[1] * s[1] + bary[2] * s[2];
            const std::int16_t r = std::int16_t(std::clamp(std::lround(v), -32768l, 32767l));
            std::memcpy(out + off + k * 2, &r, 2);
        }
    };
    for (const VertexElement& e : vb.elements)
    {
        const u32 off = e.offset;
        switch (e.type)
        {
        case 0: case 1: case 2: case 3: // FLOAT1..4
            for (int k = 0; k <= e.type; ++k)
            {
                float f[3];
                for (int c = 0; c < 3; ++c)
                    std::memcpy(&f[c], src[c] + off + k * 4, 4);
                const float r = float(bary[0] * f[0] + bary[1] * f[1] + bary[2] * f[2]);
                std::memcpy(out + off + k * 4, &r, 4);
            }
            break;
        case 4: // D3DCOLOR
            if (e.usage == usage_normal || e.usage == usage_tangent || e.usage == usage_binormal)
            {
                double v[3] = {};
                for (int c = 0; c < 3; ++c)
                    for (int k = 0; k < 3; ++k)
                        v[k] += bary[c] * (src[c][off + k] / 255.0 * 2.0 - 1.0);
                const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                for (int k = 0; k < 3; ++k)
                {
                    const double n = l > 1e-9 ? v[k] / l : v[k];
                    out[off + k] = u8(std::clamp(std::lround((n + 1.0) * 0.5 * 255.0), 0l, 255l));
                }
                lerp_bytes(off + 3, 1);
            }
            else
                lerp_bytes(off, 4);
            break;
        case 5: case 8: lerp_bytes(off, 4); break; // UBYTE4, UBYTE4N
        case 6: case 9: lerp_shorts(off, 2); break; // SHORT2, SHORT2N
        case 7: case 10: lerp_shorts(off, 4); break; // SHORT4, SHORT4N
        default: break;
        }
    }
}

// Билинейная выборка альфы карты высот (с повтором), 0..1.
double sample_height(const VgHeight& h, double u, double v)
{
    if (h.alpha.empty() || !h.w || !h.h)
        return 0.0;
    const double x = (u - std::floor(u)) * h.w - 0.5, y = (v - std::floor(v)) * h.h - 0.5;
    const double fx = std::floor(x), fy = std::floor(y);
    const double tx = x - fx, ty = y - fy;
    const auto at = [&](double px, double py) {
        const long ix = ((long(px) % long(h.w)) + long(h.w)) % long(h.w);
        const long iy = ((long(py) % long(h.h)) + long(h.h)) % long(h.h);
        return h.alpha[size_t(iy) * h.w + size_t(ix)] / 255.0;
    };
    return (at(fx, fy) * (1 - tx) + at(fx + 1, fy) * tx) * (1 - ty) + (at(fx, fy + 1) * (1 - tx) + at(fx + 1, fy + 1) * tx) * ty;
}

double smoothstep(double a, double b, double x)
{
    const double t = std::clamp((x - a) / std::max(b - a, 1e-12), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
} // namespace

bool bake_visual(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const VgSlot& slot,
    const BakeOptions& o, BakedVisual& out)
{
    out = {};
    out.stride = vb.stride;
    if (u64(w.ibase) + w.icount > ib.size() || u64(w.vbase) + w.vcount > vb.count || vb.elements.empty())
        return false;
    out.src_tris = w.icount / 3;

    std::vector<u8> vertices;
    std::vector<u32> indices;
    std::vector<u32> copied(w.vcount, ~0u); // вершина окна -> вершина результата (треугольники без деления)
    const auto copy_vertex = [&](u32 local) {
        if (copied[local] == ~0u)
        {
            copied[local] = u32(vertices.size() / vb.stride);
            const u8* s = vb.data + size_t(w.vbase + local) * vb.stride;
            vertices.insert(vertices.end(), s, s + vb.stride);
        }
        return copied[local];
    };

    const VgOptions& vg = o.vg;
    for (u32 k = 0; k + 2 < w.icount; k += 3)
    {
        u32 li[3] = { ib[w.ibase + k], ib[w.ibase + k + 1], ib[w.ibase + k + 2] };
        if (li[0] >= w.vcount || li[1] >= w.vcount || li[2] >= w.vcount)
            return false;
        const u32 gi[3] = { w.vbase + li[0], w.vbase + li[1], w.vbase + li[2] };
        const auto copy_tri = [&]() {
            indices.push_back(copy_vertex(li[0]));
            indices.push_back(copy_vertex(li[1]));
            indices.push_back(copy_vertex(li[2]));
            ++out.checks.copied;
        };

        float uvf[3][2];
        bool has_uv = slot.opaque_bump;
        for (int c = 0; c < 3 && has_uv; ++c)
            has_uv = vertex_uv(vb, gi[c], 1.f / 1024.f, uvf[c]);
        if (!has_uv)
        {
            copy_tri();
            continue;
        }
        Vec3 P[3] = { position_of(vb, gi[0]), position_of(vb, gi[1]), position_of(vb, gi[2]) };
        const double l01 = length(sub(P[1], P[0])), l12 = length(sub(P[2], P[1])), l20 = length(sub(P[0], P[2]));
        const Vec3 fn = cross(sub(P[1], P[0]), sub(P[2], P[0]));
        const double S2 = length(fn);
        if (S2 < 1e-12)
        {
            copy_tri();
            continue;
        }
        const auto uvlen = [&](int a, int b) {
            const double x = double(uvf[a][0]) - uvf[b][0], y = double(uvf[a][1]) - uvf[b][1];
            return std::max(std::sqrt(x * x + y * y), 1e-5);
        };
        const double wpu = (l01 / uvlen(0, 1) + l12 / uvlen(1, 2) + l20 / uvlen(2, 0)) / 3.0;
        double kdisp = 0.0156 * vg.scale * slot.depth * std::min(wpu, 50.0) * vg.gain;
        if (vg.cap_m > 0.f && kdisp > vg.cap_m)
            kdisp = vg.cap_m;
        const float spread = vg_local_spread(slot.height, uvf);
        if (spread * kdisp < vg.relief_min_m)
        {
            copy_tri();
            continue;
        }

        // Длиннейшее ребро - AB (циклический сдвиг сохраняет обход).
        int r = 0;
        const double lens[3] = { l01, l12, l20 };
        if (lens[1] > lens[r])
            r = 1;
        if (lens[2] > lens[r])
            r = 2;
        const int ia = r, ib2 = (r + 1) % 3, ic = (r + 2) % 3;
        const u32 tri[3] = { gi[ia], gi[ib2], gi[ic] };
        const Vec3 A = P[ia], B = P[ib2], C = P[ic];
        const double lab = lens[r], lbc = lens[(r + 1) % 3], lca = lens[(r + 2) % 3];
        const double height = S2 / lab; // 2 * площадь / основание = высота от C до AB
        const double texel_m = wpu / double(std::max<u32>(std::max(slot.height.full_w, slot.height.full_h), 1u));
        const double edge = std::max(double(vg.edge_m), double(vg.min_edge_texels) * texel_m);
        const unsigned cap = std::max(vg.max_factor, 1u);
        const unsigned na = std::clamp<unsigned>(unsigned(std::ceil(lab / edge)), 1u, cap);
        const unsigned nb = std::clamp<unsigned>(unsigned(std::ceil(height / edge)), 1u, cap);
        const double fw = std::min(double(o.fade_m), 0.33 * S2 / std::max({ l01, l12, l20 }));

        Vec3 nrm_orig = { fn[0] / S2, fn[1] / S2, fn[2] / S2 };
        const double uvA[2] = { uvf[ia][0], uvf[ia][1] }, uvB[2] = { uvf[ib2][0], uvf[ib2][1] },
                     uvC[2] = { uvf[ic][0], uvf[ic][1] };

        std::vector<std::vector<u32>> rows(nb + 1);
        std::vector<std::vector<Vec3>> base_pos(nb + 1);
        const u32 first_vertex = u32(vertices.size() / vb.stride);
        (void)first_vertex;
        for (unsigned row = 0; row <= nb; ++row)
        {
            const double t = double(row) / nb;
            const unsigned m = row == nb ? 0 : std::max(1u, unsigned(std::ceil((1.0 - t) * na - 1e-9)));
            for (unsigned j = 0; j <= m; ++j)
            {
                const double s = m ? double(j) / m : 0.0;
                const double bc = t, bb = s * (1.0 - t), ba = 1.0 - bb - bc;
                const double bary[3] = { ba, bb, bc };
                const size_t at = vertices.size();
                vertices.resize(at + vb.stride);
                interpolate(vb, tri, bary, vertices.data() + at);
                Vec3 pos = { ba * A[0] + bb * B[0] + bc * C[0], ba * A[1] + bb * B[1] + bc * C[1],
                    ba * A[2] + bb * B[2] + bc * C[2] };
                base_pos[row].push_back(pos);
                // смещение: h * 0.0156 * scale * глубина * min(wpu, 50) * gain (предел cap_m), у рёбер исходного - затухание
                const double u = ba * uvA[0] + bb * uvB[0] + bc * uvC[0], v = ba * uvA[1] + bb * uvB[1] + bc * uvC[1];
                const double de = std::min({ ba * S2 / std::max(lbc, 1e-9), bb * S2 / std::max(lca, 1e-9),
                    bc * S2 / std::max(lab, 1e-9) });
                const double ew = fw > 0.0 ? smoothstep(0.0, std::max(fw, 1e-4), de) : 1.0;
                const double disp = sample_height(slot.height, u, v) * kdisp * ew;
                Vec3 n;
                {
                    // нормаль вершины результата - уже интерполирована в байтах; читаем её оттуда
                    VertexBuffer tmp;
                    tmp.stride = vb.stride;
                    tmp.data = vertices.data() + at;
                    tmp.elements = vb.elements;
                    if (!vertex_normal(tmp, 0, n))
                        n = nrm_orig;
                }
                pos = { pos[0] + n[0] * disp, pos[1] + n[1] * disp, pos[2] + n[2] * disp };
                out.checks.max_disp = std::max(out.checks.max_disp, float(disp));
                const float pf[3] = { float(pos[0]), float(pos[1]), float(pos[2]) };
                if (!std::isfinite(pf[0]) || !std::isfinite(pf[1]) || !std::isfinite(pf[2]))
                    ++out.checks.non_finite;
                std::memcpy(vertices.data() + at + vb.position_offset, pf, 12);
                rows[row].push_back(u32(at / vb.stride));
            }
        }
        // Полосы между рядами.
        double lattice_area = 0.0;
        const auto emit = [&](unsigned r0, unsigned i0, unsigned r1, unsigned i1, unsigned r2, unsigned i2) {
            indices.push_back(rows[r0][i0]);
            indices.push_back(rows[r1][i1]);
            indices.push_back(rows[r2][i2]);
            const Vec3 e1 = sub(base_pos[r1][i1], base_pos[r0][i0]), e2 = sub(base_pos[r2][i2], base_pos[r0][i0]);
            const Vec3 cr = cross(e1, e2);
            lattice_area += 0.5 * length(cr);
            if (dot(cr, nrm_orig) <= 0.0 && length(cr) > 1e-12)
                ++out.checks.flipped;
        };
        for (unsigned row = 0; row < nb; ++row)
        {
            const unsigned ml = unsigned(rows[row].size()) - 1, mu = unsigned(rows[row + 1].size()) - 1;
            unsigned i = 0, j = 0;
            while (i < ml || j < mu)
            {
                bool low;
                if (i == ml)
                    low = false;
                else if (j == mu)
                    low = true;
                else
                    low = u64(i + 1) * mu <= u64(j + 1) * ml;
                if (low)
                {
                    emit(row, i, row, i + 1, row + 1, j);
                    ++i;
                }
                else
                {
                    emit(row, i, row + 1, j + 1, row + 1, j);
                    ++j;
                }
            }
        }
        out.checks.max_area_err = std::max(out.checks.max_area_err, std::fabs(lattice_area - 0.5 * S2) / (0.5 * S2));
        ++out.checks.subdivided;
    }

    // Сварка одинаковых вершин (общие места решёток и копий).
    const size_t vcount = vertices.size() / vb.stride;
    std::vector<unsigned> remap(vcount);
    const size_t unique = meshopt_generateVertexRemap(remap.data(), indices.data(), indices.size(), vertices.data(),
        vcount, vb.stride);
    out.indices.resize(indices.size());
    meshopt_remapIndexBuffer(out.indices.data(), indices.data(), indices.size(), remap.data());
    out.vertices.resize(unique * vb.stride);
    meshopt_remapVertexBuffer(out.vertices.data(), vertices.data(), vcount, vb.stride, remap.data());
    return true;
}
} // namespace xray::assets
