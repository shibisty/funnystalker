// mm19 (doc/library_plan.md LW12b): см. dg_library_rt.h.
// Файл без предкомпилированного заголовка (определения и пути Diligent - как у dg_library_gpu.cpp).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d12.h>
#undef VERIFY // как dg_passes.cpp: у Diligent свой VERIFY
#include "DeviceContextD3D12.h"
#include "DurationQueryHelper.hpp"
#include "RefCntAutoPtr.hpp"
#include "RenderDeviceD3D12.h"

#include "dg_internal.h"
#include "dg_library.h"
#include "dg_library_gpu.h"
#include "dg_library_rt.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace xray::render::dg
{
using namespace Diligent;

namespace
{
constexpr Uint32 kLwRayTextures = 192; // массивов текстур в шейдере луча (LW_TEXTURES); у мира с картами материалов (mm21) их 60-100

// ---- описания экземпляров сцены: D3D12_RAYTRACING_INSTANCE_DESC, 64 байта на расстановку
const char* const kLwSceneSource = R"(
struct LwMatrix { float4 r0, r1, r2; };
struct LwGroup
{
    uint2 blas;     // адрес структуры сетки
    uint matrix_at; // первая матрица
    uint first;     // номер первой расстановки группы в сцене
    float3 offset;  // угол ячейки
    uint flags;     // младшие 8 бит - маска, следующие 8 - флаги экземпляра D3D12
    uint row;       // первая строка таблицы материалов
    uint count;
    uint2 pad;
};
cbuffer LwBuild
{
    uint4 g_n; // x - расстановок, y - групп
};
StructuredBuffer<LwMatrix> g_matrices;
StructuredBuffer<LwGroup> g_groups;
RWByteAddressBuffer g_out;

[numthreads(64, 1, 1)]
void cs_lw_instances(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_n.x)
        return;
    uint lo = 0u, hi = g_n.y; // последняя группа, что начинается не позже этой расстановки
    while (hi - lo > 1u)
    {
        uint m = (lo + hi) / 2u;
        if (g_groups[m].first <= id.x)
            lo = m;
        else
            hi = m;
    }
    LwGroup g = g_groups[lo];
    LwMatrix m = g_matrices[g.matrix_at + (id.x - g.first)];
    uint at = id.x * 64u;
    g_out.Store4(at, asuint(float4(m.r0.xyz, m.r0.w + g.offset.x)));
    g_out.Store4(at + 16u, asuint(float4(m.r1.xyz, m.r1.w + g.offset.y)));
    g_out.Store4(at + 32u, asuint(float4(m.r2.xyz, m.r2.w + g.offset.z)));
    g_out.Store4(at + 48u, uint4((g.row & 0xFFFFFFu) | ((g.flags & 0xFFu) << 24u), ((g.flags >> 8u) & 0xFFu) << 24u, g.blas.x, g.blas.y));
}
)";

// ---- общая часть шейдеров луча: сцена, материалы, попадание, поверхность
const char* const kLwRayCommon = R"(
struct LwRow // lw::RtRow
{
    uint first, vertex_at, flags, ground;
    int tex;
    float layer, alpha, tint;
    int relief; // массив и слой карты нормалей и маски; массив -1 - нет
    float relief_layer;
    int mask;
    float mask_layer;
};
struct LwMaterial // lw::MaterialRow
{
    float4 tile, tint, rough, metal, look;
};
#define LW_DRAWN 1u
#define LW_TWO_SIDED 2u
#define LW_GROUND 4u
#define LW_BLEND 8u
struct LwGround // lw::RtGround
{
    float4 uv, detail, layers, normals, world;
};
RaytracingAccelerationStructure g_scene;
StructuredBuffer<LwRow> g_rows;
StructuredBuffer<LwGround> g_grounds;
StructuredBuffer<LwMaterial> g_materials;
ByteAddressBuffer g_vertices;
ByteAddressBuffer g_indices;
Texture2DArray g_textures[LW_TEXTURES];
SamplerState g_smp;

struct LwVertex
{
    float3 p, n;
    float2 uv;
};
// xrCore/common/LibraryWorld.hpp: MeshVertex - место, нормаль байтами со знаком (/ 127), uv
LwVertex lw_vertex(uint index)
{
    uint4 a = g_vertices.Load4(index * 24u);
    LwVertex v;
    v.p = asfloat(a.xyz);
    v.n = float3(int3(a.w << 24u, a.w << 16u, a.w << 8u) >> 24) / 127.0;
    v.uv = asfloat(g_vertices.Load2(index * 24u + 16u));
    return v;
}
void lw_triangle(LwRow r, uint prim, out LwVertex a, out LwVertex b, out LwVertex c)
{
    uint3 i = g_indices.Load3((r.first + prim * 3u) * 4u);
    a = lw_vertex(r.vertex_at + i.x);
    b = lw_vertex(r.vertex_at + i.y);
    c = lw_vertex(r.vertex_at + i.z);
}

// Луч и его прирост на соседний пиксель вправо и вниз: по нему - размер пятна на поверхности, то есть уровень
// текстуры, как у растеризатора. dir не единичной длины: у луча камеры вдоль взгляда - единица, дальность и есть глубина.
struct LwRay
{
    float3 origin, dir, dx, dy;
    float tmin, tmax;
};

// Прирост долей второй и третьей вершины на пиксель вправо (xy) и вниз (zw); всё - в координатах сетки.
float4 lw_footprint(float3 p0, float3 p1, float3 p2, float3 dir, float3 dx, float3 dy, float t)
{
    float3 e1 = p1 - p0, e2 = p2 - p0, n = cross(e1, e2);
    float nn = max(dot(n, n), 1e-30), nd = dot(n, dir);
    nd = abs(nd) < 1e-20 ? 1e-20 : nd;
    float3 x = t * (dx - dir * (dot(n, dx) / nd)), y = t * (dy - dir * (dot(n, dy) / nd));
    float3 g1 = cross(e2, n) / nn, g2 = cross(n, e1) / nn;
    return float4(dot(g1, x), dot(g2, x), dot(g1, y), dot(g2, y));
}

float4 lw_sample(int tex, float layer, float2 uv, float2 gx, float2 gy)
{
    return g_textures[NonUniformResourceIndex(uint(tex))].SampleGrad(g_smp, float3(uv, layer), gx, gy);
}

// Останавливает ли луч попадание, о котором структура спрашивает: рисуется ли часть, та ли сторона, не вырезано ли.
bool lw_stops(LwRow r, uint prim, float2 bc, bool front, float t, float3 dir, float3 dx, float3 dy)
{
    if ((r.flags & LW_DRAWN) == 0u || ((r.flags & LW_TWO_SIDED) == 0u && !front))
        return false;
    if (r.alpha <= 0.0 || r.tex < 0)
        return true;
    LwVertex a, b, c;
    lw_triangle(r, prim, a, b, c);
    float4 f = lw_footprint(a.p, b.p, c.p, dir, dx, dy, t);
    float2 tile = g_materials[r.ground].tile.xy;
    float2 u1 = (b.uv - a.uv) * tile, u2 = (c.uv - a.uv) * tile;
    return lw_sample(r.tex, r.layer, a.uv * tile + u1 * bc.x + u2 * bc.y, u1 * f.x + u2 * f.y, u1 * f.z + u2 * f.w).a >= r.alpha;
}

