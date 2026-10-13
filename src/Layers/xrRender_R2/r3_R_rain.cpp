#include "stdafx.h"

#include "r2_R_sun_support.h"

#include "Include/xrEngine/IRenderable.h"
#include "Layers/xrRender/FBasicVisual.h"
#ifdef XR_RENDER_DG
#include "Layers/xrRender/DetailManager.h" // net640: низ слоя тумана (dg_ground_low) - роса
#endif

#if defined(USE_DX11)
#include "DirectXMath.h"

using namespace DirectX;
#elif defined(USE_OGL)
namespace xray::render::RENDER_NAMESPACE
{
void XRMatrixOrthoOffCenterLH(Fmatrix* pout, float l, float r, float b, float t, float zn, float zf);
void XRMatrixInverse(Fmatrix* pout, float *pdeterminant, const Fmatrix& pm);
} // namespace xray::render::RENDER_NAMESPACE
#else
#   error No graphics API selected or enabled!
#endif

namespace xray::render::RENDER_NAMESPACE
{
const float tweak_rain_COP_initial_offs = 1200.f;
const float tweak_rain_ortho_xform_initial_offs = 1000.f; //. ?

//	Defined in r2_R_sun.cpp
Fvector3 wform(Fmatrix const& m, Fvector3 const& v);

//////////////////////////////////////////////////////////////////////////
// tables to calculate view-frustum bounds in world space
// note: D3D uses [0..1] range for Z
namespace rain
{
static Fvector3 corners[8] =
{
    {-1, -1, 0}, {-1, -1, +1},
    {-1, +1, +1}, {-1, +1, 0},
    {+1, +1, +1}, {+1, +1, 0},
    {+1, -1, +1}, {+1, -1, 0}
};
static int facetable[6][4] =
{
    {0, 3, 5, 7}, {1, 2, 3, 0},
    {6, 7, 5, 4}, {4, 2, 1, 6},
    {3, 2, 4, 5}, {1, 0, 7, 6},
};
}

#ifdef XR_RENDER_DG
// net614: мокрость и лужи копятся дождём и сохнут по погоде (время мира, с - видна перемотка). Плёнка: намокает за
// 10 мин игры при сильном дожде, сохнет за dg_wet_time ч на солнце (ночью и в пасмурно - втрое дольше, ветер
// ускоряет); лужи - наполняются за 40 мин, сохнут втрое дольше плёнки. Загрузка / время назад - по дождю сейчас
float g_dg_wet = 0.f, g_dg_puddle = 0.f, g_dg_rain_now = 0.f;
float g_dg_dew = 0.f, g_dg_frost = 0.f, g_dg_dew_base = 0.f; // net640
float g_dg_mist = 0.f; // net643
Fmatrix g_dg_rain_proj = Fidentity; // net624
bool g_dg_rain_valid = false;
namespace
{
double s_dg_wet_time = -1.0;
// net640: роса и иней. Воздух у точки росы (разрыв T - Td по Магнусу < 3 °C) или туман погоды - роса копится за
// dg_dew_time ч; солнце греет (высота x яркость) или воздух сух - сохнет (за ~45 мин на солнце). Ниже 1 °C - иней
// (до -1 °C - полностью). Локально - в шейдере мокрого: по высоте над низом слоя тумана (как плотность тумана)
float dg_dew_form()
{
    const auto& e = RHost().Environment().Descriptor();
    const float T = e.world_temperature_c;
    const float RH = std::clamp(e.world_humidity, 1.f, 100.f);
    const float g = std::log(RH / 100.f) + 17.62f * T / (243.12f + T);
    const float Td = 243.12f * g / (17.62f - g);
    const float near_dew = std::clamp((3.f - (T - Td)) / 3.f, 0.f, 1.f);
    // net642: туман погоды - только утром (солнце -5°..+20°): у ключей ЗП fog_density 0,9 и днём (лог 07.10 09:00) -
    // роса копилась весь день. Дождь - не роса (мокрое даёт дождь)
    const Fvector& from_sun = e.celestial ? e.sky_sun_dir : e.sun_dir;
    const float el = std::asin(std::clamp(-from_sun.y, -1.f, 1.f)) * 57.2958f;
    // net650: утро - до 25° (дымка в низинах держится 2-3 ч после восхода; было до 20°)
    const float morning = std::clamp((el + 5.f) / 5.f, 0.f, 1.f) * std::clamp((25.f - el) / 10.f, 0.f, 1.f);
    const float fog = std::clamp((e.fog_density - 0.3f) / 0.4f, 0.f, 1.f) * morning;
    const float dry_air = 1.f - std::clamp(e.rain_density * 4.f, 0.f, 1.f);
    return std::max(near_dew, fog) * dry_air;
}
float dg_dew_warm()
{
    const auto& e = RHost().Environment().Descriptor();
    const Fvector& from_sun = e.celestial ? e.sky_sun_dir : e.sun_dir; // ОТ солнца
    const float elev = std::clamp(-from_sun.y * 3.f, 0.f, 1.f);
    return std::clamp((e.sun_color.x + e.sun_color.y + e.sun_color.z) / 3.f, 0.f, 1.f) * elev;
}
void dg_dew_update(float dt)
{
    const auto& e = RHost().Environment().Descriptor();
    g_dg_frost = std::clamp((1.f - e.world_temperature_c) / 2.f, 0.f, 1.f);
    // низ слоя: как у тумана (net513) - низина под ногами + dg_fog_base; нет - уровень камеры - 2 м
    g_dg_dew_base = RImplementation.Details && RImplementation.Details->dg_ground_valid ?
        RImplementation.Details->dg_ground_low + ps_dg_fog_base :
        RHost().View().vCameraPosition.y - 2.f;
    const float form = dg_dew_form();
    const float warm = dg_dew_warm();
    // net643: дымка над водой - пока воздух у точки росы / утренний туман и солнце не прогрело; к цели за ~10 мин игры
    const float mist_target = form * std::clamp(1.f - warm * 0.8f, 0.f, 1.f); // net650: солнце гасит мягче (было x1,5)
    if (dt < 0.f)
        g_dg_mist = mist_target;
    else
        g_dg_mist += (mist_target - g_dg_mist) * std::min(dt / 600.f, 1.f);
    if (ps_dg_dew <= 0.f)
    {
        g_dg_dew = 0.f;
        return;
    }
    if (dt < 0.f) // загрузка, время назад - сразу по условиям
    {
        g_dg_dew = form > 0.5f && warm < 0.3f ? 1.f : 0.f;
        return;
    }
    const float grow = form * (1.f - warm) / (std::max(ps_dg_dew_time, 0.05f) * 3600.f);
    const float dry = (warm * 2.f + (1.f - form) * 0.5f) / (0.75f * 3600.f);
    g_dg_dew = std::clamp(g_dg_dew + dt * (grow - dry), 0.f, 1.f);
}
void dg_wet_update()
{
    const auto& e = RHost().Environment().Descriptor();
    const float rain = std::clamp(e.rain_density, 0.f, 1.f);
    g_dg_rain_now = rain;
    const double t = e.world_seconds;
    if (ps_dg_wet_time <= 0.f)
    {
        g_dg_wet = g_dg_puddle = rain; // выкл - как ЗП
        dg_dew_update(s_dg_wet_time < 0.0 || t < s_dg_wet_time - 1.0 ? -1.f : float(t - s_dg_wet_time)); // net640
        s_dg_wet_time = t;
        return;
    }
    if (s_dg_wet_time < 0.0 || t < s_dg_wet_time - 1.0)
    {
        g_dg_wet = g_dg_puddle = rain > 0.05f ? 1.f : 0.f;
        dg_dew_update(-1.f); // net640
        s_dg_wet_time = t;
        return;
    }
    const float dt = float(t - s_dg_wet_time);
    dg_dew_update(dt); // net640
    s_dg_wet_time = t;
    if (rain > 0.02f)
    {
        g_dg_wet += dt * rain / 600.f;
        g_dg_puddle += dt * rain / 2400.f;
    }
    else
    {
        const Fvector& to_sun_from = e.celestial ? e.sky_sun_dir : e.sun_dir; // ОТ солнца
        const float elev = std::clamp(-to_sun_from.y * 3.f, 0.f, 1.f);
        const float sun = std::clamp((e.sun_color.x + e.sun_color.y + e.sun_color.z) / 3.f, 0.f, 1.f) * elev;
        const float k = (1.f / 3.f + sun * 2.f / 3.f) + 0.05f * std::max(e.world_wind_speed, 0.f);
        const float h = ps_dg_wet_time * 3600.f;
        g_dg_wet -= dt * k / h;
        g_dg_puddle -= dt * k / (h * 3.f);
    }
    g_dg_wet = std::clamp(g_dg_wet, 0.f, 1.f);
    g_dg_puddle = std::clamp(g_dg_puddle, 0.f, g_dg_wet > 0.f ? 1.f : 0.f);
}
} // namespace
#endif

#ifdef XR_RENDER_DG
// net625: лужа в точке - тот же рисунок, что rain_patch_normal.ps (dgp_hash / dgp_noise, 3 октавы, порог по уровню)
namespace
{
float dgp_frac(float x) { return x - std::floor(x); }
float dgp_hash(float px, float py)
{
    px = dgp_frac(px * 0.1031f);
    py = dgp_frac(py * 0.1030f);
    const float d = px * (py + 33.33f) + py * (px + 33.33f);
    px += d;
    py += d;
    return dgp_frac((px + py) * px);
}
float dgp_noise(float x, float y)
{
    const float ix = std::floor(x), iy = std::floor(y);
    const float fx = x - ix, fy = y - iy;
    const float ux = fx * fx * (3.f - 2.f * fx), uy = fy * fy * (3.f - 2.f * fy);
    const float a = dgp_hash(ix, iy), b = dgp_hash(ix + 1.f, iy);
    const float c = dgp_hash(ix, iy + 1.f), d = dgp_hash(ix + 1.f, iy + 1.f);
    return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
}
} // namespace
#endif

int CRender::DgSurfaceState(float* out4) // net640: вкладка «Мир» SDK
{
#ifdef XR_RENDER_DG
    if (!out4)
        return 0;
    out4[0] = g_dg_wet;
    out4[1] = g_dg_puddle;
    out4[2] = g_dg_dew * ps_dg_dew;
    out4[3] = g_dg_frost;
    return 4;
#else
    (void)out4;
    return 0;
#endif
}

float CRender::PuddleAt(const Fvector& P)
{
#ifdef XR_RENDER_DG
    if (ps_dg_wet_time <= 0.f || ps_dg_puddles <= 0.f || g_dg_puddle <= 0.f)
        return 0.f;
    const float s = std::max(ps_dg_puddle_size, 0.1f);
    const float x = P.x / s, y = P.z / s;
    const float pn = dgp_noise(x, y) * 0.5f + dgp_noise(x * 2.03f + 17.1f, y * 2.03f + 17.1f) * 0.3f +
        dgp_noise(x * 4.1f + 5.3f, y * 4.1f + 5.3f) * 0.2f;
    return std::clamp((pn - (1.f - g_dg_puddle * ps_dg_puddles)) / 0.06f, 0.f, 1.f);
#else
    (void)P;
    return 0.f;
#endif
}

void render_rain::init()
{
    rain_factor = RHost().Environment().Descriptor().rain_density;
#ifdef XR_RENDER_DG
    dg_wet_update();
    if (RImplementation.pipeline_new()) // net776: «классика» - мокрое по силе дождя, как у R4
    {
        rain_factor = std::max(g_dg_wet, g_dg_puddle); // net614: после дождя - сохнет, проход мокрого идёт дальше
        rain_factor = std::max(rain_factor, g_dg_dew * ps_dg_dew); // net640: роса - тот же проход мокрого
    }
    // net617: элемент глубины для воды и стёкол в карте дождя - создаётся здесь (главный поток, не в calculate)
    if (ps_dg_rain_water && !dg_sorted_smap._get() && RHost().HasLevel())
        dg_sorted_smap.create("def_shaders\\def_vertex", "water\\water_water");
#endif

    o.active  = ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF);
    o.active &= rain_factor >= EPS_L;
    o.active &= !RHost().View().vCameraPositionSaved.similar(RHost().View().vCameraPosition, EPS_L) ||
        !RHost().View().vCameraDirectionSaved.similar(RHost().View().vCameraDirection, EPS_L);

