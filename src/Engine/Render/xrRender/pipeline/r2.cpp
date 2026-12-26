#include "stdafx.h"
#include "Engine/Render/xrRender/dxEnvironmentRender.h" // net788
#include "Core/xrCore/frame_census.h" // net400
#include "Engine/xrEngine/materials/GameMtlLib.h" // net598: пыль от попаданий - по материалу
#include "Engine/Render/xrRender/RenderHolderCounters.h"
#include "Engine/Render/xrRender/RendererRebuildable.h"
#include "Core/xrCore/Threading/TaskManager.hpp"

#include "Core/xrCore/PostProcess/PPInfo.hpp"

#include "Engine/xrEngine/api/engine/IGameFont.hpp"
#include "Engine/xrEngine/api/engine/IPerformanceAlert.hpp"

#include "Engine/Render/xrRender/FBasicVisual.h"
#include "Engine/Render/xrRender/FHierrarhyVisual.h" // net1017: r_pom_pick
#include "Engine/Render/xrRender/dg/dg_passes.h" // net467: dg::set_gbuffer2
#include "Engine/Render/xrRender/dg/dg_diligent.h" // net1054: dg::tess_patches_last
#include "Engine/Render/xrRender/dg/dg_library.h" // mm5 (LW3c): lw::shutdown
#include "Engine/Render/xrRender/lw_draw.h" // mm8 (LW3d): lw_draw_release
#include "Engine/Render/xrRender/SkeletonCustom.h"
#include "Engine/Render/xrRender/dxWallMarkArray.h"
#include "Engine/Render/xrRender/dxUIShader.h"

#if defined(USE_DX11)
#include "Engine/Render/xrRender/rhi/3DFluid/dx113DFluidManager.h"
#endif

namespace xray::render::RENDER_NAMESPACE
{
CRender RImplementation;

//////////////////////////////////////////////////////////////////////////
class CGlow : public IRender_Glow
{
public:
    bool bActive;

public:
    CGlow() : bActive(false) { note_render_holder(rhk_glow, +1); }
    ~CGlow() override { note_render_holder(rhk_glow, -1); }
    virtual void set_active(bool b) { bActive = b; }
    virtual bool get_active() { return bActive; }
    virtual void set_position(const Fvector& P) {}
    virtual void set_direction(const Fvector& D) {}
    virtual void set_radius(float R) {}
    virtual void set_texture(LPCSTR name) {}
    virtual void set_color(const Fcolor& C) {}
    virtual void set_color(float r, float g, float b) {}
};

float r_dtex_range = 50.f;
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_dynamic(dxRender_Visual* pVisual, float cdist_sq, u32 phase)
{
    int id = SE_R2_SHADOW;
    if (CRender::PHASE_NORMAL == phase)
    {
        id = ((_sqrt(cdist_sq) - pVisual->vis.sphere.R) < r_dtex_range) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    }
    return pVisual->shader->E[id]._get();
}
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_static(dxRender_Visual* pVisual, float cdist_sq, u32 phase)
{
    if (!pVisual->shader)
        return nullptr;
    int id = SE_R2_SHADOW;
    if (CRender::PHASE_NORMAL == phase)
    {
        id = ((_sqrt(cdist_sq) - pVisual->vis.sphere.R) < r_dtex_range) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    }
    return pVisual->shader->E[id]._get();
}
static class cl_parallax : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        float h = ps_r2_df_parallax_h;
        cmd_list.set_c(C, h, -h / 2.f, 1.f / r_dtex_range, 1.f / r_dtex_range);
    }
} binder_parallax;

// net825 (dg_plan §3.20): POM крутого параллакса (shaders/dg/sload.h)
static class cl_dg_pom : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        // net1015: x = метод x 4 + качество (r_pom_quality 0 - прежний крутой параллакс, как было)
        const float mq = ps_r_pom_quality <= 0 ? 0.f : float(std::clamp(ps_r_pom_method, 0, 6) * 4 + std::clamp(ps_r_pom_quality, 1, 3));
        cmd_list.set_c(C, mq, ps_r_pom_scale,
            ps_r_pom_depth ? ps_r_pom_distance : -ps_r_pom_distance, ps_r_pom_shadow); // net997: w; net1003: знак z - смещение глубины
    }
} binder_dg_pom;

// net1009 (dg_plan §3.20, шаг 4): параллакс земли (shaders/dg/deffer_impl_flat.ps): x глубина рельефа, м (0 - выкл.),
// y дальность, м (знак - смещение глубины, как у dg_pom.z), z качество (r_pom_quality), w самозатенение (r_pom_shadow)
static class cl_dg_terrain_pom : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r_pom_terrain, ps_r_pom_depth ? ps_r_pom_terrain_dist : -ps_r_pom_terrain_dist,
            float(ps_r_pom_quality), ps_r_pom_shadow);
    }
} binder_dg_terrain_pom;

// net1013: параллакс по материалам - по умолчанию (проход без своего обработчика) множители 1
static class cl_dg_pom_mat_default : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, 1.f, 1.f, 1.f, ps_r_pom_shadow_soft); } // net1015: w; net1017: z - дальность x1
} binder_dg_pom_mat_default;

// net1016 (§3.20 шаг 7ж): ступени параллакса по дальности - x граница точной ступени, y граница POM (м), z полоса
// перехода (доля границы), w 1 / r_pom_distance (земля - те же доли своей дальности)
static class cl_dg_pom_lod : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::max(ps_r_pom_lod_near, 0.f), std::max(ps_r_pom_lod_mid, 0.f),
            std::clamp(ps_r_pom_lod_band, 0.01f, 1.f), 1.f / std::max(ps_r_pom_distance, 1.f));
    }
} binder_dg_pom_lod;

// net1017 (§3.20 шаг 7ж п. 4): тесселяция со смещением вблизи - x дальность (м), y наибольший множитель ребра,
// z целевая длина ребра (доля расстояния до камеры)
// net1054 (T6): бюджет патчей: прошлый кадр дал больше r_pom_tess_budget патчей с тесселяцией - дальность сжимается
// (0,25…1; быстро вниз, медленно вверх - без дрожания), меньше - возвращается. Обновляется раз за кадр
static float tess_budget_scale()
{
    static float scale = 1.f;
    static u32 last_frame = u32(-1);
    const u32 frame = RHost().Frame().dwFrame;
    if (frame != last_frame)
    {
        last_frame = frame;
        if (ps_r_pom_tess_budget <= 0.f)
            scale = 1.f;
        else
        {
            const float used = float(xray::render::dg::tess_patches_last());
            const float target = used > 1.f ? std::clamp(ps_r_pom_tess_budget / used, 0.25f, 1.f) : 1.f;
            scale += (target - scale) * (target < scale ? 0.25f : 0.03f);
        }
    }
    return scale;
}
static class cl_dg_pom_tess : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::max(ps_r_pom_tess_dist * tess_budget_scale(), 1.f), std::clamp(ps_r_pom_tess_max, 1.f, 64.f),
            std::clamp(ps_r_pom_tess_edge, 0.002f, 0.2f), float(ps_r_pom_tess_debug)); // net1022: w - режим разбора
    }
} binder_dg_pom_tess;
// net1024: x - ширина затухания смещения у рёбер исходного треугольника (м; углы и жёсткие рёбра без трещин),
// y - 1: высота сглажена по шагу сетки (мип по длине сегмента - кирпич не плывёт)
static class cl_dg_pom_tess2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_r_pom_tess_fade, 0.f, 2.f), ps_r_pom_tess_filter ? 1.f : 0.f,
            std::clamp(ps_r_pom_tess_pom_cut, 0.f, 1.f),
            std::clamp(ps_r_pom_tess_hmin, 0.f, 50.f) * 0.001f); // net1025: z - снятие POM по доле геометрии; net1050: w - порог смещения (м) для деления от высоты
    }
} binder_dg_pom_tess2;
// net1050: x - множитель геометрического смещения тесселяции (только геометрия; POM пикселя не меняется)
static class cl_dg_pom_tess3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_r_pom_tess_gain, 0.f, 4.f), std::clamp(ps_r_pom_tess_maxm, 0.f, 1.f), 0.f, 0.f); // net1059: y - предел смещения (м)
    }
} binder_dg_pom_tess3;
// net1043 (T7): земля - x дальность тесселяции (м), y глубина смещения (м), z середина (доля высоты на месте)
static class cl_dg_t_tess : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::max(ps_r_pom_t_tess_dist, 1.f), std::clamp(ps_r_pom_t_tess_depth, 0.f, 0.5f),
            std::clamp(ps_r_pom_t_tess_bias, 0.f, 1.f), 0.f);
    }
} binder_dg_t_tess;
// net1044 (T3): Phong - x сила, y предел деления ребра, z дальность (м), w чувствительность к изгибу
static class cl_dg_phong : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_r_tess_phong_alpha, 0.f, 1.f), std::clamp(ps_r_tess_phong_max, 1.f, 16.f),
            std::max(ps_r_tess_phong_dist, 0.5f), std::max(ps_r_tess_phong_bend, 0.f));
    }
} binder_dg_phong;
// net1056: жёсткость Phong - cos границ (полный вес / нулевой) по углу отклонения нормали вершины от нормали грани
static class cl_dg_phong2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float a = std::clamp(ps_r_tess_phong_hard, 0.f, 85.f);
        const float rad = PI / 180.f;
        if (a <= 0.f)
            cmd_list.set_c(C, -2.f, -2.f, std::clamp(ps_r_tess_phong_edge, 0.f, 0.33f), 0.f);
        else
            cmd_list.set_c(C, std::cos(std::max(a - 8.f, 0.f) * rad), std::cos(std::min(a + 8.f, 89.f) * rad),
                std::clamp(ps_r_tess_phong_edge, 0.f, 0.33f), 0.f);
    }
} binder_dg_phong2;
// net1063: отладка прохода стеклоблока (r_glassblock_dbg)
static class cl_dg_gb : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, float(ps_r_gb_dbg), ps_r_gb_refl, 0.f, 0.f); }
} binder_dg_gb;

#if defined(USE_DX11)
static class cl_LOD : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.LOD.set_LOD(C); }
} binder_LOD;
#endif

static class cl_pos_decompress_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
#if defined(USE_DX11)
        const float VertTan = -1.0f * tanf(deg2rad(RHost().View().fFOV / 2.0f));
        const float HorzTan = -VertTan / RHost().View().fASPECT;
#else
#   error No graphics API selected or enabled!
#endif
        cmd_list.set_c(
            C, HorzTan, VertTan, (2.0f * HorzTan) / (float)RHost().Frame().dwWidth, (2.0f * VertTan) / (float)RHost().Frame().dwHeight);
    }
} binder_pos_decompress_params;

static class cl_pos_decompress_params2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, (float)RHost().Frame().dwWidth, (float)RHost().Frame().dwHeight, 1.0f / (float)RHost().Frame().dwWidth,
            1.0f / (float)RHost().Frame().dwHeight);
    }
} binder_pos_decompress_params2;

static class cl_water_intensity : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& env = RHost().Environment().Descriptor();
        const float fValue = env.m_fWaterIntensity;
        cmd_list.set_c(C, fValue, fValue, fValue, 0.f);
    }
} binder_water_intensity;

// net472: тонмаппинг сборки 1 и неба - x: 0 кривая R4, 1 AgX; y - множитель экспозиции перед AgX
static class cl_dg_tonemap : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_dg_tonemap), ps_dg_tonemap_exposure, 0.f, 0.f);
    }
} binder_dg_tonemap;

// net475: PBR-lite - x вкл (только G-буфер 2: блеск в rt_Normal.z), y/z - шероховатость при блеске 0/1, w - сила блика
static class cl_dg_pbr : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const bool on = ps_dg_pbr && RImplementation.o.dg_gbuffer;
        cmd_list.set_c(C, on ? 1.f : 0.f, ps_dg_pbr_rough0, ps_dg_pbr_rough1, ps_dg_pbr_spec);
    }
} binder_dg_pbr;

// net476: PBR-lite P2 - x сила металла, y доля диффузного у металла; net606: w - сверка с glTF (dg_pbr_ref)
static class cl_dg_pbr2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_pbr_metal, ps_dg_pbr_metal_diffuse, ps_dg_pbr_env, float(ps_dg_pbr_ref)); // net477: z - окружение
    }
} binder_dg_pbr2;

// net607: показ слагаемых освещения в сборке 1 (dg_light_debug)
static class cl_dg_light_dbg : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_dg_light_debug), ps_dg_ambient_lod, 0.f, 0.f); // net608: y - мип окружающего
    }
} binder_dg_light_dbg;

// net480: SSR воды - x сила (0 - выкл; только G-буфер 2), y длина луча, м, z шагов, w толщина заслона, м
static class cl_dg_ssr_water : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const bool on = RImplementation.o.dg_gbuffer && ps_dg_ssr_water > 0.f;
        cmd_list.set_c(C, on ? ps_dg_ssr_water : 0.f, ps_dg_ssr_dist, float(ps_dg_ssr_steps), ps_dg_ssr_thick);
    }
} binder_dg_ssr_water;

// net481: x - отладка (dg_ssr_debug: 1 - маска на воде)
static class cl_dg_ssr_water2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_dg_ssr_debug), 0.f, 0.f, 0.f);
    }
} binder_dg_ssr_water2;

// net666: вода по толщине - dg_water: x вкл (только G-буфер 2), y мутность, z преломление, w каустика;
// dg_water2: rgb поглощение 1/м, w доля текстуры поверхности; dg_water3: rgb цвет толщи, w отладка
static class cl_dg_water : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const bool on = RImplementation.o.dg_gbuffer && ps_dg_water > 0.f;
        cmd_list.set_c(C, on ? 1.f : 0.f, ps_dg_water_turbidity, ps_dg_water_refract, ps_dg_water_caustics);
    }
} binder_dg_water;
static class cl_dg_water2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_water_absorb.x, ps_dg_water_absorb.y, ps_dg_water_absorb.z, ps_dg_water_surface);
    }
} binder_dg_water2;
static class cl_dg_water3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_water_color.x, ps_dg_water_color.y, ps_dg_water_color.z, float(ps_dg_water_debug));
    }
} binder_dg_water3;
// net667: x покрытие тины, y водоросли на дне, z размер пятен, м
static class cl_dg_water4 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_water_algae, ps_dg_water_weeds, ps_dg_water_algae_size, 0.f);
    }
} binder_dg_water4;

// net483: мокрое - x сила (dg_ssr_wet), y усиление доли отражения (dg_ssr_wet_boost) - для отражения неба (hmodel P3)
static class cl_dg_wet : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_ssr_wet, ps_dg_ssr_wet_boost, std::clamp(ps_dg_wet_rough, 0.f, 1.f), std::clamp(ps_dg_wet_film, 0.f, 2.f)); // net1030: z - шероховатость мокрого / сухая; net1034: w - гладь к горизонту
    }
} binder_dg_wet;