struct LwHit
{
    float t;
    uint row, prim;
    float2 bc;
    float3x4 to_world;
    float3 dir, dx, dy; // луч в координатах сетки
};

bool lw_trace(LwRay ray, uint mask, out LwHit hit)
{
    hit = (LwHit)0;
    RayDesc d;
    d.Origin = ray.origin;
    d.Direction = ray.dir;
    d.TMin = ray.tmin;
    d.TMax = ray.tmax;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(g_scene, RAY_FLAG_CULL_BACK_FACING_TRIANGLES, mask, d);
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        float3x3 to_mesh = (float3x3)q.CandidateWorldToObject3x4();
        if (lw_stops(g_rows[q.CandidateInstanceID() + q.CandidateGeometryIndex()], q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(),
                q.CandidateTriangleFrontFace(), q.CandidateTriangleRayT(), q.CandidateObjectRayDirection(), mul(to_mesh, ray.dx), mul(to_mesh, ray.dy)))
            q.CommitNonOpaqueTriangleHit();
    }
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return false;
    float3x3 w2o = (float3x3)q.CommittedWorldToObject3x4();
    hit.t = q.CommittedRayT();
    hit.row = q.CommittedInstanceID() + q.CommittedGeometryIndex();
    hit.prim = q.CommittedPrimitiveIndex();
    hit.bc = q.CommittedTriangleBarycentrics();
    hit.to_world = q.CommittedObjectToWorld3x4();
    hit.dir = q.CommittedObjectRayDirection();
    hit.dx = mul(w2o, ray.dx);
    hit.dy = mul(w2o, ray.dy);
    return true;
}
)";

// Поверхность в точке попадания: та же арифметика, что у шейдеров G-буфера lw_static.ps и lw_ground.ps
// (res/gamedata/shaders/dg) - правка там требует правки здесь; сошлось ли, показывает вид 4 (lw_rt_view 4).
const char* const kLwRaySurface = R"(
struct LwSurface
{
    float3 colour, normal;
    float rough, metal, ao; // mm21
};

// mm21: нормаль с рельефом - то же, что lw_relief в lw_static.ps. p1, p2 - два сдвига по поверхности, u1, u2 - сдвиги места на
// текстуре вдоль них: у растеризатора это соседние пиксели, здесь - стороны треугольника, ответ один.
float3 lw_relief(float3 n, float3 p1, float3 p2, float2 u1, float2 u2, float3 bump)
{
    float3 c2 = cross(p2, n), c1 = cross(n, p1);
    float side = dot(p1, c2) < 0.0 ? -1.0 : 1.0;
    float3 tu = (c2 * u1.x + c1 * u2.x) * side, tv = (c2 * u1.y + c1 * u2.y) * side;
    float l = dot(tu, tu);
    if (l < 1e-30)
        return n;
    float3 t = tu / sqrt(l), b = cross(n, t);
    b = dot(b, tv) < 0.0 ? -b : b;
    return normalize(t * bump.x + b * bump.y + n * bump.z);
}

float lw_hash(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}
float lw_noise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = lerp(lw_hash(i), lw_hash(i + float2(1.0, 0.0)), f.x);
    float b = lerp(lw_hash(i + float2(0.0, 1.0)), lw_hash(i + float2(1.0, 1.0)), f.x);
    return lerp(a, b, f.y);
}
// веса слоёв земли в вершине (lw_ground.vs)
float4 lw_weights(float2 tc)
{
    float pk = tc.x + 0.5;
    float w0 = floor(pk / 65536.0);
    pk -= w0 * 65536.0;
    float w1 = floor(pk / 256.0);
    return float4(w0, w1, floor(pk - w1 * 256.0), tc.y) / 255.0;
}

// blend: x - насколько высота решает, какой слой земли виден, y - сила их нормалей; distance_to - метров до точки
LwSurface lw_surface(LwHit h, float distance_to, float2 blend)
{
    LwRow r = g_rows[h.row];
    LwVertex a, b, c;
    lw_triangle(r, h.prim, a, b, c);
    float3 w = float3(1.0 - h.bc.x - h.bc.y, h.bc.x, h.bc.y);
    float3x3 m = (float3x3)h.to_world;
    LwSurface s;
    float3 n = normalize(mul(m, a.n) + 1e-9) * w.x + normalize(mul(m, b.n) + 1e-9) * w.y + normalize(mul(m, c.n) + 1e-9) * w.z;
    float4 f = lw_footprint(a.p, b.p, c.p, h.dir, h.dx, h.dy, h.t);
    if ((r.flags & LW_GROUND) == 0u)
    {
        s.colour = float3(0.50, 0.50, 0.48);
        if (r.tint > 3.5)
            s.colour = float3(0.34, 0.30, 0.22);
        else if (r.tint > 2.5)
            s.colour = float3(0.35, 0.45, 0.50);
        else if (r.tint > 1.5)
            s.colour = float3(0.10, 0.10, 0.10);
        else if (r.tint > 0.5)
            s.colour = float3(0.10, 0.22, 0.26);
        LwMaterial k = g_materials[r.ground];
        float2 u1 = b.uv - a.uv, u2 = c.uv - a.uv;
        float2 uv = a.uv + u1 * h.bc.x + u2 * h.bc.y, gx = u1 * f.x + u2 * f.y, gy = u1 * f.z + u2 * f.w;
        if (r.tex >= 0)
            s.colour = saturate(lw_sample(r.tex, r.layer, uv * k.tile.xy, gx * k.tile.xy, gy * k.tile.xy).rgb * k.tint.rgb);
        // mm21: карт ещё нет - числа, при которых их нет и на вид
        float4 mk = float4(0.8, 0.0, 1.0, 1.0), nm = float4(0.0, 0.0, 1.0, 0.8);
        if (r.mask >= 0)
            mk = lw_sample(r.mask, r.mask_layer, uv * k.tile.xy, gx * k.tile.xy, gy * k.tile.xy);
        if (r.relief >= 0)
        {
            nm = lw_sample(r.relief, r.relief_layer, uv * k.tile.zw, gx * k.tile.zw, gy * k.tile.zw);
            nm.xy = nm.xy * 2.0 - 1.00392;
        }
        s.rough = clamp(mk.r * k.rough.x + dot(pow(s.colour, 2.2), float3(0.2126, 0.7152, 0.0722)) * k.rough.y + nm.a * k.rough.z + k.rough.w, 0.04, 1.0);
        s.metal = saturate(mk.g * k.metal.x + k.metal.y);
        s.ao = saturate(1.0 - k.metal.z * (1.0 - mk.b) - k.metal.w * (1.0 - (r.relief >= 0 ? nm.b : 1.0)));
        n = normalize(n);
        float3 e1 = mul(m, b.p - a.p), e2 = mul(m, c.p - a.p), g = cross(e1, e2);
        s.normal = n;
        if (r.relief >= 0)
            s.normal = lw_relief(n, e1, e2, u1, u2, float3(nm.xy * k.tint.w, sqrt(saturate(1.0 - dot(nm.xy, nm.xy)))));
        if (k.look.z > 0.5 && (r.flags & LW_TWO_SIDED) != 0u && dot(n, g) * dot(mul(m, h.dir), g) > 0.0) // изнанка двусторонней
            s.normal = k.look.z > 1.5 ? reflect(s.normal, normalize(g)) : -s.normal;
        return s;
    }
    s.rough = 0.85;
    s.metal = 0.0;
    s.ao = 1.0;
    LwGround g = g_grounds[r.ground];
    float3 p = a.p * w.x + b.p * w.y + c.p * w.z, e1 = b.p - a.p, e2 = c.p - a.p;
    float3 px = e1 * f.x + e2 * f.y, py = e1 * f.z + e2 * f.w; // сдвиг точки на пиксель вправо и вниз
    float has = r.tex >= 0 ? 1.0 : 0.0;
    float3 cc = float3(0.34, 0.30, 0.22);
    if (r.tex >= 0)
        cc = lw_sample(r.tex, r.layer, g.uv.xy + p.zx * g.uv.zw, px.zx * g.uv.zw, py.zx * g.uv.zw).rgb;
    float4 lw = lw_weights(a.uv) * w.x + lw_weights(b.uv) * w.y + lw_weights(c.uv) * w.z;
    float sharp = 0.0;
    float2 tl = 0.0;
    float3 cl = cc;
    if (g.detail.w > 0.5)
    {
        int det = int(g.world.z);
        float2 uv = g.detail.xy + p.xz * g.detail.z, gx = px.xz * g.detail.z, gy = py.xz * g.detail.z;
        float4 c0 = lw_sample(det, g.layers.x, uv, gx, gy), c1 = lw_sample(det, g.layers.y, uv, gx, gy);
        float4 c2 = lw_sample(det, g.layers.z, uv, gx, gy), c3 = lw_sample(det, g.layers.w, uv, gx, gy);
        float4 k = lw * exp(blend.x * (float4(c0.a, c1.a, c2.a, c3.a) - 0.502));
        float ks = dot(k, float4(1.0, 1.0, 1.0, 1.0));
        k = k / max(ks, 0.0001);
        sharp = step(0.0001, ks);
        cl = (c0.rgb * k.x + c1.rgb * k.y + c2.rgb * k.z + c3.rgb * k.w) * 0.625;
        cl = cl * lerp(1.0, clamp(dot(cc, float3(0.3333, 0.3333, 0.3333)) / 0.261, 0.5, 1.6), 0.35 * has);
        cl = lerp(cl, cc, has * smoothstep(250.0, 600.0, distance_to));
        tl = lw_sample(det, g.normals.x, uv, gx, gy).ag * k.x + lw_sample(det, g.normals.y, uv, gx, gy).ag * k.y +
            lw_sample(det, g.normals.z, uv, gx, gy).ag * k.z + lw_sample(det, g.normals.w, uv, gx, gy).ag * k.w;
        tl = (tl - 0.502) * 2.0 * blend.y * sharp;
    }
    float2 at = g.world.xy + p.xz;
    float gr = 0.22 * (lw_noise(at * 1.7) - 0.5) + 0.20 * (lw_noise(at * 7.3) - 0.5) + 0.16 * (lw_noise(at * 29.0) - 0.5);
    s.colour = lerp(cc * (1.0 + 0.8 * gr * (1.0 - smoothstep(60.0, 220.0, distance_to))), cl, sharp);
    s.normal = normalize(n + float3(tl.x, 0.0, tl.y));
    return s;
}
)";

