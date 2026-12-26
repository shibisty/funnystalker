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
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace xray::render::dg
{
using namespace Diligent;

namespace
{
constexpr Uint32 kLwRayTextures = 512; // массивов текстур в шейдере луча (LW_TEXTURES); у мира с размерами по нужде (mm24) их 150-300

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
    int detail; // mm24: плитка основы под запечённым цветом
    float detail_layer;
    int shape; // рельеф самой вещи
    float shape_layer;
};
struct LwMaterial // lw::MaterialRow
{
    float4 tile, tint, rough, metal, look, world;
};
#define LW_DRAWN 1u
#define LW_TWO_SIDED 2u
#define LW_GROUND 4u
#define LW_BLEND 8u
#define LW_GLASS 16u
#define LW_CLOSED 32u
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

#ifdef LW_PATH // кадр лучами (cs_lw_path)
// mm22 (LW16): вырез - по самому подробному уровню текстуры, каким бы далёким лист ни был. Кадр, что копится, сглаживает край
// сам: сотни путей на пиксель попадают в разные места листа, и среднее - настоящая доля закрытого. Уровень размером с пиксель
// (как у растеризатора) и тем более его прозрачность как покрытие (AA1 сборки Godot) от неё отходят - измерено в mm22.
static bool g_sharp = false;

// Числа пути: последовательность Соболя со скремблированием Оуэна (Burley, 2020). Каждая пара измерений - своя перестановка:
// по первым 2^n путям пиксель покрыт ровно, а пары между собой не связаны.
static uint g_pixel = 0u, g_index = 0u, g_pair = 0u;
uint lw_mix(uint x)
{
    x ^= x >> 16u;
    x *= 0x7feb352du;
    x ^= x >> 15u;
    x *= 0x846ca68bu;
    return x ^ (x >> 16u);
}
uint lw_owen(uint x, uint seed)
{
    x = reversebits(x) + seed;
    x ^= x * 0x6c50b47cu;
    x ^= x * 0xb82f1e52u;
    x ^= x * 0xc7afe638u;
    x ^= x * 0x8d22f6e6u;
    return reversebits(x);
}
float2 lw_random()
{
    uint seed = lw_mix(g_pixel + 0x9e3779b9u * ++g_pair);
    uint i = lw_owen(g_index, seed), y = 0u, k = i;
    for (uint v = 1u << 31u; k != 0u; k >>= 1u, v ^= v >> 1u)
        if (k & 1u)
            y ^= v;
    uint2 p = uint2(lw_owen(reversebits(i), lw_mix(seed ^ 0x51633e2du)), lw_owen(y, lw_mix(seed ^ 0x68bc21ebu)));
    return float2(p >> 8u) / 16777216.0; // всегда меньше единицы
}
// mm23: число для одного полупрозрачного треугольника на дороге луча. У каждого своя последовательность: стёкла друг за
// другом решают независимо, а каждое - ровно по своей доле.
float lw_random_of(uint name)
{
    uint seed = lw_mix(lw_mix(name) ^ (g_pixel + 0x9e3779b9u * g_pair));
    return float(lw_owen(reversebits(lw_owen(g_index, seed)), lw_mix(seed ^ 0x51633e2du)) >> 8u) / 16777216.0;
}
#endif
// mm22 (LW16): на уменьшенных уровнях текстуры прозрачность тонкого листа - среднее с пустотой вокруг, и порог съедает его целиком:
// дальняя трава пропадала. Прозрачность растёт с уровнем: a * (1 + уровень * LW_KEEP). То же у lw_static.ps и lw_shadow.ps:
// lw_cut.h - там и откуда взято число.
#define LW_KEEP 0.04
float lw_keep(int tex, float2 gx, float2 gy)
{
    float3 size;
    g_textures[NonUniformResourceIndex(uint(tex))].GetDimensions(size.x, size.y, size.z);
    gx *= size.xy;
    gy *= size.xy;
    float x = dot(gx, gx), y = dot(gy, gy);
    return 1.0 + max(0.5 * log2(max(max(min(x, y), max(x, y) / 256.0), 1e-12)), 0.0) * LW_KEEP; // уровень - по узкой стороне пятна (анизотропия 16)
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
#ifdef LW_PATH
    if (g_sharp)
        f = 0.0;
#endif
    float2 tile = g_materials[r.ground].tile.xy;
    float2 u1 = (b.uv - a.uv) * tile, u2 = (c.uv - a.uv) * tile, gx = u1 * f.x + u2 * f.y, gy = u1 * f.z + u2 * f.w;
    return lw_sample(r.tex, r.layer, a.uv * tile + u1 * bc.x + u2 * bc.y, gx, gy).a * lw_keep(r.tex, gx, gy) >= r.alpha;
}

struct LwHit
{
    float t;
    uint row, prim;
    float2 bc;
    float3x4 to_world;
    float3 dir, dx, dy; // луч в координатах сетки
#ifdef LW_PATH
    float3 hue; // mm23: во что окрасили свет стёкла, сквозь которые луч сюда прошёл; верно и без попадания
    uint what;  // 0 - обычная поверхность, 1 - наклейка или грязь на стекле, 2 - луч отразился от стекла
#endif
};

)"
    R"(
#ifdef LW_PATH
// ---- mm23 (LW17a): полупрозрачное. В обычном кадре его нет вовсе, здесь луч решает его сам, пока идёт: каждая такая грань
// либо останавливает луч (краской плаката, грязью на стекле), либо отражает его, либо пропускает - с теми же вероятностями,
// с какими делит свет. Среднее по путям и есть смесь, а порядок граней не важен: остановит ближайшая из остановивших.
struct LwPane
{
    float cover, mirror; // доли луча: остановлена непрозрачным, отражена стеклом; остаток идёт дальше
    float3 hue;          // цвет, что остаток приобрёл
};
// Картинка - лист из нескольких видов (грязь по краям стекла - четыре): какой достался вещи, решает её место в мире.
float2 lw_sheet(LwMaterial k, float3x4 to_world)
{
    if (k.look.z < 2.5)
        return 0.0;
    int3 c = int3(round(float3(to_world._14, to_world._24, to_world._34) * 16.0));
    uint h = lw_mix(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u);
    uint2 n = uint2(max(round(1.0 / max(abs(k.tile.xy), 0.01)), 1.0));
    return float2(uint2(h, h >> 12u) % n) * k.tile.xy;
}
LwPane lw_pane(LwRow r, uint prim, float2 bc, float t, float3 dir, float3 dx, float3 dy, float3x4 to_world)
{
    LwPane q;
    q.cover = q.mirror = 0.0;
    q.hue = 1.0;
    bool glass = (r.flags & LW_GLASS) != 0u;
    if (r.tex < 0 && !glass)
        return q; // свечения и прочее без картинки поверхностью не служит
    LwMaterial k = g_materials[r.ground];
    LwVertex a, b, c;
    lw_triangle(r, prim, a, b, c);
    float seen = 1.0;
    if (r.tex >= 0 && (!glass || k.look.w > 0.0))
    {
        float4 f = lw_footprint(a.p, b.p, c.p, dir, dx, dy, t);
        float2 u1 = (b.uv - a.uv) * k.tile.xy, u2 = (c.uv - a.uv) * k.tile.xy;
        seen = lw_sample(r.tex, r.layer, a.uv * k.tile.xy + lw_sheet(k, to_world) + u1 * bc.x + u2 * bc.y, u1 * f.x + u2 * f.y, u1 * f.z + u2 * f.w).a;
    }
    if (!glass)
    {
        q.cover = seen;
        return q;
    }
    q.cover = saturate(k.look.w < 0.0 ? -k.look.w : k.look.w * seen);
    float3x3 m = (float3x3)to_world;
    float3 n = cross(mul(m, b.p - a.p), mul(m, c.p - a.p)), d = mul(m, dir);
    float x = 1.0 - saturate(abs(dot(n, d)) / sqrt(max(dot(n, n) * dot(d, d), 1e-30))), x2 = x * x;
    float f1 = 0.04 + 0.96 * x2 * x2 * x; // Френель одной грани
    q.hue = pow(max(k.tint.rgb, 0.0), 2.2);
    if ((r.flags & LW_CLOSED) != 0u) // пластина с двумя гранями: на каждую - половина и грязи, и цвета
    {
        q.cover = 1.0 - sqrt(1.0 - q.cover);
        q.hue = sqrt(q.hue);
    }
    else
        f1 = 2.0 * f1 / (1.0 + f1); // одна плоскость отвечает за обе грани, со всеми отражениями между ними
    q.mirror = (1.0 - q.cover) * f1;
    return q;
}
#endif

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
#ifdef LW_PATH
    float4 passed[8]; // стёкла, сквозь которые луч прошёл: цвет и дальность - часть их может оказаться за попаданием
    uint panes = 0u, what = 0u;