// net484: листва - x режим (0/1/2 отладка; только G-буфер 2), y обёртка, z просвет, w сила блика
static class cl_dg_foliage : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float mode = RImplementation.o.dg_gbuffer ? float(ps_dg_foliage) : 0.f;
        cmd_list.set_c(C, mode, ps_dg_foliage_wrap, ps_dg_foliage_trans, ps_dg_foliage_spec);
    }
} binder_dg_foliage;

// net484: x наименьшая шероховатость листвы, y сила диффузного
static class cl_dg_foliage2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_foliage_rough, ps_dg_foliage_diffuse, ps_dg_foliage_ao, 0.f); // net1158: z - доля AO у листвы
    }
} binder_dg_foliage2;

// net485: альфа-тест при увеличении - x режим (0/1/2 отладка), y порог
static class cl_dg_alpha : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(ps_dg_alpha_smooth), ps_dg_alpha_ref, 0.f, 0.f);
    }
} binder_dg_alpha;

// net486: кожа - x режим (0/1/2 отладка; только G-буфер 2), y обёртка, z наименьшая шероховатость, w сила блика
static class cl_dg_skin : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float mode = RImplementation.o.dg_gbuffer ? float(ps_dg_skin) : 0.f;
        cmd_list.set_c(C, mode, ps_dg_skin_wrap, ps_dg_skin_rough, ps_dg_skin_spec);
    }
} binder_dg_skin;

// net489: кожа - x разница каналов обёртки
static class cl_dg_skin2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_skin_scatter, 0.f, 0.f, 0.f);
    }
} binder_dg_skin2;

#ifdef XR_RENDER_NG
// net1378 (NG3a): константы света для кластерного прохода NG - те же значения, что отдают binder-ы выше (pbr, pbr2, wet, foliage, foliage2, skin, skin2) и pos_decompression_params
void ng_light_constants(float c[7][4], float pd[4])
{
    const bool on = ps_dg_pbr && RImplementation.o.dg_gbuffer;
    const float v0[4] = {on ? 1.f : 0.f, ps_dg_pbr_rough0, ps_dg_pbr_rough1, ps_dg_pbr_spec};
    const float v1[4] = {ps_dg_pbr_metal, ps_dg_pbr_metal_diffuse, ps_dg_pbr_env, float(ps_dg_pbr_ref)};
    const float v2[4] = {ps_dg_ssr_wet, ps_dg_ssr_wet_boost, std::clamp(ps_dg_wet_rough, 0.f, 1.f), std::clamp(ps_dg_wet_film, 0.f, 2.f)};
    const float fm = RImplementation.o.dg_gbuffer ? float(ps_dg_foliage) : 0.f;
    const float v3[4] = {fm, ps_dg_foliage_wrap, ps_dg_foliage_trans, ps_dg_foliage_spec};
    const float v4[4] = {ps_dg_foliage_rough, ps_dg_foliage_diffuse, ps_dg_foliage_ao, 0.f};
    const float sm = RImplementation.o.dg_gbuffer ? float(ps_dg_skin) : 0.f;
    const float v5[4] = {sm, ps_dg_skin_wrap, ps_dg_skin_rough, ps_dg_skin_spec};
    const float v6[4] = {ps_dg_skin_scatter, 0.f, 0.f, 0.f};
    std::memcpy(c[0], v0, 16); std::memcpy(c[1], v1, 16); std::memcpy(c[2], v2, 16); std::memcpy(c[3], v3, 16);
    std::memcpy(c[4], v4, 16); std::memcpy(c[5], v5, 16); std::memcpy(c[6], v6, 16);
    const float vert_tan = -1.0f * tanf(deg2rad(RHost().View().fFOV / 2.0f));
    const float horz_tan = -vert_tan / RHost().View().fASPECT;
    pd[0] = horz_tan; pd[1] = vert_tan;
    pd[2] = (2.0f * horz_tan) / float(RHost().Frame().dwWidth);
    pd[3] = (2.0f * vert_tan) / float(RHost().Frame().dwHeight);
}
#endif

// net491: объёмный туман в сборке 1 - x вкл (итог этого кадра есть), y near, z 1/ln(far/near), w сила
static class cl_dg_fog : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        constexpr float near_z = 0.5f;
        const float far_z = std::max(ps_dg_fog_far, 2.f * near_z);
        cmd_list.set_c(C, g_dg_fog_ready ? 1.f : 0.f, near_z, 1.f / std::log(far_z / near_z), ps_dg_fog_strength);
    }
} binder_dg_fog;

// net718: свет частиц - x сила (0 - выкл. или света этого кадра нет), y множитель, z отладка
static class cl_dg_plight : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float on = (g_dg_fog_ready && g_dg_plight_ready) ? std::clamp(ps_dg_particle_light, 0.f, 1.f) : 0.f;
        cmd_list.set_c(C, on, ps_dg_particle_light_gain, float(ps_dg_particle_light_debug), 0.f);
    }
} binder_dg_plight;

// net639: dg_fog2 - x воздушная перспектива (dg_fog_aerial)
static class cl_dg_fog2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_fog_aerial * dg_world_mult(&ps_dg_fogw[0][4], 5), std::clamp(ps_dg_fog_aerial_sat, 0.f, 1.f), 0.f, 0.f); // net1038: x - по времени и погоде // net640: y
    }
} binder_dg_fog2;

// net640: dg_dew - x роса (0..1, x dg_dew), y спад по высоте (1/м, как туман), z низ слоя (м), w иней (0..1)
static class cl_dg_dew : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, g_dg_dew * ps_dg_dew, std::max(ps_dg_fog_height, 0.02f), g_dg_dew_base, g_dg_frost);
    }
} binder_dg_dew;

// net641: dg_sky_land - x сила маски «земли в кубе неба», y отладка
static class cl_dg_sky_land : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_sky_land, ps_dg_sky_land_debug ? 1.f : 0.f, 0.f, 0.f);
    }
} binder_dg_sky_land;

// net583: эпиполярные лучи солнца - x есть (итог этого кадра), y сила (уже в текстуре; 1)
static class cl_dg_epi : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, g_dg_epi_ready ? 1.f : 0.f, 1.f, 0.f, 0.f); }
} binder_dg_epi;

// net537: небо - физическая атмосфера: dg_sky xyz - на солнце (мир), w - доля; dg_sky_p x - яркость, y - готово
static class cl_dg_sky : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, g_dg_sky[0], g_dg_sky[1], g_dg_sky[2], g_dg_sky_ready ? g_dg_sky[3] : 0.f);
    }
} binder_dg_sky;
static class cl_dg_sky_p : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, g_dg_sky[4], g_dg_sky_ready ? 1.f : 0.f, g_dg_sky[5], g_dg_sky[6]); // net541: z - цвет неба погоды; net542: w - тон ЗП
    }
} binder_dg_sky_p;
// net549: облака DG - x сила в небе (0 - нет: кадр без облаков), yzw - запас
static class cl_dg_clouds : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, g_dg_sky_ready ? g_dg_clouds[0] : 0.f, g_dg_clouds[1], g_dg_clouds[2], g_dg_clouds[3]);
    }
} binder_dg_clouds;
// net588: облака DG - xy сдвиг ветром (км), z период рисунка (ячеек на 48 км)
static class cl_dg_clouds2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, g_dg_clouds2[0], g_dg_clouds2[1], g_dg_clouds2[2], g_dg_clouds2[3]);
    }
} binder_dg_clouds2;
// net596: дождь - x радиус кольца выборок карты дождя (мелкий навес не держит сухо), 0 - как в ЗП
static class cl_dg_rain : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, std::max(ps_dg_rain_cover, 0.f), ps_dg_rain_hemi, ps_dg_rain_hemi_width, float(ps_dg_rain_debug)); } // net613: y/z - мокро по hemi; net619: w - показ
} binder_dg_rain;
// net614: лужи - x уровень, y доля площади, z размер пятен (0 - выкл), w дождь сейчас
static class cl_dg_puddle : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const bool on = ps_dg_wet_time > 0.f && ps_dg_puddles > 0.f;
        cmd_list.set_c(C, g_dg_puddle, ps_dg_puddles, on ? std::max(ps_dg_puddle_size, 0.1f) : 0.f, g_dg_rain_now);
    }
} binder_dg_puddle;
// net1053: карта высот земли уровня ($user$ground_h) - dg_ground_uv: мир -> uv; dg_ground: x сила низин, y мип радиуса
// сглаживания, z глубина низины (м), w карта есть; dg_ground2: x ymin, y диапазон высоты, z сила потока, w шаг градиента (м)
static class cl_dg_ground_uv : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& p = dg_ground_h_params;
        cmd_list.set_c(C, p.su, p.ou, p.sv, p.ov);
    }
} binder_dg_ground_uv;
static class cl_dg_ground : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& p = dg_ground_h_params;
        const bool on = p.valid && ps_dg_wet_time > 0.f;
        const float mip = std::max(std::log2(std::max(ps_dg_puddle_low_radius, 1.f) / std::max(p.cell, 0.1f)), 0.f);
        cmd_list.set_c(C, on ? std::clamp(ps_dg_puddle_low, 0.f, 1.f) : 0.f, mip, std::max(ps_dg_puddle_low_depth, 0.02f),
            p.valid ? 1.f + (p.has_depth ? std::clamp(ps_dg_puddle_fill, 0.f, 1.f) : 0.f) : 0.f); // net1371: w - 0 нет карты, 1 + доля заливки впадин
    }
} binder_dg_ground;
static class cl_dg_ground2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& p = dg_ground_h_params;
        const bool on = p.valid && ps_dg_wet_time > 0.f;
        cmd_list.set_c(C, p.ymin, p.yrange, on ? std::clamp(ps_dg_flow, 0.f, 1.f) : 0.f, 2.f);
    }
} binder_dg_ground2;
// net1026 (§3.20а, задача B): мокрая кладка по рельефу - x мокрость плёнки (копится дождём, сохнет), y сила,
// z подтёки, w дождь сейчас
static class cl_dg_wet_relief : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, g_dg_wet, std::max(ps_dg_wet_relief, 0.f), std::clamp(ps_dg_wet_relief_streaks, 0.f, 2.f),
            g_dg_rain_now);
    }
} binder_dg_wet_relief;
// net1033 (§3.20а, A(1)): x - сила впадины рельефа (POM) для источников света
static class cl_dg_cavity : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, std::clamp(ps_dg_cavity, 0.f, 1.f), 0.f, 0.f, 0.f); }
} binder_dg_cavity;
// net1034: свет неба (окружающий и отражение неба) по времени суток и погоде - оттенок x сила (rgb), насыщенность (w).
// Время - по высоте солнца (ночь < -14 град... день > 18 град, между - рассвет/закат по часу), погода - модуляция
// поверх: пасмурно (облачность DG), дождь, туман, гроза. Все слоты 1 - как было
// net1038: веса мира на кадр - общие для цвета неба, атмосферы и тумана (раз в кадр)
void dg_world_weights(float time_w[4], float event_w[4])
{
    static u32 s_frame = u32(-1);
    static float s_t[4] = {1, 0, 0, 0}, s_e[4] = {};
    const u32 frame = RHost().Frame().dwFrame;
    if (frame != s_frame && RHost().HasLevel())
    {
        s_frame = frame;
        const auto& e = RHost().Environment().Descriptor();
        const float elev = rad2deg(std::asin(std::clamp(-e.sky_sun_dir.y, -1.f, 1.f)));
        const auto sstep = [](float a, float b, float x) {
            const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
            return t * t * (3.f - 2.f * t);
        };
        const float w_day = sstep(4.f, 18.f, elev);
        const float w_night = 1.f - sstep(-14.f, -4.f, elev);
        const float w_tw = std::max(0.f, 1.f - w_day - w_night);
        const bool morning = std::fmod(e.world_seconds, 86400.0) < 43200.0;
        s_t[0] = w_day;
        s_t[1] = morning ? w_tw : 0.f;
        s_t[2] = morning ? 0.f : w_tw;
        s_t[3] = w_night;
        s_e[0] = std::clamp(e.dg_clouds[EnvDescriptorData::dgc_cover], 0.f, 1.f);
        s_e[1] = std::clamp(e.rain_density, 0.f, 1.f);
        s_e[2] = std::clamp(e.fog_density, 0.f, 1.f);
        s_e[3] = std::clamp(e.dg_clouds[EnvDescriptorData::dgc_storm], 0.f, 1.f);
    }
    for (int i = 0; i < 4; ++i)
    {
        time_w[i] = s_t[i];
        event_w[i] = s_e[i];
    }
}
float dg_world_mult(const float* p, int stride)
{
    float tw[4], ew[4];
    dg_world_weights(tw, ew);
    float v = 0.f;
    for (int s = 0; s < 4; ++s)
        v += tw[s] * p[s * stride];
    for (int k = 0; k < 4; ++k)
        v *= 1.f + (p[(4 + k) * stride] - 1.f) * ew[k];
    return std::max(v, 0.f);
}
// net1037: значения слотов на кадр (общие для dg_skylight, dg_skylight2, dg_skylight3) - r, g, b, сила, насыщенность, замена
static void dg_skylight_values(float v[6])
{
    for (int p = 0; p < 6; ++p)
        v[p] = p < 5 ? 1.f : 0.f;
    if (!ps_dg_skylight || !RHost().HasLevel())
        return;
    float wt[4], ev[4];
    dg_world_weights(wt, ev); // net1038
    for (int p = 0; p < 6; ++p)
    {
        v[p] = 0.f;
        for (int s = 0; s < 4; ++s)
            v[p] += wt[s] * ps_dg_skylight_v[s][p];
    }
    for (int k = 0; k < 4; ++k)
    {
        const float* q = ps_dg_skylight_v[4 + k];
        const float w = ev[k] * q[5]; // оттенок события действует по его «замене»
        for (int p = 0; p < 3; ++p)
            v[p] = v[p] + (v[p] * q[p] - v[p]) * w;
        v[3] *= 1.f + (q[3] - 1.f) * ev[k]; // сила и насыщенность - всегда
        v[4] *= 1.f + (q[4] - 1.f) * ev[k];
        v[5] = v[5] + (1.f - v[5]) * w;
    }
}
// net1034/1037: цвет неба по времени суток и погоде - rgb оттенок (яркость 1), w сила
static class cl_dg_skylight : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        float v[6];
        dg_skylight_values(v);
        const float l = std::max(0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2], 1e-3f);
        cmd_list.set_c(C, v[0] / l, v[1] / l, v[2] / l, v[3]);
    }
} binder_dg_skylight;
// net1037: x насыщенность, y замена цвета, z доля на небе, w на тумане
static class cl_dg_skylight2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        float v[6];
        dg_skylight_values(v);
        const bool on = ps_dg_skylight != 0;
        cmd_list.set_c(C, v[4], v[5], on ? std::clamp(ps_dg_skylight_dome, 0.f, 1.f) : 0.f,
            on ? std::clamp(ps_dg_skylight_fog, 0.f, 1.f) : 0.f);
    }
} binder_dg_skylight2;
// net1037: x доля на отражениях неба, y на свете от неба
static class cl_dg_skylight3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const bool on = ps_dg_skylight != 0;
        cmd_list.set_c(C, on ? std::clamp(ps_dg_skylight_refl, 0.f, 1.f) : 0.f,
            on ? std::clamp(ps_dg_skylight_light, 0.f, 1.f) : 0.f, 0.f, 0.f);
    }
} binder_dg_skylight3;

