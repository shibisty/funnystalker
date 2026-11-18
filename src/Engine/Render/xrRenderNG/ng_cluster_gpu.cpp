// net1376 (NG2b): GPU-проход назначения ламп кластерам. Файл без предкомпилированного заголовка (как dg_passes.cpp).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/frame_census.h"

#include <d3d11.h>
#include <d3d12.h> // как dg_passes.cpp: ID3D11*/ID3D12* для заголовков Diligent и dg_internal.h

// VERIFY есть и у xrCore, и у Diligent: xrCore-версия не нужна
#undef VERIFY
#include "RenderDeviceD3D11.h"
#include "DeviceContextD3D11.h"
#include "RefCntAutoPtr.hpp"

#include "Engine/Render/xrRender/dg/dg_internal.h"
#include "Engine/Render/xrRender/dg/dg_textures.h"
#include "Engine/Render/xrRenderNG/ng_cluster_gpu.h"

#include <cstring>
#include <algorithm>

namespace xray::render::dg
{
using namespace Diligent;

namespace
{
// Порт Spartan light_cluster.hlsl / light_cluster_assign.hlsl (MIT, Copyright (c) 2015-2026 Panos Karabelas).
// Отличия: лампы приходят в view-пространстве (ЦП), массив float4 x3 на лампу; X-Ray: view x вправо, y вверх, z вперёд.
constexpr const char* kSource = R"(
cbuffer NGCluster
{
    float4 g_a; // znear, zscale, zbias, -
    float4 g_b; // tan_x, tan_y, -, -
    uint4 g_n;  // light_count, nx, ny, nz
};
#define CLUSTER_MAX_LIGHTS 64
#define THREADS 64
StructuredBuffer<float4> g_lights;
RWStructuredBuffer<uint2> g_grid;
RWStructuredBuffer<uint> g_idx;
RWStructuredBuffer<uint> g_stats;

groupshared uint gs_count;
groupshared uint gs_indices[CLUSTER_MAX_LIGHTS];
groupshared float3 gs_min;
groupshared float3 gs_max;

void cluster_aabb(uint3 id, out float3 mn, out float3 mx)
{
    float inv = 1.0 / max(g_a.y, 1e-6);
    float zn = max(exp((float(id.z) - g_a.z) * inv), g_a.x);
    float zf = exp((float(id.z) + 1.0 - g_a.z) * inv);
    float x0 = (float(id.x) / g_n.y * 2.0 - 1.0) * g_b.x;
    float x1 = (float(id.x + 1u) / g_n.y * 2.0 - 1.0) * g_b.x;
    float y0 = (1.0 - float(id.y + 1u) / g_n.z * 2.0) * g_b.y;
    float y1 = (1.0 - float(id.y) / g_n.z * 2.0) * g_b.y;
    mn = float3(min(min(x0 * zn, x0 * zf), min(x1 * zn, x1 * zf)), min(min(y0 * zn, y0 * zf), min(y1 * zn, y1 * zf)), zn);
    mx = float3(max(max(x0 * zn, x0 * zf), max(x1 * zn, x1 * zf)), max(max(y0 * zn, y0 * zf), max(y1 * zn, y1 * zf)), zf);
}
bool sphere_aabb(float3 c, float r, float3 mn, float3 mx)
{
    float3 d = c - clamp(c, mn, mx);
    return dot(d, d) <= r * r;
}
bool cone_sphere(float3 apex, float3 dir, float range, float cos_h, float sin_h, float3 c, float r)
{
    float3 v = c - apex;
    float axial = dot(v, dir);
    if (axial - r > range) return false;
    if (axial + r < 0.0) return false;
    float perp = sqrt(max(0.0, dot(v, v) - axial * axial));
    return cos_h * perp - sin_h * axial <= r;
}
bool light_hits(uint i, float3 mn, float3 mx)
{
    float4 a = g_lights[i * 8u];
    float4 b = g_lights[i * 8u + 1u];
    if (!sphere_aabb(a.xyz, a.w, mn, mx)) return false;
    if (b.w < 0.0) return true;
    float ang = max(b.w, 1e-3);
    float3 c = 0.5 * (mn + mx);
    float rad = 0.5 * length(mx - mn);
    return cone_sphere(a.xyz, b.xyz, a.w, cos(ang), sin(ang), c, rad);
}

[numthreads(THREADS, 1, 1)]
void cs_assign(uint3 id : SV_GroupID, uint t : SV_GroupIndex)
{
    if (t == 0)
    {
        gs_count = 0;
        cluster_aabb(id, gs_min, gs_max);
    }
    GroupMemoryBarrierWithGroupSync();
    uint flat = id.x + id.y * g_n.y + id.z * g_n.y * g_n.z;
    for (uint i = t; i < g_n.x; i += THREADS)
    {
        float4 c = g_lights[i * 8u + 2u];
        if (c.y <= 0.0) continue; // intensity
        if (!light_hits(i, gs_min, gs_max)) continue;
        uint slot;
        InterlockedAdd(gs_count, 1u, slot);
        if (slot < CLUSTER_MAX_LIGHTS) gs_indices[slot] = i;
    }
    GroupMemoryBarrierWithGroupSync();
    uint raw = gs_count;
    uint fin = min(raw, (uint)CLUSTER_MAX_LIGHTS);
    if (fin > 1u)
    {
        for (uint pad = fin + t; pad < (uint)CLUSTER_MAX_LIGHTS; pad += THREADS) gs_indices[pad] = 0xFFFFFFFFu;
        GroupMemoryBarrierWithGroupSync();
        for (uint k = 2u; k <= (uint)CLUSTER_MAX_LIGHTS; k <<= 1u)
        {
            for (uint j = k >> 1u; j > 0u; j >>= 1u)
            {
                for (uint idx = t; idx < (uint)CLUSTER_MAX_LIGHTS; idx += THREADS)
                {
                    uint ixj = idx ^ j;
                    if (ixj > idx)
                    {
                        bool asc = (idx & k) == 0u;
                        uint a = gs_indices[idx];
                        uint b = gs_indices[ixj];
                        if ((asc && a > b) || (!asc && a < b)) { gs_indices[idx] = b; gs_indices[ixj] = a; }
                    }
                }
                GroupMemoryBarrierWithGroupSync();
            }
        }
    }
    if (t == 0 && raw > (uint)CLUSTER_MAX_LIGHTS)
    {
        uint d;
        InterlockedAdd(g_stats[0], 1u, d);
    }
    uint base = flat * (uint)CLUSTER_MAX_LIGHTS;
    if (t == 0) g_grid[flat] = uint2(base, fin);
    for (uint w = t; w < fin; w += THREADS) g_idx[base + w] = gs_indices[w];
}
)";


// NG3a: освещение пикселя по списку кластера. Порт света DG (lmodel.h: dg_light, plight_local; common_functions.h: распаковка G-буфера DG_GBUFFER2,
// PBR-lite GGX, мокрое, листва, кожа, впадины) - для точечных ламп без тени. Результат (rgb - диффуз x цвет, a - блик x spec) прибавляется к накопителю.
constexpr const char* kShadeSource = R"(
cbuffer NGShade
{
    float4 g_a;    // znear, zscale, zbias, -
    float4 g_b;    // tan_x, tan_y, W, H
    uint4 g_n;     // light_count, nx, ny, nz
    float4 g_pd;   // pos_decompression_params
    float4 g_pbr;
    float4 g_pbr2;
    float4 g_wet;
    float4 g_fol;
    float4 g_fol2;
    float4 g_skin;
    float4 g_skin2;
};
#define CLUSTER_MAX_LIGHTS 64
Texture2D<float> g_pos;
Texture2D<float4> g_nrm;
Texture2D<float4> g_col;
Texture2D<float4> g_lm0; Texture2D<float4> g_lm1; Texture2D<float4> g_lm2; Texture2D<float4> g_lm3;
Texture2D<float4> g_lm4; Texture2D<float4> g_lm5; Texture2D<float4> g_lm6; Texture2D<float4> g_lm7;
Texture3D<float4> g_mat;
SamplerState g_mat_sampler;
StructuredBuffer<float4> g_lights;
StructuredBuffer<uint2> g_grid;
StructuredBuffer<uint> g_idx;
RWTexture2D<float4> g_acc;

float3 unpack_normal(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float dg_metal(float m) { return saturate(1.0 - abs(m * 4.0 - 0.5 - 3.0)) * g_pbr2.x; }
float dg_roughness(float gloss) { return clamp(lerp(g_pbr.y, g_pbr.z, saturate(gloss)), 0.04, 1.0); }
float dg_wet_roughness(float rough, float wet, float gloss_wet, float nv)
{
    float target = clamp(rough * g_wet.z, 0.06, 0.25);
    target = lerp(target, 0.03, saturate((gloss_wet - 0.97) * 33.0));
    float r = lerp(rough, target, saturate(wet));
    const float g = 1.0 - saturate(nv);
    return lerp(r, 0.04, saturate(wet) * g * g * g * g_wet.w);
}
float dg_ggx_spec_r(float3 N, float3 V, float3 L, float r, float metal)
{
    float3 H = normalize(L + V);
    float nl = saturate(dot(N, L));
    float nv = max(dot(N, V), 1e-3);
    float nh = saturate(dot(N, H));
    float vh = saturate(dot(V, H));
    float a = r * r;
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159265 * d * d);
    float k = (r + 1.0) * (r + 1.0) / 8.0;
    float G = (nl / (nl * (1.0 - k) + k)) * (nv / (nv * (1.0 - k) + k));
    float F0 = lerp(0.04, 1.0, metal);
    float F = F0 + (1.0 - F0) * pow(1.0 - vh, 5.0);
    return D * G * F / (4.0 * nv) * 3.14159265 * g_pbr.w;
}

// свойства точки (то, что DG держит в static dg_gb_*)
struct Surf { float gloss, gloss_dry, wet, cav, foliage, skin; };

// проективная текстура конуса (s_lmap DG, smp_rtlinear: линейная фильтрация, mip - ближайший, U/V по краю). DG берёт mip по
// производным квада 2x2 растеризации объёма; в compute их нет - производные по паре пикселя (x^1 / y^1), как квад. Тонкие
// стебли травы стоят на разрыве глубины: производная огромна, mip - самый размытый; mip 0 в этом месте давал шум пикселей
float4 lm_s(Texture2D<float4> t, float2 uv, float2 dx, float2 dy)
{
    uint w, h, lv;
    t.GetDimensions(0, w, h, lv);
    float2 d = float2(w, h);
    float l = log2(max(max(length(dx * d), length(dy * d)), 1e-6));
    return t.SampleLevel(g_mat_sampler, uv, clamp(floor(l + 0.5), 0.0, (float)lv - 1.0));
}
float4 lmap_sample(uint i, float2 uv, float2 dx, float2 dy)
{
    if (i == 0u) return lm_s(g_lm0, uv, dx, dy);
    if (i == 1u) return lm_s(g_lm1, uv, dx, dy);
    if (i == 2u) return lm_s(g_lm2, uv, dx, dy);
    if (i == 3u) return lm_s(g_lm3, uv, dx, dy);
    if (i == 4u) return lm_s(g_lm4, uv, dx, dy);
    if (i == 5u) return lm_s(g_lm5, uv, dx, dy);
    if (i == 6u) return lm_s(g_lm6, uv, dx, dy);
    return lm_s(g_lm7, uv, dx, dy);
}

float4 dg_light(float m, float3 N, float3 V, float3 L, Surf s)
{
    float3 H = normalize(L + V);
    float4 t = g_mat.SampleLevel(g_mat_sampler, float3(dot(L, N), dot(H, N), m), 0).xxxy;
    if (g_pbr.x > 0.5)
    {
        float metal = dg_metal(m);
        t.w = dg_ggx_spec_r(N, V, L, dg_wet_roughness(dg_roughness(s.wet > 0.0 ? s.gloss_dry : s.gloss), s.wet, s.gloss, saturate(dot(N, V))), metal);
        t.xyz *= lerp(1.0, g_pbr2.y, metal);
    }
    if (s.foliage > 0.5)
    {
        float nl = dot(N, L);
        float wrap = g_fol.y;
        float d = saturate((nl + wrap) / (1.0 + wrap));
        float tr = saturate(-nl) * g_fol.z * (0.3 + 0.7 * pow(saturate(-dot(V, L)), 4.0));
        t.xyz = (d + tr) * g_fol2.y;
        if (g_pbr.x > 0.5)
            t.w = dg_ggx_spec_r(N, V, L, max(dg_roughness(s.gloss), g_fol2.x), 0.0) * g_fol.w;
        else
            t.w *= g_fol.w;
    }
    if (s.skin > 0.5)
    {
        float nl = dot(N, L);
        float3 w = g_skin.y * lerp(float3(1.0, 1.0, 1.0), float3(1.0, 0.35, 0.2), g_skin2.x);
        t.xyz = saturate((nl + w) / (1.0 + w));
        float sp = g_pbr.x > 0.5 ? dg_ggx_spec_r(N, V, L, max(dg_roughness(s.gloss), g_skin.z), 0.0) : t.w;
        t.w = sp * 0.7 * g_skin.w;
    }
    return t;
}

[numthreads(8, 8, 1)]
void cs_shade(uint3 id : SV_DispatchThreadID)
{
    uint W = (uint)g_b.z, H = (uint)g_b.w;
    if (id.x >= W || id.y >= H) return;
    int3 p3 = int3(id.xy, 0);
    float z = g_pos.Load(p3);
    if (z <= 0.0) return; // небо
    // кластер пикселя
    float2 uv = (float2(id.xy) + 0.5) / float2(W, H);
    uint cx = min((uint)(saturate(uv.x) * g_n.y), g_n.y - 1u);
    uint cy = min((uint)(saturate(uv.y) * g_n.z), g_n.z - 1u);
    int czs = (int)floor(log(max(z, g_a.x)) * g_a.y + g_a.z);
    uint cz = min((uint)max(0, czs), g_n.w - 1u);
    uint flat = cx + cy * g_n.y + cz * g_n.y * g_n.z;
    uint2 cell = g_grid[flat];
    if (cell.y == 0u) return;

    // G-буфер DG_GBUFFER2
    float4 nrm = g_nrm.Load(p3);
    float4 col = g_col.Load(p3);
    Surf s;
    s.gloss = col.w;
    {
        uint zi = (uint)(nrm.z * 65535.0 + 0.5);
        s.gloss_dry = floor((float)zi / 256.0) / 255.0;
        s.cav = (float)(zi - (zi / 256u) * 256u) / 255.0;
    }
    s.wet = saturate((s.gloss - s.gloss_dry) * 2.0) * g_wet.x;
    uint wi = (uint)(nrm.w * 65535.0 + 0.5);
    s.foliage = (float)((wi >> 13) & 1u) * step(0.5, g_fol.x);
    s.skin = (float)((wi >> 14) & 1u) * step(0.5, g_skin.x);
    float m = (float)((wi >> 8) & 31u) * (1.0 / 31.0) * 1.333333333;
    float3 N = unpack_normal(nrm.xy);
    float3 P = float3(z * ((float2(id.xy) + 0.5) * g_pd.zw - g_pd.xy), z);

    float3 V = -normalize(P);
    // партнёры по кваду 2x2 (x^1, y^1) для mip проекции spot: тот же расчёт точки, что у самого пикселя
    int2 px = int2(id.xy);
    int2 qx = min(px ^ int2(1, 0), int2(g_b.z - 1.0, g_b.w - 1.0));
    int2 qy = min(px ^ int2(0, 1), int2(g_b.z - 1.0, g_b.w - 1.0));
    float zx = g_pos.Load(int3(qx, 0));
    float zy = g_pos.Load(int3(qy, 0));
    float3 Qx = float3(zx * ((float2(qx) + 0.5) * g_pd.zw - g_pd.xy), zx) + unpack_normal(g_nrm.Load(int3(qx, 0)).xy) * 0.015;
    float3 Qy = float3(zy * ((float2(qy) + 0.5) * g_pd.zw - g_pd.xy), zy) + unpack_normal(g_nrm.Load(int3(qy, 0)).xy) * 0.015;
    float4 acc = 0;
    for (uint k = 0; k < cell.y; ++k)
    {
        uint li = g_idx[cell.x + k];
        float4 a = g_lights[li * 8u];
        float4 lc = g_lights[li * 8u + 3u];
        float4 lf = g_lights[li * 8u + 2u];
        // spot (accum_base.ps, GBUFFER_OPTIMIZATION): виртуальный сдвиг точки на 1.5 см по нормали - и для света, и для проекции
        // текстуры; у точечных (accum_omni_unshadowed) сдвига нет
        const bool spot = g_lights[li * 8u + 1u].w >= 0.0;
        float3 Pl = spot ? P + N * 0.015 : P;
        float3 Vl = spot ? -normalize(Pl) : V;
        float3 L2P = Pl - a.xyz;
        float rsqr = dot(L2P, L2P);
        float att = saturate(1.0 - rsqr * lf.z);
        if (att <= 0.0) continue;
        float3 L = -normalize(L2P);
        float4 light = dg_light(m, N, Vl, L, s) * s.cav;
        float4 lm = 1.0;
        if (spot)
        {
            // DG рисует конус-объём: шейдер идёт только по пикселям ВНУТРИ конуса (поверхность в объёме); вне его проекция даёт
            // край текстуры, а у высокого mip (производные у разрыва) - яркое среднее
            float3 dl = normalize(P - a.xyz);
            if (dot(dl, g_lights[li * 8u + 1u].xyz) < cos(g_lights[li * 8u + 1u].w)) continue;
        }
        if (spot) // проективная текстура конуса (accum_spot_unshadowed: lightmap = s_lmap.Sample(PS.xy / PS.w))
        {
            float4 P4 = float4(Pl, 1.0);
            float pw = dot(P4, g_lights[li * 8u + 6u]);
            if (pw <= 0.0) continue; // позади источника
            float2 uv = float2(dot(P4, g_lights[li * 8u + 4u]), dot(P4, g_lights[li * 8u + 5u])) / pw;
            float4 r0 = g_lights[li * 8u + 4u], r1 = g_lights[li * 8u + 5u], r3 = g_lights[li * 8u + 6u];
            float4 Q4x = float4(Qx, 1.0), Q4y = float4(Qy, 1.0);
            float wx = dot(Q4x, r3), wy = dot(Q4y, r3);
            float2 dux = (wx > 0.0) ? float2(dot(Q4x, r0), dot(Q4x, r1)) / wx - uv : float2(1.0, 1.0);
            float2 duy = (wy > 0.0) ? float2(dot(Q4y, r0), dot(Q4y, r1)) / wy - uv : float2(1.0, 1.0);
            lm = lmap_sample((uint)(g_lights[li * 8u + 7u].x + 0.5), uv, dux, duy);
        }
        // Ldynamic_color = (цвет, spec): (rgb x диффуз, spec x блик) x lightmap
        acc += float4(lc.rgb * light.x * lm.rgb, lf.w * light.w * lm.a) * att;
    }
    g_acc[id.xy] += acc;
}
)";

