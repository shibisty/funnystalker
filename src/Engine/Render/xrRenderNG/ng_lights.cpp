#include "stdafx.h"
// net1375 (NG2a): сбор ламп кадра и эталонная раскладка по кластерам. См. ng_lights.h.
#include "Engine/Render/xrRenderNG/ng_lights.h"
#include "Engine/Render/xrRenderNG/ng_frame_graph.h"
#include "Engine/Render/xrRender/light.h"
#include "Engine/Render/xrRenderNG/ng_cluster_gpu.h"
#include "Engine/Render/xrRender/pipeline/r4_rendertarget.h"
#include "Engine/xrEngine/api/engine/IRenderable.h"
#include "Engine/xrEngine/api/render/RenderVisual.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include <map>
#include <algorithm>

namespace xray::render::RENDER_NAMESPACE
{
void ng_light_constants(float c[7][4], float pd[4]); // r2.cpp (те же значения, что у binder-ов DG)
}

namespace xray::render::RENDER_NAMESPACE::ng
{
int ps_ng_cluster_debug = 0;
int ps_ng_pipeline = 0;
int ps_ng_light_stress = 0;
int ps_ng_light_stress_spot = 0;
int ps_ng_light_stress_shadow = 0;
int ps_ng_shadow_cache = 2; // net1401: по умолчанию кэш статического слоя включён

namespace
{
xr_vector<NgLight> g_lights;

void add(const light* L, u32 flags)
{
    if (!L || !L->flags.bActive)
        return;
    NgLight n{};
    n.pos = L->position;
    n.range = L->range;
    n.dir = L->direction;
    n.cone_half = L->cone * 0.5f;
    n.intensity = _max(_max(L->color.r, L->color.g), L->color.b) * L->color.a;
    n.flags = flags | (L->flags.type == IRender_Light::SPOT ? NGL_SPOT : NGL_POINT);
    if (L->flags.bShadow)
        n.flags |= NGL_SHADOW;
    g_lights.push_back(n);
}

void add_package(const light_Package& P, u32 extra)
{
    for (const light* L : P.v_point)
        add(L, extra);
    for (const light* L : P.v_spot)
        add(L, extra);
    for (const light* L : P.v_shadowed)
        add(L, extra);
}

struct Grid
{
    float znear, zscale, zbias, tan_x, tan_y;
};

Grid make_grid()
{
    Grid g;
    g.znear = VIEWPORT_NEAR;
    const float zfar = _max(RHost().Environment().Descriptor().far_plane, g.znear * 2.f);
    g.zscale = float(CLUSTER_Z) / logf(zfar / g.znear);
    g.zbias = -logf(g.znear) * g.zscale;
    g.tan_y = tanf(deg2rad(RHost().View().fFOV) * 0.5f);
    g.tan_x = g.tan_y / RHost().View().fASPECT; // fASPECT = высота/ширина (как HorzTan в pos_decompression_params у DG)
    return g;
}

// AABB кластера (view-пространство X-Ray: x вправо, y вверх, z вперёд) - по Spartan cluster_view_space_aabb
void cluster_aabb(const Grid& g, u32 cx, u32 cy, u32 cz, Fvector& mn, Fvector& mx)
{
    const float inv = 1.f / g.zscale;
    const float zn = _max(expf((float(cz) - g.zbias) * inv), g.znear);
    const float zf = expf((float(cz) + 1.f - g.zbias) * inv);
    const float x0 = (float(cx) / CLUSTER_X * 2.f - 1.f) * g.tan_x, x1 = (float(cx + 1) / CLUSTER_X * 2.f - 1.f) * g.tan_x;
    const float y0 = (1.f - float(cy + 1) / CLUSTER_Y * 2.f) * g.tan_y, y1 = (1.f - float(cy) / CLUSTER_Y * 2.f) * g.tan_y;
    mn.set(_min(_min(x0 * zn, x0 * zf), _min(x1 * zn, x1 * zf)), _min(_min(y0 * zn, y0 * zf), _min(y1 * zn, y1 * zf)), zn);
    mx.set(_max(_max(x0 * zn, x0 * zf), _max(x1 * zn, x1 * zf)), _max(_max(y0 * zn, y0 * zf), _max(y1 * zn, y1 * zf)), zf);
}

bool sphere_aabb(const Fvector& c, float r, const Fvector& mn, const Fvector& mx)
{
    const Fvector q = {_max(mn.x, _min(c.x, mx.x)), _max(mn.y, _min(c.y, mx.y)), _max(mn.z, _min(c.z, mx.z))};
    Fvector d = {c.x - q.x, c.y - q.y, c.z - q.z};
    return d.x * d.x + d.y * d.y + d.z * d.z <= r * r;
}

// конус против сферы (Real-Time Rendering, 4-е изд., гл. 22) - по Spartan cone_intersects_sphere
bool cone_sphere(const Fvector& apex, const Fvector& dir, float range, float cos_h, float sin_h, const Fvector& c, float r)
{
    const Fvector v = {c.x - apex.x, c.y - apex.y, c.z - apex.z};
    const float axial = v.x * dir.x + v.y * dir.y + v.z * dir.z;
    if (axial - r > range || axial + r < 0.f)
        return false;
    const float perp = sqrtf(_max(0.f, v.x * v.x + v.y * v.y + v.z * v.z - axial * axial));
    return cos_h * perp - sin_h * axial <= r;
}

bool light_hits(const NgLight& l, const Fvector& pos_v, const Fvector& dir_v, const Fvector& mn, const Fvector& mx)
{
    if (!sphere_aabb(pos_v, l.range, mn, mx))
        return false;
    if (!(l.flags & NGL_SPOT))
        return true;
    const Fvector c = {(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f};
    const Fvector e = {mx.x - mn.x, mx.y - mn.y, mx.z - mn.z};
    const float rad = 0.5f * sqrtf(e.x * e.x + e.y * e.y + e.z * e.z);
    const float a = _max(l.cone_half, 1e-3f);
    return cone_sphere(pos_v, dir_v, l.range, cosf(a), sinf(a), c, rad);
}

// счётчики ламп по кластерам на ЦП (эталон); pv/dv - лампы в view-пространстве
void cpu_counts(const Grid& g, const xr_vector<Fvector>& pv, const xr_vector<Fvector>& dv, xr_vector<u32>& counts)
{
    counts.assign(CLUSTER_X * CLUSTER_Y * CLUSTER_Z, 0);
    for (u32 z = 0; z < CLUSTER_Z; ++z)
        for (u32 y = 0; y < CLUSTER_Y; ++y)
            for (u32 x = 0; x < CLUSTER_X; ++x)
            {
                Fvector mn, mx;
                cluster_aabb(g, x, y, z, mn, mx);
                u32 n = 0;
                for (size_t i = 0; i < g_lights.size(); ++i)
                    if (g_lights[i].intensity > 0.f && light_hits(g_lights[i], pv[i], dv[i], mn, mx))
                        ++n;
                counts[x + y * CLUSTER_X + z * CLUSTER_X * CLUSTER_Y] = _min(n, CLUSTER_MAX_LIGHTS);
            }
}

std::map<u32, xr_vector<u32>> g_cpu_by_tag; // кадр -> эталонные счётчики (ждут ответа GPU)

void debug_assign()
{
    if (ps_ng_cluster_debug <= 0)
    {
        g_cpu_by_tag.clear();
        return;
    }
    const u32 frame = RHost().Frame().dwFrame;
    const Grid g = make_grid();
    const Fmatrix& V = RHost().View().mView;
    xr_vector<Fvector> pv(g_lights.size()), dv(g_lights.size());
    for (size_t i = 0; i < g_lights.size(); ++i)
    {
        V.transform_tiny(pv[i], g_lights[i].pos);
        V.transform_dir(dv[i], g_lights[i].dir);
        dv[i].normalize_safe();
    }
    xr_vector<u32> counts;
    const bool gpu_only = ps_ng_cluster_debug >= 3; // net1377: только GPU-проход, без эталона и чтения - замер цены
    if (!gpu_only)
        cpu_counts(g, pv, dv, counts);

    static u32 last_frame = 0;
    if (!gpu_only && frame - last_frame >= 60)
    {
        last_frame = frame;
        u32 nonempty = 0, maxc = 0;
        u64 sum = 0;
        for (u32 n : counts)
        {
            nonempty += n ? 1 : 0;
            maxc = _max(maxc, n);
            sum += n;
        }
        const u32 total = CLUSTER_X * CLUSTER_Y * CLUSTER_Z;
        Msg("* ng clusters (CPU reference): grid %ux%ux%u, lights %u | non-empty %u/%u, avg %.2f/cluster, max %u (cap %u)", CLUSTER_X,
            CLUSTER_Y, CLUSTER_Z, u32(g_lights.size()), nonempty, total, float(sum) / total, maxc, CLUSTER_MAX_LIGHTS);
    }
    if (ps_ng_cluster_debug < 2 || ps_ng_pipeline > 0) // pipeline сам занимает списки кластеров
        return;

    // GPU: те же лампы, сверка по счётчикам кластера с задержкой кадров
    xr_vector<dg::NgClusterLight> gl(g_lights.size());
    for (size_t i = 0; i < g_lights.size(); ++i)
    {
        const NgLight& l = g_lights[i];
        dg::NgClusterLight& o = gl[i];
        o = {};
        o.pos[0] = pv[i].x; o.pos[1] = pv[i].y; o.pos[2] = pv[i].z;
        o.range = l.range;
        o.dir[0] = dv[i].x; o.dir[1] = dv[i].y; o.dir[2] = dv[i].z;
        o.cone_half = (l.flags & NGL_SPOT) ? l.cone_half : -1.f;
        o.flags = float(l.flags);
        o.intensity = l.intensity;
    }
    dg::NgClusterGrid grid{g.znear, g.zscale, g.zbias, g.tan_x, g.tan_y, CLUSTER_X, CLUSTER_Y, CLUSTER_Z, CLUSTER_MAX_LIGHTS};
    dg::NgClusterResult res;
    const u32 tag = gpu_only ? 0 : (frame ? frame : 1);
    const bool ok = dg::ng_cluster_assign(gl.data(), u32(gl.size()), grid, tag, res);
    static bool warned = false;
    if (!ok)
    {
        if (!warned)
            Msg("! ng clusters: GPU assign pass is not available (D3D11 or creation failed)");
        warned = true;
        return;
    }
    if (!gpu_only && g_cpu_by_tag.size() < 8)
        g_cpu_by_tag[tag] = counts;
    if (res.valid)
    {
        const auto it = g_cpu_by_tag.find(res.tag);
        if (it != g_cpu_by_tag.end())
        {
            u32 diff = 0, off_by_more = 0;
            for (size_t i = 0; i < it->second.size() && i < res.counts.size(); ++i)
            {
                const u32 a = it->second[i], b = res.counts[i] & 0xFFFFu;
                diff += a != b;
                off_by_more += (a > b ? a - b : b - a) > 1;
            }
            static u32 last_cmp = 0;
            if (frame - last_cmp >= 60)
            {
                last_cmp = frame;
                Msg("* ng clusters check (GPU vs CPU, frame %u): %u/%u clusters differ (%u by more than 1), GPU overflow %u", res.tag, diff,
                    u32(it->second.size()), off_by_more, res.overflow);
            }
            g_cpu_by_tag.erase(it);
        }
        // старые метки, ответа на которые не будет
        for (auto i = g_cpu_by_tag.begin(); i != g_cpu_by_tag.end();)
            i = (i->first + 16 < frame) ? g_cpu_by_tag.erase(i) : std::next(i);
    }
}

bool enabled() { return ps_ng_cluster_debug > 0; }
void run() { gather_lights(); }
const Node k_lights_node = {{"ng_light_list", {"light_vis_q"}, {"light_list"}, {}}, "rp_light_vis", &enabled, &run};

// ---- NG3a: кластерное освещение точечных ламп без тени (ng_pipeline 1) ---------------------------------------------
u32 g_pl_count = 0; // допустимых ламп в этом кадре (в списке кластеров на GPU)
u32 g_pl_frame = u32(-1);

// 1 - всегда; 2 - только в кадре Б r__step_pair (кадр А - объёмы DG): сверка картинки
bool pl_enabled() { return ps_ng_pipeline == 1 || (ps_ng_pipeline == 2 && RImplementation.step_pair_active() && RImplementation.step_variant() == 1); }

// Допустимая лампа: точечная, не в ожидании OCCQ (LP_normal), без тени и проективной текстуры, без отражённого света (render_indirect);
// остальные рисует DG объёмами как раньше
bool eligible(const light* L)
{
    return L && L->flags.bActive && L->flags.type == IRender_Light::POINT && !L->shadow_now() && !L->s_point && L->indirect.empty() &&
        L->vis.visible && !L->flags.bHudMode;
}

// NG3a-4: spot без тени - допустим так же, как точечный, но с проективной текстурой конуса (accum_spot_unshadowed: m_shadow = m_lmap)
bool eligible_spot(const light* L)
{
    return L && L->flags.bActive && L->flags.type == IRender_Light::SPOT && !L->shadow_now() && L->indirect.empty() && L->vis.visible &&
        !L->flags.bHudMode;
}

// текстуры конусов кадра: до 8 разных (имя лампы или lights\lights_spot01 по умолчанию - как s_accum_spot у DG); больше - лампа остаётся на DG
xr_vector<ref_texture> g_lmap_tex;
xr_vector<shared_str> g_lmap_name;

int lmap_index(const light* L)
{
    shared_str name = L->m_texture_name;
    if (!name.size())
        name = "lights\\lights_spot01";
    for (size_t i = 0; i < g_lmap_name.size(); ++i)
        if (g_lmap_name[i] == name)
            return int(i);
    if (g_lmap_name.size() >= 8)
        return -1;
    ref_texture t(RImplementation.Resources->_CreateTexture(name.c_str()));
    if (!t)
        return -1;
    if (!t->flags.bLoaded)
        t->Load(); // объёмы DG, грузившие текстуру при первом рисовании, исчезают - грузим сами
    g_lmap_tex.push_back(t);
    g_lmap_name.push_back(name);
    return int(g_lmap_name.size()) - 1;
}

// m_Lmap DG (r3_rendertarget_accum_spot.cpp): view камеры -> мир -> вид лампы -> проекция лампы + texel adjust (view_dim 1)
void spot_lmap(light* L, float out[12])
{
    RImplementation.LR.compute_xf_spot(L);
    const float smapsize = float(RImplementation.o.smapsize);
    const float fTexelOffs = 0.5f / smapsize;
    const float fRange = 1.f * ps_r2_ls_depth_scale;
    const float fBias = ps_r2_ls_depth_bias;
    Fmatrix adj = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, fRange, 0.0f, 0.5f + fTexelOffs, 0.5f + fTexelOffs, fBias, 1.0f};
    Fmatrix xp;
    xp.mul(adj, L->X.S.project);
    Fmatrix m;
    m.mul(L->X.S.view, RHost().View().mInvView);
    m.mulA_44(xp);
    const float r[12] = {m._11, m._21, m._31, m._41, m._12, m._22, m._32, m._42, m._14, m._24, m._34, m._44};
    std::memcpy(out, r, sizeof(r));
}

// после rp_light_vis: собрать допустимые лампы, убрать их из очереди DG (rp_lights), назначить кластерам на GPU
void pl_build()
{
    g_pl_count = 0;
    g_pl_frame = RHost().Frame().dwFrame;
    auto& list = RImplementation.LP_normal.v_point;
    auto& list_s = RImplementation.LP_normal.v_spot;
    const Fmatrix& V = RHost().View().mView;
    xr_vector< ::xray::render::dg::NgClusterLight> gl;
    xr_vector<const light*> sel;
    const auto fill = [&](light* L, bool spot) {
        ::xray::render::dg::NgClusterLight o{};
        Fvector pv;
        V.transform_tiny(pv, L->position);
        const float R = L->range * 0.95f; // как L_R у DG
        o.pos[0] = pv.x; o.pos[1] = pv.y; o.pos[2] = pv.z;
        o.range = R;
        Fvector clr = {L->color.r, L->color.g, L->color.b};
        if (spot)
        {
            clr.mul(L->get_LOD()); // как accum_spot
            Fvector d;
            V.transform_dir(d, L->direction);
            d.normalize();
            o.dir[0] = d.x; o.dir[1] = d.y; o.dir[2] = d.z;
            o.cone_half = L->cone * 0.5f;
            o.flags = float(NGL_SPOT);
            spot_lmap(L, o.lmap);
        }
        else
        {
            o.cone_half = -1.f;
            o.flags = float(NGL_POINT);
        }
        o.intensity = _max(_max(clr.x, clr.y), clr.z);
        o.invr2 = 1.f / (R * R);
        o.spec = u_diffuse2s(clr);
        o.color[0] = clr.x; o.color[1] = clr.y; o.color[2] = clr.z; o.color[3] = 0.f;
        return o;
    };
    for (light* L : list)
    {
        if (!eligible(L) || gl.size() >= 512)
            continue;
        gl.push_back(fill(L, false));
        sel.push_back(L);
    }
    for (light* L : list_s)
    {
        if (!eligible_spot(L) || gl.size() >= 512)
            continue;
        const int ti = lmap_index(L);
        if (ti < 0)
            continue;
        auto o = fill(L, true);
        o.tex = float(ti);
        gl.push_back(o);
        sel.push_back(L);
    }
    if (RImplementation.step_pair_active())
    {
        const Grid gd = make_grid();
        for (size_t i = 0; i < gl.size(); ++i)
        {
            const auto& o = gl[i];
            const float zz = _max(o.pos[2], 0.001f);
            Msg("~ ng light[%u]: view=(%.1f %.1f %.1f) R=%.1f uv=(%.2f %.2f) color=(%.2f %.2f %.2f)", u32(i), o.pos[0], o.pos[1], o.pos[2], o.range,
                0.5f + 0.5f * o.pos[0] / (zz * gd.tan_x), 0.5f - 0.5f * o.pos[1] / (zz * gd.tan_y), o.color[0], o.color[1], o.color[2]);
        }
    }
    if (gl.empty())
        return;
    const Grid g = make_grid();
    ::xray::render::dg::NgClusterGrid grid{g.znear, g.zscale, g.zbias, g.tan_x, g.tan_y, CLUSTER_X, CLUSTER_Y, CLUSTER_Z, CLUSTER_MAX_LIGHTS};
    ::xray::render::dg::NgClusterResult res;
    if (!::xray::render::dg::ng_cluster_assign(gl.data(), u32(gl.size()), grid, 0, res))
    {
        static bool warned = false;
        if (!warned)
            Msg("! ng pipeline: cluster assign is not available - lights stay on DG volumes");
        warned = true;
        return; // лампы остаются в очереди DG
    }
    // назначение принято - убрать эти лампы из очереди DG (rp_lights)
    const auto taken = [&](const light* L) { return std::find(sel.begin(), sel.end(), L) != sel.end(); };
    list.erase(std::remove_if(list.begin(), list.end(), taken), list.end());
    list_s.erase(std::remove_if(list_s.begin(), list_s.end(), taken), list_s.end());
    g_pl_count = u32(gl.size());
}

// после rp_lights: освещение по спискам кластеров, прибавка к накопителю
void pl_shade()
{
    if (g_pl_frame != RHost().Frame().dwFrame || !g_pl_count)
        return;
    auto* T = RImplementation.Target;
    ::xray::render::dg::NgShadeInputs in;
    in.position = T->rt_Position->pSurface;
    in.normal = T->rt_Normal->pSurface;
    in.color = T->rt_Color->pSurface;
    in.accum = T->rt_Accumulator->pSurface;
    in.material = T->t_material->surface_get();
    for (size_t i = 0; i < g_lmap_tex.size() && i < 8; ++i)
        in.lmap[i] = g_lmap_tex[i]->surface_get(); // текстура ещё может быть заглушкой асинхронной загрузки - заменится сама
    float c[7][4];
    ng_light_constants(c, in.pos_decomp);
    std::memcpy(in.pbr, c[0], 16); std::memcpy(in.pbr2, c[1], 16); std::memcpy(in.wet, c[2], 16);
    std::memcpy(in.foliage, c[3], 16); std::memcpy(in.foliage2, c[4], 16); std::memcpy(in.skin, c[5], 16); std::memcpy(in.skin2, c[6], 16);
    const Grid g = make_grid();
    ::xray::render::dg::NgClusterGrid grid{g.znear, g.zscale, g.zbias, g.tan_x, g.tan_y, CLUSTER_X, CLUSTER_Y, CLUSTER_Z, CLUSTER_MAX_LIGHTS};
    if (!::xray::render::dg::ng_cluster_shade(in, grid, g_pl_count))
    {
        static bool warned = false;
        if (!warned)
            Msg("! ng pipeline: clustered light pass failed (accumulator without UAV or shader error) - %u lights are not lit", g_pl_count);
        warned = true;
    }
    static u32 last = 0;
    const u32 frame = RHost().Frame().dwFrame;
    if (frame - last >= 120)
    {
        last = frame;
        Msg("* ng pipeline: %u point+spot lights without shadow lit through clusters (removed from DG volume pass)", g_pl_count);
    }
}

// net1384: стенд цены света - N настоящих точечных ламп (без тени, без проективной текстуры) перед камерой кадра, где
// выставлена консоль; DG и NG видят те же лампы (DG - объёмами, NG при `ng_pipeline 1` - кластерами). Лампы - ref_light,
// живут до `ng_light_stress 0`, смены уровня (ClearEnv) или выхода; перед выходом с уровня выставьте 0
xr_vector<ref_light> g_stress;
int g_stress_n = 0;
int g_stress_spot = 0;
int g_stress_shadow = 0;

bool stress_changed() { return ps_ng_light_stress != g_stress_n || (g_stress_n > 0 && (ps_ng_light_stress_spot != g_stress_spot || ps_ng_light_stress_shadow != g_stress_shadow)); }

void stress_sync()
{
    for (auto& l : g_stress)
    {
        if (l)
            l->set_active(false);
        l.destroy();
    }
    g_stress.clear();
    g_stress_n = ps_ng_light_stress;
    g_stress_spot = ps_ng_light_stress_spot;
    g_stress_shadow = g_stress_spot ? ps_ng_light_stress_shadow : 0; // тень - только у прожекторов
    if (g_stress_n <= 0)
    {
        Msg("* ng light stress: off");
        return;
    }
    Fmatrix inv;
    inv.invert(RHost().View().mView);
    const Grid g = make_grid();
    u32 seed = 0x9E3779B9u;
    const auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) * (1.f / 16777216.f); };
    for (int i = 0; i < g_stress_n; ++i)
    {
        const float z = 4.f + rnd() * 36.f; // 4..40 м вперёд
        const float x = (rnd() * 2.f - 1.f) * 0.9f * z * g.tan_x;
        const float y = (rnd() * 2.f - 1.f) * 0.9f * z * g.tan_y;
        Fvector p = inv.c;
        p.mad(inv.i, x).mad(inv.j, y).mad(inv.k, z);
        ref_light l;
        l = RImplementation.light_create();
        if (!l)
            continue;
        l->set_type(g_stress_spot ? IRender_Light::SPOT : IRender_Light::POINT);
        l->set_shadow(g_stress_shadow != 0);
        l->set_position(p);
        if (g_stress_spot) // прожектор: вперёд и вниз с разбросом, конус 50-80 град, текстура по умолчанию (lights_spot01)
        {
            Fvector d = inv.k;
            d.mad(inv.j, -0.5f - 0.3f * rnd()).mad(inv.i, (rnd() * 2.f - 1.f) * 0.4f);
            d.normalize();
            l->set_rotation(d, inv.i);
            l->set_cone(deg2rad(50.f + rnd() * 30.f));
            l->set_range(6.f + rnd() * 4.f);
        }
        else
            l->set_range(4.f + rnd() * 4.f); // 4..8 м, как лампы Затона (R 2.8-5.7)
        const float w = 0.5f + rnd() * 0.5f;
        l->set_color(w, w * (0.6f + 0.4f * rnd()), w * (0.3f + 0.5f * rnd()));
        l->set_active(true);
        g_stress.push_back(l);
    }
    Msg("* ng light stress: %zu %s lights in front of the camera", g_stress.size(), g_stress_shadow ? "shadowed spot" : (g_stress_spot ? "spot" : "point"));
}