// mm22: кадру лучами - те же числа, что binder_dg_fog, _fog2, _skylight и _skylight2 дают сборке кадра (lw_draw.h)
void lw_path_numbers(float fog[4], float fog2[2], float tint[4], float grade[4])
{
    constexpr float near_z = 0.5f;
    fog[0] = g_dg_fog_ready ? 1.f : 0.f;
    fog[1] = near_z;
    fog[2] = 1.f / std::log(std::max(ps_dg_fog_far, 2.f * near_z) / near_z);
    fog[3] = ps_dg_fog_strength;
    fog2[0] = ps_dg_fog_aerial * dg_world_mult(&ps_dg_fogw[0][4], 5);
    fog2[1] = std::clamp(ps_dg_fog_aerial_sat, 0.f, 1.f);
    float v[6];
    dg_skylight_values(v);
    const float l = std::max(0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2], 1e-3f);
    const bool on = ps_dg_skylight != 0;
    tint[0] = v[0] / l;
    tint[1] = v[1] / l;
    tint[2] = v[2] / l;
    tint[3] = v[3];
    grade[0] = v[4];
    grade[1] = v[5];
    grade[2] = on ? std::clamp(ps_dg_skylight_dome, 0.f, 1.f) : 0.f;
    grade[3] = on ? std::clamp(ps_dg_skylight_fog, 0.f, 1.f) : 0.f;
}
// net556: луна в небе - dg_moon: xyz - на луну (мир), w - яркость диска (0 - нет: днём, за горизонтом, механика
// выкл); dg_moon_sun: xyz - на солнце (сторона освещения - фаза), w - угловой радиус диска, рад
static class cl_dg_moon : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& e = RHost().Environment().Descriptor();
        const float up = -e.moon_dir.y;
        const float vis = e.celestial ? std::clamp((up + 0.02f) / 0.04f, 0.f, 1.f) : 0.f;
        // днём луна бледнеет на ярком небе: доля по высоте солнца (-sky_sun_dir.y)
        const float day = std::clamp((-e.sky_sun_dir.y + 0.05f) / 0.25f, 0.f, 1.f);
        cmd_list.set_c(C, -e.moon_dir.x, -e.moon_dir.y, -e.moon_dir.z, ps_dg_moon_bright * vis * (1.f - 0.85f * day));
    }
} binder_dg_moon;
static class cl_dg_moon_sun : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& e = RHost().Environment().Descriptor();
        cmd_list.set_c(C, -e.sky_sun_dir.x, -e.sky_sun_dir.y, -e.sky_sun_dir.z, ps_dg_moon_size * 0.00452f);
    }
} binder_dg_moon_sun;
// net558: тень облаков - dg_cshadow_0/1: строки точка вида (xyz, 1) -> uv карты; dg_cshadow: x - сила (0 - нет)
template <int Row>
class cl_dg_cshadow_row : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float* r = g_dg_cshadow + Row * 4;
        cmd_list.set_c(C, r[0], r[1], r[2], r[3]);
    }
};
static cl_dg_cshadow_row<0> binder_dg_cshadow_0;
static cl_dg_cshadow_row<1> binder_dg_cshadow_1;
static class cl_dg_cshadow : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, g_dg_cshadow[8], 0.f, 0.f, 0.f); }
} binder_dg_cshadow;
// net557: звёзды - dg_stars_m0..2: столбцы поворота экватор -> мир (мир -> экватор: e = (dot(m0,d), dot(m1,d),
// dot(m2,d))); dg_stars_p: x - радиан на пиксель, y - яркость (x ночь: видны с сумерек; 0 - нет), z - время, с
template <int Col>
class cl_dg_stars_m : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float* m = RHost().Environment().Descriptor().eq_to_world;
        // w: m0 - первая строка линий созвездий, m1 - число отрезков, m2 - линии вкл (dg_stars_lines)
        const float w = Col == 0 ? g_dg_star_lines[0] : (Col == 1 ? g_dg_star_lines[1] : (ps_dg_stars_lines ? 1.f : 0.f));
        cmd_list.set_c(C, m[0 * 3 + Col], m[1 * 3 + Col], m[2 * 3 + Col], w);
    }
};
static cl_dg_stars_m<0> binder_dg_stars_m0;
static cl_dg_stars_m<1> binder_dg_stars_m1;
static cl_dg_stars_m<2> binder_dg_stars_m2;
static class cl_dg_stars_p : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& e = RHost().Environment().Descriptor();
        const float sun_el = std::asin(std::clamp(-e.sky_sun_dir.y, -1.f, 1.f)) * (180.f / PI);
        const float night = std::clamp((-4.f - sun_el) / 10.f, 0.f, 1.f); // -4° .. -14°
        const float on = e.celestial && g_dg_stars_ready ? ps_dg_stars * night : 0.f;
        const float h = float(std::max(RHost().Frame().dwHeight, 1u));
        const float fov = deg2rad(RHost().View().fFOV);
        cmd_list.set_c(C, fov / h, on, RHost().Frame().fTimeGlobal, 0.f);
    }
} binder_dg_stars_p;

// net449: GTAO в сборке 1 - x затенение бликов (dg_gtao_spec), y многократное отражение (dg_gtao_bounce)
static class cl_dg_gtao_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_gtao_spec, ps_dg_gtao_bounce, 0.f, 0.f);
    }
} binder_dg_gtao_params;

// net453: тени солнца нового пути - x полоса перехода между каскадами (r2_sun_cascade_band), y кадр (шум дизеринга);
// net605: z - мягкость края (dg_sun_soft: полутень по расстоянию до заслонителя, 0 - прежний PCF)
static class cl_dg_sun_params : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r2_sun_cascade_band, float(RHost().Frame().dwFrame % 64), std::max(ps_dg_sun_soft, 0.f), 0.f);
    }
} binder_dg_sun_params;

// net459 (G2): трава в цвете земли - dg_grass_far: мир -> uv текстуры слотов; dg_grass_far2: x сила (0 - выкл.,
// и если текстуры нет), y начало перехода (м), z 1/длина перехода; dg_v2w - вид -> мир (точка G-буфера)
static class cl_dg_grass_far : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& p = dg_grass_far_params;
        cmd_list.set_c(C, p.su, p.ou, p.sv, p.ov);
    }
} binder_dg_grass_far;

static class cl_dg_grass_far2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float radius = std::max(dm_fade, 1.f); // радиус травы, м (r__detail_radius - 0,5)
        const float start = radius * std::clamp(ps_r__detail_far_start, 0.f, 0.95f);
        const float len = std::max(radius - start, 1.f);
        const float strength = dg_grass_far_params.valid ? std::clamp(ps_r__detail_far, 0.f, 1.f) : 0.f;
        const float debug = dg_grass_far_params.valid ? float(ps_r__detail_far_debug) : 0.f; // 1 цвет, 2 плотность
        cmd_list.set_c(C, std::max(strength, debug), start, 1.f / len, debug);
    }
} binder_dg_grass_far2;

// net459: x множитель плотности (r__detail_far_density), y множитель цвета (r__detail_far_gain)
static class cl_dg_grass_far3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_r__detail_far_density, ps_r__detail_far_gain, 0.f, 0.f);
    }
} binder_dg_grass_far3;

// net705 (B1): смешивание земли по высоте - x сила, y ширина перехода, z запас, w отладка
static class cl_dg_terrain : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_dg_terrain_hblend, 0.f, 1.f), ps_dg_terrain_hblend_depth,
            ps_dg_terrain_slope, float(ps_dg_terrain_debug)); // net707: z - порог крутизны склона
    }
} binder_dg_terrain;

// net909 (FP2): земля вдали - крупный слой детали: x сила, y начало (м), z 1 / длина перехода, w масштаб слоя
static class cl_dg_terrain2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_dg_terrain_far, 0.f, 1.f), ps_dg_terrain_far_start,
            1.f / std::max(ps_dg_terrain_far_length, 1.f), std::clamp(ps_dg_terrain_far_scale, 0.01f, 1.f));
    }
} binder_dg_terrain2;

// net1011 (dg_plan §3.20, шаг 5): x - доля карт высот (альфа bump#) в смешивании слоёв земли вместо яркости (0 - как
// net705), y - вода в швах при дожде (сила), z - высота уровня воды (доля глубины рельефа), w - запас
static class cl_dg_terrain3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_dg_terrain_hmap, 0.f, 1.f), std::clamp(ps_dg_terrain_seams_wet, 0.f, 2.f),
            std::clamp(ps_dg_terrain_seams_level, 0.f, 1.f), 0.f);
    }
} binder_dg_terrain3;

// net706 (I1): комнаты за окнами - x сила, y отладка; net708 (I2): z доля комнат со светом (dg_interior_lights,
// 0 - мёртвый город), w свечение = ночь x dg_interior_glow; ночь - по яркости солнца/луны погоды (ночью - луна, тусклая)
static class cl_dg_interior : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        // net710: ночь - по времени суток игры (по яркости луны не выходило: луна погоды ЗП яркая, ночь была 0):
        // 20-21 ч - зажигаются, 5-6 ч - гаснут
        const auto& env = RHost().Environment().Descriptor();
        const float hours = float(std::fmod(env.world_seconds, 86400.0) / 3600.0); // net585: дни * 86400 + время суток
        float night = std::clamp(std::max(hours - 20.f, 6.f - hours), 0.f, 1.f);
        if (!env.celestial) // время мира ставит только небесная механика (env_celestial 1); без неё - яркость солнца
        {
            const Fvector& sc = env.sun_color;
            night = std::clamp((0.35f - (0.2126f * sc.x + 0.7152f * sc.y + 0.0722f * sc.z)) / 0.25f, 0.f, 1.f);
        }
        const float lights = std::clamp(ps_dg_interior_lights, 0.f, 1.f);
        cmd_list.set_c(C, std::clamp(ps_dg_interior, 0.f, 1.f), float(ps_dg_interior_debug), lights,
            lights > 0.f ? night * std::max(ps_dg_interior_glow, 0.f) : 0.f);
    }
} binder_dg_interior;

// net710: размеры комнат за окнами - x отступ стен, y пол ниже окна, z потолок выше окна, w глубина (м)
static class cl_dg_interior2 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, ps_dg_interior_wall, ps_dg_interior_floor, ps_dg_interior_ceil, ps_dg_interior_depth);
    }
} binder_dg_interior2;

// net712: x доля штор (dg_interior_curtains), y доля мебели (dg_interior_furniture)
static class cl_dg_interior3 : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_dg_interior_curtains, 0.f, 1.f), std::clamp(ps_dg_interior_furniture, 0.f, 1.f),
            0.f, 0.f);
    }
} binder_dg_interior3;

// net714: линзы (фары, приборы) - x сила, y отладка, z глубина чаши фары, w глубина циферблата (доли радиуса)
static class cl_dg_lens : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, std::clamp(ps_dg_lens, 0.f, 1.f), float(ps_dg_lens_debug), ps_dg_lens_depth, ps_dg_lens_gauge_depth);
    }
} binder_dg_lens;

static class cl_dg_v2w : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, RHost().View().mInvView); }
} binder_dg_v2w;

static class cl_sun_shafts_intensity : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const auto& env = RHost().Environment().Descriptor();
        const float fValue = env.m_fSunShaftsIntensity;
        cmd_list.set_c(C, fValue, fValue, fValue, 0.f);
    }
} binder_sun_shafts_intensity;

static class cl_alpha_ref : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        // TODO: OGL: Implement AlphaRef.
#   if defined(USE_DX11)
        cmd_list.StateManager.BindAlphaRef(C);
#   endif
    }
} binder_alpha_ref;

// Defined in ResourceManager.cpp
IReader* open_shader(pcstr shader);

// Check shadow cascades type (old SOC/CS or new COP)
static bool must_enable_old_cascades()
{
    bool oldCascades = false;
#if RENDER != R_R1
    {
        IReader* accumSunNear = open_shader("accum_sun_near.ps");
        R_ASSERT3(accumSunNear, "Can't open shader", "accum_sun_near.ps");
        do
        {
            xr_string str(static_cast<cpcstr>(accumSunNear->pointer()), accumSunNear->length());

            pcstr begin = strstr(str.c_str(), "float4");
            if (!begin)
                break;

            begin = strstr(begin, "main");
            if (!begin)
                break;

            cpcstr end = strstr(begin, "SV_Target");
            if (!end)
                break;

            str.assign(begin, end);
            cpcstr ptr = str.data();

            if (strstr(ptr, "v2p_TL2uv"))
            {
                oldCascades = true;
            }
            else if (strstr(ptr, "v2p_volume"))
            {
                oldCascades = false;
            }
        } while (false);
        FS.r_close(accumSunNear);
    }
#endif
    return oldCascades;
}

// Returns true if compute shaders for HDAO Ultra exist
[[maybe_unused]] static bool ssao_hdao_cs_shaders_exist()
{
    IReader* hdao_cs      = open_shader("ssao_hdao.cs");
    IReader* hdao_cs_msaa = open_shader("ssao_hdao_msaa.cs");

    const bool exist      = hdao_cs && hdao_cs_msaa;

    FS.r_close(hdao_cs);
    FS.r_close(hdao_cs_msaa);

    return exist;
}

