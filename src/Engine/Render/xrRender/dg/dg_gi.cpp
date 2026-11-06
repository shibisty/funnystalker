// net1098 (GI G1): см. dg_gi.h
#include <chrono>
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d12.h>
#include "RenderDeviceD3D12.h"
#include "DeviceContextD3D12.h"
#include "RefCntAutoPtr.hpp"

#include "dg_internal.h"
#include "dg_gi.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

namespace xray::render::dg
{
using namespace Diligent;

namespace
{
// Состав как у Brixelizer (docs/techniques/brixelizer.md): атлас SDF, AABB кирпичей, на каскад - карта вокселей в кирпичи и
// AABB-дерево (3 слоя, узел 4x4x4), общие - контекст (константы каскадов), счётчики, список свободных кирпичей, scratch
constexpr Uint64 kAabbTreeBytes = (16 * 16 * 16) * 4 + (4 * 4 * 4 + 1) * 12 * 2; // FFX_BRIXELIZER_CASCADE_AABB_TREE_SIZE
constexpr Uint64 kBrickMapBytes = Uint64(kGiCascadeBricks) * kGiCascadeBricks * kGiCascadeBricks * 4;
constexpr Uint64 kCascadeInfoBytes = 128; // FfxBrixelizerCascadeInfo
constexpr Uint64 kContextInfoBytes = 16 + Uint64(kGiMaxCascades) * kCascadeInfoBytes; // FfxBrixelizerContextInfo
constexpr Uint64 kCountersBytes = 4096;
constexpr unsigned kGiMarginVoxels = 4; // запас SDF: расстояние в атласе - в долях 4 вокселей (kGiSource: GI_MARGIN_VOX)

const char* const kGiSource = R"(
cbuffer DGGi
{
    float4 g_corner; // xyz - угол куба каскада (минимум), w - воксель, м
    uint4  g_n;      // x - треугольников, y - вместимость ссылок, z - кирпичей на каскад, w - первый номер кирпича каскада
};
#define GI_N 262144u
#define GI_MARGIN_VOX 4.0
ByteAddressBuffer    g_tris;  // 9 float на треугольник
RWByteAddressBuffer  g_scr;   // [0,N) число ссылок кирпича, [N,2N) курсор, [2N,3N) смещение ссылок (0xffffffff - нет), далее ссылки
RWByteAddressBuffer  g_map;   // карта кирпичей каскада: номер в атласе или 0xffffffff
RWByteAddressBuffer  g_list;  // net1105: номер кирпича -> ячейка карты (lin)
RWByteAddressBuffer  g_cnt;   // [0] кирпичей выдано, [1] ссылок выдано, [2] ссылок не влезло, [3] кирпичей не влезло
RWTexture3D<unorm float> g_atlas;
Texture3D<float>     g_atlas_s;
ByteAddressBuffer    g_pin;
RWByteAddressBuffer  g_pout;

void load_tri(uint t, out float3 a, out float3 b, out float3 c)
{
    uint o = t * 36u;
    a = asfloat(g_tris.Load3(o));
    b = asfloat(g_tris.Load3(o + 12u));
    c = asfloat(g_tris.Load3(o + 24u));
}

float3 closest_tri(float3 p, float3 a, float3 b, float3 c)
{
    float3 ab = b - a, ac = c - a, ap = p - a;
    float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) return a;
    float3 bp = p - b;
    float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) return b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return a + (d1 / (d1 - d3)) * ab;
    float3 cp = p - c;
    float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) return c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return a + (d2 / (d2 - d6)) * ac;
    float va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
        return b + ((d4 - d3) / ((d4 - d3) + (d5 - d6))) * (c - b);
    float denom = 1.0 / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

// кирпичи, до которых от треугольника не дальше запаса (по центру кирпича и его полудиагонали - с избытком)
void tri_bricks(uint t, uint mode)
{
    float3 a, b, c;
    load_tri(t, a, b, c);
    float B = 8.0 * g_corner.w;
    float margin = GI_MARGIN_VOX * g_corner.w;
    float3 lo = min(a, min(b, c)) - margin;
    float3 hi = max(a, max(b, c)) + margin;
    int3 i0 = max(int3(floor((lo - g_corner.xyz) / B)), int3(0, 0, 0));
    int3 i1 = min(int3(floor((hi - g_corner.xyz) / B)), int3(63, 63, 63));
    if (any(i1 < i0)) return;
    float reach = margin + 0.5 * B * 1.7320508;
    for (int z = i0.z; z <= i1.z; ++z)
        for (int y = i0.y; y <= i1.y; ++y)
            for (int x = i0.x; x <= i1.x; ++x)
            {
                float3 cen = g_corner.xyz + (float3(x, y, z) + 0.5) * B;
                float3 q = closest_tri(cen, a, b, c) - cen;
                if (dot(q, q) > reach * reach) continue;
                uint lin = uint(x) + 64u * (uint(y) + 64u * uint(z));
                if (mode == 0u)
                {
                    g_scr.InterlockedAdd(lin * 4u, 1u);
                }
                else
                {
                    uint off = g_scr.Load((2u * GI_N + lin) * 4u);
                    if (off == 0xffffffffu) continue;
                    uint cur;
                    g_scr.InterlockedAdd((GI_N + lin) * 4u, 1u, cur);
                    if (cur >= g_scr.Load(lin * 4u)) continue;
                    g_scr.Store((3u * GI_N + off + cur) * 4u, t);
                }
            }
}

[numthreads(64, 1, 1)]
void cs_gi_clear(uint3 id : SV_DispatchThreadID)
{
    uint l = id.x;
    if (l >= GI_N) return;
    g_scr.Store(l * 4u, 0u);
    g_scr.Store((GI_N + l) * 4u, 0u);
    g_scr.Store((2u * GI_N + l) * 4u, 0xffffffffu);
    g_map.Store(l * 4u, 0xffffffffu);
}

[numthreads(64, 1, 1)]
void cs_gi_count(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_n.x) return;
    tri_bricks(id.x, 0u);
}

[numthreads(64, 1, 1)]
void cs_gi_alloc(uint3 id : SV_DispatchThreadID)
{
    uint lin = id.x;
    if (lin >= GI_N) return;
    uint cnt = g_scr.Load(lin * 4u);
    if (cnt == 0u) return;
    uint bid;
    g_cnt.InterlockedAdd(0u, 1u, bid);
    if (bid >= g_n.z) // g_n.z - кирпичей на каскад
    {
        g_cnt.InterlockedAdd(12u, 1u);
        return;
    }
    g_map.Store(lin * 4u, g_n.w + bid); // g_n.w - первый номер каскада в атласе
    g_list.Store((g_n.w + bid) * 4u, lin);
    uint off;
    g_cnt.InterlockedAdd(4u, cnt, off);
    if (off + cnt > g_n.y)
    {
        g_cnt.InterlockedAdd(8u, cnt);
        return;
    }
    g_scr.Store((2u * GI_N + lin) * 4u, off);
}

[numthreads(64, 1, 1)]
void cs_gi_fill(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_n.x) return;
    tri_bricks(id.x, 1u);
}

// группа - кирпич (8x8x8 вокселей), поток - воксель: точное расстояние до треугольников кирпича, в долях запаса
[numthreads(8, 8, 8)]
void cs_gi_sdf(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID)
{
    uint lin = gid.x + 64u * (gid.y + 64u * gid.z);
    uint bid = g_map.Load(lin * 4u);
    if (bid == 0xffffffffu) return;
    uint cnt = g_scr.Load(lin * 4u);
    uint off = g_scr.Load((2u * GI_N + lin) * 4u);
    float maxd = GI_MARGIN_VOX * g_corner.w;
    float3 p = g_corner.xyz + (float3(gid * 8u + gt) + 0.5) * g_corner.w;
    float best = maxd;
    if (off != 0xffffffffu)
    {
        for (uint i = 0u; i < cnt; ++i)
        {
            uint t = g_scr.Load((3u * GI_N + off + i) * 4u);
            float3 a, b, c;
            load_tri(t, a, b, c);
            best = min(best, length(closest_tri(p, a, b, c) - p));
        }
    }
    uint3 ab = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u);
    g_atlas[ab * 8u + gt] = best / maxd;
}