const Node k_stress_node = {{"ng_light_stress", {}, {}, {}}, "rp_cull_init", &stress_changed, &stress_sync};

// net1385: диагностика пары r__step_pair - списки ламп перед rp_lights в кадрах П/повтор/А/Б (кадр А с нулевым светом при ng_light_stress)
bool pair_diag_enabled() { return RImplementation.step_pair_active(); }
void pair_diag()
{
    auto& n = RImplementation.LP_normal;
    auto& p = RImplementation.LP_pending;
    // net1387: видимость ламп на время пары - заморожена. DG перед рисованием зовёт light::vis_update() и читает запрос
    // occq: в повторах (frame_hold) результаты запросов то приходят нулевыми у всех ламп сразу, то нет - кадр А выходил
    // без света, кадр Б (NG берёт vis.visible как есть) со светом. Все лампы очередей - видимы, запрос не ждётся
    u32 forced = 0, was_invisible = 0;
    const auto freeze = [&](xr_vector<light*>& v) {
        for (light* L : v)
        {
            if (!L)
                continue;
            if (L->vis.pending)
            {
                RImplementation.occq_get(L->vis.query_id); // результат не нужен, но запрос надо вернуть в пул (ждёт GPU - только в кадрах пары)
                ++forced;
            }
            was_invisible += L->vis.visible ? 0u : 1u;
            L->vis.pending = false;
            L->vis.visible = true;
        }
    };
    freeze(n.v_point); freeze(n.v_spot); freeze(p.v_point); freeze(p.v_spot);
    Msg("* ng pair diag: variant %u frame %u | LP_normal point %zu spot %zu | LP_pending point %zu spot %zu | stress %zu | pending %u, invisible %u -> forced visible",
        RImplementation.step_variant(), RHost().Frame().dwFrame, n.v_point.size(), n.v_spot.size(), p.v_point.size(), p.v_spot.size(), g_stress.size(), forced, was_invisible);
}
const Node k_pair_diag_node = {{"ng_pair_diag", {"light_vis_q"}, {}, {}}, "rp_light_vis", &pair_diag_enabled, &pair_diag};