//////////////////////////////////////////////////////////////////////////
// Just two static storage
void CRender::create()
{
    ZoneScoped;
    apply_pipeline(); // net776: до опций, целей и шейдеров

    RHost().SeqFrame().Add(this, REG_PRIORITY_HIGH + 0x12345678);

    m_skinning = -1;
    m_MSAASample = -1;

    // hardware
    o.mrt = (HW.Caps.raster.dwMRT_count >= 3);
    o.mrtmixdepth = (HW.Caps.raster.b_MRT_mixdepth);

    // Check for NULL render target support
    o.nullrt = false;

    /*
    if (o.nullrt)		{
    Msg				("* NULLRT supported and used");
    };
    */
    if (o.nullrt)
    {
        Msg("* NULLRT supported");

        //.	    _tzset			();
        //.		??? _strdate	( date, 128 );	???
        //.		??? if (date < 22-march-07)
        if (0)
        {
            u32 device_id = HW.Caps.id_device;
            bool disable_nullrt = false;
            switch (device_id)
            {
            case 0x190:
            case 0x191:
            case 0x192:
            case 0x193:
            case 0x194:
            case 0x197:
            case 0x19D:
            case 0x19E:
            {
                disable_nullrt = true; // G80
                break;
            }
            case 0x400:
            case 0x401:
            case 0x402:
            case 0x403:
            case 0x404:
            case 0x405:
            case 0x40E:
            case 0x40F:
            {
                disable_nullrt = true; // G84
                break;
            }
            case 0x420:
            case 0x421:
            case 0x422:
            case 0x423:
            case 0x424:
            case 0x42D:
            case 0x42E:
            case 0x42F:
            {
                disable_nullrt = true; // G86
                break;
            }
            }
            if (disable_nullrt)
                o.nullrt = false;
        }
        if (o.nullrt)
            Msg("* ...and used");
    }

    // SMAP / DST
    o.HW_smap_FETCH4 = FALSE;
    o.HW_smap = true;
    o.HW_smap_PCF = o.HW_smap;

    if (o.HW_smap)
    {
#if defined(USE_DX11)
        //	For ATI it's much faster on DX11 to use D32F format
        if (HW.Caps.id_vendor == 0x1002)
            o.HW_smap_FORMAT = D3DFMT_D32F_LOCKABLE;
        else
#endif
        {
            o.HW_smap_FORMAT = D3DFMT_D24X8;
        }
        Msg("* HWDST/PCF supported and used");
    }

    o.fp16_filter = true;
    o.fp16_blend = true;

    // emulate ATI-R4xx series
    if (strstr(Core.Params, "-r4xx"))
    {
        o.mrtmixdepth = FALSE;
        o.HW_smap = FALSE;
        o.HW_smap_PCF = FALSE;
        o.fp16_filter = FALSE;
        o.fp16_blend = FALSE;
    }

    VERIFY2(o.mrt && (HW.Caps.raster.dwInstructions >= 256), "Hardware doesn't meet minimum feature-level");
    if (o.mrtmixdepth)
        o.albedo_wo = FALSE;
    else if (o.fp16_blend)
        o.albedo_wo = FALSE;
    else
        o.albedo_wo = TRUE;

    // nvstencil on NV40 and up
    // nvstencil should be enabled only for GF 6xxx and GF 7xxx
    // if hardware support early stencil (>= GF 8xxx) stencil reset trick only
    // slows down.
    o.nvstencil = FALSE;
    if (strstr(Core.Params, "-nonvs"))
        o.nvstencil = FALSE;

    // nv-dbt
    o.nvdbt = false;

    if (o.nvdbt)
        Msg("* NV-DBT supported and used");

    o.ffp = false;

    // options (smap-pool-size)
    if (strstr(Core.Params, "-smap1024"))
        o.smapsize = 1024;
    else if (strstr(Core.Params, "-smap1536"))
        o.smapsize = 1536;
    else if (strstr(Core.Params, "-smap2048"))
        o.smapsize = 2048;
    else if (strstr(Core.Params, "-smap2560"))
        o.smapsize = 2560;
    else if (strstr(Core.Params, "-smap3072"))
        o.smapsize = 3072;
    else if (strstr(Core.Params, "-smap4096"))
        o.smapsize = 4096;
    else if (strstr(Core.Params, "-smap8192"))
        o.smapsize = 8192;
    else
        o.smapsize = ps_r2_smapsize;

    // gloss
    cpcstr g = strstr(Core.Params, "-gloss ");
    o.forcegloss = g ? TRUE : FALSE;
    if (g)
    {
        o.forcegloss_v = float(atoi(g + xr_strlen("-gloss "))) / 255.f;
    }

    // options
    o.bug = (strstr(Core.Params, "-bug")) ? TRUE : FALSE;
    o.sunfilter = (strstr(Core.Params, "-sunfilter")) ? TRUE : FALSE;
    //.	o.sunstatic			= (strstr(Core.Params,"-sunstatic"))?	TRUE	:FALSE	;
    o.sunstatic = ps_r2_sun_static;
    o.advancedpp = ps_r2_advanced_pp;
#if defined(USE_DX11)
    o.volumetricfog = ps_r2_ls_flags.test(R3FLAG_VOLUMETRIC_SMOKE);
    if (o.volumetricfog && !strcmp(dg::render_api(), "vulkan")) // net1129: 3DFluid - геометрические шейдеры R4 (Vulkan: потом)
    {
        o.volumetricfog = false;
        Msg("~ dg: volumetric smoke (3DFluid, geometry shaders) is off on Vulkan");
    }
#endif
    o.sjitter = (strstr(Core.Params, "-sjitter")) ? TRUE : FALSE;
    o.depth16 = (strstr(Core.Params, "-depth16")) ? TRUE : FALSE;
    o.noshadows = (strstr(Core.Params, "-noshadows")) ? TRUE : FALSE;
    o.Tshadows = (strstr(Core.Params, "-tsh")) ? TRUE : FALSE;
    o.oldshadowcascades = must_enable_old_cascades() || ps_r2_ls_flags_ext.test(R2FLAGEXT_SUN_OLD);
    o.mblur = (strstr(Core.Params, "-mblur")) ? TRUE : FALSE;
    o.distortion_enabled = (strstr(Core.Params, "-nodistort")) ? FALSE : TRUE;
    o.distortion = o.distortion_enabled;
    o.disasm = (strstr(Core.Params, "-disasm")) ? TRUE : FALSE;
    o.forceskinw = (strstr(Core.Params, "-skinw")) ? TRUE : FALSE;

    options_pipeline(); // net780 (A3.2b): опции, зависящие от конвейера - и при переключении на лету

    o.minmax_sm = ps_r3_minmax_sm;
    o.minmax_sm_screenarea_threshold = 1600 * 1200;

#if defined(USE_DX11)
    o.tessellation =
        HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0 && ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION);
    if (o.tessellation && !strcmp(dg::render_api(), "vulkan"))
    {
        o.tessellation = false;
        Msg("~ dg: tessellation (hull/domain shaders) is off on Vulkan");
    }
    o.support_rt_arrays = true;
#else
    o.support_rt_arrays = false;
#endif

    if (o.minmax_sm == MMSM_AUTODETECT)
    {
        o.minmax_sm = MMSM_OFF;

        //	AMD device
        if (HW.Caps.id_vendor == 0x1002)
        {
            if (ps_r_sun_quality >= 3)
                o.minmax_sm = MMSM_AUTO;
            else if (ps_r_sun_shafts >= 2)
            {
                o.minmax_sm = MMSM_AUTODETECT;
                //	Check resolution in runtime in use_minmax_sm_this_frame
                o.minmax_sm_screenarea_threshold = 1600 * 1200;
            }
        }

        //	NVidia boards
        if (HW.Caps.id_vendor == 0x10DE)
        {
            if (ps_r_sun_shafts >= 2)
            {
                o.minmax_sm = MMSM_AUTODETECT;
                //	Check resolution in runtime in use_minmax_sm_this_frame
                o.minmax_sm_screenarea_threshold = 1280 * 1024;
            }
        }
    }

    // constants
    Resources->RegisterConstantSetup("parallax", &binder_parallax);
    Resources->RegisterConstantSetup("dg_pom", &binder_dg_pom); // net825
    Resources->RegisterConstantSetup("dg_terrain_pom", &binder_dg_terrain_pom); // net1009
    Resources->RegisterConstantSetup("dg_pom_mat", &binder_dg_pom_mat_default); // net1013
    Resources->RegisterConstantSetup("dg_pom_lod", &binder_dg_pom_lod); // net1016
    Resources->RegisterConstantSetup("dg_pom_tess", &binder_dg_pom_tess); // net1017
    Resources->RegisterConstantSetup("dg_pom_tess2", &binder_dg_pom_tess2); // net1024
    Resources->RegisterConstantSetup("dg_pom_tess3", &binder_dg_pom_tess3); // net1050
    Resources->RegisterConstantSetup("dg_t_tess", &binder_dg_t_tess); // net1043
    Resources->RegisterConstantSetup("dg_phong", &binder_dg_phong); // net1044
    Resources->RegisterConstantSetup("dg_phong2", &binder_dg_phong2); // net1056
    Resources->RegisterConstantSetup("dg_gb", &binder_dg_gb); // net1063
    Resources->RegisterConstantSetup("water_intensity", &binder_water_intensity);
    Resources->RegisterConstantSetup("sun_shafts_intensity", &binder_sun_shafts_intensity);
    Resources->RegisterConstantSetup("dg_gtao_params", &binder_dg_gtao_params); // net449
    Resources->RegisterConstantSetup("dg_tonemap", &binder_dg_tonemap); // net472
    Resources->RegisterConstantSetup("dg_pbr", &binder_dg_pbr); // net475
    Resources->RegisterConstantSetup("dg_pbr2", &binder_dg_pbr2); // net476
    Resources->RegisterConstantSetup("dg_light_dbg", &binder_dg_light_dbg); // net607
    Resources->RegisterConstantSetup("dg_ssr_water", &binder_dg_ssr_water); // net480
    Resources->RegisterConstantSetup("dg_ssr_water2", &binder_dg_ssr_water2); // net481
    Resources->RegisterConstantSetup("dg_water", &binder_dg_water); // net666
    Resources->RegisterConstantSetup("dg_water2", &binder_dg_water2); // net666
    Resources->RegisterConstantSetup("dg_water3", &binder_dg_water3); // net666
    Resources->RegisterConstantSetup("dg_water4", &binder_dg_water4); // net667
    Resources->RegisterConstantSetup("dg_wet", &binder_dg_wet); // net483
    Resources->RegisterConstantSetup("dg_foliage", &binder_dg_foliage); // net484
    Resources->RegisterConstantSetup("dg_foliage2", &binder_dg_foliage2); // net484
    Resources->RegisterConstantSetup("dg_alpha", &binder_dg_alpha); // net485
    Resources->RegisterConstantSetup("dg_skin", &binder_dg_skin); // net486
    Resources->RegisterConstantSetup("dg_skin2", &binder_dg_skin2); // net489
    Resources->RegisterConstantSetup("dg_fog", &binder_dg_fog); // net491
    Resources->RegisterConstantSetup("dg_plight", &binder_dg_plight); // net718
    Resources->RegisterConstantSetup("dg_fog2", &binder_dg_fog2); // net639
    Resources->RegisterConstantSetup("dg_dew", &binder_dg_dew); // net640
    Resources->RegisterConstantSetup("dg_sky_land", &binder_dg_sky_land); // net641
    Resources->RegisterConstantSetup("dg_epi", &binder_dg_epi); // net583
    Resources->RegisterConstantSetup("dg_sky", &binder_dg_sky); // net537
    Resources->RegisterConstantSetup("dg_sky_p", &binder_dg_sky_p);
    Resources->RegisterConstantSetup("dg_clouds", &binder_dg_clouds); // net549
    Resources->RegisterConstantSetup("dg_clouds2", &binder_dg_clouds2); // net588
    Resources->RegisterConstantSetup("dg_rain", &binder_dg_rain); // net596
    Resources->RegisterConstantSetup("dg_puddle", &binder_dg_puddle); // net614
    Resources->RegisterConstantSetup("dg_ground_uv", &binder_dg_ground_uv); // net1053
    Resources->RegisterConstantSetup("dg_ground", &binder_dg_ground);
    Resources->RegisterConstantSetup("dg_ground2", &binder_dg_ground2);
    Resources->RegisterConstantSetup("dg_wet_relief", &binder_dg_wet_relief); // net1026
    Resources->RegisterConstantSetup("dg_cavity", &binder_dg_cavity); // net1033
    Resources->RegisterConstantSetup("dg_skylight", &binder_dg_skylight); // net1034
    Resources->RegisterConstantSetup("dg_skylight2", &binder_dg_skylight2); // net1035
    Resources->RegisterConstantSetup("dg_skylight3", &binder_dg_skylight3); // net1037
    Resources->RegisterConstantSetup("dg_moon", &binder_dg_moon); // net556
    Resources->RegisterConstantSetup("dg_moon_sun", &binder_dg_moon_sun);
    Resources->RegisterConstantSetup("dg_cshadow_0", &binder_dg_cshadow_0); // net558
    Resources->RegisterConstantSetup("dg_cshadow_1", &binder_dg_cshadow_1);
    Resources->RegisterConstantSetup("dg_cshadow", &binder_dg_cshadow);
    Resources->RegisterConstantSetup("dg_stars_m0", &binder_dg_stars_m0); // net557
    Resources->RegisterConstantSetup("dg_stars_m1", &binder_dg_stars_m1);
    Resources->RegisterConstantSetup("dg_stars_m2", &binder_dg_stars_m2);
    Resources->RegisterConstantSetup("dg_stars_p", &binder_dg_stars_p);
    Resources->RegisterConstantSetup("dg_sun_params", &binder_dg_sun_params); // net453
    Resources->RegisterConstantSetup("dg_grass_far", &binder_dg_grass_far); // net459
    Resources->RegisterConstantSetup("dg_grass_far2", &binder_dg_grass_far2);
    Resources->RegisterConstantSetup("dg_grass_far3", &binder_dg_grass_far3);
    Resources->RegisterConstantSetup("dg_v2w", &binder_dg_v2w);
    Resources->RegisterConstantSetup("dg_terrain", &binder_dg_terrain); // net705
    Resources->RegisterConstantSetup("dg_terrain2", &binder_dg_terrain2); // net909
    Resources->RegisterConstantSetup("dg_terrain3", &binder_dg_terrain3); // net1011
    Resources->RegisterConstantSetup("dg_interior", &binder_dg_interior); // net706
    Resources->RegisterConstantSetup("dg_interior2", &binder_dg_interior2); // net710
    Resources->RegisterConstantSetup("dg_interior3", &binder_dg_interior3); // net712
    Resources->RegisterConstantSetup("dg_lens", &binder_dg_lens); // net714
    Resources->RegisterConstantSetup("pos_decompression_params", &binder_pos_decompress_params);
    Resources->RegisterConstantSetup("pos_decompression_params2", &binder_pos_decompress_params2);
    Resources->RegisterConstantSetup("m_AlphaRef", &binder_alpha_ref);
#if defined(USE_DX11)
    Resources->RegisterConstantSetup("triLOD", &binder_LOD);
#endif

    Target = make_target(); // Main target; net788

    Models = xr_new<CModelPool>();
    PSLibrary.OnCreate();
    HWOCC.occq_create(occq_size);

    rmNormal(RCache);
    q_sync_point.Create();

    report_options();

    //	TODO: OGL: Implement FluidManager.
#if defined(USE_DX11)
    FluidManager.Initialize(70, 70, 70);
    //	FluidManager.Initialize( 100, 100, 100 );
    // net446: лучи тумана - в разрешении сцены DG (их глубина - rt_Position сцены, RTWidth - кадр сцены)
    FluidManager.SetScreenSize(dg_render_w(), dg_render_h());
#endif
}