#endif
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        float3x3 to_mesh = (float3x3)q.CandidateWorldToObject3x4();
#ifdef LW_PATH
        LwRow r = g_rows[q.CandidateInstanceID() + q.CandidateGeometryIndex()];
        if ((r.flags & LW_BLEND) != 0u)
        {
            float t = q.CandidateTriangleRayT();
            LwPane a = lw_pane(r, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), t, q.CandidateObjectRayDirection(), mul(to_mesh, ray.dx),
                mul(to_mesh, ray.dy), q.CandidateObjectToWorld3x4());
            float u = lw_random_of(q.CandidateInstanceIndex() * 0x9e3779b1u ^ q.CandidateGeometryIndex() << 24u ^ q.CandidatePrimitiveIndex());
            if (u < a.cover + a.mirror)
            {
                what = u < a.cover ? 1u : 2u; // спрашивают только о том, что ближе уже найденного: последнее и есть ближайшее
                q.CommitNonOpaqueTriangleHit();
            }
            else if ((r.flags & LW_GLASS) != 0u && panes < 8u)
                passed[panes++] = float4(a.hue, t);
            continue;
        }
#endif
        if (lw_stops(g_rows[q.CandidateInstanceID() + q.CandidateGeometryIndex()], q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(),
                q.CandidateTriangleFrontFace(), q.CandidateTriangleRayT(), q.CandidateObjectRayDirection(), mul(to_mesh, ray.dx), mul(to_mesh, ray.dy)))
            q.CommitNonOpaqueTriangleHit();
    }
    bool found = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
#ifdef LW_PATH
    hit.hue = 1.0;
    for (uint n = 0u; n < panes; ++n)
        if (!found || passed[n].w < q.CommittedRayT())
            hit.hue *= passed[n].rgb;
#endif
    if (!found)
        return false;
    float3x3 w2o = (float3x3)q.CommittedWorldToObject3x4();
    hit.t = q.CommittedRayT();
    hit.row = q.CommittedInstanceID() + q.CommittedGeometryIndex();
#ifdef LW_PATH
    hit.what = (g_rows[hit.row].flags & LW_BLEND) != 0u ? what : 0u;
#endif
    hit.prim = q.CommittedPrimitiveIndex();
    hit.bc = q.CommittedTriangleBarycentrics();
    hit.to_world = q.CommittedObjectToWorld3x4();
    hit.dir = q.CommittedObjectRayDirection();
    hit.dx = mul(w2o, ray.dx);
    hit.dy = mul(w2o, ray.dy);
    return true;
}

#ifdef LW_PATH
// Сколько света доходит (mm23): непрозрачное его не пускает, стекло окрашивает и ослабляет, наклейки тени не дают - они лежат
// на том, что её уже отбросило. Стороны граней, u, v, spot и cone - как у lw_blocked ниже.
float3 lw_lit(float3 origin, float3 dir, float3 u, float3 v, float tmin, float tmax, float spot, float cone, uint mask)
{
    RayDesc d;
    d.Origin = origin;
    d.Direction = dir;
    d.TMin = tmin;
    d.TMax = tmax;
    float3 lit = 1.0;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(g_scene, RAY_FLAG_NONE, mask, d);
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        LwRow r = g_rows[q.CandidateInstanceID() + q.CandidateGeometryIndex()];
        if ((r.flags & (LW_BLEND | LW_GLASS)) == LW_BLEND)
            continue;
        float t = q.CandidateTriangleRayT();
        float k = spot / max(t, 1e-3) + cone;
        float3x3 to_mesh = (float3x3)q.CandidateWorldToObject3x4();
        float3 way = q.CandidateObjectRayDirection(), du = mul(to_mesh, u) * k, dv = mul(to_mesh, v) * k;
        if ((r.flags & LW_GLASS) != 0u)
        {
            LwPane a = lw_pane(r, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), t, way, du, dv, q.CandidateObjectToWorld3x4());
            lit *= a.hue * max(1.0 - a.cover - a.mirror, 0.0);
            if (max(max(lit.r, lit.g), lit.b) < 0.002)
                q.CommitNonOpaqueTriangleHit();
        }
        else if (lw_stops(r, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), true, t, way, du, dv))
            q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0 : lit;
}
#endif

// Закрыт ли свет: довольно первого попадания. Свет держат обе стороны грани (стена изнутри - тоже стена), вырезанное и
// полупрозрачное его пропускает, как и то, чего нет в маске экземпляров. u, v - поперёк луча; пятно луча на заслоне -
// размер пикселя на освещаемой точке и часть диска солнца, что растёт с расстоянием: по нему уровень текстуры выреза.
bool lw_blocked(float3 origin, float3 dir, float3 u, float3 v, float tmin, float tmax, float spot, float cone, uint mask)
{
    RayDesc d;
    d.Origin = origin;
    d.Direction = dir;
    d.TMin = tmin;
    d.TMax = tmax;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(g_scene, RAY_FLAG_NONE, mask, d);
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
)";

// Поверхность в точке попадания: та же арифметика, что у шейдеров G-буфера lw_static.ps и lw_ground.ps
// (res/gamedata/shaders/dg) - правка там требует правки здесь; сошлось ли, показывает вид 4 (lw_rt_view 4).
const char* const kLwRaySurface = R"(
struct LwSurface
{
    float3 colour, normal;
    float rough, metal, ao; // mm21
    float3 at, face;        // mm22: точка в мире и нормаль самой грани (в какую сторону - как вышло)
    float kind;             // вид света (MaterialShade)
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

// mm24: то же, что lw_axis, lw_project и lw_ripple в lw_static.ps - там и пояснения.
float lw_axis(float3 n, float u)
{
    float3 w = n * n;
    w *= w;
    w *= w;
    w /= max(w.x + w.y + w.z, 1e-20);
    return u < w.x ? 0.0 : (u < w.x + w.y ? 1.0 : 2.0);
}
float2 lw_project(float3 p, float axis)
{
    return axis < 0.5 ? -p.zy : (axis < 1.5 ? -p.zx : -p.xy);
}
float lw_ripple(LwRow r, float2 uv, float2 tile, float2 gx, float2 gy)
{
    float3 size, baked;
    g_textures[NonUniformResourceIndex(uint(r.detail))].GetDimensions(size.x, size.y, size.z);
    g_textures[NonUniformResourceIndex(uint(r.tex))].GetDimensions(baked.x, baked.y, baked.z);
    float2 per = size.xy * tile / baked.xy, sx = gx * tile * size.xy, sy = gy * tile * size.xy;
    float seen = min(dot(sx, sx), dot(sy, sy)), level = max(log2(max(max(per.x, per.y), 1.0)), 0.5 * log2(max(seen, 1.0)));
    float3 at = float3(uv * tile, r.detail_layer);
    float fine = dot(lw_sample(r.detail, r.detail_layer, at.xy, gx * tile, gy * tile).rgb, 0.3333);
    float soft = dot(g_textures[NonUniformResourceIndex(uint(r.detail))].SampleLevel(g_smp, at, level).rgb, 0.3333);
    return clamp((fine + 0.02) / (soft + 0.02), 0.4, 2.5);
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
    s.at = mul(h.to_world, float4(a.p * w.x + b.p * w.y + c.p * w.z, 1.0));
    s.face = normalize(cross(mul(m, b.p - a.p), mul(m, c.p - a.p)) + 1e-20);
    s.kind = 0.0;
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
        s.kind = r.tint > 0.5 && r.tint < 1.5 ? 3.0 : k.look.x; // вода - и там, где материал о ней не говорит
        float2 u1 = b.uv - a.uv, u2 = c.uv - a.uv;
        float2 uv = a.uv + u1 * h.bc.x + u2 * h.bc.y, sheet = 0.0;
        if (k.world.x > 0.0) // mm24: картинка лежит по месту в мире
        {
#ifdef LW_PATH
            float side = lw_axis(normalize(n), lw_random_of(h.prim ^ 0x5bd1e995u));
#else
            float side = lw_axis(normalize(n), 0.5);
#endif
            uv = lw_project(s.at * k.world.x + k.world.yzw, side);
            u1 = lw_project(mul(m, b.p - a.p) * k.world.x, side);
            u2 = lw_project(mul(m, c.p - a.p) * k.world.x, side);
        }
        float2 gx = u1 * f.x + u2 * f.y, gy = u1 * f.z + u2 * f.w;
#ifdef LW_PATH
        sheet = lw_sheet(k, h.to_world);
#endif
        if (r.tex >= 0)
        {
            s.colour = lw_sample(r.tex, r.layer, uv * k.tile.xy + sheet, gx * k.tile.xy, gy * k.tile.xy).rgb * k.tint.rgb;
            if (r.detail >= 0)
                s.colour *= lw_ripple(r, uv, k.tile.zw, gx, gy);
            s.colour = saturate(s.colour);
        }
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
        // mm24: мелкий рельеф плитки ложится на рельеф самой вещи - наклоны складываются
        float2 sh = 0.0;
        if (r.shape >= 0)
            sh = (lw_sample(r.shape, r.shape_layer, uv * k.tile.xy, gx * k.tile.xy, gy * k.tile.xy).xy * 2.0 - 1.00392) * k.world.y;
        if (r.relief >= 0 || r.shape >= 0)
            s.normal = lw_relief(n, e1, e2, u1, u2, float3(nm.xy * k.tint.w + sh, sqrt(saturate(1.0 - dot(nm.xy, nm.xy)) * saturate(1.0 - dot(sh, sh)))));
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
        lit += lw_blocked(origin, to, u, v, away * 0.5, g_sun.w, spot, g_fwd.w * 0.25, uint(g_who.x)) ? 0.0 : 1.0;
    }
    g_out[id.xy] = lit / float(rays);
}
)";