// сверка: значения атласа выбранных кирпичей - в буфер (по 512 на кирпич)
[numthreads(8, 8, 8)]
void cs_gi_probe(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID)
{
    uint bid = g_pin.Load(gid.x * 4u);
    uint3 ab = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u);
    float v = g_atlas_s.Load(int4(int3(ab * 8u + gt), 0));
    uint l = gt.x + 8u * (gt.y + 8u * gt.z);
    g_pout.Store((gid.x * 512u + l) * 4u, asuint(v));
}
)";


const char* const kGiSdfCommon = R"(
Texture3D<float> g_atlas;
ByteAddressBuffer g_map0;
ByteAddressBuffer g_map1;
ByteAddressBuffer g_map2;
ByteAddressBuffer g_map3;
uint map_at(int c, uint lin)
{
    if (c == 0) return g_map0.Load(lin * 4u);
    if (c == 1) return g_map1.Load(lin * 4u);
    if (c == 2) return g_map2.Load(lin * 4u);
    return g_map3.Load(lin * 4u);
}
// каскад, содержащий точку (самый мелкий), или -1
int cascade_of(float3 p)
{
    int n = int(g_p.x);
    [loop] for (int c = 0; c < n; ++c)
    {
        float3 q = (p - g_corner[c].xyz) / (512.0 * g_corner[c].w);
        if (all(q >= 0.0) && all(q < 1.0))
            return c;
    }
    return -1;
}
// значение SDF вокселя каскада c (в долях запаса; вне куба и в пустом кирпиче - запас)
float vox_val(int c, int3 vox)
{
    if (any(vox < 0) || any(vox >= 512)) return 1.0;
    int3 cell = vox >> 3;
    uint bid = map_at(c, uint(cell.x) + 64u * (uint(cell.y) + 64u * uint(cell.z)));
    if (bid == 0xffffffffu) return 1.0;
    uint3 ab = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u);
    return g_atlas.Load(int4(int3(ab * 8u) + (vox & 7), 0));
}
// расстояние до поверхности в метрах: трилинейно по центрам вокселей самого мелкого каскада с точкой; вне каскадов - 1e3
float sdf_world(float3 p)
{
    int c = cascade_of(p);
    if (c < 0) return 1e3;
    float v = g_corner[c].w;
    float3 l = (p - g_corner[c].xyz) / v - 0.5;
    int3 i0 = int3(floor(l));
    float3 f = l - float3(i0);
    float a00 = lerp(vox_val(c, i0), vox_val(c, i0 + int3(1, 0, 0)), f.x);
    float a10 = lerp(vox_val(c, i0 + int3(0, 1, 0)), vox_val(c, i0 + int3(1, 1, 0)), f.x);
    float a01 = lerp(vox_val(c, i0 + int3(0, 0, 1)), vox_val(c, i0 + int3(1, 0, 1)), f.x);
    float a11 = lerp(vox_val(c, i0 + int3(0, 1, 1)), vox_val(c, i0 + int3(1, 1, 1)), f.x);
    return lerp(lerp(a00, a10, f.y), lerp(a01, a11, f.y), f.z) * 4.0 * v;
}
Texture3D<float4> g_rad; // излучение кэша (net1105)
// излучение кэша в точке: трилинейно по 8 ближайшим ячейкам у поверхности (a = 1 - есть)
float4 rad_at(float3 p)
{
    int c = cascade_of(p);
    if (c < 0) return float4(0, 0, 0, 0);
    float v = g_corner[c].w;
    float3 l = (p - g_corner[c].xyz) / (2.0 * v) - 0.5;
    int3 i0 = int3(floor(l));
    float3 f = l - float3(i0);
    float3 acc = 0.0;
    float ws = 0.0;
    [unroll] for (int k = 0; k < 8; ++k)
    {
        int3 o = int3(k & 1, (k >> 1) & 1, k >> 2);
        int3 cl = i0 + o;
        if (any(cl < 0) || any(cl >= 256)) continue;
        int3 bc = cl >> 2;
        uint bid = map_at(c, uint(bc.x) + 64u * (uint(bc.y) + 64u * uint(bc.z)));
        if (bid == 0xffffffffu) continue;
        uint3 ab = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u);
        float4 r = g_rad.Load(int4(int3(ab * 4u) + (cl & 3), 0));
        if (r.a < 0.5) continue;
        float3 w3 = lerp(1.0 - f, f, float3(o));
        float w = w3.x * w3.y * w3.z;
        acc += r.rgb * w;
        ws += w;
    }
    return ws > 1e-4 ? float4(acc / ws, 1.0) : float4(0, 0, 0, 0);
}

// ближайшее пересечение по SDF: t или -1 (вне каскадов - промах)
float gi_cast(float3 o, float3 d, float tmax)
{
    float t = 0.0;
    [loop] for (int i = 0; i < 192; ++i)
    {
        if (t > tmax) return -1.0;
        float3 p = o + d * t;
        int c = cascade_of(p);
        if (c < 0) return -1.0;
        float v = g_corner[c].w;
        float B = 8.0 * v;
        int3 cell = int3(floor((p - g_corner[c].xyz) / v)) >> 3;
        uint bid = map_at(c, uint(cell.x) + 64u * (uint(cell.y) + 64u * uint(cell.z)));
        if (bid == 0xffffffffu)
        {
            float3 bmin = g_corner[c].xyz + float3(cell) * B;
            float3 e = float3(d.x > 0.0 ? (bmin.x + B - p.x) / d.x : (d.x < 0.0 ? (bmin.x - p.x) / d.x : 1e30),
                              d.y > 0.0 ? (bmin.y + B - p.y) / d.y : (d.y < 0.0 ? (bmin.y - p.y) / d.y : 1e30),
                              d.z > 0.0 ? (bmin.z + B - p.z) / d.z : (d.z < 0.0 ? (bmin.z - p.z) / d.z : 1e30));
            t += max(min(e.x, min(e.y, e.z)), 1e-3 * v) + 1e-3 * v;
            continue;
        }
        float dist = sdf_world(p);
        if (dist < 0.6 * v) return t;
        t += max(dist - 0.87 * v, 0.2 * v);
    }
    return -1.0;
}
)";

const char* const kGiLightHead = R"(
cbuffer DGGiL
{
    float4 g_corner[4];  // xyz - угол куба каскада, w - воксель
    float4 g_p;          // x - каскадов, y - альбедо ячеек без захвата
    float4 g_sun;        // xyz - на солнце
    float4 g_suncol;
    float4 g_skycol;
    uint4  g_n;          // x - первый номер кирпича каскада, y - кирпичей, z - каскад
    float4 g_screen;     // ширина, высота, 1/ширина, 1/высота
    float4 g_proj;       // _11, _22, _31, _32
    float4 g_right;
    float4 g_up;
    float4 g_fwd;
    float4 g_cam;
};
ByteAddressBuffer g_list;
Texture3D<float4> g_alb;
RWTexture3D<float4> g_radw;
RWTexture3D<unorm float4> g_albw;
Texture2D g_pos;
Texture2D g_col;
Texture2D g_nrm;
Texture2D<float4> g_pe_prev;      // зонды прошлого кадра
Texture2D<float4> g_pg_prev;
RWTexture2D<float4> g_pe;         // зонды: освещённость
RWTexture2D<float4> g_pg;         // зонды: нормаль в мире, z вида
)";