const Node k_build_node = {{"ng_cluster_build", {"light_vis_q"}, {"cluster_grid"}, {}}, "rp_light_vis", &pl_enabled, &pl_build};
const Node k_shade_node = {{"ng_clustered_light", {"cluster_grid", "zbuffer", "gbuf", "view_z"}, {"accum"}, {"accum"}}, "rp_lights", &pl_enabled, &pl_shade};
} // namespace

void register_light_nodes()
{
    register_node(&k_stress_node);
    register_node(&k_pair_diag_node);
    register_node(&k_lights_node);
    register_node(&k_build_node);
    register_node(&k_shade_node);
}


void gather_lights()
{
    g_lights.clear();
    add_package(RImplementation.LP_normal, 0);
    add_package(RImplementation.LP_pending, NGL_PENDING);
    debug_assign();
}

const xr_vector<NgLight>& lights() { return g_lights; }
// net1395 (NG4a-1): сухой прогон кэша карт теней ламп. Для каждой затенённой лампы кадра: ключ (положение, направление, конус,
// дальность, размер карты) тот же, что в прошлом кадре, и в её сфере не двигался и не появился ни один рисуемый объект
// (STYPE_RENDERABLE: положение сферы сравнивается с прошлым кадром) - тогда карту можно было бы не рисовать. Рисование не меняется.
namespace
{
struct ShadowKey
{
    Fvector pos, dir;
    float cone, range;
    u32 size;
};
xr_unordered_map<const light*, ShadowKey> g_sc_keys;
xr_unordered_map<const ISpatial*, Fvector> g_sc_obj; // положение рисуемых объектов в прошлый раз, когда лампа их видела
struct ShadowCacheStats
{
    u32 frames{}, lamps{}, statics{}, key_same{}, mover{}, hit{}, objs{};
    u32 last_log{};
};
ShadowCacheStats g_sc;
} // namespace

