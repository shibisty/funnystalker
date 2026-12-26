#include "stdafx.h"
#pragma hdrstop

#include "xrRender_console.h"
#include "Engine/Render/xrRender/dg/dg_diligent.h" // net795: dg_resources
#include "Engine/Render/xrRender/dg/dg_library.h" // mm5 (LW3c): команды lw_* - мир библиотеки мувимейкера
#include "Engine/Render/xrRender/lw_draw.h" // mm8 (LW3d): lw_draw_connect
#ifdef XR_RENDER_NG
#include "Engine/Render/xrRenderNG/ng_frame_graph.h" // net1373 (NG1a): ng_graph
#include "Engine/Render/xrRenderNG/ng_lights.h" // net1375 (NG2a): ng_cluster_debug
#endif
#include "Core/xrCore/xr_token.h"
#include "Core/xrCore/Animation/SkeletonMotions.hpp"
#include "Engine/xrEngine/animation/SkeletonPose.h" // net232: psSkeletonUpdate
#include "Engine/xrEngine/animation/OzzMotions.h" // net235: psAnimOzz

#include "Engine/xrEngine/api/render/RenderConsole.h"
#include "logic/ImageCompare.h" // net426 (RT3)

#include <algorithm>
#include <filesystem>
#include <fstream>

#if RENDER != R_R1
#include "r__pixel_calculator.h"
#endif

#if defined(USE_DX11)
#include "Engine/Render/xrRender/rhi/StateManager/dx11SamplerStateCache.h"
#endif

#if (RENDER == R_R3) || (RENDER == R_R4)
#   ifndef MASTER_GOLD
#   include "Engine/Render/xrRender/rhi/3DFluid/dx113DFluidManager.h"
#   endif
#endif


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
#endif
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
// net455: прореживание травы вдали (0 - выкл): дальше lod_dist остаётся доля (lod_dist/d)^2 кустов, не меньше
// lod_min, оставшиеся шире до lod_widen раз - покрытие земли то же, кустов в кадре кратно меньше
float ps_r__detail_lod_dist = 40.f;
int ps_r__detail_lod_keep_one = 1; // net506: при прореживании у вида в слоте остаётся хотя бы один куст
float ps_r__detail_lod_widen = 2.f;
float ps_r__detail_lod_min = 0.1f;
// net459 (G2, DG): трава в цвете земли - сила подмешивания цвета травы в террейн и начало перехода (доля радиуса)
float ps_r__detail_clump_radius = 700.f; // net909 (FP1): дальние кусты за радиусом травы до этого радиуса (м, 0 - выкл)
float ps_r__detail_clump_count = 12.f; // net909: кустов на слот 2x2 м у края радиуса травы
float ps_r__detail_clump_width = 2.5f; // net909: множитель ширины дальнего куста
float ps_r__detail_clump_height = 1.f; // net909: множитель высоты
float ps_r__detail_far = 0.6f;
float ps_r__detail_far_start = 0.3f;
float ps_r__detail_far_density = 4.f; // net459: множитель плотности (в данных CoP средняя ~0,17)
float ps_r__detail_far_gain = 1.5f; // net459: множитель цвета травы (атлас темнее травы в кадре)
int ps_r__detail_far_debug = 0; // net459: 1 - вместо земли показать саму карту травы (цвет x плотность)
float ps_r__detail_edge = 0.6f; // net511: трава на GPU - край радиуса дизерингом с этой доли радиуса (0 - сжатие, как ЦП)
int ps_r__detail_spot_shadows = 0; // net543: трава в тенях прожекторов (фонарик) - 1 вкл (дорого: вся видимая трава в каждую карту)
float ps_r__lod_px = 1.f; // net949 (FP5.2): LOD статики - окно, у которого ошибка на экране меньше стольких пикселей (0 - выкл)
int ps_r__model_async = 1; // net934 (RS4.1): худ-прогрев и прогрев к онлайну - базовые модели на фоне
int ps_r__tex_async = 1; // net919 (RS2): текстура в кадре - заглушка и фоновая загрузка (DG; 0 - сразу, как было)
int ps_r__detail_gpu = 2; // net503: трава на GPU (DG) - 0 выкл, 1 - данные уровня и сверка с кэшем ЦП (лог раз в 2 с); net508: 2 - рисование с GPU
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

Flags32 ps_r_stage = {0xFFFFFFFFu}; // net1407: этапы кадра - все включены
Flags32 ps_r_stage2 = {0xFFFFFFFFu}; // net1410: остальные этапы
int ps_r_view = 0; // net1409: разбор кадра - 0 итог, 1 альбедо, 2 нормали, 3 глубина, 4 блеск, 5 свет, 6 AO

Flags32 ps_r2_ls_flags_ext = {
    /*R2FLAGEXT_SSAO_OPT_DATA |*/ R2FLAGEXT_SSAO_HALF_DATA | R2FLAGEXT_ENABLE_TESSELLATION | R3FLAGEXT_SSR_HALF_DEPTH |
    R3FLAGEXT_SSR_JITTER};

float ps_r2_df_parallax_h = 0.02f;
// net825 (dg_plan §3.20): POM крутого параллакса - качество (0 прежний, 1..3), множитель глубины, дальность, м
int ps_r_pom_quality = 2;
float ps_r_pom_scale = 1.f;
float ps_r_pom_distance = 30.f;
float ps_r_pom_shadow = 1.f; // net997: самозатенение POM (сила; 0 - выкл.)
int ps_r_pom_all = 1; // net1000: POM на всех материалах с bump#, не только помеченных в .thm
int ps_r_pom_depth = 1; // net1003: смещение глубины POM (позиция G-буфера - в точку попадания)
int ps_r_pom_method = 3; // net1015: метод параллакса (0 крутой ЗП, 1 offset-limited, 2 POM, 3 POM + секущие, 4 relief, 5/6 конусы)
float ps_r_pom_shadow_soft = 0.6f; // net1015: мягкость тени рельефа по расстоянию (0 - как net997)
float ps_r_pom_lod_near = 6.f, ps_r_pom_lod_mid = 18.f, ps_r_pom_lod_band = 0.15f; // net1016: ступени параллакса по дальности
// net1017: тесселяция со смещением вблизи (статика с крутым параллаксом): вкл., дальность, наибольший множитель ребра,
// целевая длина ребра (доля расстояния)
int ps_r_tess_phong_static = 0; // net1052: Phong на статике (круглые предметы): перезагрузка уровня
int ps_r_tess_phong = 0, ps_r_tess_chars = 0, ps_r_tess_trees = 0; // net1044 (T3-T5): смена - перезагрузка уровня
float ps_r_tess_phong_alpha = 0.6f, ps_r_tess_phong_dist = 8.f, ps_r_tess_phong_max = 10.f, ps_r_tess_phong_bend = 6.f,
    ps_r_tess_phong_edge = 0.25f, ps_r_tess_phong_hard = 0.f; // net1044; net1056: max 10, bend 6; hard 0 (net1057: порог по грани давал трещины у труб)
int ps_r_pom_t_tess = 0; // net1043: тесселяция земли (детальные слои вблизи); смена - перезагрузка уровня
float ps_r_pom_t_tess_dist = 12.f, ps_r_pom_t_tess_depth = 0.08f, ps_r_pom_t_tess_bias = 0.5f; // net1043
int ps_r_pom_tess_models = 0; // net1042: тесселяция и моделям с крутым параллаксом без опции шейдера
int ps_r_pom_tess = 0; // net1020: по умолчанию выкл. - объекты с тесселяцией в DG пропадали (разбор)
float ps_r_pom_tess_budget = 0.f; // net1054 (T6): бюджет патчей с тесселяцией за кадр (0 - без предела)
volatile int ps_r_gb_seen = 0; // net1062: в кадре есть прозрачный проход стеклоблока - снимок сцены нужен (сбрасывает кадр сборки)
float ps_r_gb_refl = 0.35f; // net1070: сила отражения неба на стеклоблоке (Френель умножается на это)
int ps_r_gb_dbg = 0; // net1063: отладка прохода стеклоблока (1 сцена без сдвига, 2 небо, 3 только преломление, 4 uv, 5 глубина, 6 нормаль, 7 зелёный)
int ps_r_gb_fwd = 1; // net1062 (GB2): стеклоблоки - прозрачный проход со сквозным видом (применяется при пересоздании шейдеров)
float ps_r_pom_tess_maxm = 0.05f; // net1059: предел геометрического смещения тесселяции, м (0 - без предела)
float ps_r_pom_tess_gain = 1.f; // net1050: множитель геометрического смещения тесселяции
float ps_r_pom_tess_hmin = 1.5f; // net1050: деление от высоты - наименьшее смещение, мм (0 - только от длины ребра)
float ps_r_pom_tess_fade = 0.15f; // net1024: затухание смещения у рёбер треугольника, м
float ps_r_pom_tess_pom_cut = 0.7f; // net1025: доля POM, снимаемая там, где рельеф дала геометрия
int ps_r_pom_tess_filter = 1; // net1024: высота по шагу сетки
int ps_r_pom_tess_debug = 0; // net1022: 1 - множители 1 без смещения, 2 - множители как есть без смещения
float ps_r_pom_tess_dist = 8.f, ps_r_pom_tess_max = 64.f, /* net1025: 16 -> 64 - сетка до шага рисунка */ ps_r_pom_tess_edge = 0.02f;
float ps_r_pom_terrain = 0.06f; // net1009: параллакс земли - глубина рельефа, м (0 - выкл.)
float ps_r_pom_terrain_dist = 25.f; // net1009: дальность параллакса земли, м
// net1010: множители глубины параллакса земли по зонам (класс слоя - configs\dg_terrain_relief.ltx)
float ps_r_pom_t_ground = 1.f, ps_r_pom_t_asphalt = 0.35f, ps_r_pom_t_stone = 1.5f, ps_r_pom_t_other = 1.f;
// net1013: параллакс по материалам - множители глубины и тени класса (кирпич, бетон, металл, плитка, дерево, штукатурка,
// стекло, прочее; класс - configs\dg_pom_materials.ltx)
float ps_r_pom_m_depth[8] = {1.2f, 0.8f, 0.45f, 0.6f, 0.7f, 0.6f, 0.3f, 1.f};
float ps_r_pom_m_shadow[8] = {1.2f, 1.f, 0.6f, 0.8f, 0.8f, 0.8f, 0.f, 1.f};
float ps_r_pom_m_dist[8] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f}; // net1017: множитель дальности и ступеней класса
// net1049 (§3.20 шаг 7б): метод класса (-1 - общий r_pom_method): кладка и плитка - конусы, металл и стекло - один шаг
int ps_r_pom_m_method[8] = {5, -1, 1, 5, -1, -1, 1, -1};
int ps_r_pom_auto = 1; // net1049 (6д): глубина по исходному диапазону высот карты (configs\dg_pom_auto.ltx)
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
int ps_r2_sun_proxy = 1; // net379 (B3.2): каскады солнца по прокси level.b3 (xrAssetsBuild)
int ps_r2_sun_details_cascades = 1; // net512: трава в тени солнца (r2_sun_details) - только в первых N каскадах
int ps_r2_sun_cascade_interval = 4; // net453: новый путь каскадов - последний рисуется раз в N кадров (предпоследний - N/2); 1 - каждый кадр
int ps_r2_sun_cascade_debug = 0; // net453: 1 - свет солнца окрашен цветом каскада
int ps_r2_sun_portals = 0; // net456: 1 - каскады солнца по обходу порталов (как было), 0 - все сектора по пирамиде
float ps_r2_sun_cascade_band = 0.08f; // net453: полоса перехода между каскадами (доля карты от края), 0 - стык резкий
// net465 (S4): контактные тени солнца (DG)
float ps_dg_contact = 1.f; // сила, 0 - выкл
float ps_dg_contact_len = 0.3f; // м, длина луча у камеры
float ps_dg_contact_dist = 40.f; // м, дальность
float ps_dg_contact_thick = 0.25f; // м, толщина заслона
float ps_r2_sun_far_cache_move = 1.f; // м - сдвиг камеры, после которого карта рисуется заново
float ps_r2_sun_far_cache_turn = 2.f; // градусы - поворот камеры
int ps_r2_sun_far_split = 1; // net339: новая карта строится по частям за N кадров во втором слое
int ps_r2_sun_far_cover = 0; // net342: замер покрытия вида готовой картой (cover_x100), только с -frame_diag
int ps_r2_sun_old_mt = 1; // net348: карты каскадов старого солнца - на воркере (при r2_mt_render 1)
string64 ps_r__step{}; // net355: r__step - запрос снимка целей после фазы следующего кадра (фаза или "all")
string64 ps_r__step_pair{}; // net428: r__step_pair - то же парой: кадр и его повтор, затем сравнение
int ps_r__step_keep = 0; // net435: 1 - снимки прошедшей пары не удалять
float ps_dg_dlss_mip = -1.f; // net959: DLSS со сценой ниже экрана - ещё сдвиг мипов (NVIDIA: log2(доля) - 1), чётче даль
bool dg_mip_bias_dlss = false; // net959: ставит DG - DLSS с долей < 1 (тогда + ps_dg_dlss_mip)
float dg_mip_bias_extra = 0.f; // net445: добавка к r2_tf_mipbias при сцене ниже экрана (log2 доли), ставит DG; вне DG - 0
int ps_dg_luminance = 2; // net434: экспозиция на Diligent - 0 нет, 1 всегда, 2 в кадре Б r__step_pair
int ps_dg_taa = 1; // net437: TAA на Diligent (дрожание проекции + история) - 0 нет, 1 да (принят 02.10 - вкл.)
float ps_dg_taa_blend = 0.1f; // net437: доля нового кадра в истории TAA
float ps_dg_render_scale = 1.f; // net444: доля разрешения сцены DG (до сборки), растяжка - DLSS / билинейно; vid_restart
int ps_dg_dlss = 0; // net443: DLAA (DLSS NGX) вместо TAA DG
int ps_dg_dlss_preset = 0; // net443: пресет DLSS (0 - по умолчанию)
int ps_dg_dlss_jitter = 0; // net443: знак дрожания для NGX (1 - x, 2 - y наоборот)
int ps_dg_dlss_mode = 0; // net445: 0 DLAA, 1 качество, 2 баланс, 3 производительность, 4 ультра; vid_restart
int ps_dg_gtao = 0; // net448: GTAO на Diligent вместо SSAO/HDAO/HBAO (2 - показ AO); vid_restart
float ps_dg_gtao_radius = 0.5f; // net448: радиус GTAO, м
float ps_dg_gtao_power = 2.2f; // net448: степень итога GTAO (контраст)
int ps_dg_gtao_quality = 2; // net448: 0..3 - срезов x шагов: 1x2, 2x2, 3x3, 4x4
float ps_dg_gtao_blend = 0.2f; // net449: доля нового кадра в накоплении AO (1 - без накопления)
float ps_dg_gtao_spec = 1.f; // net449: сила затенения бликов (прямой свет) по AO
float ps_dg_gtao_bounce = 1.f; // net449: многократное отражение (светлое затеняется меньше), 0 - нет
float ps_dg_taa_reactive = 0.6f; // net442: сила маски реакции TAA на прозрачное (0 - нет)
int ps_dg_taa_jitter = 1; // net457: дрожание проекции TAA (0 - без дрожания, TAA остаётся - разбор мерцания)
int ps_dg_taa_velocity = 1; // net457: свои векторы движения объектов в TAA (0 - только движение камеры)
// net472: экспозиция по гистограмме и тонмаппинг AgX (DG)
int ps_dg_exposure = 1;
float ps_dg_exposure_low = 0.5f;
float ps_dg_exposure_high = 0.95f;
float ps_dg_exposure_key = 1.f;
float ps_dg_exposure_max = 1.6f; // net553: предел множителя экспозиции - ночь остаётся тёмной (0 - без предела)
int ps_dg_tonemap = 1;
// net475: PBR-lite (GGX-блик, шероховатость из блеска)
int ps_dg_pbr = 1;
float ps_dg_pbr_rough0 = 0.85f; // шероховатость при блеске 0
float ps_dg_pbr_rough1 = 0.25f; // при блеске 1
float ps_dg_pbr_spec = 1.f; // сила блика
float ps_dg_pbr_metal = 1.f; // net476: сила металла (из материала .thm)
float ps_dg_pbr_metal_diffuse = 0.3f; // net476: доля диффузного у металла (до отражения окружения P3)
// net478: SSR
float ps_dg_ssr = 1.f; // сила, 0 - выкл
float ps_dg_ssr_rough = 0.6f; // шероховатее - не отражает
float ps_dg_ssr_dist = 40.f; // м, длина луча
int ps_dg_ssr_steps = 24;
float ps_dg_ssr_thick = 0.5f; // м, толщина заслона
int ps_dg_ssr_debug = 0; // net479: 1 маска, 2 цвет отражения, 3 блеск
float ps_dg_ssr_gloss = 4.f; // net481: множитель блеска для шероховатости SSR (net482: 4 - по прогону)
float ps_dg_wet_rough = 0.3f; // net1034: 0,45 -> 0,3 (и цель 0,06..0,25)
float ps_dg_wet_film = 1.f; // net1034: к горизонту - гладь воды над шершавым (Френель воды)
float ps_dg_skylight_dome = 1.f, ps_dg_skylight_fog = 1.f; // net1035: доля цвета неба на куполе и тумане
float ps_dg_skylight_refl = 1.f, ps_dg_skylight_light = 0.f; // net1037: на отражениях неба; на свете от неба (0 - как был)
// net1038: мир по времени суток и погоде - множители (1 - как было) для слотов день, рассвет, закат, ночь,
// пасмурно, дождь, туман, гроза. Небо: голубизна (Рэлей), дымка (Ми), тон ЗП. Туман: плотность, высота слоя (спад
// с высотой /), солнце, свет неба, воздушная перспектива
float ps_dg_skyw[8][3] = {{1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}};
float ps_dg_fogw[8][5] = {{1, 1, 1, 1, 1}, {1, 1, 1, 1, 1}, {1, 1, 1, 1, 1}, {1, 1, 1, 1, 1}, {1, 1, 1, 1, 1},
    {1, 1, 1, 1, 1}, {1, 1, 1, 1, 1}, {1, 1, 1, 1, 1}};