const char* const kGiLightBody = R"(
float3 sdf_grad(float3 p, float e)
{
    return float3(sdf_world(p + float3(e, 0, 0)) - sdf_world(p - float3(e, 0, 0)),
                  sdf_world(p + float3(0, e, 0)) - sdf_world(p - float3(0, e, 0)),
                  sdf_world(p + float3(0, 0, e)) - sdf_world(p - float3(0, 0, e)));
}
// мягкая тень по SDF (Quilez): 1 - свободно, 0 - закрыто; pen - тангенс полуугла полутени; пустые кирпичи - шаг DDA до границы
float gi_shadow(float3 o, float3 d, float pen, float tmax)
{
    float res = 1.0;
    float t = 0.0;
    [loop] for (int i = 0; i < 160; ++i)
    {
        if (t > tmax) break;
        float3 p = o + d * t;
        int c = cascade_of(p);
        if (c < 0) break;
        float v = g_corner[c].w;
        float B = 8.0 * v;
        int3 cell = int3(floor((p - g_corner[c].xyz) / v)) >> 3;
        uint bid = map_at(c, uint(cell.x) + 64u * (uint(cell.y) + 64u * uint(cell.z)));
        if (bid == 0xffffffffu)
        {
            float3 bmin = g_corner[c].xyz + float3(cell) * B;
            float3 e = float3(d.x > 0.0 ? (bmin.x + B - p.x) / d.x : (d.x < 0.0 ? (bmin.x - p.x) / d.x : 1e30),
                              d.y > 0.0 ? (bmin.y + B - p.y) / d.y : (d.y < 0.0 ? (bmin.y - p.y) / d.y : 1e30),
                              d.z > 0.0 ? (bmin.z + B - p.z) / d.z : (d.z < 0.0 ? (bmin.z - p.z) / d.z : 1e30));
            t += max(min(e.x, min(e.y, e.z)), 1e-3 * v) + 1e-3 * v;
            continue;
        }
        float dist = sdf_world(p);
        if (dist < 0.3 * v) return 0.0;
        res = min(res, dist / (pen * t + v));
        t += max(dist * 0.8, 0.25 * v);
    }
    return res * res * (3.0 - 2.0 * res);
}

// группа - кирпич (4x4x4 ячеек по 2x2x2 вокселя), поток - ячейка кэша: свет в точке поверхности у центра ячейки
[numthreads(4, 4, 4)]
void cs_gi_light(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID)
{
    uint bid = g_n.x + gid.x;
    uint lin = g_list.Load(bid * 4u);
    int3 bc = int3(lin & 63u, (lin >> 6u) & 63u, lin >> 12u);
    uint3 tc = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u) * 4u + gt;
    int k = int(g_n.z);
    float v = g_corner[k].w;
    float3 pc = g_corner[k].xyz + (float3(bc * 8) + float3(gt) * 2.0 + 1.0) * v;
    float s = sdf_world(pc);
    if (s > 3.0 * v)
    {
        g_radw[tc] = float4(0, 0, 0, 0);
        return;
    }
    float3 gr = sdf_grad(pc, v);
    float3 n = dot(gr, gr) > 1e-10 ? normalize(gr) : float3(0, 1, 0);
    float3 o = pc - n * s + n * (1.5 * v);
    float4 a = g_alb.Load(int4(int3(tc), 0));
    float3 alb = a.a > 0.5 ? a.rgb : g_p.yyy;
    float ndl = dot(n, g_sun.xyz);
    float sun = ndl > 0.0 ? ndl * gi_shadow(o, g_sun.xyz, 0.03, 300.0) : 0.0;
    // видимость неба: нормаль (двойной вес) и четыре луча под 45 градусов к ней
    float3 ax = abs(n.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0);
    float3 tx = normalize(cross(ax, n));
    float3 ty = cross(n, tx);
    float vis = 2.0 * gi_shadow(o, n, 0.5, 80.0);
    vis += gi_shadow(o, normalize(n + tx), 0.5, 80.0);
    vis += gi_shadow(o, normalize(n - tx), 0.5, 80.0);
    vis += gi_shadow(o, normalize(n + ty), 0.5, 80.0);
    vis += gi_shadow(o, normalize(n - ty), 0.5, 80.0);
    vis *= 1.0 / 6.0;
    float3 sky = g_skycol.rgb * (0.5 + 0.5 * n.y) * vis;
    g_radw[tc] = float4(alb * (g_suncol.rgb * sun + sky), 1.0);
}

float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
uint hash_u(uint h)
{
    h = h * 747796405u + 2891336453u;
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    return (h >> 22u) ^ h;
}
float rnd01(uint h) { return float(hash_u(h) & 0xffffffu) * (1.0 / 16777216.0); }

// экранные зонды (G5): группа - зонд на плитку 8x8 пикселей, поток - луч (64 луча, косинусное распределение вокруг нормали, расслоено
// 8x8, дрожь и поворот по кадру); освещённость копится по времени, если зонд видит ту же поверхность
groupshared float3 s_sum[64];
[numthreads(8, 8, 1)]
void cs_gi_probes(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
    int2 sz = int2(g_screen.xy);
    int2 px = min(int2(gid.xy) * 8 + 4, sz - 1);
    float z = g_pos.Load(int3(px, 0)).x;
    bool valid = z >= 0.3 && z <= 150.0;
    float3 N = float3(0, 1, 0);
    float3 acc = 0.0;
    if (valid)
    {
        float2 nd = float2((float(px.x) + 0.5) * g_screen.z * 2.0 - 1.0, 1.0 - (float(px.y) + 0.5) * g_screen.w * 2.0);
        float3 vd = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0);
        float3 P = g_cam.xyz + (g_right.xyz * vd.x + g_up.xyz * vd.y + g_fwd.xyz * vd.z) * z;
        float3 Nv = oct_decode(g_nrm.Load(int3(px, 0)).xy);
        N = normalize(g_right.xyz * Nv.x + g_up.xyz * Nv.y + g_fwd.xyz * Nv.z);
        uint h0 = gid.x + 4099u * gid.y + 7919u * g_n.w;
        float2 j = float2(rnd01(h0), rnd01(h0 + 1u));
        float rot = rnd01(h0 + 2u) * 6.2831853;
        float2 u = (float2(gt.xy) + j) / 8.0;
        float r = sqrt(u.x);
        float phi = 6.2831853 * u.y + rot;
        float3 dl = float3(r * cos(phi), r * sin(phi), sqrt(max(0.0, 1.0 - u.x)));
        float3 ax = abs(N.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0);
        float3 tx = normalize(cross(ax, N));
        float3 ty = cross(N, tx);
        float3 d = tx * dl.x + ty * dl.y + N * dl.z;
        float3 o = P + N * (g_corner[0].w * 1.1);
        float t = gi_cast(o, d, 100.0);
        if (t >= 0.0)
            acc = rad_at(o + d * t).rgb;
        else if (g_p.z > 0.5)
            acc = g_skycol.rgb * (0.5 + 0.5 * d.y);
    }
    s_sum[gi] = acc;
    [unroll] for (uint s = 32u; s > 0u; s >>= 1u)
    {
        GroupMemoryBarrierWithGroupSync();
        if (gi < s) s_sum[gi] += s_sum[gi + s];
    }
    if (gi == 0u)
    {
        float3 E = s_sum[0] * (1.0 / 64.0);
        float4 og = g_pg_prev.Load(int3(gid.xy, 0));
        float4 oe = g_pe_prev.Load(int3(gid.xy, 0));
        bool same = valid && og.w > 0.0 && dot(og.xyz, N) > 0.95 && abs(og.w - z) < 0.05 * z + 0.02;
        E = lerp(same ? oe.rgb : E, E, same ? 0.2 : 1.0);
        g_pe[gid.xy] = float4(E, 1.0);
        g_pg[gid.xy] = float4(N, valid ? z : -1.0);
    }
}