// Опись настроек рендера - по одной строке на подъём.
//
// Тот же приём, что и с описью уровня: она уже доказала, что уровень после свопа
// перезагружается до числа одинаково. Значит расходится что-то в самом рендере, а
// полей у него полсотни, и половина вычисляется из консольных значений, половина -
// из возможностей железа. Перебирать их по одному дороже, чем напечатать все разом
// и сравнить две строки: чистый подъём и подъём после свопа обязаны совпасть, а
// разошедшееся поле назовёт себя само.
void CRender::report_options()
{
    // Оговорка про mt_stale: o.mt_calculate/o.mt_render присваиваются не здесь, а
    // в Calculate() на каждом кадре. На чистом подъёме они ещё нули, после свопа
    // хранят значение прошлого кадра - расхождение 0/0 против 1/1 в двух описях
    // является следствием момента съёмки, а не разной настройкой.
    //
    // DX10Only и FeatureLevel есть только у DX-версии CHW: этот файл собирается
    // ещё и в xrRender_GL, где такого поля нет. Отсюда две ветки.
#if defined(USE_DX11)
    const u32 api_a = u32(HW.DX10Only);
    const u32 api_b = u32(HW.FeatureLevel);
#else
    const u32 api_a = 0;
    const u32 api_b = 0;
#endif

    DiagMsg("~ renderer options [api=%u/%X]: smap=%u rain_smap=%u advpp=%u sunstatic=%u oldcascades=%u rtarrays=%u "
        "hwsmap=%u/%u/%u fmt=%u depth16=%u mrt=%u mrtmixdepth=%u fp16=%u/%u albedo_wo=%u nullrt=%u "
        "sm4_1=%u msaa=%u/%u/%u/%u minmax=%u gbuf_opt=%u distortion=%u volfog=%u mblur=%u sunfilter=%u "
        "sjitter=%u noshadows=%u tshadows=%u gloss=%u/%.3f mt_stale=%u/%u",
        api_a, api_b, u32(o.smapsize), u32(o.rain_smapsize), u32(o.advancedpp), u32(o.sunstatic),
        u32(o.oldshadowcascades), u32(o.support_rt_arrays), u32(o.HW_smap), u32(o.HW_smap_PCF),
        u32(o.HW_smap_FETCH4), u32(o.HW_smap_FORMAT), u32(o.depth16), u32(o.mrt), u32(o.mrtmixdepth),
        u32(o.fp16_filter), u32(o.fp16_blend), u32(o.albedo_wo), u32(o.nullrt), u32(o.dx11_sm4_1),
        u32(o.msaa), u32(o.msaa_samples), u32(o.msaa_opt), u32(o.msaa_hybrid), u32(o.minmax_sm),
        u32(o.gbuffer_opt), u32(o.distortion), u32(o.volumetricfog), u32(o.mblur), u32(o.sunfilter),
        u32(o.sjitter), u32(o.noshadows), u32(o.Tshadows), u32(o.forcegloss), o.forcegloss_v,
        u32(o.mt_calculate), u32(o.mt_render));

    DiagMsg("~ renderer scalars: ls_flags=%08X ext=%08X gmaterial=%.3f tonemap(amount=%.3f mid=%.3f adapt=%.3f low=%.3f) "
        "sun_lumscale=%.3f/hemi=%.3f/amb=%.3f slight_fade=%.3f ssao=%u/%u sun_quality=%u sun_shafts=%u",
        ps_r2_ls_flags.flags, ps_r2_ls_flags_ext.flags, ps_r2_gmaterial,
        ps_r2_tonemap_amount, ps_r2_tonemap_middlegray, ps_r2_tonemap_adaptation, ps_r2_tonemap_low_lum,
        ps_r2_sun_lumscale, ps_r2_sun_lumscale_hemi, ps_r2_sun_lumscale_amb, ps_r2_slight_fade,
        ps_r_ssao, ps_r_ssao_mode, ps_r_sun_quality, ps_r_sun_shafts);
}

void gamesave_shot_poll(); // net926: dx11r_screenshot.cpp
void gamesave_shot_shutdown();
void fp4_release(); // net941: r2_R_render.cpp

void CRender::destroy()
{
    lw_draw_release(); // mm8 (LW3d): шейдер и геометрия мира библиотеки
    lw::shutdown(); // mm5 (LW3c): мир библиотеки - остановить его потоки чтения до сноса рендера
#if defined(USE_DX11)
    CTexture::AsyncShutdown(); // net921: фоновые текстуры и заглушка - до сноса устройства
#endif
    gamesave_shot_shutdown(); // net926
    fp4_release(); // net941
    m_target_elements[0].clear(); // net784
    m_target_elements[1].clear();
    xr_delete(m_targets[0]); // net788
    xr_delete(m_targets[1]);
    compare_release(); // net785
    dg_capture_release(); // net796
#if defined(USE_DX11)
    FluidManager.Destroy();
#endif
    q_sync_point.Destroy();
    HWOCC.occq_destroy();
    xr_delete(Models);
    xr_delete(Target);
    PSLibrary.OnDestroy();
    RHost().SeqFrame().Remove(this);
}

void CRender::reset_begin()
{
    ZoneScoped;
    // Wait for tasks to be done
    r_main.sync();
    r_sun.sync();
    r_sun_old.sync();
#if RENDER != R_R2
    r_rain.sync();
#endif

    Resources->reset_begin();

    // Update incremental shadowmap-visibility solver
    // BUG-ID: 10646
    {
        u32 it = 0;
        for (it = 0; it < Lights_LastFrame.size(); it++)
        {
            if (0 == Lights_LastFrame[it])
                continue;
            try
            {
                for (int id = 0; id < R__NUM_CONTEXTS; ++id)
                    Lights_LastFrame[it]->svis[id].resetoccq();
            }
            catch (...)
            {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }
        }
        Lights_LastFrame.clear();
    }

    //AVO: let's reload details while changed details options on vid_restart
    if (b_loaded && (dm_current_size != dm_size ||
        !fsimilar(ps_r__Detail_density, ps_current_detail_density) ||
        !fsimilar(ps_r__Detail_height, ps_current_detail_height)))
    {
        Details->Unload();
        xr_delete(Details);
    }
    //-AVO

    xr_delete(Target);
    xr_delete(m_targets[0]); // net788: и цели спящего конвейера (размер кадра меняется)
    xr_delete(m_targets[1]);
    HWOCC.occq_destroy();
    q_sync_point.Destroy();
}

// net776 (A3.2a): конвейер кадра - по r_pipeline при создании рендера. «Классика»: корневые dg_* - нейтральные
// (dg_pipeline_apply, копия игрока не трогается), MSAA как у R4, шейдеры r3, без опций сборки DG
void CRender::apply_pipeline()
{
    if (ps_r_pipeline_start >= 0) // net782: режим модуля (renderer_r4/renderer_dg)
        ps_r_pipeline = ps_r_pipeline_start;
    m_pipeline_new = ps_r_pipeline != 0;
    ps_r_pipeline_active = ps_r_pipeline; // net778
    dg_pipeline_apply(!m_pipeline_new);
    Msg("* render pipeline: %s (r_pipeline %d)", m_pipeline_new ? "new (DG)" : "classic (R4 picture)", ps_r_pipeline);
}

// net780 (A3.2b, doc/architecture_plan.md): смена конвейера на лету. Ресурсы (текстуры, геометрия, визуалы, сцена)
// общие и не трогаются; своё у конвейера - опции, цели кадра (CRenderTarget пересоздаётся) и элементы шейдеров
// (CResourceManager::switch_pipeline: у каждого Shader два набора, второй компилируется при первой смене и дальше
// только меняется местами - повторное переключение без компиляции)
void CRender::switch_pipeline()
{
    ZoneScoped;
    CTimer timer;
    timer.Start();
    r_main.sync();
    r_sun.sync();
    r_sun_old.sync();
    r_rain.sync();

    const float t_sync = timer.GetElapsed_sec() * 1000.f;
    const int from = m_pipeline_new ? 1 : 0;
    if (ps_r_keep_inactive)
    {
        // net788: цели уходящего конвейера живут (свои имена у «нового») - возврат без создания целей
        m_targets[from] = Target;
        Target = nullptr;
    }
    else
    {
        // net784: держим все элементы на время сноса целей; после него те, что держим только мы (ref_count 1), -
        // элементы шейдеров целей этого конвейера: оставить до следующего прихода в конвейер. Без этого его
        // CRenderTarget каждый раз заново создавал программы (~0,7 с под ASan, net783)
        xr_vector<ref_selement> hold;
        Resources->hold_elements(hold);
        xr_delete(Target); // до смены наборов: шейдеры целей уходят вместе с ними, а не компилируются впустую
        xr_vector<ref_selement>& keep = m_target_elements[m_pipeline_new ? 1 : 0];
        for (ref_selement& e : hold)
            if (e->ref_count == 1)
                keep.push_back(e);
    }
    const float t_drop = timer.GetElapsed_sec() * 1000.f;
    apply_pipeline();
    options_pipeline();
    Resources->mark_scripts_dirty(); // net788: до целей кадра - их шейдеры по скриптам нового конвейера
    // net788: цели кадра - до наборов шейдеров (их шейдеры создаются сразу в новом конвейере и не переводятся)
    const int to = m_pipeline_new ? 1 : 0;
    if (m_targets[to])
    {
        Target = m_targets[to];
        m_targets[to] = nullptr;
        // net789: размер сцены (m_dg_rw/rh, m_dg_scaled) считается в конструкторе CRenderTarget и общий у CRender -
        // цели «классики» его сбросили (без DLSS - 1:1). Вернуть по текущим настройкам; цели сцены держащегося
        // конвейера другого размера (DLSS/масштаб сменили, пока он спал) - пересоздать
        dg_render_dims_update();
        CRT* scene_rt = Target->rt_Position._get();
        if (scene_rt && (scene_rt->dwWidth != m_dg_rw || scene_rt->dwHeight != m_dg_rh))
        {
            Msg("~ render pipeline: kept targets are %ux%u, scene is %ux%u now - recreated", scene_rt->dwWidth,
                scene_rt->dwHeight, m_dg_rw, m_dg_rh);
            xr_delete(Target);
            Target = make_target();
        }
    }
    else
        Target = make_target();
    const float t_targets = timer.GetElapsed_sec() * 1000.f;
    const auto stats = Resources->switch_pipeline();
    const float t_shaders = timer.GetElapsed_sec() * 1000.f;
#if defined(USE_DX11)
    FluidManager.SetScreenSize(dg_render_w(), dg_render_h());
#endif
    cleanup_contexts();
    if (dxEnvironmentRender::s_active) // net788: стадии текстур неба - по новым элементам
        dxEnvironmentRender::s_active->refresh_stages();
    m_taa.prev_valid = false; // net789: история TAA держащихся целей - с кадра до смены, не брать
    m_bFirstFrameAfterReset = true;
    const float t_all = timer.GetElapsed_sec() * 1000.f;
    Msg("* render pipeline: switched to %s in %.0f ms (shaders: %u swapped, %u compiled, %u shared, %u orphaned, "
        "%u targets', %u current)",
        m_pipeline_new ? "new (DG)" : "classic (R4 picture)", t_all, stats.swapped, stats.compiled, stats.shared,
        stats.orphaned, stats.pinned, stats.current);
    // net783 (A3.4): из чего время; net788: цели - до шейдеров, «kept» - цели спящего конвейера держались
    Msg("* render pipeline: sync %.0f ms, targets drop %.0f ms, targets %s %.0f ms, shaders %.0f ms (scripts %.0f ms), "
        "rest %.0f ms",
        t_sync, t_drop - t_sync, ps_r_keep_inactive ? "kept/create" : "create", t_targets - t_drop,
        t_shaders - t_targets, stats.scripts_ms, t_all - t_shaders);
}

CRenderTarget* CRender::make_target()
{
    // net788: имена целей «нового» (Resources->pipeline_rt_name) - всё, что CRenderTarget создаёт как цели; известные
    // по r2_types.h - заранее (шейдер в конструкторе может взять текстуру цели раньше, чем она создана)
    for (pcstr n : { r2_RT_depth, r2_RT_MSAAdepth, r2_RT_P, r2_RT_N, r2_RT_albedo, r2_RT_velocity, r2_RT_dg_scene,
             r2_RT_accum, r2_RT_accum_temp, r2_RT_generic0, r2_RT_generic0_r, r2_RT_generic1, r2_RT_generic1_r,
             r2_RT_generic2, r2_RT_generic, r2_RT_ssao_temp, r2_RT_half_depth, r2_RT_bloom1, r2_RT_bloom2,
             r2_RT_luminance_t64, r2_RT_luminance_t8, r2_RT_luminance_src, r2_RT_smap_surf,
             r2_RT_smap_depth, r2_RT_smap_rain, r2_RT_smap_depth_minmax, r2_jitter_mipped })
        Resources->pipeline_rt_register(n);
    for (int i = 0; i < 16; ++i)
    {
        // шум (текстуры CRenderTarget, не цели) и пул экспозиции
        string64 n;
        xr_sprintf(n, "%s%d", r2_jitter, i);
        Resources->pipeline_rt_register(n);
        xr_sprintf(n, "%s_%d", r2_RT_luminance_pool, i);
        Resources->pipeline_rt_register(n);
    }
    Resources->m_rt_scope = true;
    CRenderTarget* t = xr_new<CRenderTarget>();
    Resources->m_rt_scope = false;
    return t;
}

void CRender::dg_gtao_options()
{
    // net448: GTAO DG вместо SSAO/HDAO/HBAO R4 - их пути (цели, проходы, макросы шейдеров) выключены; с MSAA - нет.
    // Снятые флаги после dg_gtao 0 + vid_restart не возвращаются (обычный SSAO в сборке 1 - да; HDAO/HBAO - после
    // перезапуска игры)
    o.dg_gtao = o.msaa || !pipeline_new() ? 0 : u32(std::clamp(ps_dg_gtao, 0, 2)); // net776: классика - без GTAO
    if (o.dg_gtao)
    {
        o.ssao_blur_on = o.ssao_opt_data = o.ssao_half_data = false;
        o.ssao_hdao = o.ssao_hbao = false;
    }
}

// net780 (A3.2b): опции, зависящие от конвейера (SSAO/HDAO/HBAO, MSAA, GTAO, G-буфер) - из create() и при
// переключении конвейера на лету (switch_pipeline): «новый» снимает SSAO и MSAA, «классика» должна их вернуть
void CRender::options_pipeline()
{
    o.ssao_blur_on = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_BLUR) && (ps_r_ssao != 0);
    o.ssao_opt_data = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_OPT_DATA) && (ps_r_ssao != 0);
    o.ssao_half_data = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HALF_DATA) && o.ssao_opt_data && (ps_r_ssao != 0);
#if defined(USE_DX11)
    o.ssao_hdao = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HDAO) && (ps_r_ssao != 0);
    o.ssao_ultra = HW.ComputeShadersSupported && ssao_hdao_cs_shaders_exist();
    o.ssao_hbao = !o.ssao_hdao && ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HBAO) && (ps_r_ssao != 0);
#else
#   error No graphics API selected or enabled!
#endif

    //	TODO: fix hbao shader to allow to perform per-subsample effect!
    if (o.ssao_hbao && HW.Caps.id_vendor == 0x1002)
        o.hbao_vectorized = true;
    else
        o.hbao_vectorized = false;