// ---- точка G-буфера: общее у проверочного вида и тени от солнца
const char* const kLwRasterSource = R"(
Texture2D g_pos;
Texture2D g_normal;
// нормаль вида - раскладки те же, что у dg::frame_view
float3 lw_raster_normal(int3 at)
{
#ifdef DG_GBUFFER2
    float2 f = g_normal.Load(at).xy * 2.0 - 1.0;
    float3 o = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-o.z);
    o.x += o.x >= 0.0 ? -t : t;
    o.y += o.y >= 0.0 ? -t : t;
    return o;
#elif defined(DG_VIEW_OPT)
    float2 e = g_pos.Load(at).xy;
    float3 packed;
    packed.z = e.x;
    packed.x = 2.0 * abs(e.y) - 1.0;
    packed.y = (e.y < 0.0 ? -1.0 : 1.0) * sqrt(abs(1.0 - packed.x * packed.x - packed.z * packed.z));
    return packed;
#else
    return g_normal.Load(at).xyz;
#endif
}
)";

// ---- проверочный вид
const char* const kLwViewSource = R"(
cbuffer LwView
{
    float4 g_cam;    // xyz - камера, w - ближняя плоскость
    float4 g_right;  // w - дальняя плоскость
    float4 g_up;     // w - во сколько раз пятно пикселя больше (сдвиг уровня текстур)
    float4 g_fwd;    // w - считать ли сошедшиеся пиксели
    float4 g_proj;   // _11, _22, _31, _32
    float4 g_params; // x - вид, y, z - смешивание слоёв земли и сила нормалей, w - сдвиг глубины G-буфера вдоль нормали, м
    float4 g_gloss;  // x, y - шероховатость при блеске 0 и 1 (dg_pbr)
};
Texture2D g_color;
RWByteAddressBuffer g_count;

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};
VSOut vs_lw_view(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = t;
    return o;
}

void lw_count(uint slot, uint value)
{
    uint old;
    g_count.InterlockedAdd(slot * 4u, value, old);
}