int ps_dg_skylight = 1; // net1034/1037: цвет неба по времени суток и погоде (dg_skylight_<слот>_<r|g|b|i|s|a>)
// [слот][r, g, b, сила, насыщенность, замена цвета]: день, рассвет, закат, ночь (по высоте солнца), пасмурно, дождь,
// туман, гроза. Замена 0 - цвет как был (оттенок не действует)
float ps_dg_skylight_v[8][6] = {{1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 0},
    {1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 0}};
float ps_dg_ssr_wet = 1.f; // net482: мокрое от дождя - гладкое (0 - не учитывать)
int ps_dg_ssr_hiz = 1; // net604: SSR по пирамиде Hi-Z (0 - равные шаги, как было)
float ps_dg_sun_soft = 3.f; // net605: мягкость края тени солнца (x угловой размер солнца), 0 - прежний PCF
float ps_dg_ssr_glossy = 0.7f; // net603: матовое отражение по GGX - доля хвоста (0 - зеркало, как было)
float ps_dg_ssr_wet_boost = 3.f; // net483: усиление доли отражения на мокром (SSR и небо P3)
// net484: листва (деревья, кусты, трава с альфа-тестом)
int ps_dg_foliage = 1; // 0 выкл, 1 вкл, 2 отладка (зелёным)
float ps_dg_foliage_wrap = 0.5f; // обёртка света - мягкий терминатор
float ps_dg_foliage_trans = 0.6f; // просвет - свет сзади сквозь лист
float ps_dg_foliage_spec = 0.25f; // сила блика и отражения неба
float ps_dg_foliage_rough = 0.7f; // наименьшая шероховатость
float ps_dg_foliage_diffuse = 0.85f; // сила диффузного
float ps_dg_foliage_ao = 0.3f; // net1158: доля экранного AO у листвы (0 - AO на траве и кронах нет, 1 - как у всего)
int ps_dg_alpha_smooth = 1; // net485: альфа-тест при увеличении - бикубика (0 выкл, 1 вкл, 2 отладка)
float ps_dg_alpha_ref = 200.f / 255.f; // net485: порог альфа-теста (как def_aref)
// net486: кожа (лица людей)
int ps_dg_skin = 1; // 0 выкл, 1 вкл, 2 отладка (оранжевым)
float ps_dg_skin_wrap = 0.5f; // обёртка (рассеяние под кожей), красный - глубже
float ps_dg_skin_rough = 0.45f; // наименьшая шероховатость
float ps_dg_skin_spec = 0.6f; // сила блика
float ps_dg_skin_scatter = 0.8f; // net489: разница каналов обёртки (красный глубже)
// net494: TAA - мерцание тонких дальних краёв с дрожанием
float ps_dg_taa_clip = 2.5f; // ширина коробки истории на месте (сигм); при движении - 1,25
float ps_dg_taa_antiflicker = 1.f; // веса кадра и истории по яркости (0 - выкл)
// net499: история - по точке без дрожания (иначе на месте история сдвигается на дрожание каждый кадр - мерцание краёв)
int ps_dg_taa_unjitter = 1;
// net491: объёмный туман
int ps_dg_fog = 1; // 0 выкл, 1 вкл
float ps_dg_fog_density = 0.004f; // плотность, 1/м (x (0,25 + туман погоды))
float ps_dg_fog_height = 0.05f; // спад плотности с высотой над камерой, 1/м
float ps_dg_fog_aniso = 0.6f; // анизотропия (g): больше - ярче против солнца
float ps_dg_fog_sun = 1.f; // сила солнца в тумане
// net583: эпиполярные лучи солнца - сила (0 - солнце в сетке тумана, как раньше), линий, точек, шагов марша, дальность
// по сцене и по небу (м)
float ps_dg_epi_contrast = 3.f; // net592: контраст лучей (доля с тенью в степени)
float ps_dg_epi = 1.f, ps_dg_epi_dist = 400.f, ps_dg_epi_sky = 800.f;
float ps_dg_epi_high = 0.35f; // net610: высота солнца (синус), с которой усиление dg_epi > 1 не действует
int ps_dg_epi_slices = 512, ps_dg_epi_samples = 256, ps_dg_epi_steps = 64; // net601: шагов 64 (марш - в ~1/8 точек)
float ps_dg_fog_ambient = 0.5f; // сила окружающего света в тумане
float ps_dg_fog_far = 400.f; // дальность сетки, м; net534: 150 -> 400 (тень солнца c3 достаёт на 390-640 м вперёд)
float ps_dg_fog_strength = 1.f; // сила наложения в сборке
float ps_dg_fog_aerial = 1.f; // net639: воздушная перспектива (рассеяние не меньше цвета тумана x (1 - T))
float ps_dg_fog_aerial_sat = 0.35f; // net640: насыщенность цвета добора (0 - серый, 1 - цвет тумана)
float ps_dg_dew = 1.f, ps_dg_dew_time = 1.f; // net640: роса/иней - сила; часов до полной росы
float ps_dg_sky_land = 1.f; // net641: холмы куба неба не закрывать атмосферой и облаками
float ps_dg_fog_mist = 0.06f, ps_dg_fog_mist_height = 3.f, ps_dg_fog_mist_light = 2.f; // net643: дымка над водой - плотность у воды (1/м), толщина (м)
float ps_dg_motes = 1.f, ps_dg_motes_cell = 0.12f, ps_dg_motes_density = 0.08f, ps_dg_motes_dist = 10.f,
      ps_dg_motes_size = 0.003f, ps_dg_motes_contrast = 4.f; // net644: искры в луче
float ps_dg_motes_motion = 1.f, ps_dg_motes_cap = 1.5f; // net646: гасить в движении; предел яркости пылинки
float ps_dg_motes_min = 0.003f; // net894: наименьшая видимая яркость пылинки - тусклее не рисуются
float ps_dg_motes_sun = 0.5f, ps_dg_motes_sun_dist = 6.f; // net719: пылинки в лучах солнца - сила, дальность (м)
float ps_dg_splash = 1.f, ps_dg_splash_rate = 60.f, ps_dg_splash_dist = 18.f, ps_dg_splash_size = 1.f; // net721: брызги дождя (F4.0)
int ps_dg_splash_debug = 0; // net721
float ps_dg_impact = 1.f; // net723: частицы попаданий (GPU) - множитель числа, 0 - выкл
int ps_dg_particles_test = 0; // net726: проба постоянного источника - номер вида (1 - первый), 0 - выкл
float ps_dg_particles_wind = 1.f, ps_dg_particles_fields = 1.f; // net727: ветер и силовые поля для GPU-частиц (множители)
float ps_dg_particles_haze = 1.f; // net730: марево над пламенем (множитель, 0 - выкл)
float ps_dg_rain_drops = 20000.f, ps_dg_rain_drop_size = 1.f; // net734: падающий дождь GPU-частицами (0 - старый)
float ps_dg_rain_drips = 4096.f; // net735: капель с краёв крыш - проб в кадре (0 - нет)
int ps_dg_sky_land_debug = 0;
float ps_dg_fog_blend = 0.15f; // net498: доля нового кадра в накоплении (1 - без накопления)
// net501: неоднородность плотности (шум в мире) и снос ветром погоды
float ps_dg_fog_noise = 0.6f; // сила шума: 0 - ровный, 1 - клочья до нуля
float ps_dg_fog_noise_size = 30.f; // размер клочьев, м
float ps_dg_fog_wind = 1.f; // множитель скорости ветра погоды
float ps_dg_fog_move = 1.f; // net737: подвижный туман (тела, аномалии): сила, 0 - выкл
// net513: высота тумана - от низин уровня (10-я перцентиль высоты земли под травой), а не от камеры
int ps_dg_fog_ground = 1; // 1 - от низин уровня, 0 - от камеры (как было)
float ps_dg_fog_base = 2.f; // м над низинами - где плотность dg_fog_density
float ps_dg_fog_tint = 0.5f; // net514: окружающий свет тумана - к цвету тумана погоды (0 - небо и ambient, 1 - цвет погоды)
int ps_dg_fog_indoor_map = 64; // net523: карта «под крышей» - новых ячеек (по 5 лучей) за кадр; 0 - по камере (net521)
float ps_dg_fog_iso = 0.4f; // net522: доля изотропного рассеяния - лучи видны и сбоку, не только против света
float ps_dg_fog_indoor_dust = 4.f; // net521: в помещении плотность x (пыль в лучах из окон)
float ps_dg_fog_indoor_ambient = 0.25f; // net521: в помещении свет неба в тумане x
int ps_dg_fog_debug = 0; // net518: 1 - туман показывает только видимость солнца (тени каскадов)
int ps_dg_fog_res = 1; // net517: сетка тумана по экрану: 0 - 160x90, 1 - 240x135, 2 - 320x180 (срезов 64)
int ps_dg_fog_old_shafts = 0; // net516: 1 - прежние объёмные лучи солнца и при объёмном тумане DG (по умолчанию выкл)
int ps_dg_fog_lights_pick = 1; // net524: отбор источников в туман: 0 - ближайшие, 1 - по вкладу, 2 - по вкладу + лог
int ps_dg_fog_lights_skip_vol = 1; // net524: без прожекторов со своим объёмным конусом (тень + volumetric)
float ps_dg_fog_dust = 1.f; // net544: пыль от попаданий по стенам в объёмном тумане (0 - выкл)
float ps_dg_fog_dust_time = 10.f; // net544: с - сколько оседает облако пыли
float ps_dg_fog_lights_fade = 0.5f; // net535: с - появление/угасание источника в тумане (0 - сразу)
int ps_dg_fog_light_shadows = 1; // net526: тени прожекторов (до 4) в объёмном тумане
float ps_dg_fog_spot_boost = 3.f; // net525: сила конусов (фонарики, прожекторы) в тумане относительно ламп
float ps_dg_fog_rain = 0.03f; // net525: рассеяние света источников на каплях при полном дожде (1/м)
float ps_dg_fog_lights = 1.f; // net515: сила источников света (фонари, лампы, фонарик) в объёмном тумане (0 - выкл)
float ps_dg_fog_weather = 1.f; // net514: плотность от дальности тумана погоды (fog_distance: 300 м - x1, 100 м - x3)
float ps_dg_sky_mix = 0.f; // net537: небо - доля физической атмосферы поверх кубов погоды (0 - как было, 1 - только атмосфера)
float ps_dg_sky_scale = 8.f; // net537: яркость атмосферы (x яркость солнца погоды)
float ps_dg_sky_haze = 1.f;
float ps_dg_sky_tone = 1.f;
// net549: объёмные облака (DG) - сила (x доля атмосферы), покрытие и тип (-1 - по погоде), плотность (1/км), низ и
// толщина слоя (км), ветер (x ветер погоды), шагов луча, свет неба, делитель разрешения, дымка (км)
float ps_dg_clouds = 1.f;
float ps_dg_clouds_cover = -1.f;
float ps_dg_clouds_type = -1.f;
float ps_dg_clouds_density = 30.f;
float ps_dg_clouds_bottom = 1.5f;
float ps_dg_clouds_thick = 2.5f;
float ps_dg_clouds_wind = 1.f;
int ps_dg_clouds_steps = 48;
float ps_dg_clouds_ambient = 1.f;
int ps_dg_async_clouds = 0; // net1116: облака на очереди compute (-dg_async), запуск до фаз кадра
int ps_dg_clouds_res = 2; // net1363: по умолчанию половина (замер C0: облака 18,4 -> 6,2 мс, кадр -10 мс, разницы глазом нет); 1 - полное (net589)
float ps_dg_clouds_haze = 40.f;
float ps_dg_moon_bright = 4.f; // net556: яркость диска луны в небе
float ps_dg_sky_night = 1.f; // net557: ночное небо - атмосфера от луны (x яркость; 0 - ночью кубы погоды, как было)
float ps_dg_stars = 10.f; // net557: яркость звёзд (каталог); net589: 10 по умолчанию
bool g_dg_stars_ready = false; // net557: текстуры звёзд этого кадра стоят
float g_dg_star_lines[2] = {}; // net557: линии созвездий - первая строка в текстуре звёзд, число отрезков
int ps_dg_stars_lines = 0; // net557: линии созвездий (разбор: найти созвездия)
float ps_dg_moon_size = 1.f;   // net556: размер диска (1 - настоящий, 0,52°)
float ps_dg_clouds_scale = 8.f;   // net561: размер формы облаков - тайл шума формы, км (было 12)
float ps_dg_clouds_detail = 1.f;  // net561: тайл детали (эрозии), км (было 1,5)
float ps_dg_clouds_erosion = 0.5f;
float ps_dg_clouds_sharp = 3.f; // net562: резкость края облака
float ps_dg_clouds_vary = 0.8f; // net563: разброс высоты облаков по месту // net561: эрозия краёв деталью (было 0,35)
// net565: перистые - покрытие (-1 - по погоде, 0 - нет), высота (км), оптическая толща, масштаб (км), ветер высоты
// (x ветра погоды), направление полос (град)
// net569: средний ярус - покрытие (-1 - по погоде, 0 - нет), высота низа и толщина (км), тип (-1 по погоде; 0 пелена,
// 1 барашки), плотность (1/км), масштаб ячеек (км), ветер (x ветра погоды)
float ps_dg_alto = -1.f, ps_dg_alto_height = 4.5f, ps_dg_alto_thick = 0.6f, ps_dg_alto_type = -1.f,
      ps_dg_alto_density = 12.f, ps_dg_alto_scale = 2.f, ps_dg_alto_wind = 1.6f;
// net570: верхний ярус - пелена перисто-слоистых и рябь перисто-кучевых (-1 - по погоде), сила гало
float ps_dg_cirrus_veil = -1.f, ps_dg_cirrocumulus = -1.f, ps_dg_halo = 1.f;
// net571: гроза (башни, наковальня; -1 - по погоде), верх башен (км над землёй), слоисто-дождевые и полосы дождя под
// облаками (-1 - по погоде)
float ps_dg_clouds_storm = -1.f, ps_dg_clouds_storm_top = 9.f, ps_dg_clouds_nimbo = -1.f, ps_dg_clouds_rainshafts = -1.f;
float ps_dg_clouds_temporal = 0.97f; // net598: 0,97 - без следов ворон на облаках (прогон 06.10)
// net581: сумеречные лучи в небе (тени облаков в воздухе); net582: по умолчанию выкл - гасят и луну/звёзды (альфа
// облаков - общее пропускание), шумят у солнца; правильно - отдельным проходом (эпиполярное рассеяние, dg_plan)
float ps_dg_clouds_shafts = 1.f; // net589: снова вкл (только днём, net582)
int ps_dg_clouds_checker = 0; // net612: без шахматки лучше (проверка 06.10)
float ps_dg_clouds_pattern = 1.f, ps_dg_clouds_pattern_scale = 0.6f; // net588: рисунок облаков в небе - сила, ячейка (км)
float ps_dg_clouds_cache = 1.f;
int ps_r3_rain_dynamic = 0; // net596: карта дождя и с динамикой (вороны, НПС оставляли сухое пятно), 0 - только статика
float ps_dg_curtain = 1.f, ps_dg_curtain_dist = 12.f; // net624: завеса капель у краёв крыш: сила, дальность, м
int ps_dg_curtain_steps = 32; // net625: было 24
float ps_dg_ssgi = 1.f, ps_dg_ssgi_radius = 3.f, ps_dg_ssgi_thick = 0.5f; // net630: SSGI
int ps_dg_ssgi_rays = 6, ps_dg_ssgi_steps = 10, ps_dg_ssgi_debug = 0;
int ps_dg_ssgi_half = 1; // net634
float ps_dg_probe = 1.f, ps_dg_probe_albedo = 0.35f, ps_dg_probe_sky = 1.f; // net632: зонды отражённого света
int ps_dg_probe_budget = 64, ps_dg_probe_debug = 0; // net636: 64 (лучи в фоне, net635)
float ps_dg_probe_lights = 1.f; // net633: источники в зондах
// net685: альбедо статики с экрана для зондов (окружение E1): учить, образцов за кадр, лог; множитель альбедо
int ps_dg_albedo_learn = 1, ps_dg_albedo_samples = 256, ps_dg_albedo_debug = 0;
float ps_dg_albedo_gain = 1.f;
// net686: кубы отражений (окружение E2): сила, кубов на задачу, отладка (1 - только отражение кубов, 2 - слоты)
float ps_dg_rcube = 1.f;
int ps_dg_light_dump = 0; // net693: снимок источников в лог на N кадров
int ps_dg_fp4 = 1; // net939 (FP4.1): запекание импосторов деревьев при загрузке уровня
int ps_dg_horizon = 1; // net954 (FP6.2): дальний террейн за краем уровня (кольцо по карте высот level.b3)
float ps_dg_fp4_band = 1.6f; // net946: полоса перехода сетка -> импостор (SSA: порог x полоса), 1 - скачком
int ps_dg_fp4_dump = 0; // net939: породу N - в файлы captures\fp4_N_*.raw (проверка атласа)
int ps_dg_capture_test = 0; // net694: проба захвата куба G-буфера (E4.0)
int ps_dg_rcube_capture = 1; // net695: захват G-буфера в кубы отражений (E4.1), грань за кадр
int ps_dg_rcube_gpu = 1; // net699: свет захвата на GPU (E4.3) - солнце с тенью каскадов, небо по hemi захвата
// net705 (B1): земля - смешивание 4 слоёв по высоте (яркость детальных текстур): сила, ширина перехода, отладка долей
float ps_dg_terrain_hblend = 1.f, ps_dg_terrain_hblend_depth = 0.15f;
float ps_dg_terrain_hmap = 1.f, ps_dg_terrain_seams_wet = 1.f, ps_dg_terrain_seams_level = 0.35f; // net1011
int ps_dg_terrain_debug = 0;
float ps_dg_terrain_far = 0.6f, ps_dg_terrain_far_start = 40.f, ps_dg_terrain_far_length = 160.f,
      ps_dg_terrain_far_scale = 0.15f; // net909 (FP2): земля вдали - крупный слой детали
