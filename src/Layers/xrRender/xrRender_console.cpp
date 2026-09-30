#include "stdafx.h"
#pragma hdrstop

#include "xrRender_console.h"
#include "xrCore/xr_token.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrAnimation/SkeletonPose.h" // net232: psSkeletonUpdate
#include "xrAnimation/OzzMotions.h" // net235: psAnimOzz

#include "Include/xrRender/RenderConsole.h"

#if RENDER != R_R1
#include "r__pixel_calculator.h"
#endif

#if defined(USE_DX11)
#include "Layers/xrRenderDX11/StateManager/dx11SamplerStateCache.h"
#endif

#if (RENDER == R_R3) || (RENDER == R_R4)
#   ifndef MASTER_GOLD
#   include "Layers/xrRenderDX11/3DFluid/dx113DFluidManager.h"
#   endif // MASTER_GOLD
#endif // (RENDER == R_R3) || (RENDER == R_R4)


namespace xray::render::RENDER_NAMESPACE
{
u32 ps_Preset = 2;
const xr_token qpreset_token[] =
{
    { "Minimum", 0 },
    { "Low", 1 },
    { "Default", 2 },
    { "High", 3 },
    { "Extreme", 4 },
    { nullptr, 0 }
};

u32 ps_r2_smapsize = 2048;
const xr_token qsmapsize_token[] =
{
#if !defined(MASTER_GOLD) || RENDER == R_R1
    { "256", 256 }, // Too bad for R2+
    { "512", 512 }, // But works
#endif
    { "1024", 1024 },
    { "1032", 1032 },
    { "1536", 1536 },
    { "2048", 2048 },
    { "2560", 2560 },
    { "3072", 3072 },
    { "3584", 3584 },
    { "4096", 4096 }, // XXX: runtime check for maximum smap-size on OpenGL
    { "5120", 5120 },
    { "6144", 6144 },
    { "7168", 7168 },
    { "8192", 8192 },
    { "9216", 9216 },
    { "10240", 10240 },
    { "11264", 11264 },
    { "12288", 12288 },
    { "13312", 13312 },
    { "14336", 14336 },
    { "15360", 15360 },
    { "16384", 16384 },
    { nullptr, 0 }
};

u32 ps_r_ssao_mode = ssao_mode_default;
const xr_token qssao_mode_token[] =
{
    { "disabled", ssao_mode_off },
    { "default",  ssao_mode_default },
    { "hdao",     ssao_mode_hdao },
    { "hbao",     ssao_mode_hbao },
    { nullptr,    0 }
};

u32 ps_r_sun_shafts = 2;
const xr_token qsun_shafts_token[] = {{"st_opt_off", 0}, {"st_opt_low", 1}, {"st_opt_medium", 2}, {"st_opt_high", 3}, {nullptr, 0}};

u32 ps_r_ssao = 3;
const xr_token qssao_token[] = {{"st_opt_off", 0}, {"st_opt_low", 1}, {"st_opt_medium", 2}, {"st_opt_high", 3},
    {"st_opt_ultra", 4},
{nullptr, 0}};

u32 ps_r_sun_quality = 1; // = 0;
const xr_token qsun_quality_token[] = {{"st_opt_low", 0}, {"st_opt_medium", 1}, {"st_opt_high", 2},
#if defined(USE_DX11) // TODO: OGL: fix ultra and extreme settings
    {"st_opt_ultra", 3}, {"st_opt_extreme", 4},
#endif // USE_DX11
    {nullptr, 0}};

u32 ps_r_water_reflection = 3;
const xr_token qwater_reflection_quality_token[] =
{
    { "st_opt_off", 0 },
    { "st_opt_low", 1 },
    { "st_opt_medium", 2 },
    { "st_opt_high", 3 },
    { "st_opt_ultra", 4 },
    { nullptr, -1 }
};

u32 ps_r3_msaa = 0; // = 0;
const xr_token qmsaa_token[] = {{"st_opt_off", 0}, {"2x", 1}, {"4x", 2}, {"8x", 3},
    {nullptr, 0}};

u32 ps_r3_msaa_atest = 0; // = 0;
const xr_token qmsaa__atest_token[] = {
    {"st_opt_off", 0}, {"st_opt_atest_msaa_dx10_0", 1}, {"st_opt_atest_msaa_dx10_1", 2}, {nullptr, 0}};

u32 ps_r3_minmax_sm = 3; // = 0;
const xr_token qminmax_sm_token[] = {{"off", 0}, {"on", 1}, {"auto", 2}, {"autodetect", 3}, {nullptr, 0}};

// “Off”
// “DX10.0 style [Standard]”
// “DX10.1 style [Higher quality]”

// Common
using ::xray::anim::psSkeletonUpdate; // net232: переменная - в xrAnimation
using ::xray::anim::psAnimOzz; // net235: anim_ozz
using ::xray::anim::psAnimOzzBudget; // net236: anim_ozz_budget
using ::xray::anim::psAnimOzzBlend; // net330: anim_ozz_blend
extern float r__dtex_range;

Flags32 ps_r__common_flags = { RFLAG_ACTOR_SHADOW }; // All renders

//int ps_r__Supersample = 1;
int ps_r__LightSleepFrames = 10;

float ps_r__Detail_l_ambient = 0.9f;
float ps_r__Detail_l_aniso = 0.25f;
float ps_r__Detail_density = 0.3f;
float ps_r__Detail_height = 1.f;
float ps_r__Detail_rainbow_hemi = 0.75f;

float ps_r__Tree_SBC = 1.5f; // scale bias correct
float ps_r__detail_wind = 1.f; // net375
float ps_r__tree_wind = 1.f; // net375
float ps_r__detail_trample = 1.f; // net375

float ps_r__WallmarkTTL = 50.f;
float ps_r__WallmarkSHIFT = 0.0001f;
float ps_r__WallmarkSHIFT_V = 0.0001f;

float ps_r__GLOD_ssa_start = 256.f;
float ps_r__GLOD_ssa_end = 64.f;
float ps_r__LOD = 0.75f;
//float ps_r__LOD_Power = 1.5f;
float ps_r__ssaDISCARD = 3.5f; // RO
float ps_r__ssaDONTSORT = 32.f; // RO
float ps_r__ssaHZBvsTEX = 96.f; // RO

int ps_r__tf_Anisotropic = 8;
float ps_r__tf_Mipbias = 0.0f;

int ps_r__clear_models_on_unload = 0; // Alundaio

// R1
float ps_r1_ssaLOD_A = 64.f;
float ps_r1_ssaLOD_B = 48.f;
Flags32 ps_r1_flags = {R1FLAG_DLIGHTS}; // r1-only
float ps_r1_lmodel_lerp = 0.1f;
float ps_r1_dlights_clip = 40.f;
float ps_r1_pps_u = 0.f;
float ps_r1_pps_v = 0.f;
int ps_r1_force_geomx = 0;

// R1-specific
int ps_r1_GlowsPerFrame = 16; // r1-only
float ps_r1_fog_luminance = 1.1f; // r1-only
int ps_r1_SoftwareSkinning = 0; // r1-only

// R2
bool ps_r2_sun_static = false;
bool ps_r2_advanced_pp = true; // advanced post process and effects

float ps_r2_ssaLOD_A = 64.f;
float ps_r2_ssaLOD_B = 48.f;

// R2-specific
Flags32 ps_r2_ls_flags = {R2FLAG_SUN
    //| R2FLAG_SUN_IGNORE_PORTALS
    | R2FLAG_EXP_DONT_TEST_UNSHADOWED | R2FLAG_USE_NVSTENCIL | R2FLAG_EXP_SPLIT_SCENE | R2FLAG_EXP_MT_CALC |
    R3FLAG_DYN_WET_SURF | R3FLAG_VOLUMETRIC_SMOKE
    //| R3FLAG_MSAA
    //| R3FLAG_MSAA_OPT
    | R3FLAG_GBUFFER_OPT | R2FLAG_DETAIL_BUMP | R2FLAG_DOF | R2FLAG_SOFT_PARTICLES | R2FLAG_SOFT_WATER |
    R2FLAG_STEEP_PARALLAX | R2FLAG_SUN_FOCUS | R2FLAG_SUN_TSM | R2FLAG_TONEMAP | R2FLAG_VOLUMETRIC_LIGHTS}; // r2-only

Flags32 ps_r2_ls_flags_ext = {
    /*R2FLAGEXT_SSAO_OPT_DATA |*/ R2FLAGEXT_SSAO_HALF_DATA | R2FLAGEXT_ENABLE_TESSELLATION | R3FLAGEXT_SSR_HALF_DEPTH |
    R3FLAGEXT_SSR_JITTER};

float ps_r2_df_parallax_h = 0.02f;
float ps_r2_df_parallax_range = 75.f;
float ps_r2_tonemap_middlegray = 1.f; // r2-only
float ps_r2_tonemap_adaptation = 1.f; // r2-only
float ps_r2_tonemap_low_lum = 0.0001f; // r2-only
float ps_r2_tonemap_amount = 0.7f; // r2-only
float ps_r2_ls_bloom_kernel_g = 3.f; // r2-only
float ps_r2_ls_bloom_kernel_b = .7f; // r2-only
float ps_r2_ls_bloom_speed = 100.f; // r2-only
float ps_r2_ls_bloom_kernel_scale = .7f; // r2-only // gauss
float ps_r2_ls_dsm_kernel = .7f; // r2-only
float ps_r2_ls_psm_kernel = .7f; // r2-only
float ps_r2_ls_ssm_kernel = .7f; // r2-only
float ps_r2_ls_bloom_threshold = .00001f; // r2-only
Fvector ps_r2_aa_barier = {.8f, .1f, 0}; // r2-only
Fvector ps_r2_aa_weight = {.25f, .25f, 0}; // r2-only
float ps_r2_aa_kernel = .5f; // r2-only
float ps_r2_mblur = .0f; // .5f
int ps_r2_GI_depth = 1; // 1..5
int ps_r2_GI_photons = 16; // 8..64
float ps_r2_GI_clip = EPS_L; // EPS
float ps_r2_GI_refl = .9f; // .9f
float ps_r2_ls_depth_scale = 1.00001f; // 1.00001f
float ps_r2_ls_depth_bias = -0.0003f; // -0.0001f
float ps_r2_ls_squality = 1.0f; // 1.00f
float ps_r2_sun_tsm_projection = 0.3f; // 0.18f
float ps_r2_sun_tsm_bias = -0.2f;
float ps_r2_sun_near = 20.f; // 12.0f
float ps_r2_sun_near_border = 0.75f; // 1.0f
float ps_r2_sun_far = 100.f; // 180.f
// net337: кэш дальнего каскада солнца (старые каскады): 1 - каждый кадр (как было)
int ps_r2_sun_far_interval = 3; // net340: по замеру net339 - p95 rp_sun 4,5 -> 3 мс, тени без артефактов
float ps_r2_sun_far_cache_move = 1.f; // м - сдвиг камеры, после которого карта рисуется заново
float ps_r2_sun_far_cache_turn = 2.f; // градусы - поворот камеры
int ps_r2_sun_far_split = 1; // net339: новая карта строится по частям за N кадров во втором слое
int ps_r2_sun_far_cover = 0; // net342: замер покрытия вида готовой картой (cover_x100), только с -frame_diag
int ps_r2_sun_old_mt = 1; // net348: карты каскадов старого солнца - на воркере (при r2_mt_render 1)
string64 ps_r__step{}; // net355: r__step - запрос снимка целей после фазы следующего кадра (фаза или "all")
int ps_r__gpu_passes = 0; // net347: время GPU основного прохода по пиксельным шейдерам (gpu_gb), только с -frame_diag
float ps_r2_sun_depth_far_scale = 1.00000f; // 1.00001f
float ps_r2_sun_depth_far_bias = -0.00002f; // -0.0000f
float ps_r2_sun_depth_near_scale = 1.0000f; // 1.00001f
float ps_r2_sun_depth_near_bias = 0.00001f; // -0.00005f
float ps_r2_sun_lumscale = 1.0f; // 1.0f
float ps_r2_sun_lumscale_hemi = 1.0f; // 1.0f
float ps_r2_sun_lumscale_amb = 1.0f;
float ps_r2_gmaterial = 2.2f; //
float ps_r2_zfill = 0.25f; // .1f

float ps_r2_dhemi_sky_scale = 0.08f; // 1.5f
float ps_r2_dhemi_light_scale = 0.2f;
float ps_r2_dhemi_light_flow = 0.1f;
int ps_r2_dhemi_count = 5; // 5
int ps_r2_wait_sleep = 0;
int ps_r2_wait_timeout = 500;

float ps_r2_lt_smooth = 1.f; // 1.f
float ps_r2_slight_fade = 0.5f; // 1.f

//  x - min (0), y - focus (1.4), z - max (100)
Fvector3 ps_r2_dof = Fvector3().set(-1.25f, 1.4f, 600.f);
float ps_r2_dof_sky = 30; //    distance to sky
float ps_r2_dof_kernel_size = 5.0f; //  7.0f

float ps_r3_dyn_wet_surf_near = 5.f; // 10.0f
float ps_r3_dyn_wet_surf_far = 20.f; // 30.0f
int ps_r3_dyn_wet_surf_sm_res = 256; // 256

u32 ps_steep_parallax = 0;
int ps_r__detail_radius = 49;

u32 dm_size = 24;
u32 dm_cache1_line = 12; //dm_size*2/dm_cache1_count
u32 dm_cache_line = 49; //dm_size+1+dm_size
u32 dm_cache_size = 2401; //dm_cache_line*dm_cache_line
float dm_fade = 47.5; //float(2*dm_size)-.5f;
u32 dm_current_size = 24;
u32 dm_current_cache1_line = 12; //dm_current_size*2/dm_cache1_count
u32 dm_current_cache_line = 49; //dm_current_size+1+dm_current_size
u32 dm_current_cache_size = 2401; //dm_current_cache_line*dm_current_cache_line
float dm_current_fade = 47.5; //float(2*dm_current_size)-.5f;

float ps_current_detail_density = 0.6f;
float ps_current_detail_height = 1.f;

int ps_r2_mt_calculate = 1;
int ps_r2_mt_render = 1;

xr_token ext_quality_token[] = {{"qt_off", 0}, {"qt_low", 1}, {"qt_medium", 2},
    {"qt_high", 3}, {"qt_extreme", 4}, {nullptr, 0}};
//-AVO

//- Mad Max
float ps_r2_gloss_factor = 4.0f;
//- Mad Max

//-----------------------------------------------------------------------
// Console hooks. The engine owns the commands (Device_renderconsole.cpp);
// the renderer only publishes data + these callbacks.
namespace
{
//AVO: detail draw radius
void detail_radius_apply(const RenderCVar&)
{
    dm_current_size = iFloor((float)ps_r__detail_radius / 4) * 2;
    dm_current_cache1_line = dm_current_size * 2 / 4; // assuming cache1_count = 4
    dm_current_cache_line = dm_current_size + 1 + dm_current_size;
    dm_current_cache_size = dm_current_cache_line * dm_current_cache_line;
    dm_current_fade = float(2 * dm_current_size) - .5f;
}
//-AVO

void tf_aniso_apply(const RenderCVar&)
{
#if defined(USE_DX11)
    if (nullptr == HW.pDevice)
        return;
    int val = ps_r__tf_Anisotropic;
    clamp(val, 1, 16);
    SSManager.SetMaxAnisotropy(val);
#elif defined(USE_OGL)
    // OGL: don't set aniso here because it will be updated after vid restart
#else
#   error No graphics API selected or enabled!
#endif
}

void tf_mipbias_apply(const RenderCVar&)
{
#if defined(USE_DX11)
    if (nullptr == HW.pDevice)
        return;
    SSManager.SetMipLODBias(ps_r__tf_Mipbias);
#endif
}

bool r2gm_pre(const RenderCVar&, pcstr args)
{
    if (0 == xr_strcmp(args, "on"))
    {
        ps_r2_ls_flags.set(R2FLAG_GLOBALMATERIAL, TRUE);
        return true;
    }
    if (0 == xr_strcmp(args, "off"))
    {
        ps_r2_ls_flags.set(R2FLAG_GLOBALMATERIAL, FALSE);
        return true;
    }
    return false;
}

void r2gm_changed(const RenderCVar&)
{
    if (ps_r2_ls_flags.test(R2FLAG_GLOBALMATERIAL))
    {
        static LPCSTR name[4] = {"oren", "blin", "phong", "metal"};
        float mid = ps_r2_gmaterial;
        int m0 = iFloor(mid) % 4;
        int m1 = (m0 + 1) % 4;
        float frc = mid - float(iFloor(mid));
        Msg("* material set to [%s]-[%s], with lerp of [%f]", name[m0], name[m1], frc);
    }
}

void screenshot_action(pcstr args)
{
    if (GEnv.isDedicatedServer)
        return;

    string_path name;
    name[0] = 0;
    sscanf(args, "%s", name);
    LPCSTR image = xr_strlen(name) ? name : nullptr;
    RImplementation.Screenshot(IRender::SM_NORMAL, image);
}

void stat_models_action(pcstr /*args*/) { RImplementation.Models->dump(); }

void ssao_mode_apply(const RenderCVar&)
{
    switch (ps_r_ssao_mode)
    {
    case ssao_mode_off:
    {
        ps_r_ssao = 0;
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
        break;
    }
    case ssao_mode_default:
    {
        if (ps_r_ssao == 0)
        {
            ps_r_ssao = 1;
        }
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HALF_DATA, 0);
        break;
    }
    case ssao_mode_hdao:
    {
        if (ps_r_ssao == 0)
        {
            ps_r_ssao = 1;
        }
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 1);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_OPT_DATA, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HALF_DATA, 0);
        break;
    }
    case ssao_mode_hbao:
    {
        if (ps_r_ssao == 0)
        {
            ps_r_ssao = 1;
        }
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 1);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_OPT_DATA, 1);
        break;
    }
    }
}