float4 ps_lw_view(VSOut i) : SV_Target
{
    uint w, h;
    g_pos.GetDimensions(w, h);
    int2 size = int2(w, h);
    int2 px = clamp(int2(i.uv * float2(size)), int2(0, 0), size - 1);
    float2 nd = (float2(px) + 0.5) / float2(size) * float2(2.0, -2.0) + float2(-1.0, 1.0);
    LwRay ray;
    ray.origin = g_cam.xyz;
    ray.dir = g_right.xyz * ((nd.x - g_proj.z) / g_proj.x) + g_up.xyz * ((nd.y - g_proj.w) / g_proj.y) + g_fwd.xyz;
    ray.dx = g_right.xyz * (2.0 / float(w) / g_proj.x * g_up.w);
    ray.dy = g_up.xyz * (-2.0 / float(h) / g_proj.y * g_up.w);
    ray.tmin = g_cam.w;
    ray.tmax = g_right.w;
    LwHit hit;
    bool found = lw_trace(ray, 0xFFu, hit);
    LwSurface s;
    s = (LwSurface)0;
    float z = 0.0;
    float3 nv = 0.0;
    if (found)
    {
        s = lw_surface(hit, hit.t * length(ray.dir), g_params.yz);
        nv = float3(dot(s.normal, g_right.xyz), dot(s.normal, g_up.xyz), dot(s.normal, g_fwd.xyz));
        z = hit.t + nv.z * g_params.w;
    }
    int3 at = int3(px, 0);
    float zr = DG_POSZ(g_pos.Load(at));
    bool raster = zr > 0.01;
    bool same = found && raster && abs(z - zr) <= 0.01 + 0.002 * zr;
    float3 cr = g_color.Load(at).rgb;
    float diff = same ? dot(abs(cr - saturate(s.colour)), float3(0.3333, 0.3333, 0.3333)) : 0.0;
    if (g_fwd.w > 0.5)
    {
        lw_count(0u, 1u);
        if (!found && !raster)
            lw_count(1u, 1u);
        else if (!raster)
            lw_count(2u, 1u);
        else if (!found)
            lw_count(3u, 1u);
        else if (same)
        {
            lw_count(4u, 1u);
            lw_count(7u, uint(diff * 255.0 + 0.5));
            float3 nr = lw_raster_normal(at);
            lw_count(8u, uint(saturate(1.0 - dot(normalize(nr + 1e-9), nv)) * 255.0 + 0.5));
            if (diff > 0.05)
                lw_count(9u, 1u);
            float gd = g_gloss.y - g_gloss.x; // mm21: блеск G-буфера - из той же шероховатости
            float gl = saturate((s.rough - g_gloss.x) / (abs(gd) < 0.001 ? 0.001 : gd));
            lw_count(10u, uint(abs(gl - g_color.Load(at).a) * 255.0 + 0.5));
        }
        else
            lw_count(z < zr ? 5u : 6u, 1u);
    }
    int mode = int(g_params.x + 0.5);
    if (mode == 1)
        return float4(s.colour, 1.0);
    if (mode == 2)
        return float4(nv * 0.5 + 0.5, 1.0);
    if (mode == 3)
    {
        float d = saturate(log2(1.0 + max(z, 0.0)) / log2(501.0));
        return float4(d, d, d, 1.0);
    }
    if (mode == 5)
        return float4(s.rough, s.metal, s.ao, 1.0);
    // 4: серый - сошлось и по глубине, и по цвету (чем желтее, тем дальше цвет); красный - луч ближе, синий - дальше;
    // пурпурный - в кадре есть, у луча нет; зелёный - наоборот; чёрный - небо у обоих
    if (!found && !raster)
        return float4(0.0, 0.0, 0.0, 1.0);
    if (!raster)
        return float4(0.0, 1.0, 0.0, 1.0);
    if (!found)
        return float4(1.0, 0.0, 1.0, 1.0);
    if (!same)
        return z < zr ? float4(1.0, 0.0, 0.0, 1.0) : float4(0.0, 0.2, 1.0, 1.0);
    float g = 0.15 + 0.5 * dot(cr, float3(0.3333, 0.3333, 0.3333));
    return float4(lerp(float3(g, g, g), float3(1.0, 0.9, 0.0), saturate(diff * 8.0)), 1.0);
}
)";

// ---- mm20: тень от солнца
const char* const kLwSunSource = R"(
cbuffer LwSun
{
    float4 g_cam;   // xyz - камера, w - номер кадра (0..63): шум меняется
    float4 g_right; // w - лучей на пиксель
    float4 g_up;    // w - во сколько раз пятно пикселя больше (сдвиг уровня текстур)
    float4 g_fwd;   // w - тангенс половины углового размера солнца
    float4 g_proj;  // _11, _22, _31, _32
    float4 g_sun;   // xyz - к солнцу, w - дальность луча
    float4 g_who;   // x - маска экземпляров, что держат свет: 1 - всё видимое, 2 - только с тенью в игре
};
RWTexture2D<float> g_out;

// Закрыто ли солнце: довольно первого попадания. Свет держат обе стороны грани (стена изнутри - тоже стена), вырезанное и
// полупрозрачное его пропускает, как и то, чего нет в маске. u, v - поперёк луча; пятно луча на заслоне -
// размер пикселя на освещаемой точке и часть диска солнца, что растёт с расстоянием: по нему уровень текстуры выреза.
bool lw_blocked(float3 origin, float3 dir, float3 u, float3 v, float tmin, float tmax, float spot, float cone)
{
    RayDesc d;
    d.Origin = origin;
    d.Direction = dir;
    d.TMin = tmin;
    d.TMax = tmax;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(g_scene, RAY_FLAG_NONE, uint(g_who.x), d);
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        float t = q.CandidateTriangleRayT();
        float k = spot / max(t, 1e-3) + cone; // lw_footprint умножает на t
        float3x3 to_mesh = (float3x3)q.CandidateWorldToObject3x4();
        if (lw_stops(g_rows[q.CandidateInstanceID() + q.CandidateGeometryIndex()], q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), true, t,
                q.CandidateObjectRayDirection(), mul(to_mesh, u) * k, mul(to_mesh, v) * k))
            q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

float lw_noise(float2 p) // interleaved gradient noise, как dg_sun_noise
{
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

[numthreads(8, 8, 1)]
void cs_lw_sun(uint3 id : SV_DispatchThreadID)
{
    uint w, h;
    g_pos.GetDimensions(w, h);
    if (id.x >= w || id.y >= h)
        return;
    int3 at = int3(id.xy, 0);
    float z = DG_POSZ(g_pos.Load(at));
    if (z <= 0.01) // небо
    {
        g_out[id.xy] = 1.0;
        return;
    }
    float2 px = float2(id.xy) + 0.5;
    float2 nd = px / float2(w, h) * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float3 dir = g_right.xyz * ((nd.x - g_proj.z) / g_proj.x) + g_up.xyz * ((nd.y - g_proj.w) / g_proj.y) + g_fwd.xyz;
    float3 nv = normalize(lw_raster_normal(at) + 1e-9);
    float3 n = g_right.xyz * nv.x + g_up.xyz * nv.y + g_fwd.xyz * nv.z;
    float3 sun = g_sun.xyz;
    // Луч выходит чуть над поверхностью, с той её стороны, где солнце: лист, освещённый сзади, сам себя не закрывает.
    float away = 0.004 + 0.0006 * z;
    float3 origin = g_cam.xyz + dir * z + n * (dot(n, sun) < 0.0 ? -away : away);
    float3 u = normalize(cross(abs(sun.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0), sun)), v = cross(sun, u);
    uint rays = uint(g_right.w + 0.5);
    float spot = z * 2.0 / float(h) / g_proj.y * g_up.w;
    float2 seed = float2(lw_noise(px), lw_noise(px.yx + 113.0));
    float lit = 0.0;
    for (uint i = 0u; i < rays; ++i)
    {
        // точка диска солнца: последовательность R2 по лучам и кадрам, сдвинутая своим шумом пикселя
        float2 xi = frac(seed + (g_cam.w * float(rays) + float(i)) * float2(0.7548776662, 0.5698402910));
        float r = sqrt(xi.x) * g_fwd.w, a = 6.2831853 * xi.y;
        float3 to = normalize(sun + u * (r * cos(a)) + v * (r * sin(a)));
        lit += lw_blocked(origin, to, u, v, away * 0.5, g_sun.w, spot, g_fwd.w * 0.25) ? 0.0 : 1.0;
    }
    g_out[id.xy] = lit / float(rays);
}
)";

struct SceneGroup // LwGroup шейдера
{
    Uint32 blas[2];
    Uint32 matrix, first;
    float offset[3];
    Uint32 flags;
    Uint32 row, count, pad[2];
};
static_assert(sizeof(SceneGroup) == 48 && sizeof(D3D12_RAYTRACING_INSTANCE_DESC) == 64, "layout");