    if (!o.active)
        return;

    o.mt_calc_enabled = RImplementation.o.mt_calculate;
    o.mt_draw_enabled = RImplementation.o.mt_render;

    // pre-allocate context
    context_id = RImplementation.alloc_context();
    VERIFY(context_id != R_dsgraph_structure::INVALID_CONTEXT_ID);
}

//////////////////////////////////////////////////////////////////////////
void render_rain::calculate()
{
    ZoneScoped;

    // static const float	source_offset		= 40.f;

    static const float source_offset = 10000.f;
    RainLight.direction.set(0.0f, -1.0f, 0.0f);
    RainLight.position.set(RHost().View().vCameraPosition.x, RHost().View().vCameraPosition.y + source_offset,
                            RHost().View().vCameraPosition.z);

    float fBoundingSphereRadius = 0;

    // calculate view-frustum bounds in world space
    Fmatrix ex_project, ex_full, ex_full_inverse;
    {
        const float fRainFar = ps_r3_dyn_wet_surf_far;
        ex_project.build_projection(deg2rad(RHost().View().fFOV /* * RHost().View().fASPECT*/), RHost().View().fASPECT, VIEWPORT_NEAR, fRainFar);
        ex_full.mul(ex_project, RHost().View().mView);
#if defined(USE_DX11)
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&ex_full_inverse),
            XMMatrixInverse(nullptr, XMLoadFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&ex_full))));