#if defined(USE_DX11)
    o.dx11_sm4_1 = ps_r2_ls_flags.test((u32)R3FLAG_USE_DX10_1);
    o.dx11_sm4_1 = o.dx11_sm4_1 && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1);
#else
#   error No graphics API selected or enabled!
#endif

    //	MSAA option dependencies
#if defined(USE_DX11)
    o.msaa = !!ps_r3_msaa;
    o.msaa_samples = (1 << ps_r3_msaa);

    o.msaa_opt = ps_r2_ls_flags.test(R3FLAG_MSAA_OPT);
    o.msaa_opt = o.msaa_opt && o.msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1) ||
        o.msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0);

    // o.msaa_hybrid	= ps_r2_ls_flags.test(R3FLAG_MSAA_HYBRID);
    o.msaa_hybrid = ps_r2_ls_flags.test((u32)R3FLAG_USE_DX10_1);
    o.msaa_hybrid &= !o.msaa_opt && o.msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1);
    // net470 (GB3): у DG MSAA нет - сглаживание TAA/DLSS (dg_plan 3.8); G-буфер 2, векторы, GTAO без MSAA.
    // r3_msaa остаётся настройкой R4 (net776: и конвейера «классика»)
    if (pipeline_new())
    {
        if (o.msaa)
            Msg("~ DG: r3_msaa %d ignored - DG uses TAA/DLSS instead of MSAA", ps_r3_msaa);
        o.msaa = false;
        o.msaa_samples = 1;
        o.msaa_opt = false;
        o.msaa_hybrid = false;
    }
#else
#   error No graphics API selected or enabled!
#endif
    dg_gtao_options(); // net448
    //	Allow alpha test MSAA for DX10.0

    // o.msaa_alphatest= ps_r2_ls_flags.test((u32)R3FLAG_MSAA_ALPHATEST);
    // o.msaa_alphatest= o.msaa_alphatest && o.msaa;

    // o.msaa_alphatest_atoc= (o.msaa_alphatest && !o.msaa_opt && !o.msaa_hybrid);

    o.msaa_alphatest = 0;
    if (o.msaa)
    {
        if (o.msaa_opt || o.msaa_hybrid)
        {
            if (ps_r3_msaa_atest == 1)
                o.msaa_alphatest = MSAA_ATEST_DX10_1_ATOC;
            else if (ps_r3_msaa_atest == 2)
                o.msaa_alphatest = MSAA_ATEST_DX10_1_NATIVE;
        }
        else
        {
            if (ps_r3_msaa_atest)
                o.msaa_alphatest = MSAA_ATEST_DX10_0_ATOC;
        }
    }

    o.gbuffer_opt = ps_r2_ls_flags.test(R3FLAG_GBUFFER_OPT);
    // net467 (DG): G-буфер 2 (dg_gbuffer 1, без MSAA). Шейдеры идут путём GBUFFER_OPTIMIZATION (s_position - вид
    // прежней упаковки поверх двух целей, common_samplers.h), поэтому gbuffer_opt включён
    o.dg_gbuffer = ps_dg_gbuffer != 0 && !o.msaa && pipeline_new(); // net776
    if (o.dg_gbuffer)
        o.gbuffer_opt = true;
    dg::set_gbuffer2(o.dg_gbuffer);
    Msg("* DG: G-buffer %s", o.dg_gbuffer ? "2 (depth R32F, normal octahedral RGBA16)" : "R4 layout");
}

void CRender::reset_end()
{
    ZoneScoped;
    q_sync_point.Create();
    HWOCC.occq_create(occq_size);

    dg_gtao_options(); // net448: dg_gtao меняется через vid_restart (цели и шейдеры сборки - заново)
    Target = make_target(); // net788

    //AVO: let's reload details while changed details options on vid_restart
    if (b_loaded && (dm_current_size != dm_size ||
        !fsimilar(ps_r__Detail_density, ps_current_detail_density) ||
        !fsimilar(ps_r__Detail_height, ps_current_detail_height)))
    {
        Details = xr_new<CDetailManager>();
        Details->Load();
    }
    //-AVO

#if defined(USE_DX11)
    // net446: лучи тумана - в разрешении сцены DG (их глубина - rt_Position сцены, RTWidth - кадр сцены)
    FluidManager.SetScreenSize(dg_render_w(), dg_render_h());
#endif

    cleanup_contexts();

    // Set this flag true to skip the first render frame,
    // that some data is not ready in the first frame (for example device camera position)
    m_bFirstFrameAfterReset = true;
}

void CRender::OnCameraUpdated()
{
    ZoneScoped;

    // Frustum
    ViewBase.CreateFromMatrix(RHost().View().mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    if ((!RHost().HasLevel() || RHost().MainMenuCanSkipSceneRendering()) /* net1004: мир под новым меню рисуется */)
        return;

    // Кадр, который не дойдёт до рендера (устройство потеряно, окно ещё не
    // показано хостом), не дойдёт и до Wait() этих задач - их ждут только из
    // Render(). Задача продолжала считать кэш травы, пока следующий кадр
    // перегружал Details при загрузке уровня: ACCESS_VIOLATION в
    // cache_Decompress на рабочем потоке. Не рендерим - не считаем.
    if (GetDeviceState() != DeviceState::Normal)
        return;

    // Одна задача HOM в полёте, по той же причине, что и у травы ниже.
    if (ProcessHOMTask)
        TaskScheduler->Wait(*ProcessHOMTask);
    ProcessHOMTask = &HOM.DispatchMTRender();
    if (Details)
        Details->DispatchMTCalc();
}

void CRender::OnFrame()
{
    ZoneScoped;
    gamesave_shot_poll(); // net926: картинка сохранения - чтение после забора, сжатие на фоне

    Models->DeleteQueue();
    Models->AsyncPoll(); // net934 (RS4.1): собранные на фоне базовые модели - доводка и регистрация
#if defined(USE_DX11)
    CTexture::AsyncPoll(); // net919 (RS2): готовые фоновые текстуры - вместо заглушек
#endif
    // net780 (A3.2b): r_pipeline сменили - конвейер меняется здесь, в начале кадра (прошлый кадр дорисован)
    compare_on_frame(); // net785
    g_pso_census.frame_tick.fetch_add(1, std::memory_order_relaxed); // net800
    // net782: до первого кадра конвейер держит режим (user.ltx и прочие ранние команды его не меняют)
    if (ps_r_pipeline_start >= 0)
    {
        ps_r_pipeline = ps_r_pipeline_start;
        ps_r_pipeline_start = -1;
    }
    if ((ps_r_pipeline != 0) != m_pipeline_new)
        switch_pipeline();

    if ((!RHost().HasLevel() || RHost().MainMenuCanSkipSceneRendering()) /* net1004: мир под новым меню рисуется */)
        return;
}


// Implementation
void CRender::renderer_detach() { renderer_rebuildable::release_all(); }
void CRender::renderer_attach() { renderer_rebuildable::rebuild_all(); }

IRender_ObjectSpecific* CRender::ros_create(IRenderable* parent)
{
    note_render_holder(rhk_ros, +1);
    return xr_new<CROS_impl>();
}
void CRender::ros_destroy(IRender_ObjectSpecific*& p)
{
    if (p)
        note_render_holder(rhk_ros, -1);
    xr_delete(p);
}
IRenderVisual* CRender::model_Create(LPCSTR name, IReader* data)
{
    note_render_holder(rhk_visual, +1);
    return Models->Create(name, data);
}
bool CRender::model_AsyncReady(pcstr name) // net934
{
    if (!ps_r__model_async)
        return true;
    return Models->AsyncRequest(name);
}

IRenderVisual* CRender::model_CreateChild(LPCSTR name, IReader* data)
{
    note_render_holder(rhk_visual, +1);
    return Models->CreateChild(name, data);
}
IRenderVisual* CRender::model_Duplicate(IRenderVisual* V)
{
    note_render_holder(rhk_visual, +1);
    return Models->Instance_Duplicate((dxRender_Visual*)V);
}

void CRender::model_Delete(IRenderVisual*& V, bool bDiscard)
{
    if (V)
        note_render_holder(rhk_visual, -1);
    dxRender_Visual* pVisual = (dxRender_Visual*)V;
    Models->Delete(pVisual, bDiscard);
    V = nullptr;
}

IRender_DetailModel* CRender::model_CreateDM(IReader* F)
{
    note_render_holder(rhk_dm, +1);
    CDetail* D = xr_new<CDetail>();
    D->Load(F);
    return D;
}

void CRender::model_Delete(IRender_DetailModel*& F)
{
    if (F)
    {
        note_render_holder(rhk_dm, -1);
        CDetail* D = (CDetail*)F;
        D->Unload();
        xr_delete(D);
        F = nullptr;
    }
}

IRenderVisual* CRender::model_CreatePE(LPCSTR name)
{
    PS::CPEDef* SE = PSLibrary.FindPED(name);
    R_ASSERT3(SE, "Particle effect doesn't exist", name);
    note_render_holder(rhk_visual, +1);
    return Models->CreatePE(SE);
}

bool CRender::model_ParticlesExist(pcstr name) // net628
{
    return name && (PSLibrary.FindPED(name) || PSLibrary.FindPGD(name));
}

IRenderVisual* CRender::model_CreateParticles(LPCSTR name)
{
    PS::CPEDef* SE = PSLibrary.FindPED(name);
    if (SE)
    {
        note_render_holder(rhk_visual, +1);
        return Models->CreatePE(SE);
    }

    PS::CPGDef* SG = PSLibrary.FindPGD(name);
    R_ASSERT3(SG, "Particle effect or group doesn't exist", name);
    note_render_holder(rhk_visual, +1);
    return Models->CreatePG(SG);
}
void CRender::models_Prefetch() { Models->Prefetch(); }
void CRender::models_Clear(bool b_complete) { Models->ClearPool(b_complete); }
ref_shader CRender::getShader(int id)
{
    VERIFY(id < int(Shaders.size()));
    return Shaders[id];
}
IRenderVisual* CRender::getVisual(int id)
{
    VERIFY(id < int(Visuals.size()));
    return Visuals[id];
}

VertexElement* CRender::getVB_Format(int id, bool alternative)
{
    if (alternative)
    {
        VERIFY(id < int(xDC.size()));
        return xDC[id].begin();
    }
    VERIFY(id < int(nDC.size()));
    return nDC[id].begin();
}

VertexStagingBuffer* CRender::getVB(int id, bool alternative)
{
    if (alternative)
    {
        VERIFY(id < int(xVBref.size()));
        return &xVB[xVBref[id].page];
    }
    VERIFY(id < int(nVBref.size()));
    return &nVB[nVBref[id].page];
}

u32 CRender::getVB_Offset(int id, bool alternative) const
{
    const auto& refs = alternative ? xVBref : nVBref;
    VERIFY(id < int(refs.size()));
    return refs[id].offset;
}

u32 CRender::getIB_Offset(int id, bool alternative) const
{
    const auto& refs = alternative ? xIBref : nIBref;
    VERIFY(id < int(refs.size()));
    return refs[id].offset;
}

IndexStagingBuffer* CRender::getIB(int id, bool alternative)
{
    if (alternative)
    {
        VERIFY(id < int(xIBref.size()));
        return &xIB[xIBref[id].page];
    }
    VERIFY(id < int(nIBref.size()));
    return &nIB[nIBref[id].page];
}

FSlideWindowItem* CRender::getSWI(int id)
{
    VERIFY(id < int(SWIs.size()));
    return &SWIs[id];
}

IRender_Light* CRender::light_create() { return Lights.Create(); }
IRender_Glow* CRender::glow_create() { return xr_new<CGlow>(); }
bool CRender::occ_visible(vis_data& P) { return HOM.visible(P); }
bool CRender::occ_visible(sPoly& P) { return HOM.visible(P); }
bool CRender::occ_visible(Fbox& P) { return HOM.visible(P); }
void CRender::add_Visual(u32 context_id, IRenderable* root, IRenderVisual* V, Fmatrix& m)
{
    // TODO: this whole function should be replaced by a list of renderables+xforms returned from `renderable_Render` call
    auto& dsgraph = get_context(context_id);
    dsgraph.add_leafs_dynamic(root, (dxRender_Visual*)V, m);
}
void CRender::add_StaticWallmark(ref_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* verts)
{
    VERIFY2(T, "Invalid static wallmark triangle");
    if (T->suppress_wm)
        return;
    VERIFY2(_valid(P) && _valid(s) && verts && (s > EPS_L), "Invalid static wallmark params");
    frame_census::add_count("wm_add", frame_census::section(), 1); // net400 (T0): игра добавляет следы
    Wallmarks->AddStaticWallmark(T, verts, P, &*S, s);
    dg_dust_add(P, s, u16(T->material)); // net544: попадание по стене - облако пыли в туман
}

// net723: класс материала по имени (один раз на номер): камень, металл, дерево, земля; стекло, вода и прочее - нет
// net724: из CBulletManager::FireShotmark (только пули: следы крови, гари и прочего - не попадания), и по динамике
bool CRender::impact_particles(const Fvector& P, const Fvector& axis, float s, u16 material)
{
    if (ps_dg_impact <= 0.f || !o.dg_gbuffer)
        return false;
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    if (material >= m_dg_fx_mtl.size())
        m_dg_fx_mtl.resize(size_t(material) + 1, s8(-1));
    if (m_dg_fx_mtl[material] < 0)
    {
        s8 cls = 0;
        if (material < GMLib.CountMaterial())
        {
            string256 name;
            xr_strcpy(name, GMLib.GetMaterialByIdx(material)->m_Name.c_str());
            xr_strlwr(name);
            // net725: исключения, затем классы по порядку из configs\fx\gpu_particles.ltx
            const auto has = [&](const xr_vector<xr_string>& keys) {
                for (const xr_string& k : keys)
                    if (strstr(name, k.c_str()))
                        return true;
                return false;
            };
            if (!has(m_dg_pexclude))
                for (size_t c = 0; c < m_dg_pclass_mtl.size(); ++c)
                    if (has(m_dg_pclass_mtl[c]))
                    {
                        cls = s8(c + 1);
                        break;
                    }
            static u32 s_logged = 0;
            if (s_logged++ < 32)
                DiagMsg("~ dg: impact material [%s] -> class %d", name, int(cls));
        }
        m_dg_fx_mtl[material] = cls;
    }
    const s8 cls = m_dg_fx_mtl[material];
    if (!cls)
        return false; // не наш материал - пусть рисуют частицы F3, если есть
    if (m_dg_fx.size() >= 64 * 8)
        return true; // кадр переполнен - всё равно наш материал
    Fvector n = axis;
    if (n.square_magnitude() < 1e-12f)
        n.set(0.f, 1.f, 0.f);
    n.normalize();
    const float row[8] = {P.x, P.y, P.z, s, n.x, n.y, n.z, float(cls)};
    m_dg_fx.insert(m_dg_fx.end(), row, row + 8);
    return true;
}

u32 CRender::dg_fx_take(float* out, u32 max)
{
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    const u32 n = std::min(u32(m_dg_fx.size() / 8), max);
    if (n)
        std::memcpy(out, m_dg_fx.data(), sizeof(float) * 8 * n);
    m_dg_fx.clear();
    return n;
}

// net725: виды GPU-частиц и классы материалов - configs\fx\gpu_particles.ltx (нет файла - встроенный текст ниже, тот же).
// Перечитывается раз в секунду по дате файла. Виды 2..15 (0 и 1 - брызги дождя), классы 1..7
namespace
{
constexpr char kDgParticlesDefault[] = R"(; net725 (F4.1, doc/fx_plan.md): GPU-частицы DG - виды и классы материалов попаданий пуль.
; Перечитывается на ходу (раз в секунду по дате файла) - правка видна без перезапуска. Нет файла - те же значения
; встроены в рендер.
[gpu_particles]
; классы по порядку (до 7): материал попадания - первый класс, в чьём materials есть часть имени материала
classes = metal, wood, earth, stone
; материалы без частиц (проверяются первыми; для них - старые частицы игры)
exclude = glass, water, flesh, cloth, fabric, bush, grass, dead

; emit - до трёх видов: вид:число (число - на пулю обычного размера; крупный след - до x4, dg_impact - множитель)
[class_metal]
materials = metal, iron, steel, tin, pipe, setka, barrel, car_cabine
emit = spark:14, smoke:2

[class_wood]
materials = wood, tree, board
emit = splinter:8, dust:3

[class_earth]
materials = earth, dirt, sand, gravel, mud, ground, soil
emit = clod:12, edust:6

[class_stone]
materials = concrete, brick, stone, plaster, stucco, tile, cement, asphalt, rock, shifer
emit = chip:10, dust:5

; Вид (до 14 - занято все 14). Поля (все необязательны):
;   shape       - streak (штрих по скорости), puff (клуб), diamond (ромб, вертится), flame (язык пламени)
;   color       - r, g, b (альбедо; у светящихся - цвет излучения)
;   life        - мин, макс, с          size   - мин, макс, м (радиус)
;   gravity     - м/с^2                  drag   - сопротивление, 1/с      buoyancy - всплытие, м/с^2
;   grow        - клуб растёт во столько раз за жизнь; у ромба - вытянутость (щепка)
;   restitution - доля нормальной скорости при отскоке; < 0 - без столкновений с кадром
;   friction    - доля касательной скорости при отскоке        bounces - отскоков, потом лежит до конца срока
;   emissive    - свечение (0 - освещается светом сцены; > 0 - светится, к концу краснеет, рисуется прибавкой)
;   cone        - разлёт: cos наибольшего угла от оси (1 - строго по оси, 0 - полусфера)
;   speed       - мин, макс, м/с        jitter - случайная добавка скорости, м/с
;   opacity     - непрозрачность        smear  - смаз штриха, с       offset - рождение над поверхностью, м
;   spin        - вращение ромба (0 - нет, 1 - обычное)
;   haze        - марево над частицей (net730; 0 - нет)
[kind_chip]
shape = diamond
color = 0.42, 0.40, 0.37
life = 1.5, 3.0
size = 0.004, 0.012
gravity = 9.8
drag = 0.2
restitution = 0.25
friction = 0.6
bounces = 4
cone = 0.3
speed = 1.5, 4.5
offset = 0.01

[kind_dust]
shape = puff
color = 0.50, 0.47, 0.43
life = 2.0, 4.0
size = 0.06, 0.12
gravity = 0
drag = 2.5
buoyancy = 0.04
grow = 6
restitution = -1
cone = 0.9
speed = 0.3, 0.8
jitter = 0.4
opacity = 0.3
offset = 0.04

[kind_spark]
shape = streak
color = 1.0, 0.75, 0.35
life = 0.25, 0.6
size = 0.0012, 0.0012
gravity = 9.8
drag = 0.6
restitution = 0.35
friction = 0.6
bounces = 4
emissive = 8
cone = 0.1
speed = 3.0, 8.0
smear = 0.03
offset = 0.01

[kind_splinter]
shape = diamond
color = 0.50, 0.37, 0.22
life = 1.5, 3.0
size = 0.004, 0.01
gravity = 9.8
drag = 0.2
grow = 3
restitution = 0.25
friction = 0.6
bounces = 4
cone = 0.3
speed = 1.0, 3.0
offset = 0.01

[kind_clod]
shape = diamond
color = 0.22, 0.18, 0.13
life = 1.5, 3.0
size = 0.006, 0.02
gravity = 9.8
drag = 0.2
restitution = 0.25
friction = 0.6
bounces = 4
cone = 0.4
speed = 1.0, 3.5
offset = 0.01

[kind_edust]
shape = puff
color = 0.38, 0.32, 0.25
life = 2.0, 4.0
size = 0.06, 0.12
gravity = 0
drag = 2.5
buoyancy = 0.04
grow = 6
restitution = -1
cone = 0.9
speed = 0.3, 0.8
jitter = 0.4
opacity = 0.3
offset = 0.04

[kind_smoke]
shape = puff
color = 0.45, 0.45, 0.45
life = 2.0, 4.0
size = 0.06, 0.12
gravity = 0
drag = 2.5
buoyancy = 0.15
grow = 6
restitution = -1
cone = 0.9
speed = 0.3, 0.8
jitter = 0.4
opacity = 0.3
offset = 0.04

; net729 (A3): дым и пар разных источников - для постоянных источников (огонь, бочки, пар)
[kind_smoke_black]
shape = puff
color = 0.07, 0.065, 0.06
life = 4.0, 7.0
size = 0.15, 0.3
gravity = 0
drag = 1.2
buoyancy = 0.6
grow = 8
restitution = -1
cone = 0.85
speed = 0.6, 1.2
jitter = 0.3
opacity = 0.55
offset = 0.05

[kind_smoke_wood]
shape = puff
color = 0.32, 0.31, 0.30
life = 4.0, 7.0
size = 0.12, 0.25
gravity = 0
drag = 1.2
buoyancy = 0.45
grow = 8
restitution = -1
cone = 0.85
speed = 0.5, 1.0
jitter = 0.3
opacity = 0.35
offset = 0.05

[kind_steam]
shape = puff
color = 0.85, 0.86, 0.88
life = 1.5, 3.0
size = 0.08, 0.15
gravity = 0
drag = 2.0
buoyancy = 0.5
grow = 6
restitution = -1
cone = 0.9
speed = 0.4, 0.9
jitter = 0.2
opacity = 0.22
offset = 0.03

; net730 (A4): пламя - shape = flame (язык, цвет по температуре, рисуется прибавкой), emissive - яркость,
; grow - длина языка в размерах, haze - марево над частицей (дрожание воздуха)
[kind_flame]
shape = flame
color = 1.0, 0.8, 0.55
life = 0.35, 0.8
size = 0.06, 0.12
gravity = 0
drag = 3
buoyancy = 4
grow = 2.5
restitution = -1
emissive = 6
cone = 0.9
speed = 0.3, 0.8
jitter = 0.2
offset = 0.02
haze = 1.0

[kind_flame_small]
shape = flame
color = 1.0, 0.8, 0.55
life = 0.25, 0.5
size = 0.02, 0.04
gravity = 0
drag = 3
buoyancy = 3
grow = 2.5
restitution = -1
emissive = 5
cone = 0.9
speed = 0.2, 0.5
jitter = 0.1
offset = 0.01
haze = 0.5

; net731 (B1): угли и тление (костры, сгоревшая трава)
[kind_ember]
shape = streak
color = 1.0, 0.5, 0.18
life = 1.0, 2.5
size = 0.0012, 0.002
gravity = 0
drag = 1.5
buoyancy = 1.5
restitution = -1
emissive = 5
cone = 0.7
speed = 0.4, 1.2
jitter = 0.5
smear = 0.04
offset = 0.05

[kind_smolder]
shape = puff
color = 0.30, 0.29, 0.28
life = 2.0, 4.0
size = 0.03, 0.06
gravity = 0
drag = 1.8
buoyancy = 0.3
grow = 5
restitution = -1
cone = 0.9
speed = 0.1, 0.3
jitter = 0.1
opacity = 0.15
offset = 0.05
)";

void dg_floats(pcstr s, float* out, int n)
{
    for (int k = 0; k < n && s; ++k)
    {
        string64 item;
        if (k >= _GetItemCount(s))
            break;
        _GetItem(s, k, item);
        out[k] = float(atof(item));
    }
}
} // namespace