// сброс альбедо и излучения ячеек кирпичей каскада (после пересборки номера кирпичей другие)
[numthreads(4, 4, 4)]
void cs_gi_aclear(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID)
{
    uint bid = g_n.x + gid.x;
    uint3 tc = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u) * 4u + gt;
    g_albw[tc] = float4(0, 0, 0, 0);
    g_radw[tc] = float4(0, 0, 0, 0);
}

// пиксель G-буфера: цвет (альбедо) пишется в ячейку кэша, если точка у поверхности SDF
[numthreads(8, 8, 1)]
void cs_gi_capture(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_screen.x) || id.y >= uint(g_screen.y)) return;
    int2 px = int2(id.xy);
    float sz = g_pos.Load(int3(px, 0)).x;
    if (sz < 0.3 || sz > 400.0) return;
    float2 uv = (float2(px) + 0.5) * g_screen.zw;
    float2 nd = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float3 vd = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0);
    float3 d = normalize(g_right.xyz * vd.x + g_up.xyz * vd.y + g_fwd.xyz * vd.z);
    float3 ps = g_cam.xyz + d * (sz / max(dot(d, g_fwd.xyz), 0.05));
    float sd = sdf_world(ps);
    float3 alb = g_col.Load(int3(px, 0)).rgb;
    int n = int(g_p.x);
    [loop] for (int c = 0; c < n; ++c)
    {
        float v = g_corner[c].w;
        float3 q = (ps - g_corner[c].xyz) / (512.0 * v);
        if (any(q < 0.0) || any(q >= 1.0)) continue;
        if (sd > 1.5 * v) continue;
        int3 cell = int3(floor((ps - g_corner[c].xyz) / (2.0 * v)));
        int3 bc = cell >> 2;
        uint bid = map_at(c, uint(bc.x) + 64u * (uint(bc.y) + 64u * uint(bc.z)));
        if (bid == 0xffffffffu) continue;
        uint3 ab = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u);
        g_albw[ab * 4u + uint3(cell & 3)] = float4(alb, 1.0);
    }
}
)";

struct Pass
{
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
};

struct Passes
{
    bool tried{}, ok{};
    Pass clear, count, alloc, fill, sdf, probe;
    Pass light, aclear, capture, probes; // net1105 (G4), net1106 (G5)
    RefCntAutoPtr<IBuffer> cb, lcb;
    std::string light_src;
};
Passes g_p; // живёт между gi_release (пересоздание не нужно: шейдеры и PSO не зависят от уровня)

bool make_pass(IRenderDevice* dev, const char* entry, Pass& p, const char* source = kGiSource)
{
    RefCntAutoPtr<IShader> cs;
    if (!pass_create_cs(dev, entry, entry, source, &cs))
        return false;
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = entry;
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.pCS = cs;
    dev->CreateComputePipelineState(pci, &p.pso);
    if (!p.pso)
    {
        Msg("! [GI] pipeline '%s' not created", entry);
        return false;
    }
    p.pso->CreateShaderResourceBinding(&p.srb, true);
    return p.srb != nullptr;
}

bool passes_init(IRenderDevice* dev)
{
    if (g_p.tried)
        return g_p.ok;
    g_p.tried = true;
    BufferDesc bd;
    bd.Name = "dg gi constants";
    bd.Size = 32;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_p.cb);
    g_p.ok = g_p.cb && make_pass(dev, "cs_gi_clear", g_p.clear) && make_pass(dev, "cs_gi_count", g_p.count) &&
        make_pass(dev, "cs_gi_alloc", g_p.alloc) && make_pass(dev, "cs_gi_fill", g_p.fill) && make_pass(dev, "cs_gi_sdf", g_p.sdf) &&
        make_pass(dev, "cs_gi_probe", g_p.probe);
    if (g_p.ok)
    {
        BufferDesc ld;
        ld.Name = "dg gi light constants";
        ld.Size = 256;
        ld.Usage = USAGE_DYNAMIC;
        ld.BindFlags = BIND_UNIFORM_BUFFER;
        ld.CPUAccessFlags = CPU_ACCESS_WRITE;
        dev->CreateBuffer(ld, nullptr, &g_p.lcb);
        g_p.light_src = std::string(kGiLightHead) + kGiSdfCommon + kGiLightBody;
        g_p.ok = g_p.lcb && make_pass(dev, "cs_gi_light", g_p.light, g_p.light_src.c_str()) &&
            make_pass(dev, "cs_gi_aclear", g_p.aclear, g_p.light_src.c_str()) &&
            make_pass(dev, "cs_gi_capture", g_p.capture, g_p.light_src.c_str()) &&
            make_pass(dev, "cs_gi_probes", g_p.probes, g_p.light_src.c_str());
    }
    Msg("%s [GI] SDF build passes %s", g_p.ok ? "*" : "!", g_p.ok ? "ready" : "failed");
    return g_p.ok;
}

void bind(Pass& p, const char* name, IDeviceObject* o)
{
    if (IShaderResourceVariable* v = p.srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
        v->Set(o, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
}

void run(IDeviceContext* ctx, Pass& p, Uint32 x, Uint32 y, Uint32 z)
{
    ctx->SetPipelineState(p.pso);
    ctx->CommitShaderResources(p.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{x, y, z});
}

bool read_buffer(IRenderDevice* dev, IDeviceContext* ctx, IBuffer* src, Uint64 bytes, std::vector<Uint32>& out)
{
    BufferDesc d;
    d.Name = "dg gi readback";
    d.Size = bytes;
    d.Usage = USAGE_STAGING;
    d.BindFlags = BIND_NONE;
    d.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<IBuffer> st;
    dev->CreateBuffer(d, nullptr, &st);
    if (!st)
        return false;
    ctx->CopyBuffer(src, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, st, 0, bytes, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->Flush();
    ctx->WaitForIdle();
    void* p = nullptr;
    ctx->MapBuffer(st, MAP_READ, MAP_FLAG_NONE, p);
    if (!p)
        return false;
    out.resize(size_t(bytes / 4));
    std::memcpy(out.data(), p, size_t(bytes));
    ctx->UnmapBuffer(st, MAP_READ);
    return true;
}

struct V3
{
    float x, y, z;
};
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// точка треугольника, ближайшая к p (Ericson, Real-Time Collision Detection) - как closest_tri в шейдере
V3 closest_tri_cpu(V3 p, V3 a, V3 b, V3 c)
{
    const V3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot3(ab, ap), d2 = dot3(ac, ap);
    if (d1 <= 0.f && d2 <= 0.f)
        return a;
    const V3 bp = p - b;
    const float d3 = dot3(ab, bp), d4 = dot3(ac, bp);
    if (d3 >= 0.f && d4 <= d3)
        return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f)
        return a + ab * (d1 / (d1 - d3));
    const V3 cp = p - c;
    const float d5 = dot3(ab, cp), d6 = dot3(ac, cp);
    if (d6 >= 0.f && d5 <= d6)
        return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f)
        return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.f && (d4 - d3) >= 0.f && (d5 - d6) >= 0.f)
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float denom = 1.f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}


struct Cascade
{
    RefCntAutoPtr<IBuffer> brick_map, aabb_tree;
    float voxel{};
    float extent{}; // м по ребру
    float corner[3]{}; // net1099: минимум куба (кратен кирпичу)
    std::vector<float> cpu; // net1099: треугольники на CPU для сверки (dg_gi_debug 2)
    RefCntAutoPtr<IBuffer> tris; // net1099 (G2a): треугольники статики в кубе каскада, 9 float
    unsigned tri_count{};
    bool built{}; // net1101: SDF каскада записан в атлас
    Uint32 bricks{}; // net1105: кирпичей выдано (номера base..base+bricks-1)
};