float ps_dg_terrain_slope = 0.75f; // net707 (B2): склоны с |n.y| ниже - боковая проекция детали (0 - выкл.)
// net706 (I1): комнаты за стеклом окон - сила, отладка (1 маска стекла, 2 только комната)
float ps_dg_interior = 1.f;
int ps_dg_interior_debug = 0;
// net708 (I2): свет в комнатах ночью - доля комнат (0 - выключен: мёртвый город), яркость свечения
float ps_dg_interior_lights = 0.f, ps_dg_interior_glow = 1.5f;
// net710: размеры комнат (м) - отступ стен от окна, пол ниже низа окна, потолок выше верха, глубина
float ps_dg_interior_wall = 0.8f, ps_dg_interior_floor = 1.1f, ps_dg_interior_ceil = 0.35f, ps_dg_interior_depth = 4.5f;
// net712: доля штор/тюля/жалюзи и мебели в комнатах (0 - выкл., 1 - как задумано)
float ps_dg_interior_curtains = 1.f, ps_dg_interior_furniture = 1.f;
// net714: линзы - фары машин и приборы (объём под стеклом): сила, отладка, глубина чаши фары и циферблата (радиусы)
float ps_dg_lens = 1.f, ps_dg_lens_depth = 0.7f, ps_dg_lens_gauge_depth = 0.12f;
int ps_dg_lens_debug = 0;
int ps_dg_probe_vis = 1; // net689: видимость зондов (окружение E3) - тест Чебышёва по дальностям лучей
int ps_dg_rcube_budget = 2, ps_dg_rcube_debug = 0;
float ps_dg_probe_fade = 1.f; // net636 (net637: 1 с): проявление и перетекание зондов, с
int ps_dg_rain_debug = 0; // net619: показ слагаемых мокрого
int ps_dg_rain_water = 1; // net617: вода и стёкла в карте дождя
float ps_dg_wet_time = 2.f; // net614: часов игры до высыхания плёнки на солнце (0 - как ЗП: мокро = дождь)
float ps_dg_cavity = 0.7f; // net1033: впадина рельефа для источников (швы темнее в свете фонаря)
float ps_dg_wet_relief = 1.f, ps_dg_wet_relief_streaks = 0.6f; // net1026: мокрая кладка по рельефу, подтёки
float ps_dg_puddles = 0.45f, ps_dg_puddle_size = 4.f; // net614: доля площади под лужами, размер пятен, м
float ps_dg_puddle_fill = 1.f; // net1371: доля заливки впадин (Priority-Flood) в низине: 0 - как net1053 (сглаживание), 1 - только настоящие впадины
float ps_dg_puddle_low = 0.8f, ps_dg_puddle_low_radius = 4.f, ps_dg_puddle_low_depth = 0.12f; // net1053: лужи по низинам карты высот земли (сила, радиус сглаживания м, глубина низины м)
float ps_dg_flow = 0.6f; // net1053: поток по склону террейна (0 - выкл)
float ps_dg_rain_hemi = 0.4f, ps_dg_rain_hemi_width = 0.2f; // net613: мокро у проёмов по видимости неба (порог, ширина; 0 - выкл)
float ps_dg_rain_cover = 0.35f; // net596, net598: косой дождь - наклон (tg, 0,35 ~ 20 градусов): под трубой мокро, 0 - как в ЗП // net587: кеш неба по направлениям (облака при повороте - из уже виденного), 0 - выкл
int ps_dg_clouds_manual = 0;
float ps_dg_dlss_sky = 1.f; // net586: DLSS - маска на небе (облака, звёзды - текущий кадр), 0 - без // net585: 1 - виды облаков из cvar (проверка), 0 - из погоды // net578: шахматка 2x2 (луч в 1/4 пикселей за кадр, остальное - из накопления) // net566: накопление облаков по кадрам - вес истории (0 - выкл)
float ps_dg_cirrus = -1.f, ps_dg_cirrus_height = 9.f, ps_dg_cirrus_depth = 0.4f, ps_dg_cirrus_scale = 6.f,
      ps_dg_cirrus_wind = 3.f, ps_dg_cirrus_dir = 30.f;
int ps_dg_clouds_env = 1; // net560: облака в кубе окружения (окружающий свет, отражения неба)
float ps_dg_clouds_shadow = 0.85f; // net558: тень облаков на земле (сила)
float ps_dg_clouds_shadow_size = 16.f; // net558: область карты тени вокруг камеры, км
float g_dg_cshadow[12] = {}; // net558: строки вид -> uv карты тени (2 x float4), x[8] - сила (0 - нет)
// mm15: свет облаков под сплошной облачностью (dg_passes.cpp, cl_march): «потолок темноты» - ниже этой доли
// изотропно освещённого облака и неба точка облака не темнеет (0 - как было до mm15); доля уровня погоды (кубов
// неба ЗП) в свете низа облаков (0 - как было). Свет дня (dg/dg_daylight.h): доля солнца времени суток в яркости
// облаков и неба под облачностью (0 - как было: от солнца ключа погоды) и доля света дня, что остаётся воздуху под
// сплошным слоем. Пока подбираются - в настройки не сохраняются
float ps_dg_clouds_floor = 0.15f;
float ps_dg_clouds_tone = 1.f;
float ps_dg_clouds_day = 1.f;
float ps_dg_clouds_under = 0.3f;
float ps_dg_clouds_sun = 2.f; // net550: сила солнца в облаках (толстое облако отражает ~0,25 освещённости - октавы дают ~0,1)
// net575: молния ЗП этого кадра (dxThunderboltRender) - xyz центр (мир, м), w фаза 0..1, [4] - кадр
float g_dg_bolt[5] = {};
bool g_dg_epi_ready = false; // net583: лучи этого кадра есть ($user$dg_epi)
bool g_dg_plight_ready = false; // net718: свет для частиц этого кадра есть ($user$dg_plight)
// net718: освещение частиц светом сетки тумана: сила (0 - как было), отладка (1 - только свет), доля для сложения
float ps_dg_particle_light = 1.f, ps_dg_particle_light_gain = 1.f;
int ps_dg_particle_light_debug = 0;
// net575: молнии в облаках - сила (0 - нет), частота вспышек внутри облаков (1/с, -1 - по грозе), радиус свечения (км)
float ps_dg_clouds_flash = 1.f, ps_dg_clouds_flash_rate = -1.f, ps_dg_clouds_flash_radius = 1.5f;
float g_dg_clouds2[4] = {}; // net588: xy - сдвиг облаков ветром (км), z - период рисунка (ячеек на 48 км)
float g_dg_clouds[4] = {}; // net549: x - сила облаков в небе (0 - нет), для sky2.ps / clouds.ps
float ps_dg_sky_ambient = 1.f; // net546: доля атмосферы в кубах окружения (окружающий свет, отражения неба)
float ps_dg_sky_glow = 0.85f; // net543: ореол у солнца - анизотропия Ми g (больше - уже и ярче у диска) // net542: тон ЗП - цвет поясов неба по кубам погоды (0 - чистая атмосфера) // net537: дымка (Ми) x (0,5 + 1,5 x туман погоды)
bool g_dg_sky_ready = false; // net537: таблица неба этого кадра есть
float g_dg_sky[8] = {}; // net537: xyz - на солнце, w - доля; яркость, готово
bool g_dg_fog_ready = false; // net491: итог тумана этого кадра есть (ставит phase_combine, читает константа dg_fog)
float ps_dg_ssr_water = 1.f; // net480: SSR на воде - сила, 0 - выкл
// net666: вода по толщине (water.ps): поглощение по каналам, рассеяние толщи, преломление, каустика
float ps_dg_water = 1.f; // 0 - прежняя вода
float ps_dg_light_shadow_dist = 25.f; // net669: тень источника - ближе этого (м от края объёма), 0 - всем
float ps_dg_light_shadow_screen = 0.04f; // net669: и крупнее этой доли половины высоты экрана
float ps_dg_water_turbidity = 1.5f; // множитель поглощения (net667: болото - мутнее)
float ps_dg_water_refract = 1.f;
float ps_dg_water_caustics = 0.4f; // net673: было 1 - слишком ярко
float ps_dg_water_surface = 0.3f; // доля текстуры поверхности (прежний вид)
int ps_dg_portal_dbg = 0; // net683: 1 без HOM порталов, 2 без SSA/затухания порталов, 4 лог отброшенных порталов
int ps_dg_water_debug = 0; // 1 путь в воде, 2 каустика, 3 пропускание
// net667: болотная вода (снимки Днестра и торфяного пруда) - синий гаснет быстрее всего (растворённая органика),
// затем красный: дно уходит в жёлто-зелёный, толща - зеленовато-грязная
Fvector ps_dg_water_absorb = {0.75f, 0.42f, 1.25f}; // 1/м
Fvector ps_dg_water_color = {0.07f, 0.085f, 0.035f}; // цвет толщи
float ps_dg_water_algae = 0.35f; // net667: покрытие тины на поверхности (0 - нет)
float ps_dg_water_weeds = 0.6f; // net667: водоросли на дне
float ps_dg_water_algae_size = 6.f; // net667: размер пятен, м
float ps_dg_pbr_env = 1.f; // net477: сила отражения окружения (кубы неба)
int ps_dg_light_debug = 0; // net607: показ слагаемых освещения
float ps_dg_ambient_lod = 5.f; // net608: мип куба окружения для окружающего света (размытие по полусфере); net1008: было 0 - резкий куб с облаками давал пятна
int ps_dg_pbr_ref = 1; // net606: поправки по glTF PBR (цвет блика, Френель металла, диффузное x (1 - F))
int ps_dg_adapt = 1; // net473: привыкание глаза к свету и темноте
float ps_dg_adapt_bright = 0.6f; // с - к свету (быстро)
float ps_dg_adapt_dark = 3.f; // с - к темноте (медленно)
float ps_dg_tonemap_exposure = 1.f;
int ps_dg_tree_inst = 1; // net471: деревья экземплярами (DG)
float ps_dg_vg_px = 1.5f; // net1087 (VG3): порог ошибки кластера на экране, пикселей
int ps_dg_vg_mem = 0; // net1095 (VG5): бюджет пулов страниц запечённой статики, МБ (при загрузке уровня); 0 - всё в памяти
int ps_dg_vg_pages = 32; // net1095: страниц, начинающих загрузку за кадр
int ps_dg_vg_log = 0; // net1095: раз в ~5 с строка о подгрузке страниц
int ps_dg_gi = 0; // net1098 (GI G1): ресурсы SDF-каскадов по level.vg при загрузке уровня (D3D12); 0 - нет
int ps_dg_gi_cascades = 3; // net1098: число каскадов, воксель каскада = dg_gi_voxel * 2^k
float ps_dg_gi_voxel = 0.25f; // net1098: самый мелкий воксель, м
int ps_dg_gi_view = 0; // net1101: отладочный вид SDF (0 выкл, 1 кирпичи, 2 SDF, 3 шаги, 4 сверка с глубиной, 5 излучение кэша, 6 альбедо кэша)
int ps_dg_gi_diffuse = 0; // net1106 (G5): 0 выкл, 1 отскок света прибавкой, 2 полный свет вместо кадра (отладка), 3 освещённость зондов
float ps_dg_gi_diffuse_scale = 1.f; // net1106
int ps_dg_gi_light_split = 1; // net1121
int ps_dg_gi_spec = 0; // net1107 (G6): 0 выкл, 1 отражения по SDF прибавкой, 2 только отражение вместо кадра (отладка)
float ps_dg_gi_spec_scale = 1.f; // net1107
float ps_dg_gi_albedo = 0.35f; // net1105: альбедо ячеек кэша, которых камера ещё не видела
int ps_dg_gi_debug = 0; // net1099: 1 - статистика построения SDF, 2 - ещё сверка атласа с расчётом на CPU
int ps_dg_gi_scratch = 256; // net1098: рабочий буфер построения SDF, МБ
int ps_dg_vg = 0; // net1085 (VG2a): запечённая статика из level.vg - при загрузке уровня; 1 - level.vg, N > 1 - level.vg_e<N>
int ps_dg_gd = 3; // net882 (GD2): статика основного прохода - multi-draw indirect по геометрии (D3D12/Vulkan); net889: 2 - bindless-материалы (GD2.3); net892: 3 - отбор на GPU по умолчанию
int ps_dg_gd_hiz_dbg = 0; // net905: разбор Hi-Z в лог
int ps_dg_gd_lights = 1; // net908: тени источников - статика и деревья отбором на GPU (0 - обход, как было)
int ps_dg_gd_hiz = 1; // net904: Hi-Z в два прохода для статики GD3 (0 - только пирамида видимости)
int ps_dg_gd_trees = 1; // net899 (GD5): деревья - отбор на GPU (при загрузке уровня; 0 - как было)
int ps_dg_gd_sun = 1; // net896 (GD4): тени солнца - статика отбором на GPU по каскадам (0 - обход каскадов, как было)
int ps_dg_gbuffer_depth = 1; // net470: принято 03.10 (проход 0,08 мс GPU)
// net468 (GB2): 1 - z из буфера глубины (проход линеаризации), 0 - пишет G-буфер
int ps_dg_gbuffer = 1; // net470: принято 03.10 // net467: G-буфер DG 2 (глубина R32F, нормаль октаэдром RGBA16) - при создании рендера
int ps_dg_taa_pass = 1; // net457: проход TAA (0 - дрожание и прочее TAA есть, свёртки истории нет - разбор)
int ps_dg_taa_debug = 0; // net437: показ TAA - 1 сдвиг и маски, 2 вклад и ограничение

// net776 (A3.2a): конвейер кадра (0 «классика» = картинка R4, 1 «новый» = DG). Читается в CRender::create.
int ps_r_pipeline = 1;
int ps_r_pipeline_active = -1; // net778
int ps_r_pipeline_start = -1;
int ps_r_compare_request = 0; // net785: r_compare - заказ (обрабатывает CRender::OnFrame)
float ps_r_compare_split = 0.5f;
int ps_r_keep_inactive = 1; // net788: цели кадра спящего конвейера держать (смена без создания целей) // net785: граница шторки, доля ширины // net782: конвейер режима (renderer_r4 - 0, renderer_dg - 1), до первого кадра

// Корневые настройки фич DG. Все dg_* читаются только в коде DG (doc/render_pipelines.md: 282 из 283), поэтому
// конвейер «классика» = корни выключены. Консоль и user.ltx работают с копией игрока (cv.value перенаправлен на
// user), код рендера читает рабочую переменную: «новый» - значение игрока, «классика» - нейтральное. Сохранение
// конфига пишет значения игрока, а не нейтральные.
namespace dg_pipeline
{
struct Master
{
    void* effective;
    bool is_float;
    float neutral;
    float user_f{};
    int user_i{};
    bool bound{};
    void (*orig)(const RenderCVar&){};
};
#define DGM_I(v, n) Master{ &(v), false, float(n) }
#define DGM_F(v, n) Master{ &(v), true, float(n) }
Master s_masters[] = {
    DGM_I(ps_dg_gbuffer, 0), DGM_I(ps_dg_gbuffer_depth, 0), DGM_I(ps_dg_gtao, 0), DGM_I(ps_dg_luminance, 0),
    DGM_I(ps_dg_taa, 0), DGM_I(ps_dg_dlss, 0), DGM_I(ps_dg_fog, 0), DGM_I(ps_dg_tree_inst, 0), DGM_I(ps_dg_gd, 0), DGM_I(ps_dg_gd_sun, 0), DGM_I(ps_dg_gd_trees, 0), DGM_I(ps_dg_gd_hiz, 0), DGM_I(ps_dg_gd_lights, 0),
    DGM_I(ps_dg_rain_water, 0), DGM_I(ps_dg_rcube_capture, 0), DGM_I(ps_dg_capture_test, 0),
    DGM_I(ps_dg_particles_test, 0), DGM_I(ps_dg_light_dump, 0), DGM_I(ps_dg_albedo_learn, 0),
    DGM_I(ps_dg_fog_light_shadows, 0),
    DGM_F(ps_dg_render_scale, 1), DGM_F(ps_dg_clouds, 0), DGM_F(ps_dg_clouds_shadow, 0), DGM_F(ps_dg_impact, 0),
    DGM_F(ps_dg_fog_dust, 0), DGM_F(ps_dg_probe, 0), DGM_F(ps_dg_rcube, 0), DGM_F(ps_dg_ssgi, 0),
    DGM_F(ps_dg_ssr, 0), DGM_F(ps_dg_ssr_water, 0), DGM_F(ps_dg_water, 0), DGM_F(ps_dg_sky_mix, 0),
    DGM_F(ps_dg_light_shadow_dist, 0), DGM_F(ps_dg_rain_drops, 0), DGM_F(ps_dg_motes, 0), DGM_F(ps_dg_motes_sun, 0),
    DGM_F(ps_dg_epi, 0), DGM_F(ps_dg_fog_mist, 0), DGM_F(ps_dg_fog_lights, 0), DGM_F(ps_dg_wet_time, 0),
    DGM_F(ps_dg_puddles, 0), DGM_F(ps_dg_puddle_low, 0), DGM_F(ps_dg_flow, 0), DGM_F(ps_dg_dew, 0), DGM_F(ps_dg_particles_fields, 0), DGM_F(ps_dg_contact, 0), DGM_F(ps_dg_terrain_far, 0),
};
#undef DGM_I
#undef DGM_F
bool s_classic = false;

void sync(Master& m)
{
    if (!m.bound)
        return;
    if (m.is_float)
        *static_cast<float*>(m.effective) = s_classic ? m.neutral : m.user_f;
    else
        *static_cast<int*>(m.effective) = s_classic ? int(m.neutral) : m.user_i;
}

void changed(const RenderCVar& cv)
{
    for (Master& m : s_masters)
    {
        if (cv.value == &m.user_f || cv.value == &m.user_i)
        {
            sync(m);
            if (m.orig)
                m.orig(cv);
            return;
        }
    }
}

// перед RHost().BindConsoleVars: команды корней - на копию игрока
void bind(xr_vector<RenderCVar>& cvars)
{
    for (RenderCVar& cv : cvars)
    {
        for (Master& m : s_masters)
        {
            if (cv.value != m.effective)
                continue;
            if (m.is_float)
            {
                m.user_f = *static_cast<float*>(m.effective);
                cv.value = &m.user_f;
            }
            else
            {
                m.user_i = *static_cast<int*>(m.effective);
                cv.value = &m.user_i;
            }
            m.bound = true;
            m.orig = cv.on_change;
            cv.on_change = changed;
        }
    }
    for (Master& m : s_masters)
        sync(m);
}
} // namespace dg_pipeline

void dg_pipeline_apply(bool classic)
{
    dg_pipeline::s_classic = classic;
    for (dg_pipeline::Master& m : dg_pipeline::s_masters)
        dg_pipeline::sync(m);
}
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
int ps_r2_occq_async = 1; // net900: видимость источников - запросы без ожидания (результат прошлого кадра)
int ps_r2_wait_timeout = 500;

float ps_r2_lt_smooth = 1.f; // 1.f
float ps_r2_slight_fade = 0.5f; // 1.f