void shadow_cache_probe(const light_Package& LP)
{
    if (!ps_ng_shadow_cache)
        return;
    const u32 frame = RHost().Frame().dwFrame;
    ++g_sc.frames;
    xr_vector<ISpatial*> near_obj;
    xr_unordered_map<const ISpatial*, Fvector> seen; // положения этого кадра у объектов, замеченных любой лампой
    for (const light* L : LP.v_shadowed)
    {
        ++g_sc.lamps;
        if (L->flags.bStatic)
            ++g_sc.statics;
        const ShadowKey now{L->position, L->direction, L->cone, L->range, u32(L->X.S.size)};
        bool same = false;
        const auto it = g_sc_keys.find(L);
        if (it != g_sc_keys.end())
        {
            const ShadowKey& k = it->second;
            same = k.pos.similar(now.pos, 0.001f) && k.dir.similar(now.dir, 0.0005f) && _abs(k.cone - now.cone) < 1e-4f &&
                _abs(k.range - now.range) < 1e-3f && k.size == now.size;
        }
        g_sc_keys[L] = now;
        if (same)
            ++g_sc.key_same;
        near_obj.clear();
        RHost().SpatialSpace().q_sphere(near_obj, 0, STYPE_RENDERABLE, L->position, L->range);
        bool mover = false;
        for (const ISpatial* sp : near_obj)
        {
            const Fvector p = const_cast<ISpatial*>(sp)->GetSpatialData().sphere.P;
            seen[sp] = p;
            const auto o = g_sc_obj.find(sp);
            if (o == g_sc_obj.end() || !o->second.similar(p, 0.01f))
                mover = true;
        }
        g_sc.objs += u32(near_obj.size());
        if (mover)
            ++g_sc.mover;
        if (same && !mover)
            ++g_sc.hit;
    }
    for (const auto& [sp, p] : seen)
        g_sc_obj[sp] = p;
    if (g_sc_obj.size() > 8192 || g_sc_keys.size() > 1024) // забытые объекты и лампы
    {
        g_sc_obj.clear();
        g_sc_keys.clear();
    }
    if (frame - g_sc.last_log >= 120 && g_sc.frames)
    {
        g_sc.last_log = frame;
        const float f = 1.f / float(g_sc.frames);
        Msg("* ng shadow cache (dry run, %u frames): shadowed lamps %.1f/frame (static %.1f) | same key %.1f | dynamic object moved or appeared in sphere %.1f | would hit %.1f (%.0f%%) | renderables near lamps %.1f",
            g_sc.frames, g_sc.lamps * f, g_sc.statics * f, g_sc.key_same * f, g_sc.mover * f, g_sc.hit * f,
            g_sc.lamps ? 100.f * g_sc.hit / g_sc.lamps : 0.f, g_sc.objs * f);
        g_sc.frames = g_sc.lamps = g_sc.statics = g_sc.key_same = g_sc.mover = g_sc.hit = g_sc.objs = 0;
    }
}