void preset_apply(const RenderCVar&)
{
    string_path _cfg;
    string_path cmd;

    switch (ps_Preset)
    {
    case 0: xr_strcpy(_cfg, "rspec_minimum.ltx"); break;
    case 1: xr_strcpy(_cfg, "rspec_low.ltx"); break;
    case 2: xr_strcpy(_cfg, "rspec_default.ltx"); break;
    case 3: xr_strcpy(_cfg, "rspec_high.ltx"); break;
    case 4: xr_strcpy(_cfg, "rspec_extreme.ltx"); break;
    default: return;
    }
    FS.update_path(_cfg, "$game_config$", _cfg);
    strconcat(sizeof(cmd), cmd, "cfg_load", " ", _cfg);
    RHost().ConsoleExecute(cmd);
}

void memory_stats_action(pcstr /*args*/)
{
    // TODO: OGL: Implement memory usage statistics.
#if defined(USE_DX11)
    u32 m_base = 0;
    u32 c_base = 0;
    u32 m_lmaps = 0;
    u32 c_lmaps = 0;

    RImplementation.ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("memory usage  mb \t \t video    \t managed      \t system \n");

    const float MiB = 1024*1024; // XXX: use it as common enum value (like in X-Ray 2.0)
    const u32* mem_usage = HW.stats_manager.memory_usage_summary[enum_stats_buffer_type_vertex];

    float vb_video = mem_usage[D3DPOOL_DEFAULT] / MiB;
    float vb_managed = mem_usage[D3DPOOL_MANAGED] / MiB;
    float vb_system = mem_usage[D3DPOOL_SYSTEMMEM] / MiB;
    Msg("vertex buffer      \t \t %f \t %f \t %f ", vb_video, vb_managed, vb_system);

    float ib_video = mem_usage[D3DPOOL_DEFAULT] / MiB;
    float ib_managed = mem_usage[D3DPOOL_MANAGED] / MiB;
    float ib_system = mem_usage[D3DPOOL_SYSTEMMEM] / MiB;
    Msg("index buffer      \t \t %f \t %f \t %f ", ib_video, ib_managed, ib_system);

    float textures_video = (m_base+m_lmaps)/MiB;
    Msg("textures          \t \t %f \t %f \t %f ", textures_video, 0.f, 0.f);

    mem_usage = HW.stats_manager.memory_usage_summary[enum_stats_buffer_type_rtarget];
    float rt_video = mem_usage[D3DPOOL_DEFAULT] / MiB;
    float rt_managed = mem_usage[D3DPOOL_MANAGED] / MiB;
    float rt_system = mem_usage[D3DPOOL_SYSTEMMEM] / MiB;
    Msg("R-Targets         \t \t %f \t %f \t %f ", rt_video, rt_managed, rt_system);

    Msg("\nTotal             \t \t %f \t %f \t %f ", vb_video + ib_video + textures_video + rt_video,
        vb_managed + ib_managed + rt_managed, vb_system + ib_system + rt_system);
#endif // !USE_OGL
}