// ---- mm22 (LW12d): кадр лучами с накоплением
// Всё считается в линейном свете. Кадр движка живёт в «гамме»: цвет = цвет поверхности x свет, и только перед кривой экрана
// результат возводится в 2,2. Поэтому сюда всё, что в его числах (цвет поверхности, солнце, небо), входит возведённым в 2,2:
// поверхность лицом к солнцу выходит той же яркости, что у растеризатора, а складывается свет уже как настоящий.
const char* const kLwPathSource = R"(
cbuffer LwPath
{
    float4 g_cam;    // xyz - камера, w - ближняя плоскость
    float4 g_right;  // w - дальность луча
    float4 g_up;     // w - во сколько раз пятно пикселя больше
    float4 g_fwd;    // w - тангенс половины углового размера солнца
    float4 g_proj;   // _11, _22; z - отскоков, w - предел яркости одного отражённого вклада
    float4 g_sun;    // xyz - к солнцу, w - ламп
    float4 g_light;  // rgb - свет солнца, w - сила ламп
    float4 g_dome;   // rgb - множитель куба неба (до степени), w - сила света неба
    float4 g_tint;   // цвет неба по времени суток: dg_skylight
    float4 g_grade;  // dg_skylight2
    float4 g_cloud;  // карта тени облаков: центр (x, z), 1 / размер, есть ли
    float4 g_fog;    // dg_fog
    float4 g_far;    // x, y - dg_fog2; z, w - дальний туман: множитель расстояния и сдвиг
    float4 g_haze;   // rgb - цвет тумана погоды, w - доля атмосферы в нём
    float4 g_blend;  // x, y - смешивание слоёв земли и сила нормалей, z - вырез по самой подробной текстуре, w - 0
    uint4 g_area;    // первый ряд и рядов этого прохода; размер кадра
};
struct LwLamp // lw::RtLamp
{
    float3 at;
    float range;
    float3 colour;
    float kind; // 0 - во все стороны, 1 - конус, 2 - площадка
    float3 dir;
    float cone; // косинус края конуса
    float inner, shadow; // косинус, с которого конус в полную силу; закрывают ли его тени
    float indirect;      // mm24: помощник - только в отражённый свет
    float pad;
};
StructuredBuffer<LwLamp> g_lamps;
TextureCube<float4> g_env;       // куб неба (dg::sky_env)
Texture2D<float> g_clouds;       // тень облаков
Texture2D<float4> g_sky;         // небо кадра до кривой экрана, но уже с экспозицией
Texture2D<float> g_exposure;     // экспозиция, с которой оно нарисовано
Texture3D<float4> g_volume;      // объёмный туман кадра
SamplerState g_linear;
RWTexture2D<float4> g_sum;       // свет поверхностей и сколько путей до них дошло
RWTexture2D<float4> g_sum_sky;   // свет неба там, где поверхности нет; всего путей
RWTexture2D<float4> g_sum_fog;   // туман перед поверхностями: рассеяние и пропускание

float lw_luma(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}
float3 lw_lin(float3 c)
{
    return pow(max(c, 0.0), 2.2);
}
// dg_sky_grade (common_functions.h): цвет неба по времени суток и погоде
float3 lw_grade(float3 c, float share)
{
    float l = lw_luma(c);
    float3 m = max(lerp(float3(l, l, l), c, g_grade.x), 0.0);
    m = lerp(m, l * g_tint.rgb, saturate(g_grade.y)) * g_tint.w;
    return lerp(c, m, saturate(share));
}
// Небо как источник света, в числах кадра, без экспозиции. Ниже горизонта земли у него нет: там тот же цвет, темнее - земля
// за краем мира. У солнца в кубе неба (32 точки на грань) лежит ореол, в разы ярче единицы; степень 2,2 делала из него второе
// солнце, размытое на полнеба: ясный день выходил пасмурным, а редкие лучи в ореол - яркими точками. Само солнце уже посчитано
// (lw_sources), поэтому ярче единицы или полутора зенитов небо не светит.
float3 lw_sky(float3 d, float share)
{
    float3 c = lw_grade(g_env.SampleLevel(g_linear, normalize(float3(d.x, max(d.y, 0.0), d.z) + float3(0.0, 1e-4, 0.0)), 0).rgb * g_dome.rgb, share);
    float3 z = lw_grade(g_env.SampleLevel(g_linear, float3(0.0, 1.0, 0.0), 5).rgb * g_dome.rgb, share);
    float most = max(1.0, 1.5 * max(max(z.r, z.g), z.b)), m = max(max(c.r, c.g), c.b);
    return c * (m > most ? most / m : 1.0) * lerp(1.0, 0.4, saturate(-d.y * 4.0));
}
// Туман перед поверхностью, как в сборке кадра (combine_1.ps): rgb - рассеяние, a - пропускание. z - глубина, away - расстояние
float4 lw_haze(float2 uv, float z, float3 dir, float away)
{
    float ft = 1.0;
    float3 fins = 0.0;
    float rest = saturate(away * g_far.z + g_far.w);
    if (g_fog.x > 0.5 && z > 0.2)
    {
        float w = log(max(z, g_fog.y) / g_fog.y) * g_fog.z - 0.5 / 64.0;
        float4 v = g_volume.SampleLevel(g_linear, float3(uv, clamp(w, 0.5 / 64.0, 1.0 - 0.5 / 64.0)), 0);
        ft = lerp(1.0, v.a, saturate(g_fog.w));
        fins = v.rgb * g_fog.w;
        float reach = g_fog.y * exp(1.0 / max(g_fog.z, 1e-4));
        float near_part = saturate(min(away, reach) * g_far.z + g_far.w);
        rest = saturate(1.0 - (1.0 - rest) / max(1.0 - near_part, 1e-3));
    }
    float3 c = lerp(g_haze.rgb, g_env.SampleLevel(g_linear, normalize(float3(dir.x, max(dir.y, 0.0) + 1e-4, dir.z)), 0).rgb * g_dome.rgb, g_haze.w);
    c = lw_grade(c, g_grade.w);
    float3 aerial = lerp(dot(c, float3(0.3, 0.59, 0.11)).xxx, c, g_far.y);
    fins += max(aerial * ((1.0 - ft) * g_far.x) - fins, 0.0);
    return float4(lerp(fins, c, rest), ft * (1.0 - rest));
}
float lw_cloud(float3 p)
{
    if (g_cloud.w < 0.5)
        return 1.0;
    float2 uv = (p.xz - g_cloud.xy) * g_cloud.z + 0.5;
    float edge = saturate(min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y)) * 10.0);
    return lerp(1.0, g_clouds.SampleLevel(g_linear, uv, 0).r, edge);
}

)"
    R"(