void CRender::dg_fx_config()
{
    const float now = RHost().Frame().fTimeGlobal;
    if (m_dg_pcfg_loaded && std::abs(now - m_dg_pcfg_check) < 1.f)
        return;
    m_dg_pcfg_check = now;
    string_path fn;
    const bool has = FS.exist(fn, "$game_config$", "fx\\gpu_particles.ltx");
    const u32 age = has ? FS.get_file_age(fn) : 0;
    if (m_dg_pcfg_loaded && age == m_dg_pcfg_age)
        return;
    const bool first = !m_dg_pcfg_loaded;
    m_dg_pcfg_loaded = true;
    m_dg_pcfg_age = age;
    std::unique_ptr<CInifile> ini;
    if (has)
        ini = std::make_unique<CInifile>(fn);
    else
    {
        IReader r(const_cast<char*>(kDgParticlesDefault), sizeof(kDgParticlesDefault) - 1);
        ini = std::make_unique<CInifile>(&r);
    }
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    std::fill(std::begin(m_dg_pkinds), std::end(m_dg_pkinds), 0.f);
    std::fill(std::begin(m_dg_pclasses), std::end(m_dg_pclasses), -1.f);
    m_dg_pclass_mtl.clear();
    m_dg_pexclude.clear();
    m_dg_fx_mtl.clear(); // классы материалов - заново
    const auto items = [](pcstr s, xr_vector<xr_string>& out) {
        for (int k = 0, n = s ? _GetItemCount(s) : 0; k < n; ++k)
        {
            string256 it;
            _GetItem(s, k, it);
            xr_strlwr(it);
            if (it[0])
                out.emplace_back(it);
        }
    };
    constexpr pcstr S = "gpu_particles";
    if (ini->line_exist(S, "exclude"))
        items(ini->r_string(S, "exclude"), m_dg_pexclude);
    xr_vector<xr_string> classes, kinds;
    if (ini->line_exist(S, "classes"))
        items(ini->r_string(S, "classes"), classes);
    // вид по имени -> номер (2..15), строки таблицы - как в шейдере (dg_passes.cpp, kp)
    const auto kind_id = [&](const xr_string& name) -> int {
        for (size_t k = 0; k < kinds.size(); ++k)
            if (kinds[k] == name)
                return int(k) + 2;
        if (kinds.size() >= 14)
            return -1;
        string256 sect;
        xr_sprintf(sect, "kind_%s", name.c_str());
        if (!ini->section_exist(sect))
        {
            Msg("! dg: gpu particles - no section [%s]", sect);
            return -1;
        }
        kinds.push_back(name);
        const int id = int(kinds.size()) + 1;
        float* r = &m_dg_pkinds[id * 28]; // net730: 7 строк на вид
        const auto get = [&](pcstr key, float* out, int n, std::initializer_list<float> def) {
            int k = 0;
            for (float d : def)
                out[k++] = d;
            if (ini->line_exist(sect, key))
                dg_floats(ini->r_string(sect, key), out, n);
            if (n == 2 && ini->line_exist(sect, key) && _GetItemCount(ini->r_string(sect, key)) == 1)
                out[1] = out[0]; // одно число - мин = макс
        };
        get("color", r + 0, 3, {0.5f, 0.5f, 0.5f});
        pcstr shape = ini->line_exist(sect, "shape") ? ini->r_string(sect, "shape") : "diamond";
        r[3] = strstr(shape, "streak") ? 1.f : strstr(shape, "puff") ? 2.f : strstr(shape, "flame") ? 4.f : 3.f;
        get("life", r + 4, 2, {1.f, 2.f});
        get("size", r + 6, 2, {0.005f, 0.01f});
        get("gravity", r + 8, 1, {9.8f});
        get("drag", r + 9, 1, {0.2f});
        get("buoyancy", r + 10, 1, {0.f});
        get("grow", r + 11, 1, {1.f});
        get("restitution", r + 12, 1, {-1.f});
        get("friction", r + 13, 1, {0.6f});
        get("bounces", r + 14, 1, {4.f});
        get("emissive", r + 15, 1, {0.f});
        get("cone", r + 16, 1, {0.5f});
        get("speed", r + 17, 2, {1.f, 2.f});
        get("jitter", r + 19, 1, {0.f});
        get("opacity", r + 20, 1, {1.f});
        get("smear", r + 21, 1, {0.016f});
        get("offset", r + 22, 1, {0.01f});
        get("spin", r + 23, 1, {1.f});
        get("haze", r + 24, 1, {0.f}); // net730
        return id;
    };
    for (size_t c = 0; c < classes.size() && c < 7; ++c)
    {
        string256 sect;
        xr_sprintf(sect, "class_%s", classes[c].c_str());
        m_dg_pclass_mtl.emplace_back();
        if (!ini->section_exist(sect))
        {
            Msg("! dg: gpu particles - no section [%s]", sect);
            continue;
        }
        if (ini->line_exist(sect, "materials"))
            items(ini->r_string(sect, "materials"), m_dg_pclass_mtl.back());
        pcstr emit = ini->line_exist(sect, "emit") ? ini->r_string(sect, "emit") : "";
        float* row = &m_dg_pclasses[(c + 1) * 8]; // класс 0 - нет
        for (int k = 0, n = _GetItemCount(emit), slot = 0; k < n && slot < 3; ++k)
        {
            string256 it;
            _GetItem(emit, k, it);
            pcstr colon = strchr(it, ':');
            const float count = colon ? float(atof(colon + 1)) : 8.f;
            if (colon)
                it[colon - it] = 0;
            xr_strlwr(it);
            const int id = kind_id(it);
            if (id < 0)
                continue;
            row[slot * 2] = float(id);
            row[slot * 2 + 1] = count;
            ++slot;
        }
    }
    // net726: и виды без класса (для постоянных источников) - все [kind_*]
    for (const CInifile::Sect* sect : ini->sections())
        if (strstr(sect->Name.c_str(), "kind_") == sect->Name.c_str())
        {
            string256 nm;
            xr_strcpy(nm, sect->Name.c_str() + 5);
            xr_strlwr(nm);
            kind_id(nm);
        }
    m_dg_pkind_names = kinds;
    Msg("%s dg: gpu particles config %s - %u classes, %u kinds", first ? "*" : "~", has ? fn : "(built-in)",
        u32(m_dg_pclass_mtl.size()), u32(kinds.size()));
    {
        string1024 list = "";
        for (size_t k = 0; k < kinds.size(); ++k)
        {
            string64 one;
            xr_sprintf(one, "%s%u %s", k ? ", " : "", u32(k + 1), kinds[k].c_str());
            xr_strcat(list, one);
        }
        DiagMsg("~ dg: gpu particles kinds (dg_particles_test): %s", list); // net726
    }
}