constexpr unsigned kMaxLights = 512, kRing = 4, kDelay = 3;
constexpr unsigned kClusters = 16 * 9 * 24;
constexpr unsigned kGridBytes = kClusters * 8;

struct State
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs;
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> cb, lights, grid, idx, stats, rb[kRing];
    unsigned tag[kRing]{}, age[kRing]{};
    std::vector<std::uint32_t> cpu;
    // NG3a: освещение по кластерам
    bool shade_tried{}, shade_ok{};
    RefCntAutoPtr<IShader> shade_cs;
    RefCntAutoPtr<IPipelineState> shade_pso;
    RefCntAutoPtr<IShaderResourceBinding> shade_srb;
    RefCntAutoPtr<IBuffer> shade_cb;
};
State g;

bool create(IRenderDevice* dev)
{
    IShader* shader = nullptr;
    if (!pass_create_cs(dev, "cs_ng_cluster_assign", "cs_assign", kSource, &shader))
        return false;
    g.cs.Attach(shader);
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "ng light cluster assign";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.pCS = g.cs;
    dev->CreateComputePipelineState(pci, &g.pso);
    if (!g.pso)
        return false;
    g.pso->CreateShaderResourceBinding(&g.srb, true);
    BufferDesc bd;
    bd.Name = "ng cluster constants";
    bd.Size = 48;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g.cb);
    BufferDesc ld;
    ld.Name = "ng cluster lights";
    ld.Size = kMaxLights * 128; // 8 float4 на лампу (NG3a-4: + проекция текстуры spot)
    ld.Usage = USAGE_DYNAMIC;
    ld.BindFlags = BIND_SHADER_RESOURCE;
    ld.CPUAccessFlags = CPU_ACCESS_WRITE;
    ld.Mode = BUFFER_MODE_STRUCTURED;
    ld.ElementByteStride = 16;
    dev->CreateBuffer(ld, nullptr, &g.lights);
    const auto uav = [&](const char* name, unsigned size, unsigned stride, IBuffer** out) {
        BufferDesc d;
        d.Name = name;
        d.Size = size;
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = BIND_UNORDERED_ACCESS | BIND_SHADER_RESOURCE;
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = stride;
        dev->CreateBuffer(d, nullptr, out);
    };
    uav("ng cluster grid", kGridBytes, 8, &g.grid);
    uav("ng cluster indices", kClusters * 64 * 4, 4, &g.idx);
    uav("ng cluster stats", 16, 4, &g.stats);
    for (auto& rb : g.rb)
    {
        BufferDesc rd;
        rd.Name = "ng cluster readback";
        rd.Size = kGridBytes + 16;
        rd.Usage = USAGE_STAGING;
        rd.CPUAccessFlags = CPU_ACCESS_READ;
        dev->CreateBuffer(rd, nullptr, &rb);
        if (!rb)
            return false;
    }
    if (!g.srb || !g.cb || !g.lights || !g.grid || !g.idx || !g.stats)
        return false;
    if (IShaderResourceVariable* v = g.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "NGCluster"))
        v->Set(g.cb);
    g.cpu.resize(kClusters);
    return true;
}