// net355 (B2.4 ч.2): r__step <фаза|all> - в следующем кадре уровня после фазы (или после каждой)
// её цели пишутся в captures (DDS, RGBA16F). Разовый запрос: исполняет CRender::Render.
static void r_step_action(pcstr args)
{
    string64 phase{};
    if (!args || 1 != sscanf(args, "%63s", phase))
    {
        Msg("~ r__step <phase|all>: save render targets after the phase of the next level frame to "
            "captures/step_<level>_<frame> (DDS RGBA16F). Phases with targets: rp_gbuffer, rp_gbuffer_late, "
            "rp_hud_ui, rp_wallmarks (position/normal/color), rp_light_only, rp_sun, rp_self_illum, rp_lights "
            "(accum), rp_combine (generic_0, final)");
        return;
    }
    xr_strcpy(ps_r__step, phase);
    Msg("* r__step: '%s' armed for the next level frame", ps_r__step);
}

void dump_resources_action(pcstr /*args*/)
{
    RImplementation.Models->dump();
    RImplementation.Resources->Dump(false);
}

void stat_motions_action(pcstr /*args*/) { g_pMotionsContainer->dump(); }

void stat_textures_action(pcstr /*args*/) { RImplementation.Resources->_DumpMemoryUsage(); }

#if RENDER != R_R1
void build_ssa_action(pcstr /*args*/)
{
    r_pixel_calculator c;
    c.run();
}
#endif