struct RtState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IPipelineState> build;
    RefCntAutoPtr<IShaderResourceBinding> build_srb;
    RefCntAutoPtr<IBuffer> build_cb;
    RefCntAutoPtr<IBuffer> groups, rows, grounds, looks; // таблицы сцены; looks - числа материалов (mm21)
    RefCntAutoPtr<IBuffer> descs, scratch;        // описания экземпляров, рабочая память построения
    RefCntAutoPtr<ITopLevelAS> scene;
    Uint32 capacity{};
    bool ready{};
    float blend{12.f}, relief{1.f};
    std::vector<SceneGroup> list;
    std::unique_ptr<DurationQueryHelper> build_time, view_time;
    double build_ms{}, view_ms{};
    // проверочный вид
    bool view_tried{}, view_ok{}, gbuffer2{}, opt{};
    int anisotropy{};
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IShader> vs, ps;
    RefCntAutoPtr<IPipelineState> view;
    RefCntAutoPtr<IShaderResourceBinding> view_srb;
    RefCntAutoPtr<IBuffer> view_cb, count, count_read;
    unsigned measured{}; // кадр, чей счёт ждёт чтения (0 - не ждёт)
    unsigned measure_last{}, told{};
    double told_share{-1.0};
    // mm20: тень от солнца
    bool sun_tried{}, sun_ok{}, sun_gbuffer2{}, sun_opt{};
    int sun_anisotropy{};
    RefCntAutoPtr<IPipelineState> sun;
    RefCntAutoPtr<IShaderResourceBinding> sun_srb;
    RefCntAutoPtr<IBuffer> sun_cb;
    std::unique_ptr<DurationQueryHelper> sun_time;
    double sun_ms{};
    unsigned sun_said{}, sun_ran{};
    int sun_rays{};
};
RtState g_rt;

bool make(IRenderDevice* dev, const char* name, Uint64 size, Diligent::BIND_FLAGS bind, BUFFER_MODE mode, Uint32 stride, RefCntAutoPtr<IBuffer>& out,
    USAGE usage = USAGE_DEFAULT, CPU_ACCESS_FLAGS cpu = CPU_ACCESS_NONE)
{
    BufferDesc d;
    d.Name = name;
    d.Size = size;
    d.BindFlags = bind;
    d.Mode = mode;
    d.ElementByteStride = stride;
    d.Usage = usage;
    d.CPUAccessFlags = cpu;
    out.Release();
    dev->CreateBuffer(d, nullptr, &out);
    if (!out)
        Msg("! [LW] rt: buffer '%s' of %.1f MB was not made", name, double(size) / 1048576.0);
    return out != nullptr;
}

// Таблица целиком в структурный буфер; места не хватает - новый, с запасом.
bool upload(IRenderDevice* dev, IDeviceContext* ctx, const char* name, const void* data, Uint32 stride, Uint32 count, RefCntAutoPtr<IBuffer>& out)
{
    const Uint64 need = Uint64(stride) * (std::max)(count, 1u);
    if (!out || out->GetDesc().Size < need)
    {
        const Uint64 room = Uint64(stride) * ((std::max)(count, 1u) + count / 2 + 64);
        if (!make(dev, name, room, BIND_SHADER_RESOURCE, BUFFER_MODE_STRUCTURED, stride, out))
            return false;
    }
    if (count)
        ctx->UpdateBuffer(out, 0, need, data, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    return true;
}

void bind(IShaderResourceBinding* srb, SHADER_TYPE stage, const char* name, IDeviceObject* object)
{
    if (IShaderResourceVariable* v = srb->GetVariableByName(stage, name))
        v->Set(object);
}

bool build_init(IRenderDevice* dev)
{
    if (g_rt.tried)
        return g_rt.ok;
    g_rt.tried = true;
    RefCntAutoPtr<IShader> cs;
    if (!pass_create_cs(dev, "cs_lw_instances", "cs_lw_instances", kLwSceneSource, &cs))
        return false;
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "lw rt instances";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.pCS = cs;
    dev->CreateComputePipelineState(pci, &g_rt.build);
    if (g_rt.build)
        g_rt.build->CreateShaderResourceBinding(&g_rt.build_srb, true);
    g_rt.ok = g_rt.build_srb && make(dev, "lw rt build constants", 16, BIND_UNIFORM_BUFFER, BUFFER_MODE_UNDEFINED, 0, g_rt.build_cb, USAGE_DYNAMIC, CPU_ACCESS_WRITE);
    if (g_rt.ok && dev->GetDeviceInfo().Features.TimestampQueries == DEVICE_FEATURE_STATE_ENABLED)
        g_rt.build_time = std::make_unique<DurationQueryHelper>(dev, 4, 16);
    Msg("%s [LW] rt: the scene's pass %s", g_rt.ok ? "*" : "!", g_rt.ok ? "ready" : "failed");
    return g_rt.ok;
}

ID3D12Resource* native(IDeviceObject* object, Uint64 handle)
{
    return object ? reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(handle)) : nullptr;
}
} // namespace