struct GiState
{
    bool on{};
    GiConfig cfg;
    RefCntAutoPtr<ITexture> atlas;
    RefCntAutoPtr<IBuffer> brick_aabbs, free_bricks, context, counters, scratch, brick_list;
    RefCntAutoPtr<ITexture> pe[2], pg[2]; // net1106 (G5): зонды (двойная буферизация)
    unsigned probe_w{}, probe_h{}, probe_cur{};
    RefCntAutoPtr<ITexture> radiance, albedo; // net1105 (G4): кэш излучения и альбедо, ячейка = 2x2x2 вокселя (4x4x4 на кирпич)
    std::vector<Cascade> cascades;
    Uint64 bytes{};
};
GiState g;

bool make_buffer(IRenderDevice* dev, const char* name, Uint64 size, Diligent::BIND_FLAGS bind, BUFFER_MODE mode, Uint32 stride,
    RefCntAutoPtr<IBuffer>& out, const void* init = nullptr)
{
    BufferDesc d;
    d.Name = name;
    d.Size = size;
    d.Usage = USAGE_DEFAULT;
    d.BindFlags = bind;
    d.Mode = mode;
    d.ElementByteStride = stride;
    BufferData bd;
    bd.pData = init;
    bd.DataSize = init ? size : 0;
    dev->CreateBuffer(d, init ? &bd : nullptr, &out);
    if (!out)
    {
        Msg("! [GI] buffer '%s' (%.1f MB) not created", name, double(size) / (1024.0 * 1024.0));
        return false;
    }
    g.bytes += size;
    return true;
}
} // namespace

bool gi_active() { return g.on; }
unsigned gi_cascade_count() { return g.on ? unsigned(g.cascades.size()) : 0u; }
float gi_cascade_voxel(unsigned k) { return k < g.cascades.size() ? g.cascades[k].voxel : 0.f; }
float gi_cascade_extent(unsigned k) { return k < g.cascades.size() ? g.cascades[k].extent : 0.f; }

bool gi_upload_triangles(unsigned k, const float* xyz9, unsigned triangles, const float center[3])
{
    IRenderDevice* dev = diligent_device();
    if (!g.on || !dev || k >= g.cascades.size())
        return false;
    Cascade& c = g.cascades[k];
    if (c.tris)
    {
        g.bytes -= Uint64(c.tri_count) * 36;
        c.tris.Release();
    }
    c.tri_count = 0;
    c.cpu.clear();
    for (int a = 0; a < 3; ++a)
        c.corner[a] = center[a] - c.extent * 0.5f;
    if (!triangles)
        return true;
    if (!make_buffer(dev, "dg gi triangles", Uint64(triangles) * 36, BIND_SHADER_RESOURCE, BUFFER_MODE_RAW, 0, c.tris, xyz9))
        return false;
    c.tri_count = triangles;
    if (g.cfg.debug >= 2)
        c.cpu.assign(xyz9, xyz9 + size_t(triangles) * 9);
    return true;
}

bool gi_cascade_center(unsigned k, float out[3])
{
    if (!g.on || k >= g.cascades.size())
        return false;
    for (int a = 0; a < 3; ++a)
        out[a] = g.cascades[k].corner[a] + g.cascades[k].extent * 0.5f;
    return true;
}

bool gi_view_resources(GiViewResources& r)
{
    r = GiViewResources{};
    if (!g.on || !g.atlas)
        return false;
    r.atlas = g.atlas;
    for (unsigned k = 0; k < g.cascades.size() && k < 4 && g.cascades[k].built; ++k)
    {
        r.map[k] = g.cascades[k].brick_map;
        for (int a = 0; a < 3; ++a)
            r.corner[k][a] = g.cascades[k].corner[a];
        r.voxel[k] = g.cascades[k].voxel;
        r.cascades = k + 1;
    }
    r.radiance = g.radiance;
    r.albedo = g.albedo;
    return r.cascades > 0;
}

void gi_shutdown()
{
    g = GiState{};
    g_p = Passes{};
}

void gi_release()
{
    g = GiState{};
}

namespace
{
void async_test(IRenderDevice* dev, IDeviceContext* gfx); // net1114: определена ниже
}