//  x - min (0), y - focus (1.4), z - max (100)
// net960 (FP6.5): базовая ГРИП без размытия дали - у оригинала полное размытие к 600 м ("мыло" за 150-200 м при
// дальности прорисовки в километры); ближняя (оружие) и прицельная (zoom_dof оружия) - как были
Fvector3 ps_r2_dof = Fvector3().set(-1.25f, 1.4f, 10000.f);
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
// net1051: объявление вне безымянного пространства имён (внутреннее связывание -> LNK/C4211 «символ не определён»)
bool pom_material_set(pcstr texture, float depth, float shadow, float dist, int method); // uber_deffer.cpp (net1049)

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
#else
#   error No graphics API selected or enabled!
#endif
}

void tf_mipbias_apply(const RenderCVar&)
{
#if defined(USE_DX11)
    if (nullptr == HW.pDevice)
        return;
    SSManager.SetMipLODBias(ps_r__tf_Mipbias + dg_mip_bias_extra + (dg_mip_bias_dlss ? ps_dg_dlss_mip : 0.f)); // net445; net959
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
#endif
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

// net426 (RT3, doc/render_plan.md «Тесты рендера»): r__step_compare [А Б] - сравнить два снимка r__step
// (папки captures/step_*; без аргументов - две последние по времени): одноимённые цели поканально, допуск -
// r__step_tolerance. Порядок приёмки шага DG: r__step all у R4, renderer_switch renderer_dg, r__step all,
// r__step_compare (сначала R4 против R4 - «шум» сцены).
static float ps_r__step_tolerance = 0.002f;
// net432: «почти» - не больше этой доли пикселей сверх допуска и разница не больше 2 шагов 8 бит (0,008): остаток
// округления 8-битных целей (итог, generic_0) на ±1 шаг в единичных точках
static float ps_r__step_near_px = 0.001f;

bool step_compare_impl(pcstr args) // net428: вне файла - r_step_compare_action (после безымянного пространства)
{
    namespace fs = std::filesystem;
    using namespace xray::render::logic;
    string_path root_s;
    FS.update_path(root_s, "$app_data_root$", "captures", false);
    const fs::path root(root_s);
    std::error_code ec;
    string_path a_name{}, b_name{};
    const int given = args ? sscanf(args, "%259s %259s", a_name, b_name) : 0;
    fs::path a, b;
    if (given == 2)
    {
        a = root / a_name;
        b = root / b_name;
    }
    else
    {
        // две последние папки step_* по времени записи: А - раньше, Б - позже
        std::vector<std::pair<fs::file_time_type, fs::path>> dirs;
        for (const fs::directory_entry& e : fs::directory_iterator(root, ec))
            if (e.is_directory(ec) && e.path().filename().string().rfind("step_", 0) == 0)
                dirs.emplace_back(e.last_write_time(ec), e.path());
        if (dirs.size() < 2)
        {
            Msg("~ r__step_compare [A B]: compare two r__step captures (folders captures/step_*; default - the two "
                "latest). Found %u in %s", u32(dirs.size()), root_s);
            return false;
        }
        std::sort(dirs.begin(), dirs.end());
        a = dirs[dirs.size() - 2].second;
        b = dirs.back().second;
    }
    const auto read = [](const fs::path& p, xr_vector<char>& out) {
        std::ifstream f(p, std::ios::binary);
        if (!f)
            return false;
        out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        return true;
    };
    std::vector<fs::path> files;
    for (const fs::directory_entry& e : fs::directory_iterator(a, ec))
        if (e.is_regular_file(ec) && e.path().extension() == ".dds")
            files.push_back(e.path().filename());
    std::sort(files.begin(), files.end());
    // net778: файлы - по имени стадии без номера «NN_»: номер - порядковый вызов step_after, и лишняя стадия одного
    // рендера (у DG) сдвигала все следующие - «missing» вместо сравнения
    const auto stage = [](const xr_string& n) {
        const size_t u = n.find('_');
        return u != xr_string::npos && u > 0 && std::all_of(n.begin(), n.begin() + u, ::isdigit) ? n.substr(u + 1) : n;
    };
    xr_map<xr_string, fs::path> b_files;
    for (const fs::directory_entry& e : fs::directory_iterator(b, ec))
        if (e.is_regular_file(ec) && e.path().extension() == ".dds")
            b_files[stage(e.path().filename().string().c_str())] = e.path().filename();
    const auto info = [&](const fs::path& dir) {
        std::ifstream f(dir / "info.txt");
        std::string line;
        return f && std::getline(f, line) ? xr_string(line.c_str()) : xr_string("renderer=? (no info.txt)");
    };
    Msg("* r__step_compare: %s vs %s, %u files, tolerance %g", a.filename().string().c_str(),
        b.filename().string().c_str(), u32(files.size()), ps_r__step_tolerance);
    Msg("* r__step_compare: A %s | B %s", info(a).c_str(), info(b).c_str());
    u32 same = 0, near_count = 0, differ = 0, missing = 0, broken = 0;
    double worst = -1;
    xr_string worst_name;
    xr_vector<char> da, db;
    for (const fs::path& name : files)
    {
        const xr_string n = name.string().c_str();
        const auto bi = b_files.find(stage(n));
        const fs::path b_name = bi != b_files.end() ? bi->second : name;
        if (bi != b_files.end())
            b_files.erase(bi);
        if (!read(a / name, da) || !read(b / b_name, db))
        {
            Msg("~ r__step_compare: %s - missing in %s", n.c_str(), b.filename().string().c_str());
            ++missing;
            continue;
        }
        StepImage ia, ib;
        if (!parse_step_dds(da.data(), da.size(), ia) || !parse_step_dds(db.data(), db.size(), ib))
        {
            Msg("! r__step_compare: %s - not an r__step DDS", n.c_str());
            ++broken;
            continue;
        }
        // net433: color G-буфера - только там, где G-буфер писал (position того же снимка не нулевой)
        xr_vector<char> ma, mb;
        StepImage pa{}, pb{};
        bool masked = false;
        {
            const xr_string suffix = "_color.dds";
            if (n.size() > suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0)
            {
                const xr_string pos = n.substr(0, n.size() - suffix.size()) + "_position.dds";
                const auto bp = b_files.find(stage(pos));
                const xr_string b_pos = bp != b_files.end() ? xr_string(bp->second.string().c_str()) : pos;
                masked = read(a / pos.c_str(), ma) && read(b / b_pos.c_str(), mb) &&
                    parse_step_dds(ma.data(), ma.size(), pa) && parse_step_dds(mb.data(), mb.size(), pb);
            }
        }
        const ImageDiff d = masked ? compare_rgba16f(ia, ib, ps_r__step_tolerance, &pa, &pb) :
                                     compare_rgba16f(ia, ib, ps_r__step_tolerance);
        if (d.size_mismatch)
        {
            Msg("! r__step_compare: %s - size %ux%u vs %ux%u", n.c_str(), ia.width, ia.height, ib.width, ib.height);
            ++differ;
            continue;
        }
        const bool ok = d.same();
        const bool nearly = !ok && d.pixels_over_fraction(ia.width, ia.height) <= double(ps_r__step_near_px) &&
            d.max_abs <= 2.0 / 255.0 + 5e-4 && d.nan_mismatch == 0; // net432; net433: + полшага half у 1,0
        (ok ? same : nearly ? near_count : differ) += 1;
        const double frac = 100.0 * d.pixels_over_fraction(ia.width, ia.height);
        if (frac > worst)
        {
            worst = frac;
            worst_name = n;
        }
        Msg("%s r__step_compare: %s - %s: max %.4f at (%u,%u), mean %.6f, psnr %.1f dB, over %.3f%% px, nan %llu%s",
            ok || nearly ? "*" : "!", n.c_str(), ok ? "same" : nearly ? "near" : "DIFFERS", d.max_abs, d.worst_x, d.worst_y, d.mean_abs,
            std::isinf(d.psnr) ? 999.0 : d.psnr, frac, (unsigned long long)d.nan_mismatch,
            masked ? " (masked by position)" : "");
    }
    for (const auto& [st, fname] : b_files) // net778: цели, которых нет в А (лишние у Б)
        Msg("~ r__step_compare: %s - only in %s", fname.string().c_str(), b.filename().string().c_str());
    Msg("%s r__step_compare: same %u, near %u, differ %u, missing %u, broken %u; worst %s (%.3f%% px)",
        differ || missing || broken ? "~" : "*", same, near_count, differ, missing, broken,
        worst_name.empty() ? "-" : worst_name.c_str(), worst < 0 ? 0.0 : worst);
    return !differ && !missing && !broken; // net435
}

// net428 (RT3): r__step_pair <фаза|all> - снимок r__step в следующем кадре (А), затем кадр-повтор (frame_hold:
// время и логика мира стоят, тот же мир рисуется ещё раз) со снимком Б и r__step_compare А Б. Одинаковый путь -
// ожидается same; в шаге (д) DG кадр Б рисует путь Diligent (CRender::step_variant)
static void r_step_pair_action(pcstr args)
{
    string64 phase{};
    if (!args || 1 != sscanf(args, "%63s", phase))
    {
        Msg("~ r__step_pair <phase|all>: r__step in the next level frame (A), then a held repeat of it "
            "(frame_hold: no time, no world logic) as B, then r__step_compare A B");
        return;
    }
    xr_strcpy(ps_r__step_pair, phase);
    Msg("* r__step_pair: '%s' armed for the next level frame and its held repeat", ps_r__step_pair);
}

void dump_resources_action(pcstr /*args*/)
{
    RImplementation.Models->dump();
    RImplementation.Resources->Dump(false);
}

void stat_motions_action(pcstr /*args*/) { g_pMotionsContainer->dump(); }

void stat_textures_action(pcstr /*args*/) { RImplementation.Resources->_DumpMemoryUsage(); }
void tex_report_action(pcstr /*args*/) { RImplementation.Resources->_TextureSummary(); } // net932
// net1017 (dg_plan §3.20, 6г): текстура и класс параллакса под прицелом
void pom_pick_action(pcstr /*args*/)
{
    RImplementation.dg_pom_pick();
}
// net1049 (6г): r_pom_set <текстура> <глубина> <тень> <дальность> [метод] - своя строка текстуры на лету (как [textures]
// dg_pom_materials.ltx до перезапуска; < 0 - как у класса). Пишет в файл панель SDK «Параллакс: материал под прицелом»
void pom_set_action(pcstr args)
{
    string256 tex{};
    float d = -1.f, s = -1.f, r = -1.f;
    int m = -1;
    if (!args || sscanf(args, "%255s %f %f %f %d", tex, &d, &s, &r, &m) < 2)
    {
        Msg("~ r_pom_set <texture> <depth> [shadow] [distance] [method]; < 0 - as the class");
        return;
    }
    if (pom_material_set(tex, d, s, r, m))
        Msg("* r_pom_set: %s = %.2f, %.2f, %.2f, %d", tex, d, s, r, m);
    else
        Msg("~ r_pom_set: %s - not used by a loaded shader yet (applies when it loads)", tex);
}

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
#   endif
#endif

// Storage for the published table: the engine's commands reference it.
xr_vector<RenderCVar> s_cvars;
} // namespace

// net428: r__step_compare - и для рендера (r__step_pair), объявление в xrRender_console.h
void r_step_compare_action(pcstr args) { step_compare_impl(args); }
bool r_step_compare(pcstr args) { return step_compare_impl(args); } // net435

// mm5 (library_plan.md LW3c): мир библиотеки мувимейкера - команды lw_* (dg/dg_library.h); строки состояния - в лог
static void lw_log_line(const char* text) { Msg("%s", text); }
static void lw_open_action(pcstr args) { lw::command("open", args); }
static void lw_close_action(pcstr args) { lw::command("close", args); }
static void lw_anchor_action(pcstr args) { lw::command("anchor", args); }
static void lw_range_action(pcstr args) { lw::command("range", args); }
static void lw_budget_action(pcstr args) { lw::command("budget", args); }
static void lw_grass_action(pcstr args) { lw::command("grass", args); }
static void lw_threads_action(pcstr args) { lw::command("threads", args); }
static void lw_queue_action(pcstr args) { lw::command("queue", args); } // mm6
static void lw_log_action(pcstr args) { lw::command("log", args); }
static void lw_stat_action(pcstr args) { lw::command("stat", args); }
static void lw_draw_action(pcstr args) { lw::command("draw", args); } // mm8
static void lw_cull_action(pcstr args) { lw::command("cull", args); } // mm8
static void lw_tex_action(pcstr args) { lw::command("tex", args); } // mm9
static void lw_accept_action(pcstr args) { lw::command("accept", args); } // mm9
static void lw_level_action(pcstr args) { lw::command("level", args); } // mm11
static void lw_ground_action(pcstr args) { lw::command("ground", args); } // mm12
static void lw_gdetail_action(pcstr args) { lw::command("gdetail", args); } // mm13
static void lw_mat_action(pcstr args) { lw::command("mat", args); } // mm21
static void lw_shadow_action(pcstr args) { lw::command("shadow", args); } // mm14
static void lw_rt_action(pcstr args) { lw::command("rt", args); } // mm16
static void lw_rt_view_action(pcstr args) { lw::command("rt_view", args); } // mm19
static void lw_rt_sun_action(pcstr args) { lw::command("rt_sun", args); } // mm20
static void lw_path_action(pcstr args) { lw::command("path", args); } // mm22
static void lw_path_light_action(pcstr args) { lw::command("path_light", args); } // mm22
static void lw_lamps_action(pcstr args) { lw::command("lamps", args); } // mm24
static void lw_shot_action(pcstr args) { lw::command("shot", args); } // mm22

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
    CV.push_back(RenderCVar::A("r_tex_report", tex_report_action)); // net932 (RS3.0)
    CV.push_back(RenderCVar::A("r_pom_pick", pom_pick_action)); // net1017
#endif

    CV.push_back(RenderCVar::F("r__dtex_range", &r__dtex_range, 5, 175));

    // Common
    CV.push_back(RenderCVar::A("screenshot", screenshot_action, false));

    // mm5 (library_plan.md LW3c): мир библиотеки мувимейкера
    lw::set_log(lw_log_line);
    CV.push_back(RenderCVar::A("lw_open", lw_open_action));
    CV.push_back(RenderCVar::A("lw_close", lw_close_action));
    CV.push_back(RenderCVar::A("lw_anchor", lw_anchor_action));
    CV.push_back(RenderCVar::A("lw_range", lw_range_action));
    CV.push_back(RenderCVar::A("lw_budget", lw_budget_action));
    CV.push_back(RenderCVar::A("lw_grass", lw_grass_action));
    CV.push_back(RenderCVar::A("lw_threads", lw_threads_action));
    CV.push_back(RenderCVar::A("lw_queue", lw_queue_action)); // mm6
    CV.push_back(RenderCVar::A("lw_log", lw_log_action));
    CV.push_back(RenderCVar::A("lw_stat", lw_stat_action));
    CV.push_back(RenderCVar::A("lw_draw", lw_draw_action)); // mm8
    CV.push_back(RenderCVar::A("lw_cull", lw_cull_action)); // mm8
    CV.push_back(RenderCVar::A("lw_tex", lw_tex_action)); // mm9
    CV.push_back(RenderCVar::A("lw_accept", lw_accept_action)); // mm9
    CV.push_back(RenderCVar::A("lw_level", lw_level_action)); // mm11
    CV.push_back(RenderCVar::A("lw_ground", lw_ground_action)); // mm12
    CV.push_back(RenderCVar::A("lw_gdetail", lw_gdetail_action)); // mm13
    CV.push_back(RenderCVar::A("lw_mat", lw_mat_action)); // mm21
    CV.push_back(RenderCVar::A("lw_shadow", lw_shadow_action)); // mm14
    CV.push_back(RenderCVar::A("lw_rt", lw_rt_action)); // mm16
    CV.push_back(RenderCVar::A("lw_rt_view", lw_rt_view_action)); // mm19
    CV.push_back(RenderCVar::A("lw_rt_sun", lw_rt_sun_action)); // mm20
    CV.push_back(RenderCVar::A("lw_path", lw_path_action)); // mm22
    CV.push_back(RenderCVar::A("lw_path_light", lw_path_light_action)); // mm22
    CV.push_back(RenderCVar::A("lw_lamps", lw_lamps_action)); // mm24
    CV.push_back(RenderCVar::A("lw_shot", lw_shot_action)); // mm22
    lw_draw_connect(); // mm8 (LW3d): буферы мира библиотеки - на видеокарту (dg_library_gpu.cpp)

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
#endif
    CV.push_back(RenderCVar::F("r__wallmark_ttl", &ps_r__WallmarkTTL, 1.0f, 10.f * 60.f));

    // r__supersample: engine variable, registered by xrEngine (xr_ioc_cmd.cpp)

    CV.push_back(RenderCVar::F("r__geometry_lod", &ps_r__LOD, 0.1f, 2.f));
    //CMD4(CCC_Float, "r__geometry_lod_pow", &ps_r__LOD_Power, 0, 2);

    CV.push_back(RenderCVar::F("r__detail_density", &ps_current_detail_density/*&ps_r__Detail_density*/, 0.1f, 0.99f));
    CV.push_back(RenderCVar::I("r__detail_radius", &ps_r__detail_radius, 49, 300).Changed(detail_radius_apply));
    CV.push_back(RenderCVar::F("r__detail_height", &ps_r__Detail_height, 1, 2));
    CV.push_back(RenderCVar::F("r__detail_lod_dist", &ps_r__detail_lod_dist, 0.f, 300.f)); // net455
    CV.push_back(RenderCVar::I("r__detail_lod_keep_one", &ps_r__detail_lod_keep_one, 0, 1)); // net506
    CV.push_back(RenderCVar::F("r__detail_lod_widen", &ps_r__detail_lod_widen, 1.f, 4.f));
    CV.push_back(RenderCVar::F("r__detail_lod_min", &ps_r__detail_lod_min, 0.01f, 1.f));
    CV.push_back(RenderCVar::F("r__detail_far", &ps_r__detail_far, 0.f, 1.f)); // net459
    CV.push_back(RenderCVar::F("r__detail_clump_radius", &ps_r__detail_clump_radius, 0.f, 2000.f)); // net909: на лету
    CV.push_back(RenderCVar::F("r__detail_clump_count", &ps_r__detail_clump_count, 0.f, 64.f));
    CV.push_back(RenderCVar::F("r__detail_clump_width", &ps_r__detail_clump_width, 0.3f, 8.f));
    CV.push_back(RenderCVar::F("r__detail_clump_height", &ps_r__detail_clump_height, 0.3f, 3.f));
    CV.push_back(RenderCVar::F("r__detail_far_start", &ps_r__detail_far_start, 0.f, 0.95f));
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("r__detail_far_debug", &ps_r__detail_far_debug, 0, 2));
#endif
    CV.push_back(RenderCVar::I("r__detail_gpu", &ps_r__detail_gpu, 0, 2)); // net503, net508
    CV.push_back(RenderCVar::I("r__tex_async", &ps_r__tex_async, 0, 1)); // net919: на лету
    CV.push_back(RenderCVar::I("r__model_async", &ps_r__model_async, 0, 1)); // net934
    CV.push_back(RenderCVar::F("r__lod_px", &ps_r__lod_px, 0.f, 16.f)); // net949
    CV.push_back(RenderCVar::I("r__detail_spot_shadows", &ps_r__detail_spot_shadows, 0, 1)); // net543
    CV.push_back(RenderCVar::F("r__detail_edge", &ps_r__detail_edge, 0.f, 0.95f)); // net511
    CV.push_back(RenderCVar::F("r__detail_far_density", &ps_r__detail_far_density, 0.f, 16.f));
    CV.push_back(RenderCVar::F("r__detail_far_gain", &ps_r__detail_far_gain, 0.f, 4.f));
    // net375 (W3): трава и листва по ветру мира, примятие травы; 0 - как было
    CV.push_back(RenderCVar::F("r__detail_wind", &ps_r__detail_wind, 0.f, 3.f));
    CV.push_back(RenderCVar::F("r__tree_wind", &ps_r__tree_wind, 0.f, 3.f));
    CV.push_back(RenderCVar::F("r__detail_trample", &ps_r__detail_trample, 0.f, 2.f));