// Depth of field: the three scalar commands validate against each other.
void dof_apply(const RenderCVar&) { RHost().SetBaseDof(ps_r2_dof); }

bool dof_reject(const RenderCVar& v, pcstr expected, pcstr show)
{
    Msg("~ Invalid syntax in call to '%s'", v.name);
    Msg("~ Valid arguments: %s", expected);
    RHost().ConsoleExecute(show);
    return true;
}

bool dof_far_pre(const RenderCVar& v, pcstr args)
{
    const float f = float(atof(args));
    if (f < ps_r2_dof.y + 0.1f)
        return dof_reject(v, "float value greater or equal to r2_dof_focus+0.1", "r2_dof_focus");
    return false;
}

bool dof_near_pre(const RenderCVar& v, pcstr args)
{
    const float f = float(atof(args));
    if (f > ps_r2_dof.y - 0.1f)
        return dof_reject(v, "float value less or equal to r2_dof_focus-0.1", "r2_dof_focus");
    return false;
}

bool dof_focus_pre(const RenderCVar& v, pcstr args)
{
    const float f = float(atof(args));
    if (f > ps_r2_dof.z - 0.1f)
        return dof_reject(v, "float value less or equal to r2_dof_far-0.1", "r2_dof_far");
    if (f < ps_r2_dof.x + 0.1f)
        return dof_reject(v, "float value greater or equal to r2_dof_far-0.1", "r2_dof_near");
    return false;
}

bool dof_pre(const RenderCVar& v, pcstr args)
{
    Fvector t;
    if (3 != sscanf(args, "%f,%f,%f", &t.x, &t.y, &t.z))
    {
        Msg("~ Invalid syntax in call to '%s'", v.name);
        return true;
    }
    if ((t.x > t.y - 0.1f) || (t.z < t.y + 0.1f))
    {
        Msg("~ Invalid syntax in call to '%s'", v.name);
        Msg("x <= y - 0.1");
        Msg("y <= z - 0.1");
        return true;
    }
    return false;
}

//  Allow real-time fog config reload
#if (RENDER == R_R3) || (RENDER == R_R4)
#   ifndef MASTER_GOLD
void fog_reload_action(pcstr /*args*/) { FluidManager.UpdateProfiles(); }
#   endif // MASTER_GOLD
#endif // (RENDER == R_R3) || (RENDER == R_R4)

// Storage for the published table: the engine's commands reference it.
xr_vector<RenderCVar> s_cvars;
} // namespace