// Поверхность для света: v - к глазу, n - нормаль с рельефом, face - нормаль грани, обе со стороны глаза.
struct LwBody
{
    float3 v, n, face, base, through, f0;
    float rough, a2, p_spec, p_through;
};
void lw_across(float3 n, out float3 u, out float3 v)
{
    u = normalize(cross(abs(n.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0), n));
    v = cross(n, u);
}
float3 lw_fresnel(float3 f0, float c)
{
    float k = 1.0 - saturate(c), k2 = k * k;
    return f0 + (1.0 - f0) * (k2 * k2 * k);
}
LwBody lw_body(LwSurface s, float3 v, float least_rough)
{
    LwBody b;
    b.v = v;
    b.face = dot(s.face, v) < 0.0 ? -s.face : s.face;
    b.n = s.normal;
    float side = dot(b.n, b.face);
    if (side < 0.0) // нормаль с другой стороны грани: отразить в её плоскости
        b.n -= 2.0 * side * b.face;
    float nv = dot(b.n, v);
    if (nv < 0.02) // рельеф отвернулся от глаза
        b.n = normalize(b.n + v * (0.02 - nv));
    float3 c = lw_lin(s.colour);
    b.rough = s.rough;
    b.through = 0.0;
    if (s.kind > 0.5 && s.kind < 1.5) // лист: часть света проходит насквозь, блик слабый и широкий
    {
        b.rough = max(b.rough, 0.45);
        b.through = c * 0.8;
        float most = max(max(c.r, c.g), c.b) * 1.8;
        float k = most > 0.92 ? 0.92 / most : 1.0;
        c *= k;
        b.through *= k;
    }
    else if (s.kind > 2.5 && s.kind < 3.5) // вода: гладкая, сама почти чёрная (пока без волн - LW14)
    {
        b.rough = 0.05;
        c *= 0.25;
    }
    b.rough = max(b.rough, least_rough);
    float a = b.rough * b.rough;
    b.a2 = max(a * a, 1e-6);
    b.f0 = lerp(float3(0.04, 0.04, 0.04), c, s.metal);
    b.base = c * (1.0 - s.metal);
    float ls = lw_luma(lw_fresnel(b.f0, dot(b.n, v))), ld = lw_luma(b.base), lt = lw_luma(b.through);
    b.p_spec = ld + lt > 1e-4 ? clamp(ls / (ls + ld + lt), 0.08, 0.92) : 1.0;
    b.p_through = lt > 0.0 ? (1.0 - b.p_spec) * lt / (ld + lt) : 0.0;
    return b;
}
// Сколько света, пришедшего вдоль -l, уходит к глазу: для источника, что даёт на белую поверхность лицом к себе единицу.
float3 lw_reply(LwBody b, float3 l)
{
    float nl = dot(b.n, l);
    if (dot(b.face, l) <= 0.0)
        return b.through * abs(nl);
    if (nl <= 0.0)
        return b.p_through > 0.0 ? b.base * -nl : float3(0.0, 0.0, 0.0);
    float3 h = normalize(b.v + l);
    float nv = max(dot(b.n, b.v), 1e-3), nh = saturate(dot(b.n, h));
    float d = nh * nh * (b.a2 - 1.0) + 1.0;
    float vis = 0.5 / max(nl * sqrt(b.a2 + (1.0 - b.a2) * nv * nv) + nv * sqrt(b.a2 + (1.0 - b.a2) * nl * nl), 1e-6);
    return (b.base + lw_fresnel(b.f0, dot(b.v, h)) * (b.a2 / (d * d) * vis)) * nl; // 1 / pi блика ушло в единицу источника
}
// Направление следующего луча; k - на сколько умножить всё, что он принесёт; false - путь кончился.
bool lw_next(LwBody b, float ao, out float3 l, out float3 k, out float cone)
{
    float3 u, v;
    lw_across(b.n, u, v);
    l = b.n;
    k = 0.0;
    cone = 0.0;
    float pick = lw_random().x;
    float2 xi = lw_random();
    if (pick < b.p_spec)
    {
        // GGX по видимым нормалям (Dupuy, Benyoub, 2023)
        float a = b.rough * b.rough;
        float3 e = float3(dot(b.v, u), dot(b.v, v), dot(b.v, b.n));
        float3 w = normalize(float3(a * e.xy, max(e.z, 1e-3)));
        float phi = 6.2831853 * xi.x, z = (1.0 - xi.y) * (1.0 + w.z) - w.z, r = sqrt(saturate(1.0 - z * z));
        float3 m = float3(r * cos(phi), r * sin(phi), z) + w;
        m = normalize(float3(a * m.xy, max(m.z, 1e-4)));
        float3 h = u * m.x + v * m.y + b.n * m.z;
        l = reflect(-b.v, h);
        float nl = dot(b.n, l), nv = max(e.z, 1e-3);
        if (nl <= 1e-4)
            return false;
        float sl = sqrt(b.a2 + (1.0 - b.a2) * nl * nl), sv = sqrt(b.a2 + (1.0 - b.a2) * nv * nv);
        k = lw_fresnel(b.f0, dot(b.v, h)) * (nl * (nv + sv) / max(nl * sv + nv * sl, 1e-6)) / b.p_spec; // G2 / G1
        cone = 0.002 + 0.3 * a;
    }
    else
    {
        float r = sqrt(xi.x), phi = 6.2831853 * xi.y;
        float3 d = u * (r * cos(phi)) + v * (r * sin(phi)) + b.n * sqrt(saturate(1.0 - xi.x));
        bool through = pick >= 1.0 - b.p_through;
        l = through ? -d : d;
        k = (through ? b.through / max(b.p_through, 1e-6) : b.base / max(1.0 - b.p_spec - b.p_through, 1e-6)) * ao;
        cone = 0.15;
        if (through)
        {
            float s = dot(l, b.face);
            if (s > 0.0) // нормаль рельефа и грань расходятся: луч должен выйти с той стороны листа
                l -= 2.0 * s * b.face;
            return true;
        }
    }
    float s = dot(l, b.face);
    if (s <= 1e-4) // ушёл бы под поверхность
        l = normalize(l + b.face * (1e-3 - 2.0 * s));
    return true;
}

float lw_lamp(LwLamp q, float3 p, out float3 l, out float away)
{
    float3 d = q.at - p;
    float d2 = max(dot(d, d), 1e-4);
    away = sqrt(d2);
    l = d / away;
    float x = d2 / max(q.range * q.range, 1e-4), fade = saturate(1.0 - x * x);
    float w = fade * fade / max(d2, 0.01);
    if (q.kind > 0.5)
    {
        float c = dot(-l, q.dir);
        w *= q.kind > 1.5 ? saturate(c) : smoothstep(q.cone, max(q.inner, q.cone + 1e-3), c);
    }
    return w;
}

// Свет источников в точке: солнце - случайная точка его диска, лампы - одна из всех, взятая по вкладу.
// seen: поверхность видна прямо - помощники (mm24) её не освещают.
float3 lw_sources(LwBody b, float3 p, float off, float spot, bool seen)
{
    float3 sum = 0.0;
    float2 xi = lw_random();
    float3 su, sv;
    lw_across(g_sun.xyz, su, sv);
    float r = sqrt(xi.x) * g_fwd.w, phi = 6.2831853 * xi.y;
    float3 l = normalize(g_sun.xyz + su * (r * cos(phi)) + sv * (r * sin(phi)));
    float3 k = lw_reply(b, l) * g_light.rgb;
    if (lw_luma(k) > 1e-6)
    {
        k *= lw_cloud(p);
        sum += k * lw_lit(p + b.face * (dot(b.face, l) < 0.0 ? -off : off), l, su, sv, 0.0, g_right.w, spot, g_fwd.w * 0.25, 1u);
    }
    uint lamps = uint(g_sun.w + 0.5);
    float all = 0.0, taken = 0.0, u = lw_random().x;
    uint best = 0u;
    for (uint n = 0u; n < lamps; ++n)
    {
        LwLamp q = g_lamps[n];
        float away;
        float w = seen && q.indirect > 0.5 ? 0.0 : lw_lamp(q, p, l, away);
        if (w <= 0.0 || (b.p_through <= 0.0 && dot(b.face, l) <= 0.0))
            continue;
        w *= lw_luma(q.colour);
        all += w;
        float share = w / all;
        if (u < share)
        {
            best = n;
            taken = w;
            u /= share;
        }
        else
            u = (u - share) / max(1.0 - share, 1e-6);
    }
    if (taken > 0.0)
    {
        LwLamp q = g_lamps[best];
        float away;
        float w = lw_lamp(q, p, l, away);
        k = lw_reply(b, l) * q.colour * (w * g_light.w * all / taken);
        if (lw_luma(k) > 1e-6)
        {
            lw_across(l, su, sv);
            if (q.shadow > 0.5)
                k *= lw_lit(p + b.face * (dot(b.face, l) < 0.0 ? -off : off), l, su, sv, 0.0, max(away - 0.12, 0.0), spot, 0.002, 1u);
            sum += k;
        }
    }
    return sum;
}

float3 lw_limit(float3 c, bool first)
{
    if (any(isnan(c)) || any(isinf(c)))
        return 0.0;
    float m = max(max(c.r, c.g), c.b);
    return first || m <= g_proj.w ? c : c * (g_proj.w / m);
}