#ifdef DEBUG
    CV.push_back(RenderCVar::F("r__detail_l_ambient", &ps_r__Detail_l_ambient, .5f, .95f));
    CV.push_back(RenderCVar::F("r__detail_l_aniso", &ps_r__Detail_l_aniso, .1f, .5f));
#endif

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
#endif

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
    CV.push_back(RenderCVar::I("r2_sun_proxy", &ps_r2_sun_proxy, 0, 2)); // net379: 0 - нет, 1 - дальний каскад, 2 - все
    CV.push_back(RenderCVar::I("r2_sun_details_cascades", &ps_r2_sun_details_cascades, 1, 4)); // net512
    CV.push_back(RenderCVar::I("r2_sun_cascade_interval", &ps_r2_sun_cascade_interval, 1, 8)); // net453
    CV.push_back(RenderCVar::F("r2_sun_cascade_band", &ps_r2_sun_cascade_band, 0.f, 0.25f)); // net453
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("r2_sun_cascade_debug", &ps_r2_sun_cascade_debug, 0, 1)); // net453
#endif
    CV.push_back(RenderCVar::I("r2_sun_portals", &ps_r2_sun_portals, 0, 1)); // net456
    CV.push_back(RenderCVar::F("dg_contact", &ps_dg_contact, 0.f, 1.f)); // net465
    CV.push_back(RenderCVar::F("dg_contact_len", &ps_dg_contact_len, 0.02f, 2.f)); // net465
    CV.push_back(RenderCVar::F("dg_contact_dist", &ps_dg_contact_dist, 1.f, 200.f)); // net465
    CV.push_back(RenderCVar::F("dg_contact_thick", &ps_dg_contact_thick, 0.02f, 2.f)); // net465
    CV.push_back(RenderCVar::F("r2_sun_far_cache_move", &ps_r2_sun_far_cache_move, 0.f, 50.f));
    CV.push_back(RenderCVar::F("r2_sun_far_cache_turn", &ps_r2_sun_far_cache_turn, 0.f, 45.f));
    CV.push_back(RenderCVar::I("r2_sun_far_split", &ps_r2_sun_far_split, 0, 1)); // net339
    CV.push_back(RenderCVar::I("r2_sun_far_cover", &ps_r2_sun_far_cover, 0, 1)); // net342
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("r__gpu_passes", &ps_r__gpu_passes, 0, 1)); // net347
    CV.push_back(RenderCVar::A("r__step", r_step_action)); // net355
    CV.push_back(RenderCVar::A("r__step_compare", r_step_compare_action)); // net426 (RT3)
    CV.push_back(RenderCVar::A("r__step_pair", r_step_pair_action)); // net428 (RT3)
    CV.push_back(RenderCVar::I("r__step_keep", &ps_r__step_keep, 0, 1)); // net435