// net1397/1398 (NG4a-2/3): кэш СТАТИЧЕСКОГО слоя карт теней ламп. Единица кэша - группа ламп одной карты (smap_ID: весь слой 0
// атласа, глубина копируется только целым подресурсом). В кэше - карта только со статикой (корзины GD4, деревья GD5/FP4);
// подвижное рисуется каждый кадр поверх (render_lights, часть 2). Группа совпадает, если те же лампы с тем же ключом (положение,
// направление, конус, дальность, размер, место в атласе) - сцена и движущиеся объекты в ключ не входят. Кладём в кэш группу, не
// менявшуюся с прошлого кадра (иначе копия каждый кадр).
// Что не учтено: качание деревьев GD5/FP4 в тени лампы (застывает в слое)
namespace
{
constexpr u32 kCacheSlots = 8;
struct CacheEntry
{
    u64 hash{};
    u32 last_used{};
    bool valid{};
};
CacheEntry g_cache[kCacheSlots];
xr_unordered_map<u32, u64> g_cache_prev; // smap_ID -> хеш группы в прошлый раз (стоит ли группа на месте)
struct CacheStats
{
    u32 groups{}, hits{}, captures{}, lamps_hit{}, lamps_all{};
    u32 last_log{};
};
CacheStats g_cs;

u64 fnv(u64 h, const void* p, size_t n)
{
    const u8* b = static_cast<const u8*>(p);
    for (size_t i = 0; i < n; ++i)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
int q(float v, float s) { return int(v * s + (v >= 0.f ? 0.5f : -0.5f)); }

u64 batch_hash(const xr_vector<light*>& batch)
{
    u64 h = 1469598103934665603ull;
    for (const light* L : batch)
    {
        const int k[12] = {q(L->position.x, 1000.f), q(L->position.y, 1000.f), q(L->position.z, 1000.f), q(L->direction.x, 2000.f),
            q(L->direction.y, 2000.f), q(L->direction.z, 2000.f), q(L->cone, 10000.f), q(L->range, 1000.f), int(L->X.S.size),
            int(L->X.S.posX), int(L->X.S.posY), int(L->flags.type)};
        h = fnv(h, &L, sizeof(L));
        h = fnv(h, k, sizeof(k));
    }
    return h;
}
} // namespace

namespace
{
int cache_find(u64 h)
{
    for (u32 i = 0; i < kCacheSlots; ++i)
        if (g_cache[i].valid && g_cache[i].hash == h)
            return int(i);
    return -1;
}
} // namespace

int shadow_cache_lookup(const xr_vector<light*>& batch)
{
    if (ps_ng_shadow_cache < 2 || batch.empty())
        return -1;
    ++g_cs.groups;
    g_cs.lamps_all += u32(batch.size());
    const u64 h = batch_hash(batch);
    const int i = cache_find(h);
    if (i < 0)
        return -1;
    // режим 3 (сверка картинки парой кадров): кэш заполняется всегда, но берётся только в кадре Б пары (вариант 1)
    if (ps_ng_shadow_cache == 3 && RImplementation.step_variant() != 1)
        return -1;
    g_cache[i].last_used = RHost().Frame().dwFrame;
    ++g_cs.hits;
    g_cs.lamps_hit += u32(batch.size());
    return i;
}

bool shadow_cache_capture_wanted(const xr_vector<light*>& batch)
{
    if (ps_ng_shadow_cache < 2 || batch.empty())
        return false;
    const u64 h = batch_hash(batch);
    if (cache_find(h) >= 0) // уже в кэше (режим 3: кадр А пары рисует всё сам)
        return false;
    // net1400: режим 3 - кадр А (вариант 0) захватывает любую группу сразу, чтобы кадр Б пары нашёл её в кэше
    if (ps_ng_shadow_cache == 3)
    {
        g_cache_prev[batch.front()->vis.smap_ID] = h;
        return RImplementation.step_variant() == 0;
    }
    const u32 id = batch.front()->vis.smap_ID;
    const auto it = g_cache_prev.find(id);
    const bool still = it != g_cache_prev.end() && it->second == h;
    g_cache_prev[id] = h;
    return still;
}

void shadow_cache_store(const xr_vector<light*>& batch)
{
    if (ps_ng_shadow_cache < 2 || batch.empty())
        return;
    const u64 h = batch_hash(batch);
    u32 slot = 0;
    for (u32 i = 0; i < kCacheSlots; ++i)
    {
        if (!g_cache[i].valid)
        {
            slot = i;
            break;
        }
        if (g_cache[i].last_used < g_cache[slot].last_used)
            slot = i;
    }
    RImplementation.smap_lamp_cache_copy(true, slot);
    g_cache[slot] = {h, RHost().Frame().dwFrame, true};
    ++g_cs.captures;
}

void shadow_cache_stats_frame()
{
    if (ps_ng_shadow_cache < 2)
        return;
    const u32 frame = RHost().Frame().dwFrame;
    if (frame - g_cs.last_log < 120)
        return;
    g_cs.last_log = frame;
    Msg("* ng shadow cache (static layer): groups %u | hits %u (lamps %u of %u) | captures %u", g_cs.groups, g_cs.hits,
        g_cs.lamps_hit, g_cs.lamps_all, g_cs.captures);
    g_cs = CacheStats{};
    g_cs.last_log = frame;
}

void stress_release()
{
    for (CacheEntry& e : g_cache) // net1397: кэш карт теней - смена уровня/окружения
        e.valid = false;
    g_cache_prev.clear();
    for (auto& l : g_stress)
    {
        if (l)
            l->set_active(false);
        l.destroy();
    }
    g_stress.clear();
    g_stress_n = 0;
    ps_ng_light_stress = 0;
    g_lmap_tex.clear(); // NG3a-4: текстуры конусов - до сноса менеджера ресурсов
    g_lmap_name.clear();
}
} // namespace xray::render::RENDER_NAMESPACE::ng