#elif defined(USE_OGL)
        XRMatrixInverse(&ex_full_inverse, nullptr, ex_full);
#else
#   error No graphics API selected or enabled!
#endif

        //	Calculate view frustum were we can see dynamic rain radius
        {
            //	b^2 = 2RH, B - side enge of the pyramid, h = height
            //	R = b^2/(2*H)
            const float H = fRainFar;
            const float a = tanf(deg2rad(RHost().View().fFOV) / 2);
            const float c = tanf(deg2rad(RHost().View().fFOV * RHost().View().fASPECT) / 2);
            const float b_2 = H * H * (1.0f + a * a + c * c);
            fBoundingSphereRadius = b_2 / (2.0f * H);
        }
    }

    // Compute volume(s) - something like a frustum for infinite directional light
    // Also compute virtual light position and sector it is inside
    CFrustum cull_frustum;
    xr_vector<Fplane> cull_planes;
    Fvector3 cull_COP;
    Fmatrix cull_xform;
    {
        // Lets begin from base frustum
        Fmatrix fullxform_inv = ex_full_inverse;
#ifdef _DEBUG
        typedef DumbConvexVolume<true> t_volume;
#else
        typedef DumbConvexVolume<false> t_volume;
#endif
        t_volume hull;
        {
            hull.points.reserve(9);
            for (int p = 0; p < 8; p++)
            {
                Fvector3 xf = wform(fullxform_inv, rain::corners[p]);
                hull.points.push_back(xf);
            }
            for (int plane = 0; plane < 6; plane++)
            {
                hull.polys.push_back(t_volume::_poly());
                for (int pt = 0; pt < 4; pt++)
                    hull.polys.back().points.push_back(rain::facetable[plane][pt]);
            }
        }
        // hull.compute_caster_model	(cull_planes,fuckingsun->direction);
        hull.compute_caster_model(cull_planes, RainLight.direction);
#ifdef _DEBUG
        for (u32 it = 0; it < cull_planes.size(); it++)
            RImplementation.Target->dbg_addplane(cull_planes[it], 0xffffffff);
#endif

        // COP - 100 km away
        cull_COP.mad(RHost().View().vCameraPosition, RainLight.direction, -tweak_rain_COP_initial_offs);
        cull_COP.x += fBoundingSphereRadius * RHost().View().vCameraDirection.x;
        cull_COP.z += fBoundingSphereRadius * RHost().View().vCameraDirection.z;

        // Create frustum for query
        cull_frustum._clear();
        for (u32 p = 0; p < cull_planes.size(); p++)
            cull_frustum._add(cull_planes[p]);

        // Create approximate ortho-xform
        // view: auto find 'up' and 'right' vectors
        Fmatrix mdir_View, mdir_Project;
        Fvector L_dir, L_up, L_right, L_pos;
        L_pos.set(RainLight.position);
        L_dir.set(RainLight.direction).normalize();
        L_right.set(1, 0, 0);
        if (_abs(L_right.dotproduct(L_dir)) > .99f)
            L_right.set(0, 0, 1);
        L_up.crossproduct(L_dir, L_right).normalize();
        L_right.crossproduct(L_up, L_dir).normalize();
        mdir_View.build_camera_dir(L_pos, L_dir, L_up);

        // projection: box
        //	Simple
        Fbox frustum_bb;
        frustum_bb.invalidate();
        for (int it = 0; it < 8; it++)
        {
            // for (int it=0; it<9; it++)	{
            Fvector xf = wform(mdir_View, hull.points[it]);
            frustum_bb.modify(xf);
        }
        Fbox& bb = frustum_bb;
        bb.grow(EPS);

        //	HACK
        //	TODO: DX11: Calculate bounding sphere for view frustum
        //	TODO: DX11: Reduce resolution.
        // bb.vMin.x = -50;
        // bb.vMax.x = 50;
        // bb.vMin.y = -50;
        // bb.vMax.y = 50;

        //	Offset RainLight position to center rain shadowmap
        Fvector3 vRectOffset =
        {
            fBoundingSphereRadius * RHost().View().vCameraDirection.x,
            0,
            fBoundingSphereRadius * RHost().View().vCameraDirection.z
        };
        bb.vMin.x = -fBoundingSphereRadius + vRectOffset.x;
        bb.vMax.x = fBoundingSphereRadius + vRectOffset.x;
        bb.vMin.y = -fBoundingSphereRadius + vRectOffset.z;
        bb.vMax.y = fBoundingSphereRadius + vRectOffset.z;

#if defined(USE_DX11)
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&mdir_Project),
            XMMatrixOrthographicOffCenterLH(
                bb.vMin.x, bb.vMax.x, bb.vMin.y, bb.vMax.y,
                bb.vMin.z - tweak_rain_ortho_xform_initial_offs,
                bb.vMin.z + 2 * tweak_rain_ortho_xform_initial_offs
            )
        );