//-----------------------------------------------------------------------
void xrRender_initconsole()
{
    ZoneScoped;

    // Built once; on re-entry (renderer hot-swap back to this module) the
    // same table is simply re-bound.
    if (!s_cvars.empty())
    {
        RHost().BindConsoleVars(s_cvars.data(), s_cvars.size());
        return;
    }

    xr_vector<RenderCVar>& CV = s_cvars;
    CV.reserve(256);

    CV.push_back(RenderCVar::T("_preset", &ps_Preset, qpreset_token).Changed(preset_apply));

    CV.push_back(RenderCVar::I("rs_skeleton_update", &psSkeletonUpdate, 2, 128));
    CV.push_back(RenderCVar::I("anim_ozz", &psAnimOzz, 0, 1)); // net235 (M1.2): выборка ключей ozz
    CV.push_back(RenderCVar::I("anim_ozz_budget", &psAnimOzzBudget, 0, 50)); // net236: мс перевода в ozz на кадр
    CV.push_back(RenderCVar::I("anim_ozz_blend", &psAnimOzzBlend, 0, 1)); // net330 (M2.1): смешивание позы на ozz
#ifndef MASTER_GOLD
    CV.push_back(RenderCVar::A("dump_resources", dump_resources_action));
    CV.push_back(RenderCVar::A("stat_motions", stat_motions_action));
    CV.push_back(RenderCVar::A("stat_textures", stat_textures_action));
#endif

    CV.push_back(RenderCVar::F("r__dtex_range", &r__dtex_range, 5, 175));

    // Common
    CV.push_back(RenderCVar::A("screenshot", screenshot_action, false));

#ifdef DEBUG
#if RENDER != R_R1
    CV.push_back(RenderCVar::A("build_ssa", build_ssa_action));
#endif
    CV.push_back(RenderCVar::I("r__lsleep_frames", &ps_r__LightSleepFrames, 4, 30));
    CV.push_back(RenderCVar::F("r__ssa_glod_start", &ps_r__GLOD_ssa_start, 128, 512));
    CV.push_back(RenderCVar::F("r__ssa_glod_end", &ps_r__GLOD_ssa_end, 16, 96));
    CV.push_back(RenderCVar::F("r__wallmark_shift_pp", &ps_r__WallmarkSHIFT, 0.0f, 1.f));
    CV.push_back(RenderCVar::F("r__wallmark_shift_v", &ps_r__WallmarkSHIFT_V, 0.0f, 1.f));
    CV.push_back(RenderCVar::A("stat_models", stat_models_action));
#endif // DEBUG
    CV.push_back(RenderCVar::F("r__wallmark_ttl", &ps_r__WallmarkTTL, 1.0f, 10.f * 60.f));

    // r__supersample: engine variable, registered by xrEngine (xr_ioc_cmd.cpp)

    CV.push_back(RenderCVar::F("r__geometry_lod", &ps_r__LOD, 0.1f, 2.f));
    //CMD4(CCC_Float, "r__geometry_lod_pow", &ps_r__LOD_Power, 0, 2);

    CV.push_back(RenderCVar::F("r__detail_density", &ps_current_detail_density/*&ps_r__Detail_density*/, 0.1f, 0.99f));
    CV.push_back(RenderCVar::I("r__detail_radius", &ps_r__detail_radius, 49, 300).Changed(detail_radius_apply));
    CV.push_back(RenderCVar::F("r__detail_height", &ps_r__Detail_height, 1, 2));
    // net375 (W3): трава и листва по ветру мира, примятие травы; 0 - как было
    CV.push_back(RenderCVar::F("r__detail_wind", &ps_r__detail_wind, 0.f, 3.f));
    CV.push_back(RenderCVar::F("r__tree_wind", &ps_r__tree_wind, 0.f, 3.f));
    CV.push_back(RenderCVar::F("r__detail_trample", &ps_r__detail_trample, 0.f, 2.f));

#ifdef DEBUG
    CV.push_back(RenderCVar::F("r__detail_l_ambient", &ps_r__Detail_l_ambient, .5f, .95f));
    CV.push_back(RenderCVar::F("r__detail_l_aniso", &ps_r__Detail_l_aniso, .1f, .5f));
#endif // DEBUG

    CV.push_back(RenderCVar::M("r__actor_shadow", &ps_r__common_flags, RFLAG_ACTOR_SHADOW));
    CV.push_back(RenderCVar::M("r__reset_refs_watch", &ps_r__common_flags, RFLAG_RESET_REFS_WATCH));

    CV.push_back(RenderCVar::I("r__tf_aniso", &ps_r__tf_Anisotropic, 1, 16).Changed(tf_aniso_apply).Status(tf_aniso_apply));
    CV.push_back(RenderCVar::F("r1_tf_mipbias", &ps_r__tf_Mipbias, -3.f, +3.f).Changed(tf_mipbias_apply).Status(tf_mipbias_apply));
    CV.push_back(RenderCVar::F("r2_tf_mipbias", &ps_r__tf_Mipbias, -3.f, +3.f).Changed(tf_mipbias_apply).Status(tf_mipbias_apply));

    CV.push_back(RenderCVar::I("r__clear_models_on_unload", &ps_r__clear_models_on_unload, 0, 1)); // Alundaio

    // R1
    CV.push_back(RenderCVar::F("r1_ssa_lod_a", &ps_r1_ssaLOD_A, 16, 96));
    CV.push_back(RenderCVar::F("r1_ssa_lod_b", &ps_r1_ssaLOD_B, 16, 64));
    CV.push_back(RenderCVar::F("r1_lmodel_lerp", &ps_r1_lmodel_lerp, 0, 0.333f));
    CV.push_back(RenderCVar::M("r1_dlights", &ps_r1_flags, R1FLAG_DLIGHTS));
    CV.push_back(RenderCVar::F("r1_dlights_clip", &ps_r1_dlights_clip, 10.f, 150.f));
    CV.push_back(RenderCVar::F("r1_pps_u", &ps_r1_pps_u, -1.f, +1.f));
    CV.push_back(RenderCVar::F("r1_pps_v", &ps_r1_pps_v, -1.f, +1.f));
    CV.push_back(RenderCVar::I("r1_force_geomx", &ps_r1_force_geomx, 0, 1));

    // R1-specific
    CV.push_back(RenderCVar::I("r1_glows_per_frame", &ps_r1_GlowsPerFrame, 2, 32));
    CV.push_back(RenderCVar::M("r1_detail_textures", &ps_r2_ls_flags, R1FLAG_DETAIL_TEXTURES));

    CV.push_back(RenderCVar::F("r1_fog_luminance", &ps_r1_fog_luminance, 0.2f, 5.f));

    // Software Skinning
    // 0 - disabled (renderer can override)
    // 1 - enabled
    // 2 - forced hardware skinning (renderer can not override)
    CV.push_back(RenderCVar::I("r1_software_skinning", &ps_r1_SoftwareSkinning, 0, 2));

    CV.push_back(RenderCVar::M("r1_ffp", &ps_r1_flags, R1FLAG_FFP));
    CV.push_back(RenderCVar::M("r1_ffp_lightmaps", &ps_r1_flags, R1FLAG_FFP_LIGHTMAPS));

    // R2
    CV.push_back(RenderCVar::F("r2_ssa_lod_a", &ps_r2_ssaLOD_A, 16, 96));
    CV.push_back(RenderCVar::F("r2_ssa_lod_b", &ps_r2_ssaLOD_B, 32, 64));

    // R2-specific
    ps_r2_gmaterial = 0;
    CV.push_back(RenderCVar::F("r2em", &ps_r2_gmaterial, 0.f, 4.f).Pre(r2gm_pre).Changed(r2gm_changed));
    CV.push_back(RenderCVar::M("r2_tonemap", &ps_r2_ls_flags, R2FLAG_TONEMAP));
    CV.push_back(RenderCVar::F("r2_tonemap_middlegray", &ps_r2_tonemap_middlegray, 0.0f, 2.0f));
    CV.push_back(RenderCVar::F("r2_tonemap_adaptation", &ps_r2_tonemap_adaptation, 0.01f, 10.0f));
    CV.push_back(RenderCVar::F("r2_tonemap_lowlum", &ps_r2_tonemap_low_lum, 0.0001f, 1.0f));
    CV.push_back(RenderCVar::F("r2_tonemap_amount", &ps_r2_tonemap_amount, 0.0000f, 1.0f));
    CV.push_back(RenderCVar::F("r2_ls_bloom_kernel_scale", &ps_r2_ls_bloom_kernel_scale, 0.5f, 2.f));
    CV.push_back(RenderCVar::F("r2_ls_bloom_kernel_g", &ps_r2_ls_bloom_kernel_g, 1.f, 7.f));
    CV.push_back(RenderCVar::F("r2_ls_bloom_kernel_b", &ps_r2_ls_bloom_kernel_b, 0.01f, 1.f));
    CV.push_back(RenderCVar::F("r2_ls_bloom_threshold", &ps_r2_ls_bloom_threshold, 0.f, 1.f));
    CV.push_back(RenderCVar::F("r2_ls_bloom_speed", &ps_r2_ls_bloom_speed, 0.f, 100.f));
    CV.push_back(RenderCVar::M("r2_ls_bloom_fast", &ps_r2_ls_flags, R2FLAG_FASTBLOOM));
    CV.push_back(RenderCVar::F("r2_ls_dsm_kernel", &ps_r2_ls_dsm_kernel, .1f, 3.f));
    CV.push_back(RenderCVar::F("r2_ls_psm_kernel", &ps_r2_ls_psm_kernel, .1f, 3.f));
    CV.push_back(RenderCVar::F("r2_ls_ssm_kernel", &ps_r2_ls_ssm_kernel, .1f, 3.f));
    CV.push_back(RenderCVar::F("r2_ls_squality", &ps_r2_ls_squality, .5f, 1.f));

    CV.push_back(RenderCVar::M("r2_zfill", &ps_r2_ls_flags, R2FLAG_ZFILL));
    CV.push_back(RenderCVar::F("r2_zfill_depth", &ps_r2_zfill, .001f, .5f));
    CV.push_back(RenderCVar::M("r2_allow_r1_lights", &ps_r2_ls_flags, R2FLAG_R1LIGHTS));

    //- Mad Max
    CV.push_back(RenderCVar::F("r2_gloss_factor", &ps_r2_gloss_factor, .0f, 10.f));
//- Mad Max

#ifdef DEBUG
    CV.push_back(RenderCVar::M("r2_use_nvdbt", &ps_r2_ls_flags, R2FLAG_USE_NVDBT));
    CV.push_back(RenderCVar::M("r2_mt", &ps_r2_ls_flags, R2FLAG_EXP_MT_CALC));
#endif // DEBUG

    CV.push_back(RenderCVar::M("r2_sun", &ps_r2_ls_flags, R2FLAG_SUN));
    CV.push_back(RenderCVar::M("r2_sun_details", &ps_r2_ls_flags, R2FLAG_SUN_DETAILS));
    CV.push_back(RenderCVar::M("r2_sun_focus", &ps_r2_ls_flags, R2FLAG_SUN_FOCUS));
    //CMD3(CCC_Mask, "r2_sun_static", &ps_r2_ls_flags, R2FLAG_SUN_STATIC);
    //CMD3(CCC_Mask, "r2_exp_splitscene", &ps_r2_ls_flags, R2FLAG_EXP_SPLIT_SCENE);
    //CMD3(CCC_Mask, "r2_exp_donttest_uns", &ps_r2_ls_flags, R2FLAG_EXP_DONT_TEST_UNSHADOWED);
    CV.push_back(RenderCVar::M("r2_exp_donttest_shad", &ps_r2_ls_flags, R2FLAG_EXP_DONT_TEST_SHADOWED));

    CV.push_back(RenderCVar::M("r2_sun_tsm", &ps_r2_ls_flags, R2FLAG_SUN_TSM));
    CV.push_back(RenderCVar::F("r2_sun_tsm_proj", &ps_r2_sun_tsm_projection, .001f, 0.8f));
    CV.push_back(RenderCVar::F("r2_sun_tsm_bias", &ps_r2_sun_tsm_bias, -0.5, +0.5));
    CV.push_back(RenderCVar::F("r2_sun_near", &ps_r2_sun_near, 1.f, 150.f)); //AVO: extended from 50.f to 150.f
#if RENDER != R_R1
    CV.push_back(RenderCVar::F("r2_sun_far", &ps_r2_sun_far, 51.f, 180.f));
    CV.push_back(RenderCVar::I("r2_sun_far_interval", &ps_r2_sun_far_interval, 1, 8)); // net337
    CV.push_back(RenderCVar::F("r2_sun_far_cache_move", &ps_r2_sun_far_cache_move, 0.f, 50.f));
    CV.push_back(RenderCVar::F("r2_sun_far_cache_turn", &ps_r2_sun_far_cache_turn, 0.f, 45.f));
    CV.push_back(RenderCVar::I("r2_sun_far_split", &ps_r2_sun_far_split, 0, 1)); // net339
    CV.push_back(RenderCVar::I("r2_sun_far_cover", &ps_r2_sun_far_cover, 0, 1)); // net342
    CV.push_back(RenderCVar::I("r__gpu_passes", &ps_r__gpu_passes, 0, 1)); // net347
    CV.push_back(RenderCVar::A("r__step", r_step_action)); // net355
    CV.push_back(RenderCVar::I("r2_sun_old_mt", &ps_r2_sun_old_mt, 0, 1)); // net348
#endif
    CV.push_back(RenderCVar::F("r2_sun_near_border", &ps_r2_sun_near_border, .5f, 1.0f));
    CV.push_back(RenderCVar::F("r2_sun_depth_far_scale", &ps_r2_sun_depth_far_scale, 0.5, 1.5));
    CV.push_back(RenderCVar::F("r2_sun_depth_far_bias", &ps_r2_sun_depth_far_bias, -0.5, +0.5));
    CV.push_back(RenderCVar::F("r2_sun_depth_near_scale", &ps_r2_sun_depth_near_scale, 0.5, 1.5));
    CV.push_back(RenderCVar::F("r2_sun_depth_near_bias", &ps_r2_sun_depth_near_bias, -0.5, +0.5));
    CV.push_back(RenderCVar::F("r2_sun_lumscale", &ps_r2_sun_lumscale, -1.0, +3.0));
    CV.push_back(RenderCVar::F("r2_sun_lumscale_hemi", &ps_r2_sun_lumscale_hemi, 0.0, +3.0));
    CV.push_back(RenderCVar::F("r2_sun_lumscale_amb", &ps_r2_sun_lumscale_amb, 0.0, +3.0));

    CV.push_back(RenderCVar::M("r2_aa", &ps_r2_ls_flags, R2FLAG_AA));
    CV.push_back(RenderCVar::F("r2_aa_kernel", &ps_r2_aa_kernel, 0.3f, 0.7f));
    CV.push_back(RenderCVar::F("r2_mblur", &ps_r2_mblur, 0.0f, 1.0f));

    CV.push_back(RenderCVar::M("r2_gi", &ps_r2_ls_flags, R2FLAG_GI));
    CV.push_back(RenderCVar::F("r2_gi_clip", &ps_r2_GI_clip, EPS, 0.1f));
    CV.push_back(RenderCVar::I("r2_gi_depth", &ps_r2_GI_depth, 1, 5));
    CV.push_back(RenderCVar::I("r2_gi_photons", &ps_r2_GI_photons, 8, 256));
    CV.push_back(RenderCVar::F("r2_gi_refl", &ps_r2_GI_refl, EPS_L, 0.99f));

    CV.push_back(RenderCVar::I("r2_wait_sleep", &ps_r2_wait_sleep, 0, 1));
    CV.push_back(RenderCVar::I("r2_wait_timeout", &ps_r2_wait_timeout, 100, 1000));

#ifndef MASTER_GOLD
    CV.push_back(RenderCVar::I("r2_dhemi_count", &ps_r2_dhemi_count, 4, 25));
    CV.push_back(RenderCVar::F("r2_dhemi_sky_scale", &ps_r2_dhemi_sky_scale, 0.0f, 100.f));
    CV.push_back(RenderCVar::F("r2_dhemi_light_scale", &ps_r2_dhemi_light_scale, 0, 100.f));
    CV.push_back(RenderCVar::F("r2_dhemi_light_flow", &ps_r2_dhemi_light_flow, 0, 1.f));
    CV.push_back(RenderCVar::F("r2_dhemi_smooth", &ps_r2_lt_smooth, 0.f, 10.f));
    CV.push_back(RenderCVar::M("rs_hom_depth_draw", &ps_r2_ls_flags_ext, R_FLAGEXT_HOM_DEPTH_DRAW));
    CV.push_back(RenderCVar::M("r2_shadow_cascede_zcul", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_ZCULLING));
    CV.push_back(RenderCVar::M("r2_shadow_cascede_old", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_OLD));

#endif // DEBUG

    CV.push_back(RenderCVar::F("r2_ls_depth_scale", &ps_r2_ls_depth_scale, 0.5, 1.5));
    CV.push_back(RenderCVar::F("r2_ls_depth_bias", &ps_r2_ls_depth_bias, -0.5, +0.5));

    CV.push_back(RenderCVar::F("r2_parallax_h", &ps_r2_df_parallax_h, .0f, .5f));
    //  CMD4(CCC_Float,     "r2_parallax_range",    &ps_r2_df_parallax_range,   5.0f,   175.0f  );

    CV.push_back(RenderCVar::F("r2_slight_fade", &ps_r2_slight_fade, .2f, 1.f));
    CV.push_back(RenderCVar::T("r2_smap_size", &ps_r2_smapsize, qsmapsize_token));

    Fvector tw_min, tw_max;
    tw_min.set(0, 0, 0);
    tw_max.set(1, 1, 1);
    CV.push_back(RenderCVar::V3("r2_aa_break", &ps_r2_aa_barier, tw_min, tw_max));

    tw_min.set(0, 0, 0);
    tw_max.set(1, 1, 1);
    CV.push_back(RenderCVar::V3("r2_aa_weight", &ps_r2_aa_weight, tw_min, tw_max));

    // Igor: Depth of field
    tw_min.set(-10000, -10000, 0);
    tw_max.set(10000, 10000, 10000);
    CV.push_back(RenderCVar::V3("r2_dof", &ps_r2_dof, tw_min, tw_max).Pre(dof_pre).Changed(dof_apply).NoSave());
    CV.push_back(RenderCVar::F("r2_dof_near", &ps_r2_dof.x, tw_min.x, tw_max.x).Pre(dof_near_pre).Changed(dof_apply).NoSave());
    CV.push_back(RenderCVar::F("r2_dof_focus", &ps_r2_dof.y, tw_min.y, tw_max.y).Pre(dof_focus_pre).Changed(dof_apply).NoSave());
    CV.push_back(RenderCVar::F("r2_dof_far", &ps_r2_dof.z, tw_min.z, tw_max.z).Pre(dof_far_pre).Changed(dof_apply).NoSave());

    CV.push_back(RenderCVar::F("r2_dof_kernel", &ps_r2_dof_kernel_size, .0f, 10.f));
    CV.push_back(RenderCVar::F("r2_dof_sky", &ps_r2_dof_sky, -10000.f, 10000.f));
    CV.push_back(RenderCVar::M("r2_dof_enable", &ps_r2_ls_flags, R2FLAG_DOF));

    //float ps_r2_dof_near = 0.f; // 0.f
    //float ps_r2_dof_focus = 1.4f; // 1.4f

    // r__sunshafts_intensity: engine variable, registered by xrEngine (xr_ioc_cmd.cpp)

    CV.push_back(RenderCVar::M("r2_volumetric_lights", &ps_r2_ls_flags, R2FLAG_VOLUMETRIC_LIGHTS));
    //CMD3(CCC_Mask, "r2_sun_shafts", &ps_r2_ls_flags, R2FLAG_SUN_SHAFTS);
    CV.push_back(RenderCVar::T("r2_sun_shafts", &ps_r_sun_shafts, qsun_shafts_token));
    CV.push_back(RenderCVar::T("r2_ssao_mode", &ps_r_ssao_mode, qssao_mode_token).Changed(ssao_mode_apply));
    CV.push_back(RenderCVar::T("r2_ssao", &ps_r_ssao, qssao_token));
    CV.push_back(RenderCVar::M("r2_ssao_blur", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_BLUR)); // Need restart
    CV.push_back(RenderCVar::M("r2_ssao_opt_data", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_OPT_DATA)); // Need restart
    CV.push_back(RenderCVar::M("r2_ssao_half_data", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_HALF_DATA)); // Need restart
    CV.push_back(RenderCVar::M("r2_ssao_hbao", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_HBAO)); // Need restart
    CV.push_back(RenderCVar::M("r2_ssao_hdao", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_HDAO)); // Need restart
    CV.push_back(RenderCVar::M("r4_enable_tessellation", &ps_r2_ls_flags_ext, R2FLAGEXT_ENABLE_TESSELLATION)); // Need restart
    // Live since the fill mode is overridden on the backend for the main pass
    // (R_dsgraph_structure::render_graph); the blender still bakes it too, which
    // is harmless - it only ever sets the same mode.
    CV.push_back(RenderCVar::M("r4_wireframe", &ps_r2_ls_flags_ext, R2FLAGEXT_WIREFRAME));
    CV.push_back(RenderCVar::M("r4_light_only", &ps_r2_ls_flags_ext, R2FLAGEXT_LIGHT_ONLY));
    CV.push_back(RenderCVar::M("r4_flat_normals", &ps_r2_ls_flags_ext, R2FLAGEXT_FLAT_NORMALS));
    CV.push_back(RenderCVar::M("r2_steep_parallax", &ps_r2_ls_flags, R2FLAG_STEEP_PARALLAX));
    CV.push_back(RenderCVar::M("r2_detail_bump", &ps_r2_ls_flags, R2FLAG_DETAIL_BUMP));

    CV.push_back(RenderCVar::T("r2_sun_quality", &ps_r_sun_quality, qsun_quality_token));

    //Igor: need restart
    CV.push_back(RenderCVar::M("r2_soft_water", &ps_r2_ls_flags, R2FLAG_SOFT_WATER));
    CV.push_back(RenderCVar::M("r2_soft_particles", &ps_r2_ls_flags, R2FLAG_SOFT_PARTICLES));

    CV.push_back(RenderCVar::T("r3_water_refl", &ps_r_water_reflection, qwater_reflection_quality_token));
    CV.push_back(RenderCVar::M("r3_water_refl_half_depth", &ps_r2_ls_flags_ext, R3FLAGEXT_SSR_HALF_DEPTH));
    CV.push_back(RenderCVar::M("r3_water_refl_jitter", &ps_r2_ls_flags_ext, R3FLAGEXT_SSR_JITTER));

    //CMD3(CCC_Mask, "r3_msaa", &ps_r2_ls_flags, R3FLAG_MSAA);
    CV.push_back(RenderCVar::T("r3_msaa", &ps_r3_msaa, qmsaa_token));
    //CMD3(CCC_Mask, "r3_msaa_hybrid", &ps_r2_ls_flags, R3FLAG_MSAA_HYBRID);
    //CMD3(CCC_Mask, "r3_msaa_opt", &ps_r2_ls_flags, R3FLAG_MSAA_OPT);
    CV.push_back(RenderCVar::M("r3_gbuffer_opt", &ps_r2_ls_flags, R3FLAG_GBUFFER_OPT));
    CV.push_back(RenderCVar::M("r3_use_dx10_1", &ps_r2_ls_flags, (u32)R3FLAG_USE_DX10_1));
    //CMD3(CCC_Mask, "r3_msaa_alphatest", &ps_r2_ls_flags, (u32)R3FLAG_MSAA_ALPHATEST);
    CV.push_back(RenderCVar::T("r3_msaa_alphatest", &ps_r3_msaa_atest, qmsaa__atest_token));
    CV.push_back(RenderCVar::T("r3_minmax_sm", &ps_r3_minmax_sm, qminmax_sm_token));

//  Allow real-time fog config reload
#if (RENDER == R_R3) || (RENDER == R_R4)
#   ifndef MASTER_GOLD
    CV.push_back(RenderCVar::A("r3_fog_reload", fog_reload_action));
#   endif
#endif // (RENDER == R_R3) || (RENDER == R_R4)

    CV.push_back(RenderCVar::M("r3_dynamic_wet_surfaces", &ps_r2_ls_flags, R3FLAG_DYN_WET_SURF));
    CV.push_back(RenderCVar::F("r3_dynamic_wet_surfaces_near", &ps_r3_dyn_wet_surf_near, 5, 70));
    CV.push_back(RenderCVar::F("r3_dynamic_wet_surfaces_far", &ps_r3_dyn_wet_surf_far, 20, 100));
    CV.push_back(RenderCVar::I("r3_dynamic_wet_surfaces_sm_res", &ps_r3_dyn_wet_surf_sm_res, 64, 2048));

    CV.push_back(RenderCVar::M("r3_volumetric_smoke", &ps_r2_ls_flags, R3FLAG_VOLUMETRIC_SMOKE));
    CV.push_back(RenderCVar::A("render_memory_stats", memory_stats_action));

    //CMD3(CCC_Mask, "r2_sun_ignore_portals", &ps_r2_ls_flags, R2FLAG_SUN_IGNORE_PORTALS);

    CV.push_back(RenderCVar::I("r2_mt_calculate", &ps_r2_mt_calculate, 0, 1));
#if RENDER == R_R4
    CV.push_back(RenderCVar::I("r2_mt_render", &ps_r2_mt_render,    0, 1));
#endif

    RHost().BindConsoleVars(CV.data(), CV.size());
}
} // namespace xray::render::RENDER_NAMESPACE