#endif
    CV.push_back(RenderCVar::I("dg_luminance", &ps_dg_luminance, 0, 2)); // net434
    CV.push_back(RenderCVar::I("dg_taa", &ps_dg_taa, 0, 1)); // net437
    CV.push_back(RenderCVar::F("dg_taa_blend", &ps_dg_taa_blend, 0.02f, 1.f)); // net437
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_taa_debug", &ps_dg_taa_debug, 0, 6)); // net437
#endif
    CV.push_back(RenderCVar::F("dg_taa_reactive", &ps_dg_taa_reactive, 0.f, 1.f)); // net442
    CV.push_back(RenderCVar::I("dg_taa_jitter", &ps_dg_taa_jitter, 0, 1)); // net457
    CV.push_back(RenderCVar::I("dg_taa_velocity", &ps_dg_taa_velocity, 0, 1)); // net457
    CV.push_back(RenderCVar::I("dg_taa_pass", &ps_dg_taa_pass, 0, 1)); // net457
    CV.push_back(RenderCVar::I("dg_gbuffer", &ps_dg_gbuffer, 0, 1)); // net467: после перезапуска / vid_restart
    CV.push_back(RenderCVar::I("dg_gbuffer_depth", &ps_dg_gbuffer_depth, 0, 1)); // net468: на лету
    CV.push_back(RenderCVar::I("dg_tree_inst", &ps_dg_tree_inst, 0, 1)); // net471: на лету
    CV.push_back(RenderCVar::I("dg_gd", &ps_dg_gd, 0, 3)); // net882 (GD2): на лету; net889: 2 - bindless; net891: 3 - отбор на GPU
    CV.push_back(RenderCVar::F("dg_vg_px", &ps_dg_vg_px, 0.05f, 64.f)); // net1087 (VG3): на лету
    CV.push_back(RenderCVar::I("dg_vg_mem", &ps_dg_vg_mem, 0, 65536)); // net1095 (VG5): при загрузке уровня; 0 - все страницы в памяти
    CV.push_back(RenderCVar::I("dg_vg_pages", &ps_dg_vg_pages, 1, 1024)); // net1095: на лету
    CV.push_back(RenderCVar::I("dg_vg_log", &ps_dg_vg_log, 0, 1)); // net1095: на лету
    CV.push_back(RenderCVar::I("dg_gi", &ps_dg_gi, 0, 1)); // net1098 (GI G1): при загрузке уровня; нужен level.vg
    CV.push_back(RenderCVar::I("dg_gi_cascades", &ps_dg_gi_cascades, 1, 8)); // net1098: при загрузке уровня
    CV.push_back(RenderCVar::F("dg_gi_voxel", &ps_dg_gi_voxel, 0.05f, 8.f)); // net1098: при загрузке уровня
    CV.push_back(RenderCVar::I("dg_gi_scratch", &ps_dg_gi_scratch, 16, 4096)); // net1098: МБ, при загрузке уровня
    CV.push_back(RenderCVar::I("dg_gi_debug", &ps_dg_gi_debug, 0, 2)); // net1099: при загрузке уровня
    CV.push_back(RenderCVar::I("dg_gi_view", &ps_dg_gi_view, 0, 6)); // net1101: сразу
    CV.push_back(RenderCVar::I("dg_gi_diffuse", &ps_dg_gi_diffuse, 0, 3)); // net1106: сразу
    CV.push_back(RenderCVar::F("dg_gi_diffuse_scale", &ps_dg_gi_diffuse_scale, 0.f, 16.f)); // net1106: сразу
    CV.push_back(RenderCVar::I("dg_gi_light_split", &ps_dg_gi_light_split, 1, 64)); // net1121: сразу
    CV.push_back(RenderCVar::I("dg_gi_spec", &ps_dg_gi_spec, 0, 2)); // net1107: сразу
    CV.push_back(RenderCVar::F("dg_gi_spec_scale", &ps_dg_gi_spec_scale, 0.f, 8.f)); // net1107: сразу
    CV.push_back(RenderCVar::F("dg_gi_albedo", &ps_dg_gi_albedo, 0.f, 1.f)); // net1105: сразу
    CV.push_back(RenderCVar::I("dg_vg", &ps_dg_vg, 0, 1000)); // net1085 (VG2a): 0 - выкл; 1 - level.vg; N - level.vg_e<N> (длина ребра, см); при загрузке уровня
    CV.push_back(RenderCVar::I("dg_gd_sun", &ps_dg_gd_sun, 0, 1)); // net896 (GD4): на лету
    CV.push_back(RenderCVar::I("dg_gd_trees", &ps_dg_gd_trees, 0, 1)); // net899 (GD5): при загрузке уровня
    CV.push_back(RenderCVar::I("dg_gd_hiz", &ps_dg_gd_hiz, 0, 1)); // net904: на лету
    CV.push_back(RenderCVar::I("dg_gd_hiz_dbg", &ps_dg_gd_hiz_dbg, 0, 1)); // net905
    CV.push_back(RenderCVar::I("dg_gd_lights", &ps_dg_gd_lights, 0, 1)); // net908: на лету
    CV.push_back(RenderCVar::I("dg_exposure", &ps_dg_exposure, 0, 1)); // net472
    CV.push_back(RenderCVar::F("dg_exposure_low", &ps_dg_exposure_low, 0.f, 0.99f)); // net472
    CV.push_back(RenderCVar::F("dg_exposure_high", &ps_dg_exposure_high, 0.01f, 1.f)); // net472
    CV.push_back(RenderCVar::F("dg_exposure_key", &ps_dg_exposure_key, 0.1f, 10.f)); // net472
    CV.push_back(RenderCVar::F("dg_exposure_max", &ps_dg_exposure_max, 0.f, 10.f)); // net553
    CV.push_back(RenderCVar::I("dg_tonemap", &ps_dg_tonemap, 0, 1)); // net472: 0 - кривая R4, 1 - AgX
    CV.push_back(RenderCVar::F("dg_tonemap_exposure", &ps_dg_tonemap_exposure, 0.1f, 8.f)); // net472
    CV.push_back(RenderCVar::I("dg_adapt", &ps_dg_adapt, 0, 1)); // net473
    CV.push_back(RenderCVar::I("dg_pbr", &ps_dg_pbr, 0, 1)); // net475
    CV.push_back(RenderCVar::F("dg_pbr_rough0", &ps_dg_pbr_rough0, 0.04f, 1.f)); // net475
    CV.push_back(RenderCVar::F("dg_pbr_rough1", &ps_dg_pbr_rough1, 0.04f, 1.f)); // net475
    CV.push_back(RenderCVar::F("dg_pbr_spec", &ps_dg_pbr_spec, 0.f, 8.f)); // net475
    CV.push_back(RenderCVar::F("dg_pbr_metal", &ps_dg_pbr_metal, 0.f, 1.f)); // net476
    CV.push_back(RenderCVar::F("dg_pbr_metal_diffuse", &ps_dg_pbr_metal_diffuse, 0.f, 1.f)); // net476
    CV.push_back(RenderCVar::F("dg_pbr_env", &ps_dg_pbr_env, 0.f, 8.f)); // net477
    CV.push_back(RenderCVar::I("dg_pbr_ref", &ps_dg_pbr_ref, 0, 1)); // net606
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_light_debug", &ps_dg_light_debug, 0, 9)); // net607 (net639: 9 - туман)
#endif
    CV.push_back(RenderCVar::F("dg_ambient_lod", &ps_dg_ambient_lod, 0.f, 5.f)); // net608
    CV.push_back(RenderCVar::F("dg_ssr", &ps_dg_ssr, 0.f, 4.f)); // net478
    CV.push_back(RenderCVar::F("dg_ssr_rough", &ps_dg_ssr_rough, 0.05f, 1.f)); // net478
    CV.push_back(RenderCVar::F("dg_ssr_dist", &ps_dg_ssr_dist, 1.f, 300.f)); // net478
    CV.push_back(RenderCVar::I("dg_ssr_steps", &ps_dg_ssr_steps, 4, 96)); // net478
    CV.push_back(RenderCVar::F("dg_ssr_thick", &ps_dg_ssr_thick, 0.01f, 5.f)); // net478
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_ssr_debug", &ps_dg_ssr_debug, 0, 4)); // net479, net481: 3, net482: 4
#endif
    CV.push_back(RenderCVar::F("dg_ssr_gloss", &ps_dg_ssr_gloss, 0.5f, 8.f)); // net481
    CV.push_back(RenderCVar::F("dg_ssr_wet", &ps_dg_ssr_wet, 0.f, 1.f)); // net482
    CV.push_back(RenderCVar::F("dg_wet_rough", &ps_dg_wet_rough, 0.f, 1.f)); // net1030
    CV.push_back(RenderCVar::F("dg_wet_film", &ps_dg_wet_film, 0.f, 2.f)); // net1034
    CV.push_back(RenderCVar::I("dg_skylight", &ps_dg_skylight, 0, 1)); // net1034
    CV.push_back(RenderCVar::F("dg_skylight_dome", &ps_dg_skylight_dome, 0.f, 1.f)); // net1035
    CV.push_back(RenderCVar::F("dg_skylight_fog", &ps_dg_skylight_fog, 0.f, 1.f)); // net1035
    CV.push_back(RenderCVar::F("dg_skylight_refl", &ps_dg_skylight_refl, 0.f, 1.f)); // net1037
    {
        // net1038: небо и туман по времени суток и погоде (имена - постоянные строки)
        static constexpr pcstr sky_names[8][3] = {
            "dg_sky_day_ray", "dg_sky_day_haze", "dg_sky_day_tone",
            "dg_sky_dawn_ray", "dg_sky_dawn_haze", "dg_sky_dawn_tone",
            "dg_sky_dusk_ray", "dg_sky_dusk_haze", "dg_sky_dusk_tone",
            "dg_sky_night_ray", "dg_sky_night_haze", "dg_sky_night_tone",
            "dg_sky_overcast_ray", "dg_sky_overcast_haze", "dg_sky_overcast_tone",
            "dg_sky_rain_ray", "dg_sky_rain_haze", "dg_sky_rain_tone",
            "dg_sky_fog_ray", "dg_sky_fog_haze", "dg_sky_fog_tone",
            "dg_sky_storm_ray", "dg_sky_storm_haze", "dg_sky_storm_tone"};
        static constexpr pcstr fog_names[8][5] = {
            "dg_fogw_day_dens", "dg_fogw_day_height", "dg_fogw_day_sun", "dg_fogw_day_amb", "dg_fogw_day_aerial",
            "dg_fogw_dawn_dens", "dg_fogw_dawn_height", "dg_fogw_dawn_sun", "dg_fogw_dawn_amb", "dg_fogw_dawn_aerial",
            "dg_fogw_dusk_dens", "dg_fogw_dusk_height", "dg_fogw_dusk_sun", "dg_fogw_dusk_amb", "dg_fogw_dusk_aerial",
            "dg_fogw_night_dens", "dg_fogw_night_height", "dg_fogw_night_sun", "dg_fogw_night_amb", "dg_fogw_night_aerial",
            "dg_fogw_overcast_dens", "dg_fogw_overcast_height", "dg_fogw_overcast_sun", "dg_fogw_overcast_amb", "dg_fogw_overcast_aerial",
            "dg_fogw_rain_dens", "dg_fogw_rain_height", "dg_fogw_rain_sun", "dg_fogw_rain_amb", "dg_fogw_rain_aerial",
            "dg_fogw_fog_dens", "dg_fogw_fog_height", "dg_fogw_fog_sun", "dg_fogw_fog_amb", "dg_fogw_fog_aerial",
            "dg_fogw_storm_dens", "dg_fogw_storm_height", "dg_fogw_storm_sun", "dg_fogw_storm_amb", "dg_fogw_storm_aerial"};
        static constexpr float sky_hi[3] = {4.0f, 8.0f, 4.0f};
        static constexpr float fog_hi[5] = {10.0f, 4.0f, 4.0f, 4.0f, 4.0f};
        for (int s = 0; s < 8; ++s)
        {
            for (int p = 0; p < 3; ++p)
                CV.push_back(RenderCVar::F(sky_names[s][p], &ps_dg_skyw[s][p], 0.f, sky_hi[p]));
            for (int p = 0; p < 5; ++p)
                CV.push_back(RenderCVar::F(fog_names[s][p], &ps_dg_fogw[s][p], 0.f, fog_hi[p]));
        }
    }
    CV.push_back(RenderCVar::F("dg_skylight_light", &ps_dg_skylight_light, 0.f, 1.f)); // net1037
    {
        // net1034/1037: цвет неба - имена постоянными строками (как r_pom_m_*)
        static constexpr pcstr sky_names[8][6] = {
            "dg_skylight_day_r", "dg_skylight_day_g", "dg_skylight_day_b", "dg_skylight_day_i", "dg_skylight_day_s", "dg_skylight_day_a",
            "dg_skylight_dawn_r", "dg_skylight_dawn_g", "dg_skylight_dawn_b", "dg_skylight_dawn_i", "dg_skylight_dawn_s", "dg_skylight_dawn_a",
            "dg_skylight_dusk_r", "dg_skylight_dusk_g", "dg_skylight_dusk_b", "dg_skylight_dusk_i", "dg_skylight_dusk_s", "dg_skylight_dusk_a",
            "dg_skylight_night_r", "dg_skylight_night_g", "dg_skylight_night_b", "dg_skylight_night_i", "dg_skylight_night_s", "dg_skylight_night_a",
            "dg_skylight_overcast_r", "dg_skylight_overcast_g", "dg_skylight_overcast_b", "dg_skylight_overcast_i", "dg_skylight_overcast_s", "dg_skylight_overcast_a",
            "dg_skylight_rain_r", "dg_skylight_rain_g", "dg_skylight_rain_b", "dg_skylight_rain_i", "dg_skylight_rain_s", "dg_skylight_rain_a",
            "dg_skylight_fog_r", "dg_skylight_fog_g", "dg_skylight_fog_b", "dg_skylight_fog_i", "dg_skylight_fog_s", "dg_skylight_fog_a",
            "dg_skylight_storm_r", "dg_skylight_storm_g", "dg_skylight_storm_b", "dg_skylight_storm_i", "dg_skylight_storm_s", "dg_skylight_storm_a"};
        static constexpr float sky_hi[6] = {2.f, 2.f, 2.f, 4.f, 2.f, 1.f};
        for (int s = 0; s < 8; ++s)
            for (int p = 0; p < 6; ++p)
                CV.push_back(RenderCVar::F(sky_names[s][p], &ps_dg_skylight_v[s][p], 0.f, sky_hi[p]));
    }
    CV.push_back(RenderCVar::F("dg_ssr_wet_boost", &ps_dg_ssr_wet_boost, 0.f, 10.f)); // net483
    CV.push_back(RenderCVar::F("dg_ssr_glossy", &ps_dg_ssr_glossy, 0.f, 1.f)); // net603
    CV.push_back(RenderCVar::I("dg_ssr_hiz", &ps_dg_ssr_hiz, 0, 1)); // net604
    CV.push_back(RenderCVar::F("dg_sun_soft", &ps_dg_sun_soft, 0.f, 20.f)); // net605
    CV.push_back(RenderCVar::I("dg_foliage", &ps_dg_foliage, 0, 7)); // net484; net1157: 3..7 - виды сборки
    CV.push_back(RenderCVar::F("dg_foliage_wrap", &ps_dg_foliage_wrap, 0.f, 1.f)); // net484
    CV.push_back(RenderCVar::F("dg_foliage_trans", &ps_dg_foliage_trans, 0.f, 2.f)); // net484
    CV.push_back(RenderCVar::F("dg_foliage_spec", &ps_dg_foliage_spec, 0.f, 1.f)); // net484
    CV.push_back(RenderCVar::F("dg_foliage_rough", &ps_dg_foliage_rough, 0.f, 1.f)); // net484
    CV.push_back(RenderCVar::F("dg_foliage_diffuse", &ps_dg_foliage_diffuse, 0.f, 2.f)); // net484
    CV.push_back(RenderCVar::F("dg_foliage_ao", &ps_dg_foliage_ao, 0.f, 1.f)); // net1158
    CV.push_back(RenderCVar::I("dg_alpha_smooth", &ps_dg_alpha_smooth, 0, 2)); // net485
    CV.push_back(RenderCVar::F("dg_alpha_ref", &ps_dg_alpha_ref, 0.2f, 0.95f)); // net485
    CV.push_back(RenderCVar::I("dg_skin", &ps_dg_skin, 0, 2)); // net486
    CV.push_back(RenderCVar::F("dg_skin_wrap", &ps_dg_skin_wrap, 0.f, 3.f)); // net486, net489: до 3
    CV.push_back(RenderCVar::F("dg_skin_scatter", &ps_dg_skin_scatter, 0.f, 1.f)); // net489
    CV.push_back(RenderCVar::I("dg_fog", &ps_dg_fog, 0, 1)); // net491
    CV.push_back(RenderCVar::F("dg_taa_clip", &ps_dg_taa_clip, 1.f, 6.f)); // net494
    CV.push_back(RenderCVar::F("dg_taa_antiflicker", &ps_dg_taa_antiflicker, 0.f, 1.f)); // net494
    CV.push_back(RenderCVar::I("dg_taa_unjitter", &ps_dg_taa_unjitter, 0, 1)); // net499
    CV.push_back(RenderCVar::F("dg_fog_density", &ps_dg_fog_density, 0.f, 0.1f)); // net491
    CV.push_back(RenderCVar::F("dg_fog_height", &ps_dg_fog_height, 0.f, 1.f)); // net491
    CV.push_back(RenderCVar::F("dg_fog_aniso", &ps_dg_fog_aniso, -0.9f, 0.95f)); // net491
    CV.push_back(RenderCVar::F("dg_fog_sun", &ps_dg_fog_sun, 0.f, 10.f)); // net491
    CV.push_back(RenderCVar::F("dg_epi", &ps_dg_epi, 0.f, 30.f)); // net583
    CV.push_back(RenderCVar::F("dg_epi_high", &ps_dg_epi_high, 0.f, 1.f)); // net610
    CV.push_back(RenderCVar::F("dg_epi_contrast", &ps_dg_epi_contrast, 1.f, 10.f)); // net592
    CV.push_back(RenderCVar::F("dg_epi_dist", &ps_dg_epi_dist, 50.f, 3000.f));
    CV.push_back(RenderCVar::F("dg_epi_sky", &ps_dg_epi_sky, 100.f, 20000.f));
    CV.push_back(RenderCVar::I("dg_epi_slices", &ps_dg_epi_slices, 64, 2048));
    CV.push_back(RenderCVar::I("dg_epi_samples", &ps_dg_epi_samples, 32, 1024));
    CV.push_back(RenderCVar::I("dg_epi_steps", &ps_dg_epi_steps, 8, 128));
    CV.push_back(RenderCVar::F("dg_fog_ambient", &ps_dg_fog_ambient, 0.f, 4.f)); // net491
    CV.push_back(RenderCVar::F("dg_fog_far", &ps_dg_fog_far, 20.f, 500.f)); // net491
    CV.push_back(RenderCVar::F("dg_fog_strength", &ps_dg_fog_strength, 0.f, 4.f)); // net491
    CV.push_back(RenderCVar::F("dg_fog_aerial", &ps_dg_fog_aerial, 0.f, 4.f)); // net639
    CV.push_back(RenderCVar::F("dg_fog_aerial_sat", &ps_dg_fog_aerial_sat, 0.f, 1.f)); // net640
    CV.push_back(RenderCVar::F("dg_dew", &ps_dg_dew, 0.f, 2.f)); // net640
    CV.push_back(RenderCVar::F("dg_dew_time", &ps_dg_dew_time, 0.05f, 12.f)); // net640
    CV.push_back(RenderCVar::F("dg_sky_land", &ps_dg_sky_land, 0.f, 1.f)); // net641
    CV.push_back(RenderCVar::F("dg_fog_mist", &ps_dg_fog_mist, 0.f, 0.5f)); // net643
    CV.push_back(RenderCVar::F("dg_fog_mist_height", &ps_dg_fog_mist_height, 0.3f, 30.f)); // net643
    CV.push_back(RenderCVar::F("dg_fog_mist_light", &ps_dg_fog_mist_light, 0.f, 20.f)); // net649
    CV.push_back(RenderCVar::F("dg_motes", &ps_dg_motes, 0.f, 20.f)); // net644
    CV.push_back(RenderCVar::F("dg_motes_cell", &ps_dg_motes_cell, 0.03f, 1.f)); // net644
    CV.push_back(RenderCVar::F("dg_motes_density", &ps_dg_motes_density, 0.f, 1.f)); // net644
    CV.push_back(RenderCVar::F("dg_motes_dist", &ps_dg_motes_dist, 1.f, 40.f)); // net644
    CV.push_back(RenderCVar::F("dg_motes_size", &ps_dg_motes_size, 0.0005f, 0.05f)); // net644
    CV.push_back(RenderCVar::F("dg_motes_contrast", &ps_dg_motes_contrast, 0.f, 50.f)); // net644
    CV.push_back(RenderCVar::F("dg_motes_motion", &ps_dg_motes_motion, 0.f, 10.f)); // net646
    CV.push_back(RenderCVar::F("dg_motes_cap", &ps_dg_motes_cap, 0.05f, 20.f)); // net646
    CV.push_back(RenderCVar::F("dg_motes_min", &ps_dg_motes_min, 0.f, 0.1f)); // net894
    CV.push_back(RenderCVar::F("dg_motes_sun", &ps_dg_motes_sun, 0.f, 10.f)); // net719
    CV.push_back(RenderCVar::F("dg_motes_sun_dist", &ps_dg_motes_sun_dist, 0.5f, 20.f));
    CV.push_back(RenderCVar::F("dg_splash", &ps_dg_splash, 0.f, 4.f)); // net721
    CV.push_back(RenderCVar::F("dg_splash_rate", &ps_dg_splash_rate, 0.f, 400.f)); // net721
    CV.push_back(RenderCVar::F("dg_splash_dist", &ps_dg_splash_dist, 2.f, 40.f)); // net721
    CV.push_back(RenderCVar::F("dg_splash_size", &ps_dg_splash_size, 0.2f, 4.f)); // net721
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_splash_debug", &ps_dg_splash_debug, 0, 1)); // net721
#endif
    CV.push_back(RenderCVar::F("dg_impact", &ps_dg_impact, 0.f, 4.f)); // net723
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_particles_test", &ps_dg_particles_test, 0, 14)); // net726
#endif
    CV.push_back(RenderCVar::F("dg_particles_wind", &ps_dg_particles_wind, 0.f, 4.f)); // net727
    CV.push_back(RenderCVar::F("dg_particles_fields", &ps_dg_particles_fields, 0.f, 4.f)); // net727
    CV.push_back(RenderCVar::F("dg_particles_haze", &ps_dg_particles_haze, 0.f, 4.f)); // net730
    CV.push_back(RenderCVar::F("dg_rain_drops", &ps_dg_rain_drops, 0.f, 29000.f)); // net734
    CV.push_back(RenderCVar::F("dg_rain_drop_size", &ps_dg_rain_drop_size, 0.2f, 4.f)); // net734
    CV.push_back(RenderCVar::F("dg_rain_drips", &ps_dg_rain_drips, 0.f, 8192.f)); // net735
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_sky_land_debug", &ps_dg_sky_land_debug, 0, 1)); // net641
#endif
    CV.push_back(RenderCVar::F("dg_fog_blend", &ps_dg_fog_blend, 0.02f, 1.f)); // net498
    CV.push_back(RenderCVar::F("dg_fog_noise", &ps_dg_fog_noise, 0.f, 1.f)); // net501
    CV.push_back(RenderCVar::F("dg_fog_noise_size", &ps_dg_fog_noise_size, 2.f, 500.f)); // net501
    CV.push_back(RenderCVar::F("dg_fog_wind", &ps_dg_fog_wind, 0.f, 10.f)); // net501
    CV.push_back(RenderCVar::F("dg_fog_move", &ps_dg_fog_move, 0.f, 2.f)); // net737
    CV.push_back(RenderCVar::I("dg_fog_ground", &ps_dg_fog_ground, 0, 1)); // net513
    CV.push_back(RenderCVar::F("dg_fog_base", &ps_dg_fog_base, -50.f, 200.f)); // net513
    CV.push_back(RenderCVar::F("dg_fog_tint", &ps_dg_fog_tint, 0.f, 1.f)); // net514
    CV.push_back(RenderCVar::F("dg_fog_weather", &ps_dg_fog_weather, 0.f, 1.f)); // net514
    CV.push_back(RenderCVar::F("dg_fog_lights", &ps_dg_fog_lights, 0.f, 50.f)); // net515; net525: предел 50
    CV.push_back(RenderCVar::F("dg_fog_spot_boost", &ps_dg_fog_spot_boost, 0.f, 20.f)); // net525
    CV.push_back(RenderCVar::I("dg_fog_light_shadows", &ps_dg_fog_light_shadows, 0, 1)); // net526
    CV.push_back(RenderCVar::F("dg_fog_lights_fade", &ps_dg_fog_lights_fade, 0.f, 3.f)); // net535
    CV.push_back(RenderCVar::F("dg_fog_dust", &ps_dg_fog_dust, 0.f, 10.f)); // net544
    CV.push_back(RenderCVar::F("dg_fog_dust_time", &ps_dg_fog_dust_time, 0.5f, 60.f)); // net544
    CV.push_back(RenderCVar::F("dg_sky_mix", &ps_dg_sky_mix, 0.f, 1.f)); // net537
    CV.push_back(RenderCVar::F("dg_sky_scale", &ps_dg_sky_scale, 0.f, 50.f)); // net537
    CV.push_back(RenderCVar::F("dg_sky_haze", &ps_dg_sky_haze, 0.f, 10.f)); // net537
    CV.push_back(RenderCVar::F("dg_sky_tone", &ps_dg_sky_tone, 0.f, 1.f)); // net542
    CV.push_back(RenderCVar::F("dg_sky_glow", &ps_dg_sky_glow, 0.5f, 0.98f)); // net543
    CV.push_back(RenderCVar::F("dg_sky_ambient", &ps_dg_sky_ambient, 0.f, 1.f)); // net546
    CV.push_back(RenderCVar::F("dg_clouds", &ps_dg_clouds, 0.f, 1.f)); // net549
    CV.push_back(RenderCVar::F("dg_clouds_cover", &ps_dg_clouds_cover, -1.f, 1.f));
    CV.push_back(RenderCVar::F("dg_clouds_type", &ps_dg_clouds_type, -1.f, 1.f));
    CV.push_back(RenderCVar::F("dg_clouds_density", &ps_dg_clouds_density, 1.f, 300.f));
    CV.push_back(RenderCVar::F("dg_clouds_bottom", &ps_dg_clouds_bottom, 0.3f, 6.f));
    CV.push_back(RenderCVar::F("dg_clouds_thick", &ps_dg_clouds_thick, 0.2f, 8.f));
    CV.push_back(RenderCVar::F("dg_clouds_wind", &ps_dg_clouds_wind, 0.f, 20.f));
    CV.push_back(RenderCVar::I("dg_clouds_steps", &ps_dg_clouds_steps, 8, 256));
    CV.push_back(RenderCVar::F("dg_clouds_ambient", &ps_dg_clouds_ambient, 0.f, 4.f));
    CV.push_back(RenderCVar::I("dg_clouds_res", &ps_dg_clouds_res, 1, 4));
    CV.push_back(RenderCVar::I("dg_async_clouds", &ps_dg_async_clouds, 0, 2)); // net1116
    CV.push_back(RenderCVar::F("dg_clouds_haze", &ps_dg_clouds_haze, 5.f, 200.f));
    CV.push_back(RenderCVar::F("dg_clouds_sun", &ps_dg_clouds_sun, 0.f, 8.f)); // net550
    CV.push_back(RenderCVar::F("dg_clouds_floor", &ps_dg_clouds_floor, 0.f, 1.f).NoSave()); // mm15
    CV.push_back(RenderCVar::F("dg_clouds_tone", &ps_dg_clouds_tone, 0.f, 1.f).NoSave()); // mm15
    CV.push_back(RenderCVar::F("dg_clouds_day", &ps_dg_clouds_day, 0.f, 1.f).NoSave()); // mm15
    CV.push_back(RenderCVar::F("dg_clouds_under", &ps_dg_clouds_under, 0.f, 1.f).NoSave()); // mm15
    CV.push_back(RenderCVar::F("dg_clouds_shadow", &ps_dg_clouds_shadow, 0.f, 1.f)); // net558
    CV.push_back(RenderCVar::I("dg_clouds_env", &ps_dg_clouds_env, 0, 1)); // net560
    CV.push_back(RenderCVar::F("dg_clouds_scale", &ps_dg_clouds_scale, 1.f, 40.f)); // net561
    CV.push_back(RenderCVar::F("dg_clouds_detail", &ps_dg_clouds_detail, 0.1f, 5.f));
    CV.push_back(RenderCVar::F("dg_clouds_erosion", &ps_dg_clouds_erosion, 0.f, 1.f));
    CV.push_back(RenderCVar::F("dg_clouds_sharp", &ps_dg_clouds_sharp, 0.5f, 10.f)); // net562
    CV.push_back(RenderCVar::F("dg_clouds_vary", &ps_dg_clouds_vary, 0.f, 1.f)); // net563
    CV.push_back(RenderCVar::F("dg_clouds_temporal", &ps_dg_clouds_temporal, 0.f, 0.97f)); // net566
    CV.push_back(RenderCVar::I("dg_clouds_checker", &ps_dg_clouds_checker, 0, 1)); // net578
    CV.push_back(RenderCVar::F("dg_clouds_cache", &ps_dg_clouds_cache, 0.f, 1.f)); // net587
    CV.push_back(RenderCVar::I("r3_rain_dynamic", &ps_r3_rain_dynamic, 0, 1)); // net596
    CV.push_back(RenderCVar::F("dg_rain_cover", &ps_dg_rain_cover, 0.f, 3.f)); // net596
    CV.push_back(RenderCVar::F("dg_rain_hemi", &ps_dg_rain_hemi, 0.f, 1.f)); // net613
    CV.push_back(RenderCVar::F("dg_wet_time", &ps_dg_wet_time, 0.f, 48.f)); // net614
    CV.push_back(RenderCVar::I("dg_rain_water", &ps_dg_rain_water, 0, 1)); // net617
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_rain_debug", &ps_dg_rain_debug, 0, 8)); // net619 (net640: 8 - роса)
#endif
    CV.push_back(RenderCVar::F("dg_ssgi", &ps_dg_ssgi, 0.f, 8.f)); // net630
    CV.push_back(RenderCVar::F("dg_ssgi_radius", &ps_dg_ssgi_radius, 0.2f, 20.f)); // net630
    CV.push_back(RenderCVar::F("dg_ssgi_thick", &ps_dg_ssgi_thick, 0.02f, 4.f)); // net630
    CV.push_back(RenderCVar::I("dg_ssgi_rays", &ps_dg_ssgi_rays, 1, 32)); // net630
    CV.push_back(RenderCVar::I("dg_ssgi_steps", &ps_dg_ssgi_steps, 2, 64)); // net630
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_ssgi_debug", &ps_dg_ssgi_debug, 0, 1)); // net630
#endif
    CV.push_back(RenderCVar::I("dg_ssgi_half", &ps_dg_ssgi_half, 0, 1)); // net634
    CV.push_back(RenderCVar::F("dg_probe", &ps_dg_probe, 0.f, 8.f)); // net632
    CV.push_back(RenderCVar::F("dg_probe_albedo", &ps_dg_probe_albedo, 0.f, 1.f)); // net632
    CV.push_back(RenderCVar::F("dg_probe_sky", &ps_dg_probe_sky, 0.f, 4.f)); // net632
    CV.push_back(RenderCVar::I("dg_probe_budget", &ps_dg_probe_budget, 1, 512)); // net632
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_probe_debug", &ps_dg_probe_debug, 0, 3)); // net632
#endif
    CV.push_back(RenderCVar::F("dg_probe_lights", &ps_dg_probe_lights, 0.f, 8.f)); // net633
    CV.push_back(RenderCVar::F("dg_probe_fade", &ps_dg_probe_fade, 0.f, 5.f)); // net636
    CV.push_back(RenderCVar::I("dg_albedo_learn", &ps_dg_albedo_learn, 0, 1)); // net685
    CV.push_back(RenderCVar::I("dg_albedo_samples", &ps_dg_albedo_samples, 16, 2048)); // net685
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_albedo_debug", &ps_dg_albedo_debug, 0, 2)); // net685
#endif
    CV.push_back(RenderCVar::F("dg_albedo_gain", &ps_dg_albedo_gain, 0.f, 4.f)); // net685
    CV.push_back(RenderCVar::F("dg_rcube", &ps_dg_rcube, 0.f, 4.f)); // net686
    CV.push_back(RenderCVar::I("dg_probe_vis", &ps_dg_probe_vis, 0, 1)); // net689
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_light_dump", &ps_dg_light_dump, 0, 10)); // net693
    CV.push_back(RenderCVar::I("dg_capture_test", &ps_dg_capture_test, 0, 1)); // net694
    CV.push_back(RenderCVar::I("dg_fp4", &ps_dg_fp4, 0, 1)); // net939
    CV.push_back(RenderCVar::I("dg_fp4_dump", &ps_dg_fp4_dump, -1, 255)); // net939
    CV.push_back(RenderCVar::F("dg_fp4_band", &ps_dg_fp4_band, 1.f, 4.f)); // net946
    CV.push_back(RenderCVar::I("dg_horizon", &ps_dg_horizon, 0, 1)); // net954