#elif defined(USE_OGL)
        XRMatrixOrthoOffCenterLH(&mdir_Project,
            bb.vMin.x, bb.vMax.x, bb.vMin.y, bb.vMax.y,
            bb.vMin.z - tweak_rain_ortho_xform_initial_offs,
            bb.vMin.z + 2 * tweak_rain_ortho_xform_initial_offs
        );
#else
#   error No graphics API selected or enabled!
#endif

        cull_xform.mul(mdir_Project, mdir_View);

        s32 const limit = RImplementation.o.rain_smapsize;

        // build viewport xform
        float view_dim = float(limit);
        float fTexelOffs = .5f / RImplementation.o.rain_smapsize;
#if defined(USE_DX11)
        Fmatrix m_viewport =
        {
            view_dim / 2.f, 0.0f, 0.0f, 0.0f,
            0.0f, -view_dim / 2.f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            view_dim / 2.f + fTexelOffs, view_dim / 2.f + fTexelOffs, 0.0f, 1.0f
        };
        Fmatrix m_viewport_inv;
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&m_viewport_inv),
            XMMatrixInverse(nullptr, XMLoadFloat4x4(reinterpret_cast<XMFLOAT4X4*>(&m_viewport))));
#elif defined(USE_OGL)
        Fmatrix m_viewport =
        {
            view_dim / 2.f, 0.0f, 0.0f, 0.0f,
            0.0f, view_dim / 2.f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            view_dim / 2.f + fTexelOffs, view_dim / 2.f + fTexelOffs, 0.0f, 1.0f
        };
        Fmatrix m_viewport_inv;
        XRMatrixInverse(&m_viewport_inv, nullptr, m_viewport);