bool create_shade(IRenderDevice* dev)
{
    IShader* shader = nullptr;
    if (!pass_create_cs(dev, "cs_ng_cluster_shade", "cs_shade", kShadeSource, &shader))
        return false;
    g.shade_cs.Attach(shader);
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "ng clustered light";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    SamplerDesc sd;
    sd.MinFilter = sd.MagFilter = sd.MipFilter = FILTER_TYPE_LINEAR;
    sd.AddressU = sd.AddressV = TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = TEXTURE_ADDRESS_WRAP; // как smp_material у DG (Blender_Recorder.cpp): W по кругу
    ImmutableSamplerDesc imm{SHADER_TYPE_COMPUTE, "g_mat", sd};
    pci.PSODesc.ResourceLayout.ImmutableSamplers = &imm;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    pci.pCS = g.shade_cs;
    dev->CreateComputePipelineState(pci, &g.shade_pso);
    if (!g.shade_pso)
        return false;
    g.shade_pso->CreateShaderResourceBinding(&g.shade_srb, true);
    BufferDesc bd;
    bd.Name = "ng clustered light constants";
    bd.Size = 16 * 12;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g.shade_cb);
    if (!g.shade_srb || !g.shade_cb)
        return false;
    if (IShaderResourceVariable* v = g.shade_srb->GetVariableByName(SHADER_TYPE_COMPUTE, "NGShade"))
        v->Set(g.shade_cb);
    return true;
}
} // namespace