[numthreads(8, 8, 1)]
void cs_lw_path(uint3 id : SV_DispatchThreadID)
{
    uint2 px = uint2(id.x, id.y + g_area.x);
    if (px.x >= g_area.z || id.y >= g_area.y || px.y >= g_area.w)
        return;
    float4 sky_sum = g_sum_sky[px];
    g_index = uint(sky_sum.a + 0.5);
    g_pixel = lw_mix(px.x + 65536u * px.y);
    // точка внутри пикселя - шатром шириной в два пикселя: край поверхности сглаживает само накопление
    float2 j = lw_random() * 2.0 - 1.0;
    j = sign(j) * (1.0 - sqrt(1.0 - abs(j)));
    float2 size = float2(g_area.zw), uv = (float2(px) + 0.5 + j) / size, nd = uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    LwRay ray;
    ray.origin = g_cam.xyz;
    ray.dir = g_right.xyz * (nd.x / g_proj.x) + g_up.xyz * (nd.y / g_proj.y) + g_fwd.xyz;
    ray.dx = g_right.xyz * (2.0 / size.x / g_proj.x * g_up.w);
    ray.dy = g_up.xyz * (-2.0 / size.y / g_proj.y * g_up.w);
    ray.tmin = g_cam.w;
    ray.tmax = g_right.w;
    float cone = 2.0 / size.y / g_proj.y * g_up.w, least = 0.0;
    float3 light = 0.0, k = 1.0;
    float4 haze = float4(0.0, 0.0, 0.0, 1.0);
    float solid = 0.0; // доля этого пути, что пришлась на поверхность, а не на небо
    float3 behind = 1.0; // mm23: цвет стёкол, сквозь которые камера видит небо
    uint most = uint(g_proj.z + 0.5);
    g_sharp = g_blend.z > 0.5;
    for (uint bounce = 0u; bounce <= most; ++bounce)
    {
        LwHit hit;
        bool found = lw_trace(ray, 1u, hit);
        k *= hit.hue;
        if (bounce == 0u)
            behind = hit.hue;
        if (!found)
        {
            if (bounce > 0u)
                light += lw_limit(k * lw_lin(lw_sky(ray.dir, g_grade.z)) * g_dome.w, false);
            break;
        }
        float reach = hit.t * length(ray.dir);
        LwSurface s = lw_surface(hit, bounce == 0u ? reach : distance(ray.origin + ray.dir * hit.t, g_cam.xyz), g_blend.xy);
        float3 v = -normalize(ray.dir);
        if (bounce == 0u)
        {
            haze = lw_haze(uv, hit.t, -v, reach);
            solid = 1.0 - saturate((saturate(reach * g_far.z + g_far.w) - 0.97) / 0.03); // у края тумана поверхность уходит в небо
        }
        if (hit.what == 2u) // отражение от стекла: доля Френеля уже в том, как часто сюда попадают
        {
            s.colour = 1.0;
            s.metal = s.ao = 1.0;
            s.kind = 0.0;
            if (g_materials[g_rows[hit.row].ground].look.x < 4.5) // стекло, о котором таблица материалов молчит
                s.rough = max(least, 0.1);
        }
        else if ((g_rows[hit.row].flags & LW_GLASS) != 0u) // грязь на стекле: матовая, и свет с той стороны проходит сквозь неё
        {
            if (g_rows[hit.row].tex < 0)
                s.colour = 0.5 * g_materials[g_rows[hit.row].ground].tint.rgb;
            s.rough = max(s.rough, 0.6);
            s.metal = 0.0;
            s.ao = 1.0;
            s.kind = 1.0;
        }
        if (s.kind > 3.5) // светится сама
        {
            light += lw_limit(k * lw_lin(s.colour), bounce == 0u);
            break;
        }
        LwBody b = lw_body(s, v, least);
        float off = 0.0015 + 0.0002 * reach;
        light += lw_limit(k * lw_sources(b, s.at, off, hit.t * cone, bounce == 0u), bounce == 0u);
        if (bounce == most)
            break;
        float3 l, take;
        float wide;
        if (!lw_next(b, s.ao, l, take, wide))
            break;
        k *= take;
        if (bounce >= 2u) // дальше путь продолжается с вероятностью, равной тому, что он ещё несёт
        {
            float stay = min(max(max(k.r, k.g), k.b), 0.95);
            if (lw_random().x >= stay)
                break;
            k /= stay;
        }
        least = max(least, 0.5 * b.rough); // после шероховатой поверхности зеркало не ловит солнце отдельными точками
        cone = max(cone, wide);
        ray.origin = s.at + b.face * (dot(b.face, l) < 0.0 ? -off : off);
        ray.dir = l;
        ray.tmin = 0.0;
        float3 su, sv;
        lw_across(l, su, sv);
        ray.dx = su * cone;
        ray.dy = sv * cone;
    }
    float3 sky = 0.0;
    if (solid < 1.0)
        sky = lw_lin(max(g_sky.SampleLevel(g_linear, uv, 0).rgb, 0.0) / max(g_exposure.Load(int3(0, 0, 0)), 1e-4));
    if (any(isnan(sky)) || any(isinf(sky)))
        sky = 0.0;
    if (any(isnan(haze)) || any(isinf(haze)))
        haze = float4(0.0, 0.0, 0.0, 1.0);
    g_sum[px] += float4(light, 1.0) * solid;
    g_sum_sky[px] = sky_sum + float4(sky * behind * (1.0 - solid), 1.0);
    g_sum_fog[px] += haze * solid;
}
)";

// Из накопленного - картинка: туман, экспозиция, кривая экрана (common_functions.h: dg_agx, tonemap_scene).
const char* const kLwPathShow = R"(
cbuffer LwShow
{
    float4 g_tone; // x - 0 кривая R4, 1 AgX; y - экспозиция перед AgX; z - точек накопления на пиксель вывода по стороне; w - 1: линейный свет
    float4 g_size; // размер вывода
};
Texture2D<float4> g_sum;
Texture2D<float4> g_sum_sky;
Texture2D<float4> g_sum_fog;
Texture2D<float> g_exposure;
RWTexture2D<float4> g_file;

float3 dg_agx_contrast(float3 x)
{
    float3 x2 = x * x, x4 = x2 * x2;
    return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}