#else
#   error No graphics API selected or enabled!
#endif

        // snap view-position to pixel
        //	snap zero point to pixel
        Fvector cam_proj = wform(cull_xform, Fvector().set(0, 0, 0));
        Fvector cam_pixel = wform(m_viewport, cam_proj);
        cam_pixel.x = floorf(cam_pixel.x);
        cam_pixel.y = floorf(cam_pixel.y);
        Fvector cam_snapped = wform(m_viewport_inv, cam_pixel);
        Fvector diff;
        diff.sub(cam_snapped, cam_proj);
        Fmatrix adjust;
        adjust.translate(diff);
        cull_xform.mulA_44(adjust);

        RainLight.X.D[0].minX = 0;
        RainLight.X.D[0].maxX = limit;
        RainLight.X.D[0].minY = 0;
        RainLight.X.D[0].maxY = limit;

        // full-xform
    }

    // Begin SMAP-render
    auto& dsgraph = RImplementation.get_context(context_id);
    {
        dsgraph.o.phase = CRender::PHASE_SMAP;
        dsgraph.r_pmask(true, false);
        dsgraph.o.sector_id = RImplementation.get_largest_sector();
        dsgraph.o.xform = cull_xform;
        dsgraph.o.view_frustum = cull_frustum;
        dsgraph.o.view_pos = cull_COP;
        dsgraph.o.mt_calculate = o.mt_calc_enabled;
        // net596: карта дождя - только статика (как r_dsgraph_render_subspace(..., _dynamic = FALSE) в ЗП): вороны,
        // НПС, предметы оставляли под собой сухое пятно на мокром асфальте
#ifdef XR_RENDER_DG
        if (ps_r3_rain_dynamic == 0)
            dsgraph.o.spatial_types = 0;
        // net617: вода и стёкла - в карту дождя (под водой дно не мокнет и луж нет)
        if (ps_dg_rain_water && dg_sorted_smap._get())
            dsgraph.o.sorted_smap = dg_sorted_smap->E[SE_R2_SHADOW]._get();
        // net620: разбор - раз в ~10 с: есть ли элемент и сколько прозрачной статики попало в карту дождя
        static u32 s_dbg_frame = 0;
        const bool dbg_log = (++s_dbg_frame % 600) == 1;
        dsgraph.o.sorted_smap_log = dbg_log && ps_dg_rain_debug > 0; // net621
#endif

        // Fill the database
        dsgraph.build_subspace();
#ifdef XR_RENDER_DG
        if (dbg_log && ps_dg_rain_debug > 0) // net622: строка разбора - только при показе
            DiagMsg("~ dg: rain smap: camera [%.1f %.1f %.1f], res %u, water elem %s (shader %s), transparent statics %u, static passes %u",
                RHost().View().vCameraPosition.x, RHost().View().vCameraPosition.y, RHost().View().vCameraPosition.z,
                RImplementation.o.rain_smapsize, dsgraph.o.sorted_smap ? "ok" : "none",
                dg_sorted_smap._get() ? "ok" : "none", dsgraph.o.sorted_smap_count,
                u32(dsgraph.mapNormalPasses[0][0].size()));
#endif
    }

    // Finalize & Cleanup
    RainLight.X.D[0].combine = cull_xform;
}