bool gi_build(unsigned only)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!g.on || !dev || !ctx || !passes_init(dev))
        return false;
    async_test(dev, ctx); // net1114: проверка очереди compute - при загрузке уровня (первая сборка), не посреди кадра
    constexpr Uint32 kN = kGiCascadeBricks * kGiCascadeBricks * kGiCascadeBricks;
    const Uint64 scratch_bytes = Uint64(g.cfg.scratch_mb) * 1024 * 1024;
    const Uint64 book_bytes = Uint64(kN) * 12;
    if (scratch_bytes <= book_bytes + 1024)
    {
        Msg("! [GI] scratch %u MB is too small", g.cfg.scratch_mb);
        return false;
    }
    const Uint32 refs_cap = Uint32(std::min<Uint64>((scratch_bytes - book_bytes) / 4, 0xFFFFFFF0ull));
    CTimer total;
    total.Start();
    invalidate_state(ctx);
    {
        const std::vector<Uint32> zeros(kCountersBytes / 4, 0u);
        ctx->UpdateBuffer(g.counters, 0, kCountersBytes, zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    Pass* all[] = {&g_p.clear, &g_p.count, &g_p.alloc, &g_p.fill, &g_p.sdf};
    for (Pass* p : all)
    {
        bind(*p, "DGGi", g_p.cb);
        bind(*p, "g_scr", g.scratch->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        bind(*p, "g_cnt", g.counters->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        bind(*p, "g_list", g.brick_list->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    }
    bind(g_p.sdf, "g_atlas", g.atlas->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    const Uint32 cap_per = kGiMaxBricks / Uint32(g.cascades.size()); // net1102: каскады владеют непересекающимися участками номеров - пересборка одного не трогает остальные
    std::vector<std::vector<Uint32>> maps(g.cascades.size());
    bool ok = true;
    for (unsigned k = 0; k < g.cascades.size() && ok; ++k)
    {
        Cascade& c = g.cascades[k];
        if (only != 0xFFFFFFFFu && k != only)
            continue;
        c.built = false;
        if (!c.tri_count || !c.tris)
        {
            Msg("~ [GI] SDF cascade %u: no triangles - skipped", k);
            continue;
        }
        CTimer t;
        t.Start();
        {
            void* p = nullptr;
            ctx->MapBuffer(g_p.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
            if (!p)
            {
                ok = false;
                break;
            }
            const float f[4] = {c.corner[0], c.corner[1], c.corner[2], c.voxel};
            const Uint32 n[4] = {c.tri_count, refs_cap, cap_per, k * cap_per};
            std::memcpy(p, f, 16);
            std::memcpy(static_cast<char*>(p) + 16, n, 16);
            ctx->UnmapBuffer(g_p.cb, MAP_WRITE);
        }
        {
            const Uint32 z[4] = {};
            ctx->UpdateBuffer(g.counters, 0, 16, z, RESOURCE_STATE_TRANSITION_MODE_TRANSITION); // счётчики - на каскад
        }
        for (Pass* p : all)
        {
            bind(*p, "g_map", c.brick_map->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
            bind(*p, "g_tris", c.tris->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        }
        run(ctx, g_p.clear, (kN + 63) / 64, 1, 1);
        run(ctx, g_p.count, (c.tri_count + 63) / 64, 1, 1);
        run(ctx, g_p.alloc, (kN + 63) / 64, 1, 1);
        run(ctx, g_p.fill, (c.tri_count + 63) / 64, 1, 1);
        run(ctx, g_p.sdf, kGiCascadeBricks, kGiCascadeBricks, kGiCascadeBricks);
        std::vector<Uint32> cnt;
        if (!read_buffer(dev, ctx, g.counters, kCountersBytes, cnt) || !read_buffer(dev, ctx, c.brick_map, kBrickMapBytes, maps[k]))
        {
            Msg("! [GI] SDF cascade %u: readback failed", k);
            dred_check("gi readback"); // net1113: причина (потеря устройства), если выборка не удалась
            ok = false;
            break;
        }
        const Uint32 bricks_total = cnt[0];
        const Uint32 bricks = std::min(bricks_total, cap_per);
        Uint32 used_bricks = 0;
        for (Uint32 v : maps[k])
            used_bricks += v != 0xFFFFFFFFu;
        Msg("* [GI] SDF cascade %u: %u bricks (map %u; %u of %u per cascade), %u brick-triangle refs (%.1f%% of %u), dropped: %u bricks, %u refs; %u triangles; %.0f ms",
            k, bricks, used_bricks, bricks, cap_per, cnt[1], 100.0 * cnt[1] / double(refs_cap), refs_cap, cnt[3],
            cnt[2], c.tri_count, t.GetElapsed_sec() * 1000.0);
        c.built = true;
        c.bricks = bricks;
        if (bricks && g.albedo && g.radiance)
        {
            // net1105: у новых кирпичей ячейки кэша пустые
            void* p = nullptr;
            ctx->MapBuffer(g_p.lcb, MAP_WRITE, MAP_FLAG_DISCARD, p);
            if (p)
            {
                const Uint32 n[4] = {k * cap_per, bricks, k, 0};
                std::memset(p, 0, 256);
                std::memcpy(static_cast<char*>(p) + 16 * 4 + 16 * 4, n, 16); // g_n: после g_corner[4], g_p, g_sun, g_suncol, g_skycol
                ctx->UnmapBuffer(g_p.lcb, MAP_WRITE);
                bind(g_p.aclear, "DGGiL", g_p.lcb);
                bind(g_p.aclear, "g_albw", g.albedo->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
                bind(g_p.aclear, "g_radw", g.radiance->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
                run(ctx, g_p.aclear, bricks, 1, 1);
            }
        }
        if (g.cfg.debug >= 1)
        {
            int mn[3] = {64, 64, 64}, mx[3] = {-1, -1, -1};
            for (Uint32 i = 0; i < kN; ++i)
                if (maps[k][i] != 0xFFFFFFFFu)
                {
                    const int cell[3] = {int(i % 64), int((i / 64) % 64), int(i / 4096)};
                    for (int a = 0; a < 3; ++a)
                    {
                        mn[a] = std::min(mn[a], cell[a]);
                        mx[a] = std::max(mx[a], cell[a]);
                    }
                }
            const float B = float(kGiBrickVoxels) * c.voxel;
            Msg("* [GI] SDF cascade %u: bricks span x %.0f..%.0f, y %.0f..%.0f, z %.0f..%.0f (cube from %.0f %.0f %.0f, brick %.2f m)", k,
                c.corner[0] + mn[0] * B, c.corner[0] + (mx[0] + 1) * B, c.corner[1] + mn[1] * B, c.corner[1] + (mx[1] + 1) * B,
                c.corner[2] + mn[2] * B, c.corner[2] + (mx[2] + 1) * B, c.corner[0], c.corner[1], c.corner[2], B);
        }
    }
    invalidate_state(ctx);
    if (!ok)
        return false;
    if (only == 0xFFFFFFFFu)
        Msg("* [GI] SDF build done in %.0f ms", total.GetElapsed_sec() * 1000.0);
    if (g.cfg.debug >= 2 && only == 0xFFFFFFFFu)
    {
        constexpr Uint32 kProbe = 6;
        for (unsigned k = 0; k < g.cascades.size(); ++k)
        {
            Cascade& c = g.cascades[k];
            if (maps[k].empty() || c.cpu.empty())
                continue;
            std::vector<Uint32> lins;
            for (Uint32 i = 0; i < kN; ++i)
                if (maps[k][i] != 0xFFFFFFFFu)
                    lins.push_back(i);
            if (lins.empty())
                continue;
            const Uint32 np = std::min<Uint32>(kProbe, Uint32(lins.size()));
            std::vector<Uint32> pick(np), ids(np);
            for (Uint32 i = 0; i < np; ++i)
            {
                pick[i] = lins[size_t(i) * lins.size() / np];
                ids[i] = maps[k][pick[i]];
            }
            RefCntAutoPtr<IBuffer> pin, pout;
            BufferDesc d;
            d.Name = "dg gi probe in";
            d.Size = np * 4;
            d.Usage = USAGE_IMMUTABLE;
            d.BindFlags = BIND_SHADER_RESOURCE;
            d.Mode = BUFFER_MODE_RAW;
            BufferData bdt{ids.data(), d.Size};
            dev->CreateBuffer(d, &bdt, &pin);
            d.Name = "dg gi probe out";
            d.Size = Uint64(np) * 512 * 4;
            d.Usage = USAGE_DEFAULT;
            d.BindFlags = BIND_UNORDERED_ACCESS;
            dev->CreateBuffer(d, nullptr, &pout);
            if (!pin || !pout)
                continue;
            bind(g_p.probe, "g_pin", pin->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
            bind(g_p.probe, "g_pout", pout->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
            bind(g_p.probe, "g_atlas_s", g.atlas->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            invalidate_state(ctx);
            run(ctx, g_p.probe, np, 1, 1);
            std::vector<Uint32> gpu;
            const bool rb = read_buffer(dev, ctx, pout, d.Size, gpu);
            invalidate_state(ctx);
            if (!rb)
                continue;
            // расчёт на CPU: тот же запас и тот же центр вокселя
            const float vox = c.voxel, maxd = float(kGiMarginVoxels) * vox, B = float(kGiBrickVoxels) * vox;
            double err_sum = 0.0, err_max = 0.0;
            Uint32 voxels = 0, bad = 0;
            for (Uint32 pi = 0; pi < np; ++pi)
            {
                const Uint32 lin = pick[pi];
                const Uint32 bx = lin % kGiCascadeBricks, by = (lin / kGiCascadeBricks) % kGiCascadeBricks, bz = lin / (kGiCascadeBricks * kGiCascadeBricks);
                const V3 lo{c.corner[0] + bx * B - maxd, c.corner[1] + by * B - maxd, c.corner[2] + bz * B - maxd};
                const V3 hi{lo.x + B + 2.f * maxd, lo.y + B + 2.f * maxd, lo.z + B + 2.f * maxd};
                std::vector<const float*> near_tris;
                for (Uint32 t = 0; t < c.tri_count; ++t)
                {
                    const float* v = c.cpu.data() + size_t(t) * 9;
                    bool out = false;
                    for (int a = 0; a < 3 && !out; ++a)
                    {
                        const float tl = std::min({v[a], v[3 + a], v[6 + a]}), th = std::max({v[a], v[3 + a], v[6 + a]});
                        const float bl = a == 0 ? lo.x : a == 1 ? lo.y : lo.z, bh = a == 0 ? hi.x : a == 1 ? hi.y : hi.z;
                        out = th < bl || tl > bh;
                    }
                    if (!out)
                        near_tris.push_back(v);
                }
                for (Uint32 l = 0; l < 512; ++l)
                {
                    const Uint32 tx = l % 8, ty = (l / 8) % 8, tz = l / 64;
                    const V3 p{c.corner[0] + (bx * 8 + tx + 0.5f) * vox, c.corner[1] + (by * 8 + ty + 0.5f) * vox,
                        c.corner[2] + (bz * 8 + tz + 0.5f) * vox};
                    float best = maxd;
                    for (const float* v : near_tris)
                    {
                        const V3 q = closest_tri_cpu(p, {v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7], v[8]}) - p;
                        best = std::min(best, std::sqrt(dot3(q, q)));
                    }
                    const float want = best / maxd, got = std::bit_cast<float>(gpu[size_t(pi) * 512 + l]);
                    const double e = std::fabs(double(want) - double(got));
                    err_sum += e;
                    err_max = std::max(err_max, e);
                    bad += e > 1.5 / 255.0;
                    ++voxels;
                }
            }
            Msg("* [GI] SDF check cascade %u: %u bricks, %u voxels vs CPU: max error %.4f (R8 step 0.0039), mean %.5f, over 1.5 steps: %u",
                k, np, voxels, err_max, err_sum / std::max(voxels, 1u), bad);
        }
    }
    return true;
}

const char* gi_sdf_hlsl() { return kGiSdfCommon; }

namespace
{
struct LightCb
{
    float corner[4][4];
    float p[4], sun[4], suncol[4], skycol[4];
    Uint32 n[4];
    float screen[4], proj[4], right[4], up[4], fwd[4], cam[4];
};
static_assert(sizeof(LightCb) == 240);
} // namespace

bool gi_probe_resources(GiProbeResources& r)
{
    r = GiProbeResources{};
    if (!g.on || !g.pe[g.probe_cur] || !g.probe_w)
        return false;
    r.irradiance = g.pe[g.probe_cur];
    r.geometry = g.pg[g.probe_cur];
    r.w = g.probe_w;
    r.h = g.probe_h;
    return true;
}

namespace
{
// net1112 (O2): проверка второй очереди. -dg_async_test: один раз за запуск compute-проход на очереди compute пишет буфер,
// график ждёт его на GPU (fence), читает обратно и сверяет; результат - в лог
const char* kAsyncTestSrc = R"(
RWStructuredBuffer<uint> g_o : register(u0);
[numthreads(64, 1, 1)]
void cs_async_test(uint3 id : SV_DispatchThreadID) { g_o[id.x] = id.x * 3u + 7u; }
)";

void async_test(IRenderDevice* dev, IDeviceContext* gfx)
{
    static bool done = false;
    if (done || !strstr(Core.Params, "-dg_async_test"))
        return;
    done = true;
    IDeviceContext* ac = async_context();
    if (!ac)
    {
        Msg("~ dg: async test skipped - no compute queue (-dg_async)");
        return;
    }
    constexpr Uint32 n = 4096;
    Pass p;
    if (!make_pass(dev, "cs_async_test", p, kAsyncTestSrc))
    {
        Msg("! dg: async test - pass not created");
        return;
    }
    BufferDesc bd;
    bd.Name = "dg async test";
    bd.Size = n * 4;
    bd.Usage = USAGE_DEFAULT;
    bd.BindFlags = BIND_UNORDERED_ACCESS | BIND_SHADER_RESOURCE;
    bd.Mode = BUFFER_MODE_STRUCTURED;
    bd.ElementByteStride = 4;
    RefCntAutoPtr<IBuffer> buf;
    dev->CreateBuffer(bd, nullptr, &buf);
    if (!buf)
    {
        Msg("! dg: async test - buffer not created");
        return;
    }
    bind(p, "g_o", buf->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    const auto t0 = std::chrono::steady_clock::now();
    if (!async_gfx_to_compute())
    {
        Msg("! dg: async test - fence failed");
        return;
    }
    run(ac, p, n / 64, 1, 1);
    if (!async_compute_to_gfx())
    {
        Msg("! dg: async test - fence failed");
        return;
    }
    std::vector<Uint32> v;
    if (!read_buffer(dev, gfx, buf, n * 4, v))
    {
        Msg("! dg: async test - readback failed");
        return;
    }
    // net1114: перед снятием ресурсов теста - обе очереди простаивают (на очереди compute ничего не осталось, fence не висят)
    ac->WaitForIdle();
    (state_foreign(), gfx)->WaitForIdle();
    Uint32 bad = 0, first = 0;
    for (Uint32 i = 0; i < n && i < v.size(); ++i)
        if (v[i] != i * 3u + 7u)
        {
            if (!bad)
                first = i;
            ++bad;
        }
    if (bad)
        Msg("! dg: async compute test FAILED: %u of %u values wrong, first at %u (got %u)", bad, n, first, v[first]);
    else
        Msg("* dg: async compute test OK (%u values written on the compute queue, read on graphics, %.2f ms)", n,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
}
} // namespace

bool gi_light_run(ITexture* position, ITexture* normal, ITexture* albedo, const GiLightParams& lp)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!g.on || !dev || !ctx || !position || !albedo || !g.radiance || !g.albedo || !passes_init(dev))
        return false;
    GiViewResources res;
    if (!gi_view_resources(res))
        return false;
    const Uint32 cap_per = kGiMaxBricks / Uint32(g.cascades.size());
    LightCb cb{};
    for (unsigned k = 0; k < 4; ++k)
    {
        const unsigned kk = std::min(k, res.cascades - 1);
        std::memcpy(cb.corner[k], res.corner[kk], 12);
        cb.corner[k][3] = res.voxel[kk];
    }
    cb.p[0] = float(res.cascades);
    cb.p[1] = lp.albedo_default;
    cb.p[2] = lp.diffuse >= 2 ? 1.f : 0.f; // net1106: промах луча зонда - небо (отладка) или 0 (только отскок)
    cb.n[3] = lp.frame;
    std::memcpy(cb.sun, lp.to_sun, 12);
    std::memcpy(cb.suncol, lp.sun, 12);
    std::memcpy(cb.skycol, lp.sky, 12);
    cb.screen[0] = float(lp.width);
    cb.screen[1] = float(lp.height);
    cb.screen[2] = 1.f / float(std::max(lp.width, 1u));
    cb.screen[3] = 1.f / float(std::max(lp.height, 1u));
    std::memcpy(cb.proj, lp.proj, 16);
    std::memcpy(cb.right, lp.right, 12);
    std::memcpy(cb.up, lp.up, 12);
    std::memcpy(cb.fwd, lp.fwd, 12);
    std::memcpy(cb.cam, lp.cam, 12);
    const auto upload = [&]() {
        void* p = nullptr;
        ctx->MapBuffer(g_p.lcb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        std::memset(p, 0, 256);
        std::memcpy(p, &cb, sizeof(cb));
        ctx->UnmapBuffer(g_p.lcb, MAP_WRITE);
        return true;
    };
    const auto bind_sdf = [&](Pass& ps) {
        bind(ps, "DGGiL", g_p.lcb);
        bind(ps, "g_atlas", res.atlas->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        const char* maps[4] = {"g_map0", "g_map1", "g_map2", "g_map3"};
        for (unsigned k = 0; k < 4; ++k)
            bind(ps, maps[k], res.map[std::min(k, res.cascades - 1)]->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    };
    invalidate_state(ctx);
    if (!upload())
        return false;
    bind_sdf(g_p.capture);
    bind(g_p.capture, "g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_p.capture, "g_col", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_p.capture, "g_albw", g.albedo->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    run(ctx, g_p.capture, (lp.width + 7) / 8, (lp.height + 7) / 8, 1);
    bind_sdf(g_p.light);
    bind(g_p.light, "g_list", g.brick_list->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    bind(g_p.light, "g_alb", g.albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_p.light, "g_radw", g.radiance->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    Uint32 total = 0;
    for (unsigned k = 0; k < res.cascades; ++k)
    {
        const Cascade& c = g.cascades[k];
        if (!c.bricks)
            continue;
        // net1121: свет кэша порциями - за кадр кирпичи [start, start + chunk) каждого каскада, по кругу (кадр % split)
        const Uint32 split = std::max(1u, std::min(lp.light_split, 64u));
        const Uint32 chunk = (c.bricks + split - 1) / split;
        const Uint32 start = std::min<Uint32>((lp.frame % split) * chunk, c.bricks);
        const Uint32 count = std::min<Uint32>(chunk, c.bricks - start);
        if (!count)
            continue;
        cb.n[0] = k * cap_per + start;
        cb.n[1] = c.bricks;
        cb.n[2] = k;
        if (!upload())
            break;
        bind_sdf(g_p.light);
        run(ctx, g_p.light, count, 1, 1);
        total += count;
    }
    invalidate_state(ctx);
    if (lp.diffuse > 0 && normal)
    {
        // net1106 (G5): зонды
        const unsigned pw = (lp.width + 7) / 8, ph = (lp.height + 7) / 8;
        if (g.probe_w != pw || g.probe_h != ph || !g.pe[0])
        {
            TextureDesc pd;
            pd.Type = RESOURCE_DIM_TEX_2D;
            pd.Width = pw;
            pd.Height = ph;
            pd.MipLevels = 1;
            pd.Format = TEX_FORMAT_RGBA16_FLOAT;
            pd.Usage = USAGE_DEFAULT;
            pd.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
            for (int i = 0; i < 2; ++i)
            {
                pd.Name = "dg gi probe irradiance";
                dev->CreateTexture(pd, nullptr, &g.pe[i]);
                pd.Name = "dg gi probe geometry";
                dev->CreateTexture(pd, nullptr, &g.pg[i]);
            }
            g.probe_w = g.pe[0] && g.pe[1] && g.pg[0] && g.pg[1] ? pw : 0;
            g.probe_h = ph;
            Msg("%s [GI] screen probes %ux%u (8x8 px, 64 rays)", g.probe_w ? "*" : "!", pw, ph);
        }
        if (g.probe_w)
        {
            const unsigned prev = g.probe_cur, cur = prev ^ 1u;
            cb.n[0] = cb.n[1] = cb.n[2] = 0;
            if (upload())
            {
                bind_sdf(g_p.probes);
                bind(g_p.probes, "g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                bind(g_p.probes, "g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                bind(g_p.probes, "g_rad", g.radiance->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                bind(g_p.probes, "g_pe_prev", g.pe[prev]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                bind(g_p.probes, "g_pg_prev", g.pg[prev]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                bind(g_p.probes, "g_pe", g.pe[cur]->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
                bind(g_p.probes, "g_pg", g.pg[cur]->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
                run(ctx, g_p.probes, g.probe_w, g.probe_h, 1);
                g.probe_cur = cur;
            }
        }
    }
    invalidate_state(ctx);
    static bool logged = false;
    if (!logged)
    {
        logged = true;
        Msg("* [GI] radiance cache lit: %u cascades, %u bricks (%u cells), radiance %u^3 RGBA16F + albedo RGBA8", res.cascades, total,
            total * 64, kGiAtlasSize / 2);
    }
    return true;
}

bool gi_init(const GiConfig& cfg, const GiGeometryStats& st)
{
    gi_release();
    IRenderDevice* dev = diligent_device();
    if (!dev || api_d3d11())
    {
        Msg("~ [GI] needs the D3D12 backend - off");
        return false;
    }
    g.cfg = cfg;
    g.cfg.cascades = std::clamp(cfg.cascades, 1u, 8u);
    g.cfg.voxel = std::clamp(cfg.voxel, 0.05f, 8.f);
    g.cfg.scratch_mb = std::clamp(cfg.scratch_mb, 16u, 4096u);

    TextureDesc td;
    td.Name = "dg gi sdf atlas";
    td.Type = RESOURCE_DIM_TEX_3D;
    td.Width = td.Height = td.Depth = kGiAtlasSize;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_R8_UNORM;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
    dev->CreateTexture(td, nullptr, &g.atlas);
    if (!g.atlas)
    {
        Msg("! [GI] SDF atlas %u^3 R8 not created", kGiAtlasSize);
        gi_release();
        return false;
    }
    g.bytes += Uint64(kGiAtlasSize) * kGiAtlasSize * kGiAtlasSize;

    {
        td.Name = "dg gi radiance cache";
        td.Width = td.Height = td.Depth = kGiAtlasSize / 2;
        td.Format = TEX_FORMAT_RGBA16_FLOAT;
        dev->CreateTexture(td, nullptr, &g.radiance);
        td.Name = "dg gi albedo cache";
        td.Format = TEX_FORMAT_RGBA8_UNORM;
        dev->CreateTexture(td, nullptr, &g.albedo);
        if (!g.radiance || !g.albedo)
        {
            Msg("! [GI] radiance cache %u^3 not created", kGiAtlasSize / 2);
            gi_release();
            return false;
        }
        g.bytes += Uint64(kGiAtlasSize / 2) * (kGiAtlasSize / 2) * (kGiAtlasSize / 2) * (8 + 4);
    }
    bool ok = make_buffer(dev, "dg gi brick aabbs", Uint64(kGiMaxBricks) * 4, BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS,
        BUFFER_MODE_RAW, 0, g.brick_aabbs);
    ok = ok && make_buffer(dev, "dg gi brick list", Uint64(kGiMaxBricks) * 4, BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, g.brick_list);
    ok = ok && make_buffer(dev, "dg gi free bricks", Uint64(kGiMaxBricks) * 4, BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, g.free_bricks);
    ok = ok && make_buffer(dev, "dg gi counters", kCountersBytes, BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, g.counters);
    ok = ok && make_buffer(dev, "dg gi scratch", Uint64(g.cfg.scratch_mb) * 1024 * 1024, BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, g.scratch);
    {
        BufferDesc d;
        d.Name = "dg gi context";
        d.Size = kContextInfoBytes;
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = BIND_UNIFORM_BUFFER;
        dev->CreateBuffer(d, nullptr, &g.context);
        ok = ok && g.context;
        g.bytes += kContextInfoBytes;
    }
    g.cascades.resize(g.cfg.cascades);
    for (unsigned k = 0; ok && k < g.cfg.cascades; ++k)
    {
        Cascade& c = g.cascades[k];
        c.voxel = g.cfg.voxel * float(1u << k);
        c.extent = c.voxel * float(kGiBrickVoxels * kGiCascadeBricks);
        ok = make_buffer(dev, "dg gi brick map", kBrickMapBytes, BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, c.brick_map) &&
            make_buffer(dev, "dg gi aabb tree", kAabbTreeBytes, BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, c.aabb_tree);
    }
    if (!ok)
    {
        gi_release();
        return false;
    }
    g.on = true;

    std::string ext;
    char tmp[64];
    for (const Cascade& c : g.cascades)
    {
        xr_sprintf(tmp, "%s%.0f", ext.empty() ? "" : "/", c.extent);
        ext += tmp;
    }
    Msg("* [GI] %u cascades, voxel %.2f m (x2 per cascade), %u^3 bricks per cascade, extent %s m; atlas %u^3 R8 %.1f MB, brick table %u, "
        "scratch %u MB; total %.1f MB",
        g.cfg.cascades, g.cfg.voxel, kGiCascadeBricks, ext.c_str(), kGiAtlasSize,
        double(kGiAtlasSize) * kGiAtlasSize * kGiAtlasSize / (1024.0 * 1024.0), kGiMaxBricks, g.cfg.scratch_mb,
        double(g.bytes) / (1024.0 * 1024.0));
    const float sx = st.aabb_max[0] - st.aabb_min[0], sy = st.aabb_max[1] - st.aabb_min[1], sz = st.aabb_max[2] - st.aabb_min[2];
    Msg("* [GI] static geometry (level.vg): %u visuals, %u clusters, %llu leaf triangles (roots %llu), bounds %.0f x %.0f x %.0f m "
        "[(%.0f %.0f %.0f) .. (%.0f %.0f %.0f)]; finest cascade covers %.0f m (level %s)",
        st.instances, st.clusters, (unsigned long long)st.leaf_triangles, (unsigned long long)st.root_triangles, sx, sy, sz,
        st.aabb_min[0], st.aabb_min[1], st.aabb_min[2], st.aabb_max[0], st.aabb_max[1], st.aabb_max[2], g.cascades[0].extent,
        g.cascades.back().extent >= std::max({sx, sy, sz}) ? "fits the coarsest cascade" : "is larger than the coarsest cascade");
    return true;
}
} // namespace xray::render::dg