float3 dg_agx(float3 lin)
{
    const float3x3 agx_in = float3x3(0.842479062253094, 0.0423282422610123, 0.0423756549057051, 0.0784335999999992, 0.878468636469772, 0.0784336,
        0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const float3x3 agx_out = float3x3(1.19687900512017, -0.0528968517574562, -0.0529716355144438, -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
        -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    float3 v = clamp(log2(mul(max(lin, 1e-10), agx_in)), -12.47393, 4.026069);
    v = dg_agx_contrast((v + 12.47393) / 16.499999);
    return saturate(mul(v, agx_out));
}
// линейный свет с экспозицией в точке вывода
float3 lw_light(int2 at)
{
    int n = max(int(g_tone.z + 0.5), 1);
    float4 a = 0.0, s = 0.0, f = 0.0;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            int3 p = int3(at * n + int2(x, y), 0);
            a += g_sum.Load(p);
            s += g_sum_sky.Load(p);
            f += g_sum_fog.Load(p);
        }
    float paths = max(s.a, 1.0), solid = a.a / paths;
    float3 c = s.rgb / paths;
    if (a.a > 0.0) // туман движок кладёт в своих числах - и здесь так же, на готовое среднее
        c += pow(max(pow(max(a.rgb / a.a, 0.0), 1.0 / 2.2) * (f.a / a.a) + f.rgb / a.a, 0.0), 2.2) * solid;
    return c * pow(max(g_exposure.Load(int3(0, 0, 0)), 1e-4), 2.2);
}
float3 lw_screen(float3 lin)
{
    if (g_tone.x > 0.5)
        return dg_agx(lin * g_tone.y);
    float3 c = pow(max(lin, 0.0), 1.0 / 2.2);
    return saturate(c * (1.0 + c / (1.7 * 1.7)) / (c + 1.0));
}
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_lw_show(uint id : SV_VertexID)
{
    VSOut o;
    o.pos = float4(float2((id << 1) & 2, id & 2) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
struct PSOut
{
    float4 low : SV_Target0;  // кадр на экран
    float4 high : SV_Target1; // то, из чего движок делает сияние
};
PSOut ps_lw_show(VSOut i)
{
    if (g_sum_sky.Load(int3(int2(i.pos.xy) * max(int(g_tone.z + 0.5), 1), 0)).a < 0.5)
        discard; // сюда лучи ещё не дошли - остаётся обычный кадр
    float3 lin = lw_light(int2(i.pos.xy));
    PSOut o;
    o.low = float4(lw_screen(lin), 1.0);
    o.high = float4(pow(max(lin, 0.0), 1.0 / 2.2) / 9.0, 1.0); // def_hdr
    return o;
}
[numthreads(8, 8, 1)]
void cs_lw_show(uint3 id : SV_DispatchThreadID)
{
    if (float(id.x) >= g_size.x || float(id.y) >= g_size.y)
        return;
    float3 lin = lw_light(int2(id.xy));
    g_file[id.xy] = float4(g_tone.w > 0.5 ? lin : lw_screen(lin), 1.0);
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
    // mm22: кадр лучами
    unsigned version{}; // сборок сцены
    RefCntAutoPtr<IBuffer> lamps;
    Uint32 lamp_count{};
    struct Path
    {
        bool tried{}, ok{}, going{};
        int anisotropy{};
        RefCntAutoPtr<IPipelineState> trace, show, file;
        RefCntAutoPtr<IShaderResourceBinding> trace_srb, show_srb, file_srb;
        TEXTURE_FORMAT low{TEX_FORMAT_UNKNOWN}, high{TEX_FORMAT_UNKNOWN};
        RefCntAutoPtr<IBuffer> cb, show_cb;
        RefCntAutoPtr<ITexture> sum, sum_sky, sum_fog;   // накопление
        RefCntAutoPtr<ITexture> env, clouds, exposure, sky; // чем кадр освещён: копии на время накопления (sky - сама картинка)
        RefCntAutoPtr<ITexture> no_fog;
        float c[64]{};      // постоянные прохода; последние четыре - целые, своё у каждой полосы
        float tone[2]{1.f, 1.f};
        unsigned width{}, height{}, scale{1};
        unsigned band{}, passes{}; // следующая полоса (kPathRows рядов); сделано полных проходов
        std::unique_ptr<DurationQueryHelper> time;
        std::deque<std::pair<unsigned, unsigned>> asked; // замеры, что ещё не прочитаны: первая полоса и сколько их
        std::vector<double> cost;                        // миллисекунд видеокарты на полосу; 0 - ещё не известно
        unsigned cost_width{};
        std::chrono::steady_clock::time_point since;
        double seconds{};
    } path;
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
        !upload(dev, ctx, "lw rt material numbers", scene.materials, sizeof(lw::MaterialRow), scene.material_count, g_rt.looks) ||
        !upload(dev, ctx, "lw rt lamps", scene.lamps, sizeof(lw::RtLamp), scene.lamp_count, g_rt.lamps))
        return false;
    g_rt.lamp_count = scene.lamp_count;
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
    ++g_rt.version;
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

unsigned lw_rt_scene_version()
{
    return g_rt.version;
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

// ---------------------------------------------------------------------------------------------- mm22: кадр лучами
namespace
{
constexpr unsigned kPathRows = 32; // рядов в одном вызове видеокарты: короткие вызовы не дают Windows счесть её зависшей

bool path_texture(IRenderDevice* dev, const char* name, unsigned w, unsigned h, TEXTURE_FORMAT format, Diligent::BIND_FLAGS bind, RefCntAutoPtr<ITexture>& out)
{
    if (out && out->GetDesc().Width == w && out->GetDesc().Height == h && out->GetDesc().Format == format)
        return true;
    out.Release();
    TextureDesc d;
    d.Name = name;
    d.Type = RESOURCE_DIM_TEX_2D;
    d.Width = w;
    d.Height = h;
    d.Format = format;
    d.BindFlags = bind;
    dev->CreateTexture(d, nullptr, &out);
    if (!out)
        Msg("! [LW] path: texture '%s' of %ux%u was not made", name, w, h);
    return out != nullptr;
}

// Своя копия картинки кадра - такая же, со всеми уровнями и гранями.
bool path_copy(IRenderDevice* dev, IDeviceContext* ctx, const char* name, ITexture* from, RefCntAutoPtr<ITexture>& to)
{
    const TextureDesc& s = from->GetDesc();
    if (!to || to->GetDesc().Width != s.Width || to->GetDesc().Height != s.Height || to->GetDesc().Format != s.Format || to->GetDesc().Type != s.Type ||
        to->GetDesc().MipLevels != s.MipLevels || to->GetDesc().ArraySize != s.ArraySize)
    {
        to.Release();
        TextureDesc d = s;
        d.Name = name;
        d.BindFlags = BIND_SHADER_RESOURCE;
        d.Usage = USAGE_DEFAULT;
        d.CPUAccessFlags = CPU_ACCESS_NONE;
        d.MiscFlags = MISC_TEXTURE_FLAG_NONE;
        dev->CreateTexture(d, nullptr, &to);
        if (!to)
            return false;
    }
    for (Uint32 slice = 0; slice < s.GetArraySize(); ++slice)
        for (Uint32 mip = 0; mip < s.MipLevels; ++mip)
        {
            CopyTextureAttribs a{ from, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, to, RESOURCE_STATE_TRANSITION_MODE_TRANSITION };
            a.SrcMipLevel = a.DstMipLevel = mip;
            a.SrcSlice = a.DstSlice = slice;
            ctx->CopyTexture(a);
        }
    const StateTransitionDesc back{ from, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE };
    ctx->TransitionResourceStates(1, &back);
    return true;
}

// Картинка из одной точки - там, где у кадра своей нет.
bool path_dot(IRenderDevice* dev, const char* name, RESOURCE_DIMENSION type, TEXTURE_FORMAT format, const void* texel, Uint32 bytes, RefCntAutoPtr<ITexture>& out)
{
    out.Release();
    TextureDesc d;
    d.Name = name;
    d.Type = type;
    d.Width = d.Height = 1;
    if (type == RESOURCE_DIM_TEX_CUBE)
        d.ArraySize = 6;
    d.Format = format;
    d.Usage = USAGE_IMMUTABLE;
    d.BindFlags = BIND_SHADER_RESOURCE;
    TextureSubResData sub[6];
    for (TextureSubResData& s : sub)
    {
        s.pData = texel;
        s.Stride = s.DepthStride = bytes;
    }
    TextureData data;
    data.pSubResources = sub;
    data.NumSubresources = type == RESOURCE_DIM_TEX_CUBE ? 6 : 1;
    dev->CreateTexture(d, &data, &out);
    return out != nullptr;
}

ImmutableSamplerDesc path_linear()
{
    ImmutableSamplerDesc smp;
    smp.ShaderStages = SHADER_TYPE_COMPUTE;
    smp.SamplerOrTextureName = "g_linear";
    smp.Desc.MinFilter = smp.Desc.MagFilter = smp.Desc.MipFilter = FILTER_TYPE_LINEAR;
    smp.Desc.AddressU = smp.Desc.AddressV = smp.Desc.AddressW = TEXTURE_ADDRESS_CLAMP;
    return smp;
}

bool path_init(IRenderDevice* dev, int anisotropy)
{
    RtState::Path& p = g_rt.path;
    const int aniso = (std::min)((std::max)(anisotropy, 1), 16);
    if (p.tried && p.anisotropy == aniso)
        return p.ok;
    p.tried = true;
    p.ok = false;
    p.anisotropy = aniso;
    p.trace.Release();
    p.trace_srb.Release();
    p.file.Release();
    p.file_srb.Release();
    const std::string src = "#define LW_TEXTURES " + std::to_string(kLwRayTextures) + "\n#define LW_PATH 1\n" + kLwRayCommon + kLwRaySurface + kLwPathSource;
    RefCntAutoPtr<IShader> trace, file;
    if (pass_create_ray_shader(dev, SHADER_TYPE_COMPUTE, "cs_lw_path", "cs_lw_path", src.c_str(), &trace) &&
        pass_create_ray_shader(dev, SHADER_TYPE_COMPUTE, "cs_lw_show", "cs_lw_show", kLwPathShow, &file))
    {
        const ImmutableSamplerDesc smp[2] = { ray_sampler(SHADER_TYPE_COMPUTE, aniso), path_linear() };
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.PSODesc.Name = "lw path";
        pci.PSODesc.ResourceLayout.ImmutableSamplers = smp;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = 2;
        pci.pCS = trace;
        dev->CreateComputePipelineState(pci, &p.trace);
        pci.PSODesc.Name = "lw path to a file";
        pci.PSODesc.ResourceLayout.ImmutableSamplers = nullptr;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = 0;
        pci.pCS = file;
        dev->CreateComputePipelineState(pci, &p.file);
        if (p.trace)
            p.trace->CreateShaderResourceBinding(&p.trace_srb, true);
        if (p.file)
            p.file->CreateShaderResourceBinding(&p.file_srb, true);
        const float fog[4] = { 0.f, 0.f, 0.f, 1.f };
        p.ok = p.trace_srb && p.file_srb &&
            (p.cb || make(dev, "lw path constants", 256, BIND_UNIFORM_BUFFER, BUFFER_MODE_UNDEFINED, 0, p.cb, USAGE_DYNAMIC, CPU_ACCESS_WRITE)) &&
            (p.show_cb || make(dev, "lw path show constants", 32, BIND_UNIFORM_BUFFER, BUFFER_MODE_UNDEFINED, 0, p.show_cb, USAGE_DYNAMIC, CPU_ACCESS_WRITE)) &&
            (p.no_fog || path_dot(dev, "lw path no fog", RESOURCE_DIM_TEX_3D, TEX_FORMAT_RGBA32_FLOAT, fog, sizeof(fog), p.no_fog));
    }
    if (p.ok && !p.time && dev->GetDeviceInfo().Features.TimestampQueries == DEVICE_FEATURE_STATE_ENABLED)
        p.time = std::make_unique<DurationQueryHelper>(dev, 4, 16);
    Msg("%s [LW] path: the pass %s", p.ok ? "*" : "!", p.ok ? "ready" : "failed - no frame by rays");
    return p.ok;
}

ITextureView* path_srv(ITexture* t)
{
    return t ? t->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
}

void path_done(IDeviceContext* ctx)
{
    invalidate_state(ctx);
    state_foreign();
    pso_raster_restore(ctx);
    lw_gpu_touch();
}

bool path_show_constants(IDeviceContext* ctx, bool linear, unsigned per_pixel, unsigned width, unsigned height)
{
    void* m = nullptr;
    ctx->MapBuffer(g_rt.path.show_cb, MAP_WRITE, MAP_FLAG_DISCARD, m);
    if (!m)
        return false;
    const float c[8] = { g_rt.path.tone[0], g_rt.path.tone[1], float(per_pixel), linear ? 1.f : 0.f, float(width), float(height), 0.f, 0.f };
    std::memcpy(m, c, sizeof(c));
    ctx->UnmapBuffer(g_rt.path.show_cb, MAP_WRITE);
    return true;
}

// exposure - нынешняя экспозиция кадра, а не та, с которой снято небо: глаз привыкает к показанной картинке, и с
// застывшей яркость качалась бы от одного накопления к другому.
void path_bind_sums(IShaderResourceBinding* srb, SHADER_TYPE stage, ITexture* exposure)
{
    RtState::Path& p = g_rt.path;
    bind(srb, stage, "LwShow", p.show_cb);
    bind(srb, stage, "g_sum", path_srv(p.sum));
    bind(srb, stage, "g_sum_sky", path_srv(p.sum_sky));
    bind(srb, stage, "g_sum_fog", path_srv(p.sum_fog));
    bind(srb, stage, "g_exposure", path_srv(exposure ? exposure : p.exposure.RawPtr()));
}
} // namespace

bool lw_rt_path_begin(const LwRtPathInputs& in)
{
    RtState::Path& p = g_rt.path;
    p.going = false;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || !g_rt.ready || !in.sky || !in.exposure || !in.width || !in.height || !path_init(dev, in.anisotropy))
        return false;
    const Diligent::BIND_FLAGS both = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS | BIND_RENDER_TARGET;
    if (!path_texture(dev, "lw path sum", in.width, in.height, TEX_FORMAT_RGBA32_FLOAT, both, p.sum) ||
        !path_texture(dev, "lw path sky sum", in.width, in.height, TEX_FORMAT_RGBA32_FLOAT, both, p.sum_sky) ||
        !path_texture(dev, "lw path fog sum", in.width, in.height, TEX_FORMAT_RGBA32_FLOAT, both, p.sum_fog))
        return false;
    const float zero[4] = {};
    for (ITexture* t : { p.sum.RawPtr(), p.sum_sky.RawPtr(), p.sum_fog.RawPtr() })
    {
        ITextureView* rtv = t->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        ctx->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->ClearRenderTarget(rtv, zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    ctx->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    const float dark[4] = { in.haze[0], in.haze[1], in.haze[2], 1.f };
    const float lit = 1.f;
    const bool cloudy = in.clouds && in.cloud_size > 0.f;
    if (!path_copy(dev, ctx, "lw path exposure", in.exposure, p.exposure) ||
        !(in.env ? path_copy(dev, ctx, "lw path sky cube", in.env, p.env) :
                   path_dot(dev, "lw path no sky", RESOURCE_DIM_TEX_CUBE, TEX_FORMAT_RGBA32_FLOAT, dark, sizeof(dark), p.env)) ||
        !(cloudy ? path_copy(dev, ctx, "lw path clouds", in.clouds, p.clouds) :
                   path_dot(dev, "lw path no clouds", RESOURCE_DIM_TEX_2D, TEX_FORMAT_R32_FLOAT, &lit, sizeof(lit), p.clouds)))
    {
        path_done(ctx);
        return false;
    }
    p.sky = in.sky;
    const auto lin = [](float v) { return std::pow((std::max)(v, 0.f), 2.2f); };
    const float sun[3] = { lin(in.sun[0]) * in.sun_power, lin(in.sun[1]) * in.sun_power, lin(in.sun[2]) * in.sun_power };
    const float brightest = (std::max)({ sun[0], sun[1], sun[2], 0.05f });
    const float dome = in.env ? 1.f : 0.f;
    const float c[60] = {
        in.cam[0], in.cam[1], in.cam[2], in.tmin,                                                         // g_cam
        in.right[0], in.right[1], in.right[2], 6000.f,                                                    // g_right
        in.up[0], in.up[1], in.up[2], in.spot,                                                            // g_up
        in.fwd[0], in.fwd[1], in.fwd[2], in.spread,                                                       // g_fwd
        in.proj[0], in.proj[1], float((std::max)(in.bounces, 0)), in.limit * brightest,                   // g_proj
        in.to_sun[0], in.to_sun[1], in.to_sun[2], in.lamp_power > 0.f ? float(g_rt.lamp_count) : 0.f,     // g_sun
        sun[0], sun[1], sun[2], in.lamp_power,                                                            // g_light
        in.env ? in.dome[0] : 1.f, in.env ? in.dome[1] : 1.f, in.env ? in.dome[2] : 1.f, in.sky_power,    // g_dome
        in.tint[0], in.tint[1], in.tint[2], in.tint[3],                                                   // g_tint
        in.grade[0], in.grade[1], in.grade[2], in.grade[3],                                               // g_grade
        in.cloud_at[0], in.cloud_at[1], cloudy ? 1.f / in.cloud_size : 0.f, cloudy ? 1.f : 0.f,           // g_cloud
        in.fog[0], in.fog[1], in.fog[2], in.fog[3],                                                       // g_fog
        in.fog2[0], in.fog2[1], in.fog_far[0], in.fog_far[1],                                             // g_far
        in.haze[0], in.haze[1], in.haze[2], in.haze[3] * dome,                                            // g_haze
        g_rt.blend, g_rt.relief, in.sharp ? 1.f : 0.f, 0.f,                                               // g_blend
    };
    std::memcpy(p.c, c, sizeof(c));
    p.tone[0] = in.tone[0];
    p.tone[1] = in.tone[1];
    p.width = in.width;
    p.height = in.height;
    p.scale = (std::max)(in.scale, 1u);
    p.band = p.passes = 0;
    // цена полос - с прошлого раза, но не ниже средней: там, где было небо, теперь может быть лес
    const std::size_t bands = (p.height + kPathRows - 1) / kPathRows;
    if (p.cost.size() != bands || p.cost_width != p.width)
    {
        p.cost.assign(bands, 0.0);
        p.cost_width = p.width;
        for (auto& a : p.asked)
            a.second = 0; // замеры прежнего размера - мимо
    }
    double all = 0.0;
    for (double v : p.cost)
        all += v;
    for (double& v : p.cost)
        v = (std::max)(v, all / double(bands));
    p.seconds = 0.0;
    p.since = std::chrono::steady_clock::now();
    p.going = true;
    path_done(ctx);
    return true;
}

unsigned lw_rt_path_trace(ITexture* fog, float budget_ms, unsigned samples)
{
    RtState::Path& p = g_rt.path;
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !p.going || !p.ok)
        return 0;
    p.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - p.since).count();
    if (p.passes >= samples || !bind_scene(p.trace_srb, SHADER_TYPE_COMPUTE))
        return p.passes;
    const auto put = [&p](const char* name, IDeviceObject* object) { bind(p.trace_srb, SHADER_TYPE_COMPUTE, name, object); };
    put("LwPath", p.cb);
    put("g_lamps", g_rt.lamps->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    put("g_env", path_srv(p.env));
    put("g_clouds", path_srv(p.clouds));
    put("g_sky", path_srv(p.sky));
    put("g_exposure", path_srv(p.exposure));
    put("g_volume", path_srv(fog ? fog : p.no_fog.RawPtr()));
    put("g_sum", p.sum->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    put("g_sum_sky", p.sum_sky->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    put("g_sum_fog", p.sum_fog->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    // Сколько полос на этот кадр - по цене каждой: полоса неба в сотню раз дешевле полосы леса, а работа видеокарты дольше
    // двух секунд для Windows - зависание. О которой ещё не известно, та стоит восьмую часть отпущенного.
    const unsigned bands = static_cast<unsigned>(p.cost.size()), first = p.band;
    const std::uint64_t left = std::uint64_t(samples - p.passes) * bands - first;
    double most = double(budget_ms) / 8.0, sum = 0.0;
    for (double v : p.cost)
        most = (std::max)(most, v);
    unsigned count = 0;
    for (; count < left && count < bands * 16u; ++count)
    {
        const double v = p.cost[(first + count) % bands];
        sum += v > 0.0 ? v : most;
        if (count && sum > double(budget_ms))
            break;
    }
    invalidate_state(ctx);
    ctx->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    if (p.time)
        p.time->Begin(ctx);
    ctx->SetPipelineState(p.trace);
    // Привязки - одни на все полосы кадра: каждая новая занимала бы в общей куче описаний место под все текстуры мира, и её
    // не хватило бы. Меняются только постоянные - их адрес Diligent ставит перед каждым вызовом сам.
    for (unsigned k = 0; k < count; ++k)
    {
        const unsigned row = p.band * kPathRows;
        void* m = nullptr;
        ctx->MapBuffer(p.cb, MAP_WRITE, MAP_FLAG_DISCARD, m);
        if (!m)
            break;
        const Uint32 area[4] = { row, (std::min)(kPathRows, p.height - row), p.width, p.height };
        std::memcpy(m, p.c, 60 * sizeof(float));
        std::memcpy(static_cast<float*>(m) + 60, area, sizeof(area));
        ctx->UnmapBuffer(p.cb, MAP_WRITE);
        if (!k)
            ctx->CommitShaderResources(p.trace_srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        else if (!p.band) // новый проход читает то, что записал прошлый
        {
            StateTransitionDesc wait[3];
            wait[0] = StateTransitionDesc{ p.sum.RawPtr(), RESOURCE_STATE_UNORDERED_ACCESS, RESOURCE_STATE_UNORDERED_ACCESS, STATE_TRANSITION_FLAG_NONE };
            wait[1] = StateTransitionDesc{ p.sum_sky.RawPtr(), RESOURCE_STATE_UNORDERED_ACCESS, RESOURCE_STATE_UNORDERED_ACCESS, STATE_TRANSITION_FLAG_NONE };
            wait[2] = StateTransitionDesc{ p.sum_fog.RawPtr(), RESOURCE_STATE_UNORDERED_ACCESS, RESOURCE_STATE_UNORDERED_ACCESS, STATE_TRANSITION_FLAG_NONE };
            ctx->TransitionResourceStates(3, wait);
        }
        ctx->DispatchCompute(DispatchComputeAttribs{ (p.width + 7) / 8, (area[1] + 7) / 8, 1 });
        if (++p.band >= bands)
        {
            p.band = 0;
            ++p.passes;
        }
    }
    if (p.time)
    {
        p.asked.push_back({ first, count });
        double sec = 0.0;
        if (p.time->End(ctx, sec) && !p.asked.empty()) // замер - самого давнего из ещё не прочитанных
        {
            const auto [from, of] = p.asked.front();
            p.asked.pop_front();
            if (of && sec > 0.0)
            {
                // измерена сумма: каждая из её полос дорожает или дешевеет во столько же раз
                const double even = sec * 1000.0 / of;
                double guess = 0.0;
                for (unsigned k = 0; k < of; ++k)
                {
                    double& v = p.cost[(from + k) % bands];
                    if (v <= 0.0)
                        v = even;
                    guess += v;
                }
                const double times = std::clamp(sec * 1000.0 / guess, 0.25, 4.0);
                for (unsigned k = 0; k < (std::min)(of, bands); ++k)
                    p.cost[(from + k) % bands] *= times;
            }
        }
    }
    p.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - p.since).count();
    path_done(ctx);
    return p.passes;
}

bool lw_rt_path_show(ITexture* low, ITexture* high, ITexture* exposure)
{
    RtState::Path& p = g_rt.path;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || !p.going || !low || !high)
        return false;
    if (!p.show || p.low != low->GetDesc().Format || p.high != high->GetDesc().Format)
    {
        p.show.Release();
        p.show_srb.Release();
        p.low = low->GetDesc().Format;
        p.high = high->GetDesc().Format;
        RefCntAutoPtr<IShader> vs, ps;
        if (!pass_create_ray_shader(dev, SHADER_TYPE_VERTEX, "vs_lw_show", "vs_lw_show", kLwPathShow, &vs) ||
            !pass_create_ray_shader(dev, SHADER_TYPE_PIXEL, "ps_lw_show", "ps_lw_show", kLwPathShow, &ps))
            return false;
        GraphicsPipelineStateCreateInfo pci;
        pci.PSODesc.Name = "lw path show";
        pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.GraphicsPipeline.NumRenderTargets = 2;
        pci.GraphicsPipeline.RTVFormats[0] = p.low;
        pci.GraphicsPipeline.RTVFormats[1] = p.high;
        pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
        pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
        pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
        pci.pVS = vs;
        pci.pPS = ps;
        dev->CreateGraphicsPipelineState(pci, &p.show);
        if (p.show)
            p.show->CreateShaderResourceBinding(&p.show_srb, true);
    }
    ITextureView* rtv[2] = { low->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET), high->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET) };
    if (!p.show_srb || !rtv[0] || !rtv[1] || !path_show_constants(ctx, false, p.scale, 0, 0))
        return false;
    path_bind_sums(p.show_srb, SHADER_TYPE_PIXEL, exposure);
    invalidate_state(ctx);
    ctx->SetRenderTargets(2, rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    ctx->SetPipelineState(p.show);
    ctx->CommitShaderResources(p.show_srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    ctx->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    path_done(ctx);
    return true;
}

bool lw_rt_path_read(bool linear, ITexture* exposure, LwRtPathImage& out)
{
    RtState::Path& p = g_rt.path;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || !p.going || !p.file_srb)
        return false;
    RefCntAutoPtr<ITexture> picture, near_cpu;
    if (!path_texture(dev, "lw path picture", p.width, p.height, TEX_FORMAT_RGBA16_FLOAT, BIND_UNORDERED_ACCESS | BIND_SHADER_RESOURCE, picture))
        return false;
    TextureDesc d;
    d.Name = "lw path picture for reading";
    d.Type = RESOURCE_DIM_TEX_2D;
    d.Width = p.width;
    d.Height = p.height;
    d.Format = TEX_FORMAT_RGBA16_FLOAT;
    d.Usage = USAGE_STAGING;
    d.CPUAccessFlags = CPU_ACCESS_READ;
    dev->CreateTexture(d, nullptr, &near_cpu);
    if (!near_cpu || !path_show_constants(ctx, linear, 1, p.width, p.height))
        return false;
    path_bind_sums(p.file_srb, SHADER_TYPE_COMPUTE, exposure);
    bind(p.file_srb, SHADER_TYPE_COMPUTE, "g_file", picture->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    invalidate_state(ctx);
    ctx->SetPipelineState(p.file);
    ctx->CommitShaderResources(p.file_srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{ (p.width + 7) / 8, (p.height + 7) / 8, 1 });
    ctx->CopyTexture(CopyTextureAttribs{ picture, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, near_cpu, RESOURCE_STATE_TRANSITION_MODE_TRANSITION });
    ctx->WaitForIdle();
    MappedTextureSubresource m;
    ctx->MapTextureSubresource(near_cpu, 0, 0, MAP_READ, MAP_FLAG_DO_NOT_WAIT, nullptr, m);
    const bool got = m.pData != nullptr;
    if (got)
    {
        out.width = p.width;
        out.height = p.height;
        out.half.resize(std::size_t(p.width) * p.height * 4);
        for (unsigned y = 0; y < p.height; ++y)
            std::memcpy(out.half.data() + std::size_t(y) * p.width * 4, static_cast<const char*>(m.pData) + std::size_t(y) * m.Stride, std::size_t(p.width) * 8);
        ctx->UnmapTextureSubresource(near_cpu, 0, 0);
    }
    else
        Msg("! [LW] path: the picture was not read back");
    path_done(ctx);
    return got;
}

LwRtPathState lw_rt_path_state()
{
    const RtState::Path& p = g_rt.path;
    LwRtPathState s;
    if (!p.going)
        return s;
    s.samples = p.passes;
    s.width = p.width;
    s.height = p.height;
    s.seconds = p.seconds;
    for (double v : p.cost)
        s.gpu_ms += v;
    s.lamps = g_rt.lamp_count;
    return s;
}

void lw_rt_path_drop()
{
    RtState::Path& p = g_rt.path;
    p.going = false;
    p.sum.Release();
    p.sum_sky.Release();
    p.sum_fog.Release();
    p.env.Release();
    p.clouds.Release();
    p.exposure.Release();
    p.sky.Release();
}
} // namespace xray::render::dg