void render_rain::render()
{
    if (o.active)
    {
#if defined(USE_DX11)
        //TracyD3D11Zone(HW.profiler_ctx, "render_rain::render");
#endif

        auto& dsgraph = RImplementation.get_context(context_id);

        // Render shadow-map
        {
            bool bNormal = !dsgraph.mapNormalPasses[0][0].empty() || !dsgraph.mapMatrixPasses[0][0].empty();
            if (bNormal)
            {
                PIX_EVENT_CTX(dsgraph.cmd_list, RAIN);

                RImplementation.Target->phase_smap_direct(dsgraph.cmd_list, &RainLight, SE_SUN_RAIN_SMAP);
                dsgraph.cmd_list.set_xform_world(Fidentity);
                dsgraph.cmd_list.set_xform_view(Fidentity);
                dsgraph.cmd_list.set_xform_project(RainLight.X.D[0].combine);
                dsgraph.render_graph(0);
            }
        }
    }
}

void render_rain::flush()
{
    if (o.active)
    {
#if defined(USE_DX11)
    //TracyD3D11Zone(HW.profiler_ctx, "render_rain::flush - submit and release");
#endif
        auto& dsgraph = RImplementation.get_context(context_id);

        dsgraph.cmd_list.submit();
        RImplementation.release_context(context_id);
    }

    if (!ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF))
        return;

    if (rain_factor < EPS_L)
        return;

    auto& cmd_list_imm = RImplementation.get_imm_context().cmd_list;

#if defined(USE_DX11)
    //TracyD3D11Zone(HW.profiler_ctx, "render_rain::flush - accumulate");
#endif

    cmd_list_imm.Invalidate();

    // Restore XForms
    cmd_list_imm.set_xform_world(Fidentity);
    cmd_list_imm.set_xform_view(RHost().View().mView);
    cmd_list_imm.set_xform_project(RHost().View().mProject);

    // Accumulate
    PIX_EVENT_CTX(cmd_list_imm, RainApply);

    cmd_list_imm.set_pass_targets(
        RImplementation.Target->rt_Color, /*rt_Normal*/
        nullptr,
        nullptr,
        RImplementation.Target->rt_MSAADepth
    );
    RImplementation.Target->draw_rain(cmd_list_imm, RainLight);
    RainLight.frame_render = RHost().Frame().dwFrame;
}
} // namespace xray::render::RENDER_NAMESPACE