bool lw_rt_scene_build(const lw::RtScene& scene, unsigned long long* bytes)
{
    *bytes = 0;
    g_rt.ready = false;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    IBufferView* matrices = lw_gpu_instances();
    if (!dev || !ctx || !matrices || !scene.instances || !scene.group_count || !scene.row_count || dev->GetDeviceInfo().Type != RENDER_DEVICE_TYPE_D3D12 ||
        (lw_gpu_rt_caps(nullptr) & 2u) == 0 || !build_init(dev))
        return false;
    RefCntAutoPtr<IDeviceContextD3D12> c12(ctx, IID_DeviceContextD3D12);
    if (!c12)
        return false;
    // список групп - видеокарте
    g_rt.list.resize(scene.group_count);
    for (Uint32 k = 0; k < scene.group_count; ++k)
    {
        const lw::RtGroup& from = scene.groups[k];
        SceneGroup& to = g_rt.list[k];
        const Uint64 address = lw_gpu_blas_address(from.geometry); // 0 - такой экземпляр луч не видит
        to.blas[0] = static_cast<Uint32>(address);
        to.blas[1] = static_cast<Uint32>(address >> 32);
        to.matrix = from.matrix;
        to.first = from.first;
        std::memcpy(to.offset, from.offset, sizeof(to.offset));
        Uint32 flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
        if (from.flags & lw::RT_GROUP_NO_CULL)
            flags |= D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
        if (from.flags & lw::RT_GROUP_CCW)
            flags |= D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE;
        if (from.flags & lw::RT_GROUP_ASK)
            flags |= D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE;
        else if (from.flags & lw::RT_GROUP_PLAIN)
            flags |= D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE;
        // маска: бит 1 - видно глазом, 2 - отбрасывает тень
        to.flags = 1u | ((from.flags & lw::RT_GROUP_SHADOW) ? 2u : 0u) | (flags << 8);
        to.row = from.row;
        to.count = from.instances;
        to.pad[0] = to.pad[1] = 0;
    }
    if (!upload(dev, ctx, "lw rt groups", g_rt.list.data(), sizeof(SceneGroup), scene.group_count, g_rt.groups) ||
        !upload(dev, ctx, "lw rt materials", scene.rows, sizeof(lw::RtRow), scene.row_count, g_rt.rows) ||
        !upload(dev, ctx, "lw rt ground", scene.grounds, sizeof(lw::RtGround), scene.ground_count, g_rt.grounds) ||
        !upload(dev, ctx, "lw rt material numbers", scene.materials, sizeof(lw::MaterialRow), scene.material_count, g_rt.looks))
        return false;
    // структура сцены и память под неё - с запасом, чтобы не заводить их заново с каждым шагом камеры
    if (!g_rt.scene || g_rt.capacity < scene.instances)
    {
        const Uint32 most = dev->GetAdapterInfo().RayTracing.MaxInstancesPerTLAS;
        const Uint32 room = (std::min)((std::max)(scene.instances + scene.instances / 4, 65536u), (std::max)(most, scene.instances));
        g_rt.scene.Release();
        g_rt.capacity = 0;
        TopLevelASDesc td;
        td.Name = "lw scene";
        td.MaxInstanceCount = room;
        td.Flags = RAYTRACING_BUILD_AS_PREFER_FAST_TRACE;
        dev->CreateTLAS(td, &g_rt.scene);
        if (!g_rt.scene)
        {
            Msg("! [LW] rt: the scene's structure for %u instances was not made", room);
            return false;
        }
        const Uint64 work = (std::max)(Uint64(g_rt.scene->GetScratchBufferSizes().Build), Uint64(256));
        if (!make(dev, "lw rt instances", Uint64(room) * 64, BIND_UNORDERED_ACCESS | BIND_RAY_TRACING, BUFFER_MODE_RAW, 0, g_rt.descs) ||
            !make(dev, "lw rt scene scratch", work, BIND_RAY_TRACING, BUFFER_MODE_UNDEFINED, 0, g_rt.scratch))
        {
            g_rt.scene.Release();
            return false;
        }
        g_rt.capacity = room;
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g_rt.build_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const Uint32 n[4] = { scene.instances, scene.group_count, 0, 0 };
        std::memcpy(p, n, sizeof(n));
        ctx->UnmapBuffer(g_rt.build_cb, MAP_WRITE);
    }
    if (g_rt.build_time)
        g_rt.build_time->Begin(ctx);
    // описания экземпляров
    bind(g_rt.build_srb, SHADER_TYPE_COMPUTE, "LwBuild", g_rt.build_cb);
    bind(g_rt.build_srb, SHADER_TYPE_COMPUTE, "g_matrices", matrices);
    bind(g_rt.build_srb, SHADER_TYPE_COMPUTE, "g_groups", g_rt.groups->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    bind(g_rt.build_srb, SHADER_TYPE_COMPUTE, "g_out", g_rt.descs->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    ctx->SetPipelineState(g_rt.build);
    ctx->CommitShaderResources(g_rt.build_srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{ (scene.instances + 63) / 64, 1, 1 });
    StateTransitionDesc tr[2] = {
        StateTransitionDesc{ g_rt.descs.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_BUILD_AS_READ, STATE_TRANSITION_FLAG_UPDATE_STATE },
        StateTransitionDesc{ g_rt.scratch.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_BUILD_AS_WRITE, STATE_TRANSITION_FLAG_UPDATE_STATE },
    };
    ctx->TransitionResourceStates(2, tr);
    // сборка родным вызовом: BuildTLAS Diligent берёт экземпляры по одному и с именами
    ID3D12GraphicsCommandList* list = c12->GetD3D12CommandList(); // отложенные переходы состояний при этом записываются
    ID3D12GraphicsCommandList4* list4 = nullptr;
    ID3D12Resource* target = native(g_rt.scene, g_rt.scene->GetNativeHandle());
    ID3D12Resource* descs = native(g_rt.descs, g_rt.descs->GetNativeHandle());
    ID3D12Resource* scratch = native(g_rt.scratch, g_rt.scratch->GetNativeHandle());
    if (!list || !target || !descs || !scratch || FAILED(list->QueryInterface(IID_PPV_ARGS(&list4))) || !list4)
    {
        if (g_rt.build_time)
        {
            double skip = 0.0;
            g_rt.build_time->End(ctx, skip);
        }
        Msg("! [LW] rt: no D3D12 command list for the scene's structure");
        return false;
    }
    D3D12_RESOURCE_BARRIER wait{};
    wait.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; // без ресурса - все: структуры сеток этого шага, прежняя сцена, рабочая память
    list4->ResourceBarrier(1, &wait);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
    d.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    d.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    d.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    d.Inputs.NumDescs = scene.instances;
    d.Inputs.InstanceDescs = descs->GetGPUVirtualAddress();
    d.DestAccelerationStructureData = target->GetGPUVirtualAddress();
    d.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();
    list4->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
    list4->ResourceBarrier(1, &wait);
    list4->Release();
    if (g_rt.build_time)
    {
        double sec = 0.0;
        if (g_rt.build_time->End(ctx, sec))
            g_rt.build_ms = sec * 1000.0;
    }
    state_foreign();
    lw_gpu_touch();
    g_rt.blend = scene.ground_blend;
    g_rt.relief = scene.ground_relief;
    g_rt.ready = true;
    for (IBuffer* b : { g_rt.groups.RawPtr(), g_rt.rows.RawPtr(), g_rt.grounds.RawPtr(), g_rt.looks.RawPtr(), g_rt.descs.RawPtr(), g_rt.scratch.RawPtr() })
        *bytes += b->GetDesc().Size;
    *bytes += target->GetDesc().Width;
    return true;
}

void lw_rt_scene_drop()
{
    g_rt.ready = false;
    g_rt.scene.Release(); // видеокарта дочитает: Diligent отпускает ресурс, когда кадры, что его брали, кончились
    g_rt.descs.Release();
    g_rt.scratch.Release();
    g_rt.capacity = 0;
}

void lw_rt_release()
{
    g_rt = RtState{};
}

Diligent::ITopLevelAS* lw_rt_scene()
{
    return g_rt.ready ? g_rt.scene.RawPtr() : nullptr;
}

// ---------------------------------------------------------------------------------------------- проверочный вид
namespace
{
// Общее у шейдеров, пускающих лучи из точек G-буфера: начало исходника под его раскладку, выборка текстур, привязка сцены.
std::string ray_source(bool gbuffer2, bool opt)
{
    return "#define LW_TEXTURES " + std::to_string(kLwRayTextures) + "\n" +
        (gbuffer2 ? "#define DG_GBUFFER2 1\n#define DG_POSZ(v) ((v).x)\n" : "#define DG_POSZ(v) ((v).z)\n") + (opt ? "#define DG_VIEW_OPT 1\n" : "") +
        kLwRayCommon + kLwRasterSource;
}

ImmutableSamplerDesc ray_sampler(SHADER_TYPE stage, int aniso) // как smp_base у шейдеров G-буфера
{
    ImmutableSamplerDesc smp;
    smp.ShaderStages = stage;
    smp.SamplerOrTextureName = "g_smp";
    smp.Desc.MinFilter = smp.Desc.MagFilter = smp.Desc.MipFilter = aniso > 1 ? FILTER_TYPE_ANISOTROPIC : FILTER_TYPE_LINEAR;
    smp.Desc.MaxAnisotropy = static_cast<Uint32>(aniso);
    smp.Desc.AddressU = smp.Desc.AddressV = smp.Desc.AddressW = TEXTURE_ADDRESS_WRAP;
    return smp;
}

bool bind_scene(IShaderResourceBinding* srb, SHADER_TYPE stage)
{
    IBuffer* vb = lw_gpu_vertices();
    IBuffer* ib = lw_gpu_indices();
    IBufferView* vertices = vb ? vb->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE) : nullptr;
    IBufferView* indices = ib ? ib->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE) : nullptr;
    if (!vertices || !indices || !g_rt.ready || !g_rt.scene)
        return false;
    bind(srb, stage, "g_scene", g_rt.scene);
    bind(srb, stage, "g_rows", g_rt.rows->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    bind(srb, stage, "g_grounds", g_rt.grounds->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    bind(srb, stage, "g_materials", g_rt.looks->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    bind(srb, stage, "g_vertices", vertices);
    bind(srb, stage, "g_indices", indices);
    if (IShaderResourceVariable* v = srb->GetVariableByName(stage, "g_textures"))
    {
        IDeviceObject* views[kLwRayTextures];
        for (Uint32 k = 0; k < kLwRayTextures; ++k)
        {
            bool real = false;
            views[k] = lw_gpu_texture(static_cast<int>(k), real); // нет такого массива - заглушка
        }
        v->SetArray(views, 0, kLwRayTextures);
    }
    static bool s_told = false;
    if (!s_told && lw_gpu_texture_arrays() > static_cast<int>(kLwRayTextures))
    {
        s_told = true;
        Msg("! [LW] rt: %d texture arrays, the ray shader sees only the first %u", lw_gpu_texture_arrays(), kLwRayTextures);
    }
    return true;
}

bool view_init(IRenderDevice* dev, const LwRtViewInputs& in, TEXTURE_FORMAT format)
{
    const int aniso = (std::min)((std::max)(in.anisotropy, 1), 16);
    if (g_rt.view_tried && (g_rt.gbuffer2 != pass_gbuffer2() || g_rt.opt != in.gbuffer_opt || g_rt.format != format || g_rt.anisotropy != aniso))
    {
        g_rt.view_tried = false; // раскладка G-буфера или выборка сменились
        g_rt.vs.Release();
        g_rt.ps.Release();
        g_rt.view.Release();
        g_rt.view_srb.Release();
    }
    if (g_rt.view_tried)
        return g_rt.view_ok;
    g_rt.view_tried = true;
    g_rt.view_ok = false;
    g_rt.gbuffer2 = pass_gbuffer2();
    g_rt.opt = in.gbuffer_opt;
    g_rt.format = format;
    g_rt.anisotropy = aniso;
    const std::string src = ray_source(g_rt.gbuffer2, in.gbuffer_opt) + kLwRaySurface + kLwViewSource;
    if (!pass_create_ray_shader(dev, SHADER_TYPE_VERTEX, "vs_lw_view", "vs_lw_view", src.c_str(), &g_rt.vs) ||
        !pass_create_ray_shader(dev, SHADER_TYPE_PIXEL, "ps_lw_view", "ps_lw_view", src.c_str(), &g_rt.ps))
        return false;
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "lw rt view";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pci.pVS = g_rt.vs;
    pci.pPS = g_rt.ps;
    const ImmutableSamplerDesc smp = ray_sampler(SHADER_TYPE_PIXEL, aniso);
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.PSODesc.ResourceLayout.ImmutableSamplers = &smp;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    dev->CreateGraphicsPipelineState(pci, &g_rt.view);
    if (g_rt.view)
        g_rt.view->CreateShaderResourceBinding(&g_rt.view_srb, true);
    g_rt.view_ok = g_rt.view_srb &&
        make(dev, "lw rt view constants", 112, BIND_UNIFORM_BUFFER, BUFFER_MODE_UNDEFINED, 0, g_rt.view_cb, USAGE_DYNAMIC, CPU_ACCESS_WRITE) &&
        make(dev, "lw rt view count", 64, BIND_UNORDERED_ACCESS, BUFFER_MODE_RAW, 0, g_rt.count) &&
        make(dev, "lw rt view count read", 64, BIND_NONE, BUFFER_MODE_UNDEFINED, 0, g_rt.count_read, USAGE_STAGING, CPU_ACCESS_READ);
    if (g_rt.view_ok && !g_rt.view_time && dev->GetDeviceInfo().Features.TimestampQueries == DEVICE_FEATURE_STATE_ENABLED)
        g_rt.view_time = std::make_unique<DurationQueryHelper>(dev, 4, 16);
    return g_rt.view_ok;
}

// Счёт прошлого замера: видеокарта его давно закончила - прочесть и сказать.
void view_report(IDeviceContext* ctx, unsigned frame)
{
    if (!g_rt.measured || frame - g_rt.measured < 8)
        return;
    g_rt.measured = 0;
    void* p = nullptr;
    ctx->MapBuffer(g_rt.count_read, MAP_READ, MAP_FLAG_DO_NOT_WAIT, p);
    if (!p)
        return;
    Uint32 n[11];
    std::memcpy(n, p, sizeof(n));
    ctx->UnmapBuffer(g_rt.count_read, MAP_READ);
    if (!n[0])
        return;
    const double all = n[0], both = (std::max)(n[4], 1u);
    const double share = 100.0 * (n[1] + n[4]) / all;
    if (g_rt.told && std::fabs(share - g_rt.told_share) < 0.05 && ++g_rt.told % 16 != 0)
        return;
    g_rt.told = (std::max)(g_rt.told, 1u);
    g_rt.told_share = share;
    Msg("* [LW] rt view: %.2f%% of %u pixels agree with the G-buffer by depth (surface %.2f%%, sky %.2f%%); the ray hits nearer %.2f%%, farther %.2f%%, only the "
        "ray hits %.2f%%, only the G-buffer has a surface %.2f%%; where they agree the colour differs by %.4f on average (more than 0.05 in %.2f%%), the "
        "normal's 1 - cos is %.4f, the gloss differs by %.4f; video card: rays of the view %.2f ms, the scene's build %.2f ms",
        share, n[0], 100.0 * n[4] / all, 100.0 * n[1] / all, 100.0 * n[5] / all, 100.0 * n[6] / all, 100.0 * n[2] / all, 100.0 * n[3] / all,
        n[7] / both / 255.0, 100.0 * n[9] / both, n[8] / both / 255.0, n[10] / both / 255.0, g_rt.view_ms, g_rt.build_ms);
}
} // namespace

bool lw_rt_view(const LwRtViewInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || !g_rt.ready || !in.output || !in.position || !in.color || in.mode < 1 || in.mode > 5)
        return false;
    if (!view_init(dev, in, in.output->GetDesc().Format))
        return false;
    ITextureView* rtv = in.output->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv || !bind_scene(g_rt.view_srb, SHADER_TYPE_PIXEL))
        return false;
    view_report(ctx, in.frame);
    const bool measure = !g_rt.measured && in.frame - g_rt.measure_last >= 20;
    {
        void* p = nullptr;
        ctx->MapBuffer(g_rt.view_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const float c[28] = { in.cam[0], in.cam[1], in.cam[2], in.tmin, in.right[0], in.right[1], in.right[2], in.tmax, in.up[0], in.up[1], in.up[2],
            std::exp2(in.mip_bias), in.fwd[0], in.fwd[1], in.fwd[2], measure ? 1.f : 0.f, in.proj[0], in.proj[1], in.proj[2], in.proj[3], float(in.mode),
            g_rt.blend, g_rt.relief, in.normal_shift, in.rough[0], in.rough[1], 0.f, 0.f };
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_rt.view_cb, MAP_WRITE);
    }
    if (measure)
    {
        static const Uint32 zero[16] = {};
        ctx->UpdateBuffer(g_rt.count, 0, sizeof(zero), zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    IShaderResourceBinding* srb = g_rt.view_srb;
    const auto put = [&](const char* name, IDeviceObject* object) { bind(srb, SHADER_TYPE_PIXEL, name, object); };
    put("LwView", g_rt.view_cb);
    put("g_count", g_rt.count->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    put("g_color", in.color->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    put("g_pos", in.position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (in.normal)
        put("g_normal", in.normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    invalidate_state(ctx);
    if (g_rt.view_time)
        g_rt.view_time->Begin(ctx);
    ctx->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    ctx->SetPipelineState(g_rt.view);
    ctx->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    ctx->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    if (g_rt.view_time)
    {
        double sec = 0.0;
        if (g_rt.view_time->End(ctx, sec))
            g_rt.view_ms = sec * 1000.0;
    }
    if (measure)
    {
        ctx->CopyBuffer(g_rt.count, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_rt.count_read, 0, 64, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        g_rt.measured = g_rt.measure_last = in.frame;
    }
    invalidate_state(ctx);
    state_foreign();
    pso_raster_restore(ctx);
    lw_gpu_touch(); // буферы вершин и индексов ушли в состояние чтения шейдером - шаг мира вернёт
    return true;
}

// ---------------------------------------------------------------------------------------------- mm20: тень от солнца
namespace
{
bool sun_init(IRenderDevice* dev, const LwRtSunInputs& in)
{
    const int aniso = (std::min)((std::max)(in.anisotropy, 1), 16);
    if (g_rt.sun_tried && g_rt.sun_gbuffer2 == pass_gbuffer2() && g_rt.sun_opt == in.gbuffer_opt && g_rt.sun_anisotropy == aniso)
        return g_rt.sun_ok;
    g_rt.sun_tried = true; // первый раз, либо раскладка G-буфера или выборка сменились
    g_rt.sun_ok = false;
    g_rt.sun.Release();
    g_rt.sun_srb.Release();
    g_rt.sun_gbuffer2 = pass_gbuffer2();
    g_rt.sun_opt = in.gbuffer_opt;
    g_rt.sun_anisotropy = aniso;
    const std::string src = ray_source(g_rt.sun_gbuffer2, in.gbuffer_opt) + kLwSunSource;
    RefCntAutoPtr<IShader> cs;
    if (pass_create_ray_shader(dev, SHADER_TYPE_COMPUTE, "cs_lw_sun", "cs_lw_sun", src.c_str(), &cs))
    {
        const ImmutableSamplerDesc smp = ray_sampler(SHADER_TYPE_COMPUTE, aniso);
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = "lw rt sun";
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.PSODesc.ResourceLayout.ImmutableSamplers = &smp;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
        pci.pCS = cs;
        dev->CreateComputePipelineState(pci, &g_rt.sun);
        if (g_rt.sun)
            g_rt.sun->CreateShaderResourceBinding(&g_rt.sun_srb, true);
        g_rt.sun_ok = g_rt.sun_srb &&
            (g_rt.sun_cb || make(dev, "lw rt sun constants", 112, BIND_UNIFORM_BUFFER, BUFFER_MODE_UNDEFINED, 0, g_rt.sun_cb, USAGE_DYNAMIC, CPU_ACCESS_WRITE));
    }
    if (g_rt.sun_ok && !g_rt.sun_time && dev->GetDeviceInfo().Features.TimestampQueries == DEVICE_FEATURE_STATE_ENABLED)
        g_rt.sun_time = std::make_unique<DurationQueryHelper>(dev, 4, 16);
    Msg("%s [LW] rt sun: the pass %s", g_rt.sun_ok ? "*" : "!", g_rt.sun_ok ? "ready" : "failed - the sun's shadow stays from the shadow maps");
    return g_rt.sun_ok;
}
} // namespace

bool lw_rt_sun(const LwRtSunInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || !g_rt.ready || !in.position || !in.output || in.rays < 1 || !sun_init(dev, in))
        return false;
    ITextureView* uav = in.output->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS);
    if (!uav || !bind_scene(g_rt.sun_srb, SHADER_TYPE_COMPUTE))
        return false;
    {
        void* p = nullptr;
        ctx->MapBuffer(g_rt.sun_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const float c[28] = { in.cam[0], in.cam[1], in.cam[2], float(in.frame % 64u), in.right[0], in.right[1], in.right[2], float(in.rays), in.up[0], in.up[1],
            in.up[2], std::exp2(in.mip_bias), in.fwd[0], in.fwd[1], in.fwd[2], in.spread, in.proj[0], in.proj[1], in.proj[2], in.proj[3], in.to_sun[0],
            in.to_sun[1], in.to_sun[2], 2000.f, in.all ? 1.f : 2.f, 0.f, 0.f, 0.f };
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_rt.sun_cb, MAP_WRITE);
    }
    const auto put = [](const char* name, IDeviceObject* object) { bind(g_rt.sun_srb, SHADER_TYPE_COMPUTE, name, object); };
    put("LwSun", g_rt.sun_cb);
    put("g_pos", in.position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (in.normal)
        put("g_normal", in.normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    put("g_out", uav);
    const TextureDesc& size = in.position->GetDesc();
    invalidate_state(ctx);
    ctx->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE); // G-буфер мог остаться целью
    if (g_rt.sun_time)
        g_rt.sun_time->Begin(ctx);
    ctx->SetPipelineState(g_rt.sun);
    ctx->CommitShaderResources(g_rt.sun_srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(size.Width + 7) / 8, (size.Height + 7) / 8, 1});
    if (g_rt.sun_time)
    {
        double sec = 0.0;
        if (g_rt.sun_time->End(ctx, sec))
            g_rt.sun_ms = sec * 1000.0;
    }
    const StateTransitionDesc read{in.output, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE};
    ctx->TransitionResourceStates(1, &read);
    invalidate_state(ctx);
    state_foreign();
    pso_raster_restore(ctx);
    lw_gpu_touch();
    // время лучей: через полсотни кадров после включения (или смены числа лучей) и дальше изредка
    if (g_rt.sun_rays != in.rays)
    {
        g_rt.sun_rays = in.rays;
        g_rt.sun_ran = g_rt.sun_said = 0;
    }
    if (++g_rt.sun_ran >= 50 && (!g_rt.sun_said || g_rt.sun_ran - g_rt.sun_said >= 600))
    {
        g_rt.sun_said = g_rt.sun_ran;
        Msg("* [LW] rt sun: %d rays a pixel at %ux%u, the sun %.2f degrees wide - %.2f ms of the video card", in.rays, size.Width, size.Height,
            2.0 * std::atan(double(in.spread)) * 57.29578, g_rt.sun_ms);
    }
    return true;
}
} // namespace xray::render::dg