bool ng_cluster_assign(const NgClusterLight* lights, unsigned count, const NgClusterGrid& grid, unsigned tag, NgClusterResult& out)
{
    out.valid = false;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || api_d3d11() || grid.nx != 16 || grid.ny != 9 || grid.nz != 24 || grid.max_lights != 64)
        return false;
    if (!g.tried)
    {
        g.tried = true;
        g.ok = create(dev);
        Msg("%s ng: cluster assign pass %s", g.ok ? "*" : "!", g.ok ? "ready" : "failed");
    }
    if (!g.ok)
        return false;

    // готовое: старейший буфер, которому не меньше kDelay кадров
    int ready = -1;
    for (unsigned k = 0; k < kRing; ++k)
        if (g.tag[k] && ++g.age[k] >= kDelay && (ready < 0 || g.age[k] > g.age[ready]))
            ready = int(k);
    if (ready >= 0)
    {
        void* p = nullptr;
        ctx->MapBuffer(g.rb[ready], MAP_READ, MAP_FLAG_NONE, p);
        if (p)
        {
            const auto* grid_data = static_cast<const std::uint32_t*>(p); // uint2 на кластер: (base, count)
            out.counts.resize(kClusters);
            for (unsigned i = 0; i < kClusters; ++i)
                out.counts[i] = grid_data[i * 2 + 1];
            out.overflow = *reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(p) + kGridBytes);
            out.tag = g.tag[ready];
            out.valid = true;
            ctx->UnmapBuffer(g.rb[ready], MAP_READ);
        }
        g.tag[ready] = 0;
    }

    count = std::min(count, kMaxLights);
    {
        void* p = nullptr;
        ctx->MapBuffer(g.lights, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        float* f = static_cast<float*>(p);
        for (unsigned i = 0; i < count; ++i)
        {
            const NgClusterLight& l = lights[i];
            float* o = f + i * 32;
            o[0] = l.pos[0]; o[1] = l.pos[1]; o[2] = l.pos[2]; o[3] = l.range;
            o[4] = l.dir[0]; o[5] = l.dir[1]; o[6] = l.dir[2]; o[7] = l.cone_half;
            o[8] = l.flags; o[9] = l.intensity; o[10] = l.invr2; o[11] = l.spec;
            o[12] = l.color[0]; o[13] = l.color[1]; o[14] = l.color[2]; o[15] = l.color[3];
            std::memcpy(o + 16, l.lmap, 12 * sizeof(float));
            o[28] = l.tex; o[29] = o[30] = o[31] = 0.f;
        }
        ctx->UnmapBuffer(g.lights, MAP_WRITE);
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const float a[4] = {grid.znear, grid.zscale, grid.zbias, 0.f};
        const float b[4] = {grid.tan_x, grid.tan_y, 0.f, 0.f};
        const std::uint32_t n[4] = {count, grid.nx, grid.ny, grid.nz};
        std::memcpy(p, a, 16);
        std::memcpy(static_cast<char*>(p) + 16, b, 16);
        std::memcpy(static_cast<char*>(p) + 32, n, 16);
        ctx->UnmapBuffer(g.cb, MAP_WRITE);
    }

    int slot = -1;
    if (tag)
        for (unsigned k = 0; k < kRing && slot < 0; ++k)
            if (!g.tag[k])
                slot = int(k);

    ctx->BeginDebugGroup("ng_cluster_assign");
    invalidate_state(ctx);
    const std::uint32_t zero[4] = {};
    (state_foreign(), ctx)->UpdateBuffer(g.stats, 0, 16, zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    (state_foreign(), ctx)->SetPipelineState(g.pso);
    const auto set = [](const char* name, IDeviceObject* o) {
        if (IShaderResourceVariable* v = g.srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(o);
    };
    set("g_lights", g.lights->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_grid", g.grid->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    set("g_idx", g.idx->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    set("g_stats", g.stats->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    (state_foreign(), ctx)->CommitShaderResources(g.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{grid.nx, grid.ny, grid.nz});
    if (slot >= 0)
    {
        (state_foreign(), ctx)->CopyBuffer(g.grid, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g.rb[slot], 0, kGridBytes,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        (state_foreign(), ctx)->CopyBuffer(g.stats, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g.rb[slot], kGridBytes, 4,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        g.tag[slot] = tag;
        g.age[slot] = 0;
    }
    invalidate_state(ctx);
    ctx->EndDebugGroup();
    return true;
}

bool ng_cluster_shade(const NgShadeInputs& in, const NgClusterGrid& grid, unsigned light_count)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || api_d3d11() || !g.ok || !light_count)
        return false;
    if (!g.shade_tried)
    {
        g.shade_tried = true;
        g.shade_ok = create_shade(dev);
        Msg("%s ng: clustered light pass %s", g.shade_ok ? "*" : "!", g.shade_ok ? "ready" : "failed");
    }
    if (!g.shade_ok)
        return false;
    ITexture* pos = in.position ? reg->find(in.position) : nullptr;
    ITexture* nrm = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* col = in.color ? reg->find(in.color) : nullptr;
    ITexture* acc = in.accum ? reg->find(in.accum) : nullptr;
    ITexture* mat = in.material ? reg->find(in.material) : nullptr;
    if (!pos || !nrm || !col || !acc || !mat)
        return false;
    ITextureView* acc_uav = acc->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS);
    if (!acc_uav) // накопитель создан без UAV (rt_Accumulator, CRT::CreateUAV)
        return false;
    const TextureDesc& pd = pos->GetDesc();
    {
        void* p = nullptr;
        ctx->MapBuffer(g.shade_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        float c[4 * 12] = {};
        c[0] = grid.znear; c[1] = grid.zscale; c[2] = grid.zbias;
        c[4] = grid.tan_x; c[5] = grid.tan_y; c[6] = float(pd.Width); c[7] = float(pd.Height);
        std::uint32_t n[4] = {light_count, grid.nx, grid.ny, grid.nz};
        std::memcpy(c + 8, n, 16);
        std::memcpy(c + 12, in.pos_decomp, 16);
        std::memcpy(c + 16, in.pbr, 16);
        std::memcpy(c + 20, in.pbr2, 16);
        std::memcpy(c + 24, in.wet, 16);
        std::memcpy(c + 28, in.foliage, 16);
        std::memcpy(c + 32, in.foliage2, 16);
        std::memcpy(c + 36, in.skin, 16);
        std::memcpy(c + 40, in.skin2, 16);
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g.shade_cb, MAP_WRITE);
    }
    ctx->BeginDebugGroup("ng_clustered_light");
    invalidate_state(ctx);
    (state_foreign(), ctx)->SetPipelineState(g.shade_pso);
    const auto set = [](const char* name, IDeviceObject* o) {
        if (IShaderResourceVariable* v = g.shade_srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(o);
    };
    set("g_pos", pos->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_nrm", nrm->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_col", col->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_mat", mat->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    for (unsigned i = 0; i < 8; ++i)
    {
        ITexture* lt = in.lmap[i] ? reg->find(in.lmap[i]) : nullptr; // пустой слот - любая текстура-заглушка (не читается)
        char nm[8] = {'g', '_', 'l', 'm', char('0' + i), 0};
        set(nm, (lt ? lt : col)->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    set("g_lights", g.lights->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_grid", g.grid->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_idx", g.idx->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_acc", acc_uav);
    (state_foreign(), ctx)->CommitShaderResources(g.shade_srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(pd.Width + 7) / 8, (pd.Height + 7) / 8, 1});
    invalidate_state(ctx);
    ctx->EndDebugGroup();
    return true;
}

void ng_cluster_release()
{
    g = State{};
}
} // namespace xray::render::dg