#endif
    CV.push_back(RenderCVar::I("dg_rcube_capture", &ps_dg_rcube_capture, 0, 1)); // net695
    CV.push_back(RenderCVar::I("dg_rcube_gpu", &ps_dg_rcube_gpu, 0, 1)); // net699
    CV.push_back(RenderCVar::F("dg_terrain_hblend", &ps_dg_terrain_hblend, 0.f, 1.f)); // net705
    CV.push_back(RenderCVar::F("dg_terrain_hblend_depth", &ps_dg_terrain_hblend_depth, 0.01f, 1.f));
    CV.push_back(RenderCVar::F("dg_terrain_hmap", &ps_dg_terrain_hmap, 0.f, 1.f)); // net1011
    CV.push_back(RenderCVar::F("dg_terrain_seams_wet", &ps_dg_terrain_seams_wet, 0.f, 2.f)); // net1011
    CV.push_back(RenderCVar::F("dg_terrain_seams_level", &ps_dg_terrain_seams_level, 0.f, 1.f)); // net1011
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_terrain_debug", &ps_dg_terrain_debug, 0, 2)); // net707: 2 - склоны
#endif
    CV.push_back(RenderCVar::F("dg_terrain_slope", &ps_dg_terrain_slope, 0.f, 1.f)); // net707
    CV.push_back(RenderCVar::F("dg_terrain_far", &ps_dg_terrain_far, 0.f, 1.f)); // net909: на лету
    CV.push_back(RenderCVar::F("dg_terrain_far_start", &ps_dg_terrain_far_start, 0.f, 2000.f));
    CV.push_back(RenderCVar::F("dg_terrain_far_length", &ps_dg_terrain_far_length, 1.f, 3000.f));
    CV.push_back(RenderCVar::F("dg_terrain_far_scale", &ps_dg_terrain_far_scale, 0.01f, 1.f));
    CV.push_back(RenderCVar::F("dg_interior", &ps_dg_interior, 0.f, 1.f)); // net706
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_interior_debug", &ps_dg_interior_debug, 0, 2));
#endif
    CV.push_back(RenderCVar::F("dg_interior_lights", &ps_dg_interior_lights, 0.f, 1.f)); // net708
    CV.push_back(RenderCVar::F("dg_interior_glow", &ps_dg_interior_glow, 0.f, 10.f));
    CV.push_back(RenderCVar::F("dg_interior_wall", &ps_dg_interior_wall, 0.f, 5.f)); // net710
    CV.push_back(RenderCVar::F("dg_interior_floor", &ps_dg_interior_floor, 0.f, 3.f));
    CV.push_back(RenderCVar::F("dg_interior_ceil", &ps_dg_interior_ceil, 0.f, 3.f));
    CV.push_back(RenderCVar::F("dg_interior_depth", &ps_dg_interior_depth, 0.5f, 20.f));
    CV.push_back(RenderCVar::F("dg_interior_curtains", &ps_dg_interior_curtains, 0.f, 1.f)); // net712
    CV.push_back(RenderCVar::F("dg_interior_furniture", &ps_dg_interior_furniture, 0.f, 1.f));
    CV.push_back(RenderCVar::F("dg_lens", &ps_dg_lens, 0.f, 1.f)); // net714
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_lens_debug", &ps_dg_lens_debug, 0, 1));
#endif
    CV.push_back(RenderCVar::F("dg_lens_depth", &ps_dg_lens_depth, 0.f, 2.f));
    CV.push_back(RenderCVar::F("dg_lens_gauge_depth", &ps_dg_lens_gauge_depth, 0.f, 1.f));
    CV.push_back(RenderCVar::F("dg_particle_light", &ps_dg_particle_light, 0.f, 1.f)); // net718
    CV.push_back(RenderCVar::F("dg_particle_light_gain", &ps_dg_particle_light_gain, 0.f, 4.f));
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_particle_light_debug", &ps_dg_particle_light_debug, 0, 1));
#endif
    CV.push_back(RenderCVar::I("dg_rcube_budget", &ps_dg_rcube_budget, 1, 16)); // net686
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_rcube_debug", &ps_dg_rcube_debug, 0, 3)); // net686, net696: 3 - альбедо отражения
#endif
    CV.push_back(RenderCVar::F("dg_curtain", &ps_dg_curtain, 0.f, 10.f)); // net624
    CV.push_back(RenderCVar::F("dg_curtain_dist", &ps_dg_curtain_dist, 1.f, 40.f)); // net624
    CV.push_back(RenderCVar::I("dg_curtain_steps", &ps_dg_curtain_steps, 4, 64)); // net624
    CV.push_back(RenderCVar::F("dg_puddles", &ps_dg_puddles, 0.f, 1.f)); // net614
    CV.push_back(RenderCVar::F("dg_wet_relief", &ps_dg_wet_relief, 0.f, 2.f)); // net1026
    CV.push_back(RenderCVar::F("dg_cavity", &ps_dg_cavity, 0.f, 1.f)); // net1033
    CV.push_back(RenderCVar::F("dg_wet_relief_streaks", &ps_dg_wet_relief_streaks, 0.f, 2.f)); // net1026
    CV.push_back(RenderCVar::F("dg_puddle_size", &ps_dg_puddle_size, 0.5f, 30.f)); // net614
    CV.push_back(RenderCVar::F("dg_puddle_low", &ps_dg_puddle_low, 0.f, 1.f)); // net1053
    CV.push_back(RenderCVar::F("dg_puddle_low_radius", &ps_dg_puddle_low_radius, 1.f, 32.f)); // net1053
    CV.push_back(RenderCVar::F("dg_puddle_low_depth", &ps_dg_puddle_low_depth, 0.02f, 1.f)); // net1053
    CV.push_back(RenderCVar::F("dg_puddle_fill", &ps_dg_puddle_fill, 0.f, 1.f)); // net1371
#ifdef XR_RENDER_NG
    CV.push_back(RenderCVar::I("ng_test_node", &ng::ps_ng_test_node, 0, 1)); // net1374 (NG1b): пробный узел графа
    CV.push_back(RenderCVar::I("ng_pipeline", &ng::ps_ng_pipeline, 0, 2)); // net1378 (NG3a): 1 - точечные лампы без тени по кластерам
    CV.push_back(RenderCVar::I("ng_shadow_cache", &ng::ps_ng_shadow_cache, 0, 3)); // net1395: счётчики кэша теней ламп (сухой прогон)
    CV.push_back(RenderCVar::I("ng_light_stress_shadow", &ng::ps_ng_light_stress_shadow, 0, 1)); // net1394: лампы стенда с тенью
    CV.push_back(RenderCVar::I("ng_light_stress_spot", &ng::ps_ng_light_stress_spot, 0, 1)); // net1389: лампы стенда - прожекторы
    CV.push_back(RenderCVar::I("ng_light_stress", &ng::ps_ng_light_stress, 0, 2000)); // net1384: стенд цены света - N фиктивных ламп
    CV.push_back(RenderCVar::I("ng_cluster_debug", &ng::ps_ng_cluster_debug, 0, 3)); // net1375 (NG2a)
    CV.push_back(RenderCVar::I("ng_graph", &ng::ps_ng_graph, 0, 2)); // net1373 (NG1a): 1 - описание графа кадра, 2 - сверка привязок целей
#endif
    CV.push_back(RenderCVar::F("dg_flow", &ps_dg_flow, 0.f, 1.f)); // net1053
    CV.push_back(RenderCVar::F("dg_rain_hemi_width", &ps_dg_rain_hemi_width, 0.01f, 1.f)); // net613
    CV.push_back(RenderCVar::F("dg_clouds_pattern", &ps_dg_clouds_pattern, 0.f, 3.f)); // net588
    CV.push_back(RenderCVar::F("dg_clouds_pattern_scale", &ps_dg_clouds_pattern_scale, 0.1f, 5.f)); // net588
    CV.push_back(RenderCVar::I("dg_clouds_manual", &ps_dg_clouds_manual, 0, 1)); // net585
    CV.push_back(RenderCVar::F("dg_dlss_sky", &ps_dg_dlss_sky, 0.f, 1.f)); // net586
    CV.push_back(RenderCVar::F("dg_clouds_shafts", &ps_dg_clouds_shafts, 0.f, 4.f)); // net581
    CV.push_back(RenderCVar::F("dg_clouds_flash", &ps_dg_clouds_flash, 0.f, 20.f)); // net575
    CV.push_back(RenderCVar::F("dg_clouds_flash_rate", &ps_dg_clouds_flash_rate, -1.f, 5.f));
    CV.push_back(RenderCVar::F("dg_clouds_flash_radius", &ps_dg_clouds_flash_radius, 0.2f, 6.f));
    CV.push_back(RenderCVar::F("dg_clouds_storm", &ps_dg_clouds_storm, -1.f, 1.f)); // net571
    CV.push_back(RenderCVar::F("dg_clouds_storm_top", &ps_dg_clouds_storm_top, 4.f, 14.f));
    CV.push_back(RenderCVar::F("dg_clouds_nimbo", &ps_dg_clouds_nimbo, -1.f, 1.f));
    CV.push_back(RenderCVar::F("dg_clouds_rainshafts", &ps_dg_clouds_rainshafts, -1.f, 1.f));
    CV.push_back(RenderCVar::F("dg_cirrus_veil", &ps_dg_cirrus_veil, -1.f, 1.f)); // net570
    CV.push_back(RenderCVar::F("dg_cirrocumulus", &ps_dg_cirrocumulus, -1.f, 1.f));
    CV.push_back(RenderCVar::F("dg_halo", &ps_dg_halo, 0.f, 5.f));
    CV.push_back(RenderCVar::F("dg_alto", &ps_dg_alto, -1.f, 1.f)); // net569
    CV.push_back(RenderCVar::F("dg_alto_height", &ps_dg_alto_height, 2.f, 8.f));
    CV.push_back(RenderCVar::F("dg_alto_thick", &ps_dg_alto_thick, 0.1f, 2.f));
    CV.push_back(RenderCVar::F("dg_alto_type", &ps_dg_alto_type, -1.f, 1.f));
    CV.push_back(RenderCVar::F("dg_alto_density", &ps_dg_alto_density, 0.f, 60.f));
    CV.push_back(RenderCVar::F("dg_alto_scale", &ps_dg_alto_scale, 0.3f, 12.f));
    CV.push_back(RenderCVar::F("dg_alto_wind", &ps_dg_alto_wind, 0.f, 10.f));
    CV.push_back(RenderCVar::F("dg_cirrus", &ps_dg_cirrus, -1.f, 1.f)); // net565
    CV.push_back(RenderCVar::F("dg_cirrus_height", &ps_dg_cirrus_height, 5.f, 14.f));
    CV.push_back(RenderCVar::F("dg_cirrus_depth", &ps_dg_cirrus_depth, 0.f, 3.f));
    CV.push_back(RenderCVar::F("dg_cirrus_scale", &ps_dg_cirrus_scale, 1.f, 30.f));
    CV.push_back(RenderCVar::F("dg_cirrus_wind", &ps_dg_cirrus_wind, 0.f, 20.f));
    CV.push_back(RenderCVar::F("dg_cirrus_dir", &ps_dg_cirrus_dir, -180.f, 180.f));
    CV.push_back(RenderCVar::F("dg_clouds_shadow_size", &ps_dg_clouds_shadow_size, 2.f, 64.f));
    CV.push_back(RenderCVar::F("dg_moon_bright", &ps_dg_moon_bright, 0.f, 50.f)); // net556
    CV.push_back(RenderCVar::F("dg_sky_night", &ps_dg_sky_night, 0.f, 20.f)); // net557
    CV.push_back(RenderCVar::F("dg_stars", &ps_dg_stars, 0.f, 30.f)); // net557
    CV.push_back(RenderCVar::I("dg_stars_lines", &ps_dg_stars_lines, 0, 1));
    CV.push_back(RenderCVar::F("dg_moon_size", &ps_dg_moon_size, 0.2f, 6.f));
    CV.push_back(RenderCVar::F("dg_fog_rain", &ps_dg_fog_rain, 0.f, 0.3f)); // net525
    CV.push_back(RenderCVar::I("dg_fog_lights_pick", &ps_dg_fog_lights_pick, 0, 2)); // net524
    CV.push_back(RenderCVar::I("dg_fog_lights_skip_vol", &ps_dg_fog_lights_skip_vol, 0, 1)); // net524
    CV.push_back(RenderCVar::I("dg_fog_old_shafts", &ps_dg_fog_old_shafts, 0, 1)); // net516
    CV.push_back(RenderCVar::I("dg_fog_res", &ps_dg_fog_res, 0, 2)); // net517
    CV.push_back(RenderCVar::F("dg_fog_indoor_dust", &ps_dg_fog_indoor_dust, 0.f, 20.f)); // net521
    CV.push_back(RenderCVar::F("dg_fog_iso", &ps_dg_fog_iso, 0.f, 1.f)); // net522
    CV.push_back(RenderCVar::I("dg_fog_indoor_map", &ps_dg_fog_indoor_map, 0, 1024)); // net523
    CV.push_back(RenderCVar::F("dg_fog_indoor_ambient", &ps_dg_fog_indoor_ambient, 0.f, 1.f)); // net521
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_fog_debug", &ps_dg_fog_debug, 0, 4)); // net650: 4 - только дымка над водой // net518, net519: 2 - каскады цветом; net528: 3 - только источники
#endif
    CV.push_back(RenderCVar::F("dg_skin_rough", &ps_dg_skin_rough, 0.f, 1.f)); // net486
    CV.push_back(RenderCVar::F("dg_skin_spec", &ps_dg_skin_spec, 0.f, 2.f)); // net486
    CV.push_back(RenderCVar::F("dg_ssr_water", &ps_dg_ssr_water, 0.f, 4.f)); // net480
    CV.push_back(RenderCVar::F("dg_water", &ps_dg_water, 0.f, 1.f)); // net666
    CV.push_back(RenderCVar::F("dg_light_shadow_dist", &ps_dg_light_shadow_dist, 0.f, 500.f)); // net669
    CV.push_back(RenderCVar::F("dg_light_shadow_screen", &ps_dg_light_shadow_screen, 0.f, 1.f)); // net669
    CV.push_back(RenderCVar::F("dg_water_turbidity", &ps_dg_water_turbidity, 0.f, 20.f)); // net666
    CV.push_back(RenderCVar::F("dg_water_refract", &ps_dg_water_refract, 0.f, 5.f)); // net666
    CV.push_back(RenderCVar::F("dg_water_caustics", &ps_dg_water_caustics, 0.f, 5.f)); // net666
    CV.push_back(RenderCVar::F("dg_water_surface", &ps_dg_water_surface, 0.f, 1.f)); // net666
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::I("dg_water_debug", &ps_dg_water_debug, 0, 3)); // net666
    CV.push_back(RenderCVar::I("dg_portal_dbg", &ps_dg_portal_dbg, 0, 7)); // net683
#endif
    CV.push_back(RenderCVar::F("dg_water_algae", &ps_dg_water_algae, 0.f, 1.f)); // net667
    CV.push_back(RenderCVar::F("dg_water_weeds", &ps_dg_water_weeds, 0.f, 1.f)); // net667
    CV.push_back(RenderCVar::F("dg_water_algae_size", &ps_dg_water_algae_size, 0.5f, 50.f)); // net667
    {
        Fvector lo{0.f, 0.f, 0.f}, hi{10.f, 10.f, 10.f};
        CV.push_back(RenderCVar::V3("dg_water_absorb", &ps_dg_water_absorb, lo, hi)); // net666
        hi.set(1.f, 1.f, 1.f);
        CV.push_back(RenderCVar::V3("dg_water_color", &ps_dg_water_color, lo, hi)); // net666
    }
    CV.push_back(RenderCVar::F("dg_adapt_bright", &ps_dg_adapt_bright, 0.05f, 10.f)); // net473
    CV.push_back(RenderCVar::F("dg_adapt_dark", &ps_dg_adapt_dark, 0.05f, 30.f)); // net473
    CV.push_back(RenderCVar::I("dg_dlss", &ps_dg_dlss, 0, 1)); // net443
    CV.push_back(RenderCVar::F("dg_render_scale", &ps_dg_render_scale, 0.33f, 1.f)); // net444
    CV.push_back(RenderCVar::I("dg_dlss_preset", &ps_dg_dlss_preset, 0, 15)); // net443
    CV.push_back(RenderCVar::I("dg_dlss_jitter", &ps_dg_dlss_jitter, 0, 3)); // net443
    CV.push_back(RenderCVar::I("dg_dlss_mode", &ps_dg_dlss_mode, 0, 4)); // net445
    CV.push_back(RenderCVar::F("dg_dlss_mip", &ps_dg_dlss_mip, -2.f, 0.f).Changed(tf_mipbias_apply)); // net959
    CV.push_back(RenderCVar::I("dg_gtao", &ps_dg_gtao, 0, 2)); // net448
    CV.push_back(RenderCVar::F("dg_gtao_radius", &ps_dg_gtao_radius, 0.1f, 3.f)); // net448
    CV.push_back(RenderCVar::F("dg_gtao_power", &ps_dg_gtao_power, 0.5f, 4.f)); // net448
    CV.push_back(RenderCVar::I("dg_gtao_quality", &ps_dg_gtao_quality, 0, 3)); // net448
    CV.push_back(RenderCVar::F("dg_gtao_blend", &ps_dg_gtao_blend, 0.05f, 1.f)); // net449
    CV.push_back(RenderCVar::F("dg_gtao_spec", &ps_dg_gtao_spec, 0.f, 1.f)); // net449
    CV.push_back(RenderCVar::F("dg_gtao_bounce", &ps_dg_gtao_bounce, 0.f, 1.f)); // net449
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::F("r__step_tolerance", &ps_r__step_tolerance, 0.f, 1.f)); // net426
    CV.push_back(RenderCVar::F("r__step_near_px", &ps_r__step_near_px, 0.f, 0.1f)); // net432