// net726 (A1): постоянный источник - число частиц этого кадра от частоты (дробь - случайно), вид по имени
bool CRender::particles_stream(const Fvector& pos, const Fvector& dir, pcstr kind, float rate)
{
    if (!o.dg_gbuffer || !kind || rate <= 0.f)
        return false;
    int id = -1;
    {
        std::lock_guard<std::mutex> guard(m_dg_fx_lock);
        for (size_t k = 0; k < m_dg_pkind_names.size(); ++k)
            if (0 == xr_stricmp(m_dg_pkind_names[k].c_str(), kind))
                id = int(k) + 2;
    }
    if (id < 0)
        return false;
    dg_stream_add(pos, dir, id, rate);
    return true;
}

void CRender::dg_stream_add(const Fvector& pos, const Fvector& dir, int kind, float rate)
{
    const float want = rate * std::clamp(RHost().Frame().fTimeDelta, 0.f, 0.1f);
    u32 n = u32(want);
    if (::Random.randF(0.f, 1.f) < want - float(n))
        ++n;
    if (!n)
        return;
    Fvector d = dir;
    if (d.square_magnitude() < 1e-8f)
        d.set(0.f, 1.f, 0.f);
    d.normalize();
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    if (m_dg_streams.size() >= 64 * 8)
        return;
    const float row[8] = {pos.x, pos.y, pos.z, float(std::min(n, 64u)), d.x, d.y, d.z, float(kind)};
    m_dg_streams.insert(m_dg_streams.end(), row, row + 8);
}

u32 CRender::dg_stream_take(float* out, u32 max)
{
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    const u32 n = std::min(u32(m_dg_streams.size() / 8), max);
    if (n)
        std::memcpy(out, m_dg_streams.data(), sizeof(float) * 8 * n);
    m_dg_streams.clear();
    return n;
}

// net727 (A2): силовые поля кадра (аномалии, тела) - до 32, лишние отбрасываются
void CRender::force_field(const Fvector& pos, float radius, const Fvector& vel, float strength, int type, float height)
{
    if (!o.dg_gbuffer || ps_dg_particles_fields <= 0.f || radius <= 0.f)
        return;
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    if (m_dg_fields.size() >= 32 * 12)
        return;
    const float row[12] = {pos.x, pos.y, pos.z, radius, vel.x, vel.y, vel.z, strength * ps_dg_particles_fields,
        float(type), height, 0.f, 0.f};
    m_dg_fields.insert(m_dg_fields.end(), row, row + 12);
}

u32 CRender::dg_field_take(float* out, u32 max)
{
    std::lock_guard<std::mutex> guard(m_dg_fx_lock);
    const u32 n = std::min(u32(m_dg_fields.size() / 12), max);
    if (n)
        std::memcpy(out, m_dg_fields.data(), sizeof(float) * 12 * n);
    m_dg_fields.clear();
    return n;
}

// net544: облако пыли на месте следа: рядом (1,5 м) с молодым облаком - в него (размер копится, время обновляется,
// центр смещается), иначе новое; не больше 32 (старое вытесняется). Следы приходят из потоков игры - под замком
void CRender::dg_dust_add(const Fvector& P, float s, u16 material)
{
    if (ps_dg_fog_dust <= 0.f || !ps_dg_fog)
        return;
    const float now = RHost().Frame().fTimeGlobal;
    std::lock_guard<std::mutex> guard(m_dg_dust_lock);
    // net598: пыль - только от камня (бетон, кирпич, штукатурка, плитка, камень, земля); металл, дерево, стекло - нет.
    // Решение по имени материала - один раз на номер
    if (material >= m_dg_dust_mtl.size())
        m_dg_dust_mtl.resize(size_t(material) + 1, s8(-1));
    if (m_dg_dust_mtl[material] < 0)
    {
        bool dusty = false;
        if (material < GMLib.CountMaterial())
        {
            string256 name;
            xr_strcpy(name, GMLib.GetMaterialByIdx(material)->m_Name.c_str());
            xr_strlwr(name);
            for (pcstr key : {"concrete", "brick", "stone", "plaster", "stucco", "tile", "cement", "earth", "dirt",
                     "sand", "gravel", "asphalt"})
                if (strstr(name, key))
                    dusty = true;
            static u32 s_logged = 0;
            if (s_logged++ < 24)
                DiagMsg("~ dg: dust material [%s] %s", name, dusty ? "dust" : "no dust");
        }
        m_dg_dust_mtl[material] = dusty ? 1 : 0;
    }
    if (!m_dg_dust_mtl[material])
        return;
    for (dg_dust_puff& d : m_dg_dust)
        if (d.pos.distance_to_sqr(P) < 1.5f * 1.5f && now - d.t0 < 2.f)
        {
            const float w = s / (d.size + s);
            d.pos.lerp(d.pos, P, w);
            d.size = std::min(d.size + s, 4.f);
            d.t0 = now;
            return;
        }
    if (m_dg_dust.size() >= 32)
    {
        auto oldest = std::min_element(m_dg_dust.begin(), m_dg_dust.end(),
            [](const dg_dust_puff& a, const dg_dust_puff& b) { return a.t0 < b.t0; });
        *oldest = {P, s, now};
    }
    else
        m_dg_dust.push_back({P, s, now});
}

// net544: облака кадра: радиус растёт 0,6 -> 0,6 + 3 м за жизнь (dg_fog_dust_time), плотность падает (1 - t)²;
// плотность от накопленного размера следов (пуля ~0,05-0,1, граната ~1): dg_fog_dust x 0,6 x min(размер / 0,1, 6)
void CRender::dg_dust_frame()
{
    const float now = RHost().Frame().fTimeGlobal;
    const float life = std::max(ps_dg_fog_dust_time, 0.5f);
    std::lock_guard<std::mutex> guard(m_dg_dust_lock);
    m_dg_dust_count = 0;
    for (auto it = m_dg_dust.begin(); it != m_dg_dust.end();)
    {
        const float t = (now - it->t0) / life;
        if (t >= 1.f || t < -1.f)
        {
            it = m_dg_dust.erase(it);
            continue;
        }
        const float tt = std::clamp(t, 0.f, 1.f);
        const float grow = std::min(it->size / 0.1f, 6.f);
        float* r = &m_dg_dust_rows[m_dg_dust_count * 5];
        r[0] = it->pos.x;
        r[1] = it->pos.y;
        r[2] = it->pos.z;
        r[3] = 0.6f + (3.f + 0.3f * grow) * std::sqrt(tt);
        r[4] = ps_dg_fog_dust * 0.6f * grow * (1.f - tt) * (1.f - tt) / (1.f + 2.f * tt);
        ++m_dg_dust_count;
        ++it;
    }
}

void CRender::add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V)
{
    dxWallMarkArray* pWMA = (dxWallMarkArray*)pArray;
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_StaticWallmark(*pShader, P, s, T, V);
}

void CRender::add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V)
{
    dxUIShader* pShader = (dxUIShader*)&*S;
    add_StaticWallmark(pShader->hShader, P, s, T, V);
}

void CRender::clear_static_wallmarks() { Wallmarks->clear(); }
void CRender::add_SkeletonWallmark(intrusive_ptr<CSkeletonWallmark> wm)
{
    frame_census::add_count("wm_add", frame_census::section(), 1); // net400
    Wallmarks->AddSkeletonWallmark(wm);
}
void CRender::add_SkeletonWallmark(
    const Fmatrix* xf, CKinematics* obj, ref_shader& sh, const Fvector& start, const Fvector& dir, float size)
{
    frame_census::add_count("wm_add", frame_census::section(), 1); // net400
    Wallmarks->AddSkeletonWallmark(xf, obj, sh, start, dir, size);
}
void CRender::add_SkeletonWallmark(
    const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, const Fvector& start, const Fvector& dir, float size)
{
    dxWallMarkArray* pWMA = (dxWallMarkArray*)pArray;
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_SkeletonWallmark(xf, (CKinematics*)obj, *pShader, start, dir, size);
}

void CRender::rmNear(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = { 0, 0, Target->get_width(cmd_list), Target->get_height(cmd_list), 0.f, 0.02f };
    cmd_list.SetViewport(viewport);
}

void CRender::rmFar(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = { 0, 0, Target->get_width(cmd_list), Target->get_height(cmd_list), 0.99999f, 1.f };
    cmd_list.SetViewport(viewport);
}

void CRender::rmNormal(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = { 0, 0, Target->get_width(cmd_list), Target->get_height(cmd_list), 0.f, 1.f };
    cmd_list.SetViewport(viewport);
}

void CRender::SetPostProcessParams(const SPPInfo& ppi)
{
    Target->set_blur(ppi.blur);
    Target->set_gray(ppi.gray);

    Target->set_duality_h(ppi.duality.h);
    Target->set_duality_v(ppi.duality.v);

    Target->set_noise(ppi.noise.intensity);
    Target->set_noise_scale(ppi.noise.grain);
    Target->set_noise_fps(ppi.noise.fps);

    Target->set_color_base(ppi.color_base);
    Target->set_color_gray(ppi.color_gray);
    Target->set_color_add(ppi.color_add);

    Target->set_cm_imfluence(ppi.cm_influence);
    Target->set_cm_interpolate(ppi.cm_interpolate);
    Target->set_cm_textures(ppi.cm_tex1, ppi.cm_tex2);
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CRender::CRender()
    : Sectors_xrc("render")
{
}

CRender::~CRender() {}

void CRender::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    D3DXRenderBase::DumpStatistics(font, alert);
    Stats.FrameEnd();
    font.OutNext("Lights:");
    font.OutNext("- total:      %u", Stats.l_total);
    font.OutNext("- visible:    %u", Stats.l_visible);
    font.OutNext("- shadowed:   %u", Stats.l_shadowed);
    font.OutNext("- unshadowed: %u", Stats.l_unshadowed);
    font.OutNext("Shadow maps:");
    font.OutNext("- used:       %d", Stats.s_used);
    font.OutNext("- merged:     %d", Stats.s_merged - Stats.s_used);
    font.OutNext("- finalclip:  %d", Stats.s_finalclip);
    u32 ict = Stats.ic_total + Stats.ic_culled;
    font.OutNext("ICULL:        %03.1f", 100.f * f32(Stats.ic_culled) / f32(ict ? ict : 1));
    font.OutNext("- visible:    %u", Stats.ic_total);
    font.OutNext("- culled:     %u", Stats.ic_culled);
    Stats.FrameStart();
    HOM.DumpStatistics(font, alert);
    Sectors_xrc.DumpStatistics(font, alert);
}
void pom_material_describe(pcstr texture, xr_string& out); // uber_deffer.cpp (net1017)
void pom_material_values(pcstr texture, xr_string& out); // uber_deffer.cpp (net1049)

// net1017 (dg_plan §3.20, 6г): r_pom_pick - что под прицелом: луч по статике уровня (CDB) -> точка -> наименьшая
// статическая модель уровня, чья рамка её содержит -> текстуры её шейдера (нормальный проход) -> класс параллакса
void CRender::dg_pom_pick()
{
    if (!RHost().HasLevel())
    {
        Msg("! r_pom_pick: no level");
        return;
    }
    const auto& view = RHost().View();
    collide::rq_result R;
    if (!RHost().ObjectSpace().RayPick(view.vCameraPosition, view.vCameraDirection, 300.f, collide::rqtStatic, R, nullptr))
    {
        Msg("! r_pom_pick: nothing under the crosshair (static, 300 m)");
        return;
    }
    Fvector P;
    P.mad(view.vCameraPosition, view.vCameraDirection, R.range);
    dxRender_Visual* best = nullptr;
    float best_vol = flt_max;
    const auto test = [&](dxRender_Visual* v, const auto& self) -> void {
        if (!v)
            return;
        if (auto* h = dynamic_cast<FHierrarhyVisual*>(v))
        {
            for (dxRender_Visual* c : h->children)
                self(c, self);
            return;
        }
        Fbox b = v->getVisData().box;
        b.grow(0.05f);
        if (!b.contains(P))
            return;
        Fvector sz;
        b.getsize(sz);
        const float vol = sz.x * sz.y * sz.z;
        if (vol < best_vol && v->shader)
        {
            best_vol = vol;
            best = v;
        }
    };
    for (dxRender_Visual* v : Visuals)
        test(v, test);
    Msg("* r_pom_pick: hit at %.1f m [%.2f, %.2f, %.2f]", R.range, P.x, P.y, P.z);
    if (!best)
    {
        Msg("! r_pom_pick: no static visual box contains the point (dynamic object or LOD)");
        return;
    }
    Shader* sh = best->shader._get();
    ShaderElement* e = sh ? sh->E[0]._get() : nullptr;
    if (!e || e->passes.empty() || !e->passes[0]->T._get())
    {
        Msg("! r_pom_pick: visual without textures");
        return;
    }
    pcstr base = nullptr;
    pcstr bump = nullptr; // net1049
    for (const auto& [stage, tex] : *e->passes[0]->T._get())
    {
        if (!tex._get())
            continue;
        pcstr n = tex->cName.c_str();
        Msg("*   texture [%u] %s", stage, n ? n : "?");
        if (!base && n && n[0] != '$')
            base = n;
        if (!bump && n && strstr(n, "_bump") && !strchr(n, '#') && !strstr(n, "_cone"))
            bump = n;
    }
    if (base)
    {
        xr_string d;
        pom_material_describe(base, d);
        Msg("* r_pom_pick: %s - %s; steep parallax %s", base, d.c_str(),
            Resources->m_textures_description.UseSteepParallax(base) ? "by .thm" : "by r_pom_all / none");
        Msg("*   dg_pom_materials.ltx [textures]: %s = depth, shadow, distance, method", base);
        // net1049 (6г): итог - в файл для панели SDK «Параллакс: материал под прицелом» (_appdata_\dg_pom_pick.txt)
        xr_string v;
        pom_material_values(base, v);
        string_path cone{}, fn;
        bool has_cone = false;
        if (bump)
        {
            strconcat(sizeof(cone), cone, bump, "_cone");
            has_cone = !!FS.exist(fn, "$game_textures$", cone, ".dds");
        }
        string_path out;
        FS.update_path(out, "$app_data_root$", "dg_pom_pick.txt");
        if (FILE* f = fopen(out, "wb"))
        {
            fprintf(f, "texture=%s\nbump=%s\ncone=%d\nrange=%.1f\n%s", base, bump ? bump : "", int(has_cone), R.range,
                v.c_str());
            fclose(f);
        }
    }
    else
    {
        string_path out;
        FS.update_path(out, "$app_data_root$", "dg_pom_pick.txt");
        if (FILE* f = fopen(out, "wb"))
        {
            fprintf(f, "texture=\n");
            fclose(f);
        }
    }
}
} // namespace xray::render::RENDER_NAMESPACE