#endif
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
    CV.push_back(RenderCVar::I("r2_occq_async", &ps_r2_occq_async, 0, 1)); // net900: на лету
    CV.push_back(RenderCVar::I("r2_wait_timeout", &ps_r2_wait_timeout, 100, 1000));

#ifndef MASTER_GOLD
    CV.push_back(RenderCVar::I("r2_dhemi_count", &ps_r2_dhemi_count, 4, 25));
    CV.push_back(RenderCVar::F("r2_dhemi_sky_scale", &ps_r2_dhemi_sky_scale, 0.0f, 100.f));
    CV.push_back(RenderCVar::F("r2_dhemi_light_scale", &ps_r2_dhemi_light_scale, 0, 100.f));
    CV.push_back(RenderCVar::F("r2_dhemi_light_flow", &ps_r2_dhemi_light_flow, 0, 1.f));
    CV.push_back(RenderCVar::F("r2_dhemi_smooth", &ps_r2_lt_smooth, 0.f, 10.f));
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::M("rs_hom_depth_draw", &ps_r2_ls_flags_ext, R_FLAGEXT_HOM_DEPTH_DRAW));
#endif
    CV.push_back(RenderCVar::M("r2_shadow_cascede_zcul", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_ZCULLING));
    CV.push_back(RenderCVar::M("r2_shadow_cascede_old", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_OLD));

#endif

    CV.push_back(RenderCVar::F("r2_ls_depth_scale", &ps_r2_ls_depth_scale, 0.5, 1.5));
    CV.push_back(RenderCVar::F("r2_ls_depth_bias", &ps_r2_ls_depth_bias, -0.5, +0.5));

    CV.push_back(RenderCVar::F("r2_parallax_h", &ps_r2_df_parallax_h, .0f, .5f));
    CV.push_back(RenderCVar::I("r_pom_quality", &ps_r_pom_quality, 0, 3)); // net825
    CV.push_back(RenderCVar::F("r_pom_scale", &ps_r_pom_scale, 0.f, 4.f)); // net825
    CV.push_back(RenderCVar::F("r_pom_distance", &ps_r_pom_distance, 4.f, 100.f)); // net825
    CV.push_back(RenderCVar::F("r_pom_shadow", &ps_r_pom_shadow, 0.f, 3.f)); // net997
    CV.push_back(RenderCVar::I("r_pom_all", &ps_r_pom_all, 0, 1)); // net1000
    CV.push_back(RenderCVar::I("r_pom_depth", &ps_r_pom_depth, 0, 1)); // net1003
    CV.push_back(RenderCVar::I("r_pom_method", &ps_r_pom_method, 0, 6)); // net1015
    CV.push_back(RenderCVar::F("r_pom_shadow_soft", &ps_r_pom_shadow_soft, 0.f, 2.f)); // net1015
    CV.push_back(RenderCVar::F("r_pom_lod_near", &ps_r_pom_lod_near, 0.f, 50.f)); // net1016
    CV.push_back(RenderCVar::F("r_pom_lod_mid", &ps_r_pom_lod_mid, 0.f, 100.f)); // net1016
    CV.push_back(RenderCVar::F("r_pom_lod_band", &ps_r_pom_lod_band, 0.01f, 1.f)); // net1016
    CV.push_back(RenderCVar::I("r_pom_tess", &ps_r_pom_tess, 0, 1));
    CV.push_back(RenderCVar::I("r_pom_tess_models", &ps_r_pom_tess_models, 0, 2));
    CV.push_back(RenderCVar::I("r_pom_t_tess", &ps_r_pom_t_tess, 0, 1)); // net1043: смена - перезагрузка уровня
    CV.push_back(RenderCVar::I("r_tess_phong", &ps_r_tess_phong, 0, 1)); // net1044 (T3): перезагрузка уровня
    CV.push_back(RenderCVar::I("r_tess_phong_static", &ps_r_tess_phong_static, 0, 1)); // net1052
    CV.push_back(RenderCVar::I("r_tess_chars", &ps_r_tess_chars, 0, 2)); // net1044 (T4): перезагрузка уровня
    CV.push_back(RenderCVar::I("r_tess_trees", &ps_r_tess_trees, 0, 3)); // net1044 (T5): перезагрузка уровня
    CV.push_back(RenderCVar::F("r_tess_phong_alpha", &ps_r_tess_phong_alpha, 0.f, 1.f)); // net1044
    CV.push_back(RenderCVar::F("r_tess_phong_dist", &ps_r_tess_phong_dist, 0.5f, 40.f)); // net1044
    CV.push_back(RenderCVar::F("r_tess_phong_max", &ps_r_tess_phong_max, 1.f, 16.f)); // net1044
    CV.push_back(RenderCVar::F("r_tess_phong_bend", &ps_r_tess_phong_bend, 0.f, 20.f)); // net1044
    CV.push_back(RenderCVar::F("r_tess_phong_edge", &ps_r_tess_phong_edge, 0.f, 0.33f)); // net1059
    CV.push_back(RenderCVar::F("r_tess_phong_hard", &ps_r_tess_phong_hard, 0.f, 85.f)); // net1056
    CV.push_back(RenderCVar::F("r_pom_t_tess_dist", &ps_r_pom_t_tess_dist, 1.f, 60.f)); // net1043
    CV.push_back(RenderCVar::F("r_pom_t_tess_depth", &ps_r_pom_t_tess_depth, 0.f, 0.5f)); // net1043
    CV.push_back(RenderCVar::F("r_pom_t_tess_bias", &ps_r_pom_t_tess_bias, 0.f, 1.f)); // net1043 // net1042: смена - перезагрузка уровня // net1017: смена - перезагрузка уровня / vid_restart
    CV.push_back(RenderCVar::F("r_pom_tess_hmin", &ps_r_pom_tess_hmin, 0.f, 50.f)); // net1050
    CV.push_back(RenderCVar::F("r_pom_tess_gain", &ps_r_pom_tess_gain, 0.f, 4.f)); // net1050
    CV.push_back(RenderCVar::F("r_glassblock_refl", &ps_r_gb_refl, 0.f, 1.f)); // net1070
    CV.push_back(RenderCVar::I("r_glassblock_dbg", &ps_r_gb_dbg, 0, 11)); // net1063, net1065: 8-9, net1066: 10-11
    CV.push_back(RenderCVar::I("r_glassblock_fwd", &ps_r_gb_fwd, 0, 1)); // net1062 (GB2)
    CV.push_back(RenderCVar::F("r_pom_tess_maxm", &ps_r_pom_tess_maxm, 0.f, 1.f)); // net1059
    CV.push_back(RenderCVar::F("r_pom_tess_budget", &ps_r_pom_tess_budget, 0.f, 2000000.f)); // net1054 (T6)
    CV.push_back(RenderCVar::F("r_pom_tess_fade", &ps_r_pom_tess_fade, 0.f, 2.f)); // net1024
    CV.push_back(RenderCVar::F("r_pom_tess_pom_cut", &ps_r_pom_tess_pom_cut, 0.f, 1.f)); // net1025
    CV.push_back(RenderCVar::I("r_pom_tess_filter", &ps_r_pom_tess_filter, 0, 1)); // net1024
    CV.push_back(RenderCVar::I("r_pom_tess_debug", &ps_r_pom_tess_debug, 0, 2)); // net1022: разбор пропадания
    CV.push_back(RenderCVar::F("r_pom_tess_dist", &ps_r_pom_tess_dist, 1.f, 40.f)); // net1017
    CV.push_back(RenderCVar::F("r_pom_tess_max", &ps_r_pom_tess_max, 1.f, 64.f)); // net1017
    CV.push_back(RenderCVar::F("r_pom_tess_edge", &ps_r_pom_tess_edge, 0.002f, 0.2f)); // net1017
    CV.push_back(RenderCVar::F("r_pom_terrain", &ps_r_pom_terrain, 0.f, 0.3f)); // net1009
    CV.push_back(RenderCVar::F("r_pom_terrain_dist", &ps_r_pom_terrain_dist, 4.f, 80.f)); // net1009
    CV.push_back(RenderCVar::F("r_pom_t_ground", &ps_r_pom_t_ground, 0.f, 3.f)); // net1010
    CV.push_back(RenderCVar::F("r_pom_t_asphalt", &ps_r_pom_t_asphalt, 0.f, 3.f)); // net1010
    CV.push_back(RenderCVar::F("r_pom_t_stone", &ps_r_pom_t_stone, 0.f, 3.f)); // net1010
    CV.push_back(RenderCVar::F("r_pom_t_other", &ps_r_pom_t_other, 0.f, 3.f)); // net1010
    {
        // net1013: r_pom_m_<класс> - глубина, r_pom_m_<класс>_shadow - тень (имена - постоянные строки)
        static constexpr pcstr depth_names[8] = {"r_pom_m_brick", "r_pom_m_concrete", "r_pom_m_metal", "r_pom_m_tile",
            "r_pom_m_wood", "r_pom_m_plaster", "r_pom_m_glass", "r_pom_m_other"};
        static constexpr pcstr shadow_names[8] = {"r_pom_m_brick_shadow", "r_pom_m_concrete_shadow", "r_pom_m_metal_shadow",
            "r_pom_m_tile_shadow", "r_pom_m_wood_shadow", "r_pom_m_plaster_shadow", "r_pom_m_glass_shadow", "r_pom_m_other_shadow"};
        static constexpr pcstr dist_names[8] = {"r_pom_m_brick_dist", "r_pom_m_concrete_dist", "r_pom_m_metal_dist",
            "r_pom_m_tile_dist", "r_pom_m_wood_dist", "r_pom_m_plaster_dist", "r_pom_m_glass_dist", "r_pom_m_other_dist"};
        static constexpr pcstr method_names[8] = {"r_pom_m_brick_method", "r_pom_m_concrete_method", "r_pom_m_metal_method",
            "r_pom_m_tile_method", "r_pom_m_wood_method", "r_pom_m_plaster_method", "r_pom_m_glass_method",
            "r_pom_m_other_method"};
        for (int i = 0; i < 8; ++i)
        {
            CV.push_back(RenderCVar::F(depth_names[i], &ps_r_pom_m_depth[i], 0.f, 3.f));
            CV.push_back(RenderCVar::F(shadow_names[i], &ps_r_pom_m_shadow[i], 0.f, 3.f));
            CV.push_back(RenderCVar::F(dist_names[i], &ps_r_pom_m_dist[i], 0.25f, 4.f)); // net1017
            CV.push_back(RenderCVar::I(method_names[i], &ps_r_pom_m_method[i], -1, 6)); // net1049
        }
        CV.push_back(RenderCVar::I("r_pom_auto", &ps_r_pom_auto, 0, 1)); // net1049
        CV.push_back(RenderCVar::A("r_pom_set", pom_set_action, false)); // net1049
    }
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
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CV.push_back(RenderCVar::M("r4_wireframe", &ps_r2_ls_flags_ext, R2FLAGEXT_WIREFRAME));
#endif
    CV.push_back(RenderCVar::M("r4_light_only", &ps_r2_ls_flags_ext, R2FLAGEXT_LIGHT_ONLY));
    // net1407: этапы кадра по одному, в порядке кадра (SDK строит по ним список «Этапы кадра»). Не сохраняются.
    CV.push_back(RenderCVar::I("r_view", &ps_r_view, 0, 6).NoSave()); // net1409: разбор кадра (не сохраняется)
    CV.push_back(RenderCVar::M("r_stage_rp_hud_ui", &ps_r_stage, RSTAGE_HUD_UI).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_wallmarks", &ps_r_stage, RSTAGE_WALLMARKS).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_sun", &ps_r_stage, RSTAGE_SUN).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_self_illum", &ps_r_stage, RSTAGE_SELF_ILLUM).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_lights", &ps_r_stage, RSTAGE_LIGHTS).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_probe", &ps_r_stage, RSTAGE_PROBE).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_ssgi", &ps_r_stage, RSTAGE_SSGI).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_ssr", &ps_r_stage, RSTAGE_SSR).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_volumetric", &ps_r_stage, RSTAGE_VOLUMETRIC).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_particles", &ps_r_stage, RSTAGE_PARTICLES).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_motes", &ps_r_stage, RSTAGE_MOTES).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_distort", &ps_r_stage, RSTAGE_DISTORT).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_flares", &ps_r_stage, RSTAGE_FLARES).NoSave());
    // net1410: остальные этапы (кадр без них неполон) - для разбора
    CV.push_back(RenderCVar::M("r_stage_rp_zprefill", &ps_r_stage2, RSTAGE2_ZPREFILL).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_sync", &ps_r_stage2, RSTAGE2_SYNC).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_scene_prepare", &ps_r_stage2, RSTAGE2_SCENE_PREPARE).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_gbuffer", &ps_r_stage2, RSTAGE2_GBUFFER).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_light_vis", &ps_r_stage2, RSTAGE2_LIGHT_VIS).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_gbuffer_late", &ps_r_stage2, RSTAGE2_GBUFFER_LATE).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_gbuffer_depth", &ps_r_stage2, RSTAGE2_GBUFFER_DEPTH).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_msaa_edges", &ps_r_stage2, RSTAGE2_MSAA_EDGES).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_rain_sync", &ps_r_stage2, RSTAGE2_RAIN_SYNC).NoSave());
    CV.push_back(RenderCVar::M("r_stage_rp_combine", &ps_r_stage2, RSTAGE2_COMBINE).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_ao", &ps_r_stage2, RSTAGE2_AO).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_fog", &ps_r_stage2, RSTAGE2_FOG).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_sky", &ps_r_stage2, RSTAGE2_SKY).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_combine1", &ps_r_stage2, RSTAGE2_COMBINE1).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_scene_copy", &ps_r_stage2, RSTAGE2_SCENE_COPY).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_forward", &ps_r_stage2, RSTAGE2_FORWARD).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_taa", &ps_r_stage2, RSTAGE2_TAA).NoSave());
    CV.push_back(RenderCVar::M("r_stage_cb_bloom", &ps_r_stage2, RSTAGE2_BLOOM).NoSave());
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
#endif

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

    // net776 (A3.2a): конвейер кадра - 0 «классика» (R4), 1 «новый» (DG)
    {
        // net780 (A3.2b): смена - на лету, в начале следующего кадра (CRender::OnFrame -> switch_pipeline)
        // net782: не сохраняется - конвейер на старте задаёт режим (-r4 «классика», -rdg «новый»)
        RenderCVar cv = RenderCVar::I("r_pipeline", &ps_r_pipeline, 0, 1);
        cv.no_save = true;
        CV.push_back(cv);
        // net783 (A3.4): переключатель для клавиши - bind_console r_pipeline_toggle <клавиша>
        CV.push_back(RenderCVar::A("r_pipeline_toggle", [](pcstr) { ps_r_pipeline = ps_r_pipeline ? 0 : 1; }));
        // net785 (A3.4b): шторка - тот же кадр двумя конвейерами; повтор - выход
        CV.push_back(RenderCVar::A("r_compare", [](pcstr) { ps_r_compare_request = 1; }));
        CV.push_back(RenderCVar::F("r_compare_split", &ps_r_compare_split, 0.f, 1.f));
        CV.push_back(RenderCVar::I("r_keep_inactive", &ps_r_keep_inactive, 0, 1)); // net788
        CV.push_back(RenderCVar::A("dg_resources", [](pcstr) { xray::render::dg::log_resources(); })); // net795
        // net800 (A3.5.2.0): перепись будущих PSO - r_pso_census 1 включить, 0 выключить и итог в лог
        CV.push_back(RenderCVar::A("r_pso_census", [](pcstr args) {
            PsoCensus& c = g_pso_census;
            const bool want = args && atoi(args) != 0;
            if (want && !c.on)
            {
                std::lock_guard guard(c.lock);
                c.all.clear();
                c.frame.clear();
                c.frame_id = u32(-1);
                c.draws = c.computes = 0;
                c.last_unique = c.last_new = c.max_unique = c.max_new = c.frames = c.cur_new = 0;
                c.on = true;
                Msg("* r_pso_census: on (counting state sets per draw)");
                return;
            }
            c.on = want;
            std::lock_guard guard(c.lock);
            Msg("* r_pso_census: %u frames, draws %llu, dispatches %llu; unique state sets %u; per frame - last %u "
                "(new %u), max %u, max new in a frame %u%s",
                c.frames, (unsigned long long)c.draws, (unsigned long long)c.computes, u32(c.all.size()),
                c.last_unique, c.last_new, c.max_unique, c.max_new, want ? "" : " - off");
        }));
        // net850: r_pso_shadow и r_pso_draw сняты (модуль DG рисует только через Diligent; итог - в логе при выходе)
        // net790 (A3.4): память целей кадра по конвейерам
        CV.push_back(RenderCVar::A("r_targets_mem", [](pcstr) {
            u64 b[2];
            u32 n[2];
            RImplementation.Resources->targets_memory(b, n);
            Msg("* r_targets_mem: classic + shared %u targets %.1f MB, new (DG, $user$dg|) %u targets %.1f MB; "
                "r_keep_inactive %d", n[0], double(b[0]) / 1048576.0, n[1], double(b[1]) / 1048576.0,
                ps_r_keep_inactive);
        }));
    }
    dg_pipeline::bind(CV); // корни dg_* - на копию игрока (сохраняется она), рабочие - по конвейеру
    RHost().BindConsoleVars(CV.data(), CV.size());
}
} // namespace xray::render::RENDER_NAMESPACE
