#pragma once

namespace xray::render::RENDER_NAMESPACE
{
// Common
extern ECORE_API u32 ps_r_sun_shafts; //=	0;
extern ECORE_API const xr_token qsun_shafts_token[];

extern ECORE_API u32 ps_r2_smapsize;
extern ECORE_API const xr_token qsmapsize_token[];

extern ECORE_API u32 ps_r_ssao; //	=	0;
extern ECORE_API const xr_token qssao_token[];

extern ECORE_API u32 ps_r_ssao_mode;
extern ECORE_API const xr_token qssao_mode_token[];

enum
{
    ssao_mode_off,
    ssao_mode_default,
    ssao_mode_hdao,
    ssao_mode_hbao,
};

extern ECORE_API u32 ps_r_sun_quality; //	=	0;
extern ECORE_API u32 ps_r_water_reflection; //	=	0;
extern ECORE_API const xr_token qsun_quality_token[];
extern ECORE_API const xr_token qwater_reflection_quality_token[];

extern ECORE_API u32 ps_r3_msaa; //	=	0;
extern ECORE_API const xr_token qmsaa_token[];

extern ECORE_API u32 ps_r3_msaa_atest; //=	0;
extern ECORE_API const xr_token qmsaa__atest_token[];

extern ECORE_API u32 ps_r3_minmax_sm; //	=	0;
extern ECORE_API const xr_token qminmax_sm_token[];

extern ECORE_API int ps_r__LightSleepFrames;

extern ECORE_API float ps_r__Detail_l_ambient;
extern ECORE_API float ps_r__Detail_l_aniso;
extern ECORE_API float ps_r__Detail_density;
extern ECORE_API float ps_r__Detail_height;
extern ECORE_API float ps_r__detail_lod_dist; // net455
extern ECORE_API int ps_r__detail_lod_keep_one; // net506
extern ECORE_API float ps_r__detail_lod_widen;
extern ECORE_API float ps_r__detail_lod_min;
extern ECORE_API float ps_r__detail_far; // net459
extern ECORE_API float ps_r__detail_clump_radius, ps_r__detail_clump_count, ps_r__detail_clump_width,
    ps_r__detail_clump_height; // net909
extern ECORE_API float ps_r__detail_far_start;
extern ECORE_API int ps_r__detail_far_debug;
extern ECORE_API int ps_r__detail_gpu; // net503
extern ECORE_API int ps_r__tex_async; // net919
extern ECORE_API int ps_r__model_async; // net934
extern ECORE_API float ps_r__lod_px; // net949
extern ECORE_API int ps_r__detail_spot_shadows; // net543
extern ECORE_API float ps_r__detail_edge; // net511
extern ECORE_API float ps_r__detail_far_density;
extern ECORE_API float ps_r__detail_far_gain;

extern ECORE_API float ps_r__Tree_SBC; // scale bias correct
// net375 (W3): трава и листва по ветру мира (0 - как было: качание по кругу), примятие травы
extern ECORE_API float ps_r__detail_wind;
extern ECORE_API float ps_r__tree_wind;
extern ECORE_API float ps_r__detail_trample;

extern ECORE_API float ps_r__WallmarkTTL;
extern ECORE_API float ps_r__WallmarkSHIFT;
extern ECORE_API float ps_r__WallmarkSHIFT_V;

extern ECORE_API float ps_r__GLOD_ssa_start;
extern ECORE_API float ps_r__GLOD_ssa_end;
extern ECORE_API float ps_r__LOD;
//.extern ECORE_API	float		ps_r__LOD_Power		;
extern ECORE_API float ps_r__ssaDISCARD;
extern ECORE_API float ps_r__ssaDONTSORT;
extern ECORE_API float ps_r__ssaHZBvsTEX;
extern ECORE_API int ps_r__tf_Anisotropic;
extern ECORE_API float ps_r__tf_Mipbias;

extern ECORE_API int ps_r__clear_models_on_unload;

enum
{
    RFLAG_ACTOR_SHADOW = 1 << 0,

    // Долг по сбросу устройства. Считает живые ссылки на pDevice раз в 300
    // кадров: замер по фазам сброса показал, что растёт не сам сброс, а
    // остаток после него, и ровно на столько, сколько прибавилось во время
    // игры между сбросами. Эта строка проверяет вывод напрямую - растут ли
    // ссылки без единого сброса.
    RFLAG_RESET_REFS_WATCH = 1 << 1,
};

extern ECORE_API Flags32 ps_r__common_flags;

// R1
extern ECORE_API float ps_r1_ssaLOD_A;
extern ECORE_API float ps_r1_ssaLOD_B;
extern ECORE_API float ps_r1_lmodel_lerp;
extern ECORE_API float ps_r1_dlights_clip;
extern ECORE_API float ps_r1_pps_u;
extern ECORE_API float ps_r1_pps_v;
extern ECORE_API int ps_r1_force_geomx;

// R1-specific
extern ECORE_API int ps_r1_GlowsPerFrame; // r1-only
extern ECORE_API Flags32 ps_r1_flags; // r1-only

extern ECORE_API float ps_r1_fog_luminance; // 1.f r1-only
extern ECORE_API int ps_r1_SoftwareSkinning; // r1-only

enum
{
    R1FLAG_DLIGHTS = (1 << 0),
    R1FLAG_FFP = (1 << 1), // don't use shaders, only fixed-function pipeline or software processing
    R1FLAG_FFP_LIGHTMAPS = (1 << 2),
};

// R2
extern ECORE_API bool ps_r2_sun_static;
extern ECORE_API bool ps_r2_advanced_pp; // advanced post process and effects

extern ECORE_API float ps_r2_ssaLOD_A;
extern ECORE_API float ps_r2_ssaLOD_B;

// R2-specific
extern ECORE_API Flags32 ps_r2_ls_flags; // r2-only
extern ECORE_API Flags32 ps_r2_ls_flags_ext;

// net1407: этапы кадра, которые можно выключать по одному (SDK: список «Этапы кадра»; консоль: r_stage_<этап> 0|1).
// Бит установлен - этап идёт. В user.ltx не сохраняется: после запуска все этапы включены.
// rp_* - фазы кадра (CRender::Render), cb_* - шаги сведения (CRenderTarget::phase_combine).
enum : u32
{
    RSTAGE_HUD_UI = 1u << 0,     // rp_hud_ui: экраны предмета в руках
    RSTAGE_WALLMARKS = 1u << 1,  // rp_wallmarks: следы попаданий
    RSTAGE_SUN = 1u << 2,        // rp_sun: свет солнца (карты теней считаются, свет не копится)
    RSTAGE_SELF_ILLUM = 1u << 3, // rp_self_illum: самосвечение
    RSTAGE_LIGHTS = 1u << 4,     // rp_lights: источники света
    RSTAGE_PROBE = 1u << 5,      // cb_probe: зонды отражённого света
    RSTAGE_SSGI = 1u << 6,       // cb_ssgi
    RSTAGE_SSR = 1u << 7,        // cb_ssr
    RSTAGE_VOLUMETRIC = 1u << 8, // cb_volumetric: объёмный свет ламп
    RSTAGE_PARTICLES = 1u << 9,  // cb_particles: GPU-частицы
    RSTAGE_MOTES = 1u << 10,     // cb_motes: пылинки и искры
    RSTAGE_DISTORT = 1u << 11,   // cb_distort: искажения
    RSTAGE_FLARES = 1u << 12,    // cb_flares: блики объектива
};
extern ECORE_API Flags32 ps_r_stage;
// net1409: разбор кадра - какой буфер показать вместо итога (0 - итог; 1..6 - см. dg::frame_view, dg_passes.h)
extern ECORE_API int ps_r_view;
inline bool r_stage_on(u32 stage) { return !!ps_r_stage.test(stage); }

// net1410: остальные этапы - те, без которых кадр неполон или читает старые данные. Выключаются для разбора
// «что будет без этого»; что именно делает выключение - у каждого своё (см. doc/console_commands.md, r_stage_*).
enum : u32
{
    RSTAGE2_ZPREFILL = 1u << 0,      // rp_zprefill: пропуск фазы
    RSTAGE2_SYNC = 1u << 1,          // rp_sync: без ожидания GPU (задачи отсечения ждём всегда)
    RSTAGE2_SCENE_PREPARE = 1u << 2, // rp_scene_prepare: G-буфер не очищается
    RSTAGE2_GBUFFER = 1u << 3,       // rp_gbuffer: рисуется без записи цвета (списки проходятся, цели пустые)
    RSTAGE2_LIGHT_VIS = 1u << 4,     // rp_light_vis: источники не проходят проверку видимости - списки пустые
    RSTAGE2_GBUFFER_LATE = 1u << 5,  // rp_gbuffer_late: как rp_gbuffer
    RSTAGE2_GBUFFER_DEPTH = 1u << 6, // rp_gbuffer_depth: пропуск фазы
    RSTAGE2_MSAA_EDGES = 1u << 7,    // rp_msaa_edges: пропуск фазы
    RSTAGE2_RAIN_SYNC = 1u << 8,     // rp_rain_sync: без захвата куба окружения и запекания (карту дождя ждём)
    RSTAGE2_COMBINE = 1u << 9,       // rp_combine: сведения нет (прозрачное проходится без записи цвета)
    RSTAGE2_AO = 1u << 10,           // cb_ao: GTAO не считается, затенение = 1
    RSTAGE2_FOG = 1u << 11,          // cb_fog: объёмный туман не пересчитывается (остаётся последний)
    RSTAGE2_SKY = 1u << 12,          // cb_sky: небо и облака не рисуются
    RSTAGE2_COMBINE1 = 1u << 13,     // cb_combine1: свет и G-буфер не сводятся в HDR
    RSTAGE2_SCENE_COPY = 1u << 14,   // cb_scene_copy: снимок непрозрачного для воды не обновляется
    RSTAGE2_FORWARD = 1u << 15,      // cb_forward: прозрачное проходится без записи цвета
    RSTAGE2_TAA = 1u << 16,          // cb_taa: без TAA / DLSS
    RSTAGE2_BLOOM = 1u << 17,        // cb_bloom: bloom не считается, цель bloom чёрная
};
extern ECORE_API Flags32 ps_r_stage2;
inline bool r_stage2_on(u32 stage) { return !!ps_r_stage2.test(stage); }
extern ECORE_API float ps_r2_df_parallax_h; // r2-only
extern ECORE_API int ps_r_pom_quality; // net825
extern ECORE_API float ps_r_pom_scale, ps_r_pom_distance; // net825
extern ECORE_API float ps_r_pom_shadow; // net997
extern ECORE_API int ps_r_pom_all; // net1000
extern ECORE_API int ps_r_pom_depth; // net1003
extern ECORE_API int ps_r_pom_method; // net1015
extern ECORE_API float ps_r_pom_shadow_soft; // net1015
extern ECORE_API float ps_r_pom_lod_near, ps_r_pom_lod_mid, ps_r_pom_lod_band; // net1016
extern ECORE_API int ps_r_pom_tess; // net1017
extern ECORE_API int ps_r_gb_fwd; // net1062 (GB2)
extern ECORE_API int ps_r_gb_dbg; // net1063
extern ECORE_API float ps_r_gb_refl; // net1070
extern ECORE_API volatile int ps_r_gb_seen; // net1062
extern ECORE_API int ps_r_pom_tess_models; // net1042
extern ECORE_API int ps_r_pom_t_tess; // net1043
extern ECORE_API int ps_r_tess_phong, ps_r_tess_chars, ps_r_tess_trees; // net1044
extern ECORE_API int ps_r_tess_phong_static; // net1052
extern ECORE_API float ps_r_tess_phong_alpha, ps_r_tess_phong_dist, ps_r_tess_phong_max, ps_r_tess_phong_bend, ps_r_tess_phong_hard, ps_r_tess_phong_edge; // net1044; net1056
extern ECORE_API float ps_r_pom_t_tess_dist, ps_r_pom_t_tess_depth, ps_r_pom_t_tess_bias; // net1043
extern ECORE_API int ps_r_pom_tess_debug; // net1022
extern ECORE_API float ps_r_pom_tess_hmin, ps_r_pom_tess_gain, ps_r_pom_tess_maxm; // net1050; net1059
extern ECORE_API float ps_r_pom_tess_budget; // net1054 (T6)
extern ECORE_API float ps_r_pom_tess_fade; // net1024
extern ECORE_API int ps_r_pom_tess_filter; // net1024
extern ECORE_API float ps_r_pom_tess_pom_cut; // net1025
extern ECORE_API float ps_r_pom_tess_dist, ps_r_pom_tess_max, ps_r_pom_tess_edge; // net1017
extern ECORE_API float ps_r_pom_terrain, ps_r_pom_terrain_dist; // net1009
extern ECORE_API float ps_r_pom_t_ground, ps_r_pom_t_asphalt, ps_r_pom_t_stone, ps_r_pom_t_other; // net1010
extern ECORE_API float ps_r_pom_m_depth[8], ps_r_pom_m_shadow[8]; // net1013
extern ECORE_API float ps_r_pom_m_dist[8]; // net1017
extern ECORE_API int ps_r_pom_m_method[8]; // net1049
extern ECORE_API int ps_r_pom_auto; // net1049
extern ECORE_API float ps_r2_df_parallax_range; // r2-only
extern ECORE_API float ps_r2_gmaterial; // r2-only
extern ECORE_API float ps_r2_tonemap_middlegray; // r2-only
extern ECORE_API float ps_r2_tonemap_adaptation; // r2-only
extern ECORE_API float ps_r2_tonemap_low_lum; // r2-only
extern ECORE_API float ps_r2_tonemap_amount; // r2-only
extern ECORE_API float ps_r2_ls_bloom_kernel_scale; // r2-only	// gauss
extern ECORE_API float ps_r2_ls_bloom_kernel_g; // r2-only	// gauss
extern ECORE_API float ps_r2_ls_bloom_kernel_b; // r2-only	// bilinear
extern ECORE_API float ps_r2_ls_bloom_threshold; // r2-only
extern ECORE_API float ps_r2_ls_bloom_speed; // r2-only
extern ECORE_API float ps_r2_ls_dsm_kernel; // r2-only
extern ECORE_API float ps_r2_ls_psm_kernel; // r2-only
extern ECORE_API float ps_r2_ls_ssm_kernel; // r2-only
extern ECORE_API Fvector ps_r2_aa_barier; // r2-only
extern ECORE_API Fvector ps_r2_aa_weight; // r2-only
extern ECORE_API float ps_r2_aa_kernel; // r2-only
extern ECORE_API float ps_r2_mblur; // .5f
extern ECORE_API int ps_r2_GI_depth; // 1..5
extern ECORE_API int ps_r2_GI_photons; // 8..256
extern ECORE_API float ps_r2_GI_clip; // EPS
extern ECORE_API float ps_r2_GI_refl; // .9f
extern ECORE_API float ps_r2_ls_depth_scale; // 1.0f
extern ECORE_API float ps_r2_ls_depth_bias; // -0.0001f
extern ECORE_API float ps_r2_ls_squality; // 1.0f
extern ECORE_API float ps_r2_sun_near; // 10.0f
extern ECORE_API float ps_r2_sun_near_border; // 1.0f
extern ECORE_API float ps_r2_sun_far;
extern ECORE_API int ps_r2_sun_far_interval; // net337
extern ECORE_API int ps_r2_sun_details_cascades; // net512
extern ECORE_API int ps_r2_sun_proxy; // net379 (B3.2): каскады солнца по прокси level.b3: 0 - нет, 1 - дальний, 2 - все
extern ECORE_API int ps_r2_sun_cascade_interval; // net453
extern ECORE_API float ps_r2_sun_cascade_band; // net453
extern ECORE_API int ps_r2_sun_cascade_debug; // net453
extern ECORE_API int ps_r2_sun_portals; // net456
extern ECORE_API float ps_dg_contact, ps_dg_contact_len, ps_dg_contact_dist, ps_dg_contact_thick; // net465
extern ECORE_API float ps_r2_sun_far_cache_move;
extern ECORE_API float ps_r2_sun_far_cache_turn;
extern ECORE_API int ps_r2_sun_far_split; // net339
extern ECORE_API int ps_r2_sun_far_cover; // net342
extern ECORE_API int ps_r__gpu_passes; // net347
extern ECORE_API string64 ps_r__step; // net355
extern ECORE_API string64 ps_r__step_pair; // net428
extern ECORE_API float dg_mip_bias_extra; // net445: общий (R4/GL - всегда 0)
extern ECORE_API int ps_dg_luminance; // net434
extern ECORE_API int ps_dg_taa; // net437
extern ECORE_API float ps_dg_taa_blend; // net437
extern ECORE_API int ps_dg_taa_debug; // net437
extern ECORE_API float ps_dg_taa_reactive; // net442
extern ECORE_API int ps_dg_taa_jitter; // net457
extern ECORE_API int ps_dg_taa_velocity; // net457
extern ECORE_API int ps_dg_taa_pass; // net457
extern ECORE_API int ps_dg_gbuffer; // net467
extern ECORE_API int ps_dg_gbuffer_depth; // net468
extern ECORE_API int ps_dg_tree_inst; // net471
extern ECORE_API int ps_dg_vg; // net1085
extern ECORE_API float ps_dg_vg_px; // net1087
extern ECORE_API int ps_dg_vg_mem; // net1095 (VG5)
extern ECORE_API int ps_dg_vg_pages;
extern ECORE_API int ps_dg_vg_log;
extern ECORE_API int ps_dg_gi; // net1098 (GI G1)
extern ECORE_API int ps_dg_gi_cascades;
extern ECORE_API float ps_dg_gi_voxel;
extern ECORE_API int ps_dg_gi_scratch;
extern ECORE_API int ps_dg_gi_debug; // net1099
extern ECORE_API int ps_dg_gi_view; // net1101
extern ECORE_API float ps_dg_gi_albedo; // net1105
extern ECORE_API int ps_dg_gi_diffuse; // net1106
extern ECORE_API int ps_dg_gi_spec; // net1107
extern ECORE_API float ps_dg_gi_spec_scale; // net1107
extern ECORE_API float ps_dg_gi_diffuse_scale; // net1106
extern ECORE_API int ps_dg_gi_light_split; // net1121
extern ECORE_API int ps_dg_gd; // net882
extern ECORE_API int ps_dg_gd_sun; // net896
extern ECORE_API int ps_dg_gd_trees; // net899
extern ECORE_API int ps_dg_gd_hiz; // net904
extern ECORE_API int ps_dg_gd_lights; // net908
extern ECORE_API int ps_dg_gd_hiz_dbg; // net905
extern ECORE_API int ps_dg_exposure, ps_dg_tonemap; // net472
extern ECORE_API int ps_dg_adapt; // net473
extern ECORE_API int ps_dg_pbr; // net475
extern ECORE_API float ps_dg_pbr_rough0, ps_dg_pbr_rough1, ps_dg_pbr_spec; // net475
extern ECORE_API float ps_dg_pbr_metal, ps_dg_pbr_metal_diffuse, ps_dg_pbr_env; // net476, net477
extern ECORE_API int ps_dg_pbr_ref; // net606
extern ECORE_API int ps_dg_light_debug; // net607
extern ECORE_API float ps_dg_ambient_lod; // net608
extern ECORE_API float ps_dg_ssr, ps_dg_ssr_rough, ps_dg_ssr_dist, ps_dg_ssr_thick; // net478
extern ECORE_API int ps_dg_ssr_steps; // net478
extern ECORE_API int ps_dg_ssr_debug; // net479
extern ECORE_API float ps_dg_ssr_gloss; // net481
extern ECORE_API float ps_dg_ssr_wet, ps_dg_ssr_wet_boost; // net482, net483
extern ECORE_API float ps_dg_ssr_glossy; // net603
extern ECORE_API int ps_dg_ssr_hiz; // net604
extern ECORE_API float ps_dg_sun_soft; // net605
extern ECORE_API int ps_dg_foliage; // net484
extern ECORE_API float ps_dg_foliage_wrap, ps_dg_foliage_trans, ps_dg_foliage_spec, ps_dg_foliage_rough,
    ps_dg_foliage_diffuse, ps_dg_foliage_ao; // net484; net1158
extern ECORE_API int ps_dg_alpha_smooth; // net485
extern ECORE_API float ps_dg_alpha_ref; // net485
extern ECORE_API int ps_dg_skin; // net486
extern ECORE_API float ps_dg_skin_wrap, ps_dg_skin_rough, ps_dg_skin_spec, ps_dg_skin_scatter; // net486, net489
extern ECORE_API int ps_dg_fog; // net491
extern ECORE_API float ps_dg_taa_clip, ps_dg_taa_antiflicker; // net494
extern ECORE_API int ps_dg_taa_unjitter; // net499
extern ECORE_API float ps_dg_fog_density, ps_dg_fog_height, ps_dg_fog_aniso, ps_dg_fog_sun, ps_dg_fog_ambient,
    ps_dg_fog_far, ps_dg_fog_strength, ps_dg_fog_blend; // net491, net498
extern ECORE_API float ps_dg_fog_aerial; // net639
extern ECORE_API float ps_dg_fog_aerial_sat, ps_dg_dew, ps_dg_dew_time; // net640
extern ECORE_API float ps_dg_sky_land; // net641
extern ECORE_API float ps_dg_fog_mist, ps_dg_fog_mist_height, ps_dg_fog_mist_light; // net643, net649
extern ECORE_API float ps_dg_motes, ps_dg_motes_cell, ps_dg_motes_density, ps_dg_motes_dist, ps_dg_motes_size,
    ps_dg_motes_contrast; // net644
extern ECORE_API float ps_dg_motes_motion, ps_dg_motes_cap; // net646
extern ECORE_API float ps_dg_motes_min; // net894
extern ECORE_API float ps_dg_motes_sun, ps_dg_motes_sun_dist; // net719
extern ECORE_API float ps_dg_splash, ps_dg_splash_rate, ps_dg_splash_dist, ps_dg_splash_size; // net721
extern ECORE_API int ps_dg_splash_debug; // net721
extern ECORE_API float ps_dg_impact; // net723
extern ECORE_API int ps_dg_particles_test; // net726
extern ECORE_API float ps_dg_particles_wind, ps_dg_particles_fields; // net727
extern ECORE_API float ps_dg_particles_haze; // net730
extern ECORE_API float ps_dg_rain_drops, ps_dg_rain_drop_size; // net734
extern ECORE_API float ps_dg_rain_drips; // net735
extern ECORE_API int ps_dg_sky_land_debug;
extern ECORE_API float ps_dg_fog_noise, ps_dg_fog_noise_size, ps_dg_fog_wind; // net501
extern ECORE_API float ps_dg_fog_move; // net737
extern ECORE_API int ps_dg_fog_ground; // net513
extern ECORE_API float ps_dg_fog_base;
extern ECORE_API float ps_dg_fog_tint, ps_dg_fog_weather; // net514
extern ECORE_API float ps_dg_fog_lights; // net515
extern ECORE_API int ps_dg_fog_lights_pick; // net524
extern ECORE_API float ps_dg_fog_spot_boost; // net525
extern ECORE_API int ps_dg_fog_light_shadows; // net526
extern ECORE_API float ps_dg_fog_lights_fade; // net535
extern ECORE_API float ps_dg_fog_dust, ps_dg_fog_dust_time; // net544
extern ECORE_API float ps_dg_fog_rain; // net525
extern ECORE_API int ps_dg_fog_lights_skip_vol; // net524
extern ECORE_API int ps_dg_fog_old_shafts; // net516
extern ECORE_API int ps_dg_fog_res; // net517
extern ECORE_API float ps_dg_fog_indoor_dust, ps_dg_fog_indoor_ambient; // net521
extern ECORE_API float ps_dg_fog_iso; // net522
extern ECORE_API int ps_dg_fog_indoor_map; // net523
extern ECORE_API int ps_dg_fog_debug; // net518
extern ECORE_API bool g_dg_fog_ready; // net491
extern ECORE_API float ps_dg_sky_mix, ps_dg_sky_scale, ps_dg_sky_haze; // net537
extern ECORE_API float ps_dg_sky_tone; // net542
extern ECORE_API float ps_dg_sky_glow; // net543
extern ECORE_API float ps_dg_sky_ambient; // net546
extern ECORE_API float ps_dg_clouds, ps_dg_clouds_cover, ps_dg_clouds_type, ps_dg_clouds_density; // net549
extern ECORE_API float ps_dg_clouds_bottom, ps_dg_clouds_thick, ps_dg_clouds_wind, ps_dg_clouds_ambient, ps_dg_clouds_haze;
extern ECORE_API int ps_dg_clouds_steps, ps_dg_clouds_res, ps_dg_async_clouds; // net1116
extern ECORE_API float ps_dg_clouds_sun; // net550
extern ECORE_API float ps_dg_clouds_floor, ps_dg_clouds_tone; // mm15: свет облаков под сплошной облачностью
extern ECORE_API float ps_dg_clouds_day, ps_dg_clouds_under; // mm15: свет дня под облачностью
extern ECORE_API float ps_dg_clouds_shadow, ps_dg_clouds_shadow_size, g_dg_cshadow[12]; // net558
extern ECORE_API int ps_dg_clouds_env; // net560
extern ECORE_API float ps_dg_clouds_scale, ps_dg_clouds_detail, ps_dg_clouds_erosion; // net561
extern ECORE_API float ps_dg_clouds_sharp, ps_dg_clouds_vary; // net562, net563
extern ECORE_API float ps_dg_cirrus, ps_dg_cirrus_height, ps_dg_cirrus_depth, ps_dg_cirrus_scale, ps_dg_cirrus_wind,
    ps_dg_cirrus_dir; // net565
extern ECORE_API float ps_dg_clouds_temporal; // net566
extern ECORE_API int ps_dg_clouds_checker; // net578
extern ECORE_API float ps_dg_clouds_cache; // net587
extern ECORE_API int ps_r3_rain_dynamic; // net596
extern ECORE_API float ps_dg_rain_cover; // net596
extern ECORE_API float ps_dg_rain_hemi, ps_dg_rain_hemi_width; // net613
extern ECORE_API float ps_dg_wet_time, ps_dg_puddles, ps_dg_puddle_size; // net614
extern ECORE_API float ps_dg_puddle_low, ps_dg_puddle_low_radius, ps_dg_puddle_low_depth, ps_dg_flow; // net1053
extern ECORE_API float ps_dg_puddle_fill; // net1371
extern ECORE_API float ps_dg_wet_relief, ps_dg_wet_relief_streaks; // net1026
extern ECORE_API float ps_dg_wet_rough; // net1030
extern ECORE_API float ps_dg_cavity; // net1033
extern ECORE_API float ps_dg_wet_film; // net1034
extern ECORE_API int ps_dg_skylight; // net1034
extern ECORE_API float ps_dg_skylight_dome, ps_dg_skylight_fog; // net1035
extern ECORE_API float ps_dg_skylight_refl, ps_dg_skylight_light; // net1037
extern ECORE_API float ps_dg_skylight_v[8][6]; // net1034/1037
extern ECORE_API float ps_dg_skyw[8][3], ps_dg_fogw[8][5]; // net1038
extern ECORE_API int ps_dg_rain_water; // net617
extern ECORE_API int ps_dg_rain_debug; // net619
extern ECORE_API float ps_dg_ssgi, ps_dg_ssgi_radius, ps_dg_ssgi_thick; // net630
extern ECORE_API int ps_dg_ssgi_rays, ps_dg_ssgi_steps, ps_dg_ssgi_debug;
extern ECORE_API int ps_dg_ssgi_half; // net634
extern ECORE_API float ps_dg_probe, ps_dg_probe_albedo, ps_dg_probe_sky; // net632
extern ECORE_API int ps_dg_probe_budget, ps_dg_probe_debug;
extern ECORE_API float ps_dg_probe_lights; // net633
extern ECORE_API float ps_dg_probe_fade; // net636
extern ECORE_API int ps_dg_albedo_learn, ps_dg_albedo_samples, ps_dg_albedo_debug; // net685
extern ECORE_API float ps_dg_albedo_gain; // net685
extern ECORE_API float ps_dg_rcube; // net686
extern ECORE_API int ps_dg_probe_vis; // net689
extern ECORE_API int ps_dg_light_dump; // net693
extern ECORE_API int ps_dg_capture_test; // net694
extern ECORE_API int ps_dg_fp4; // net939
extern ECORE_API int ps_dg_fp4_dump; // net939
extern ECORE_API float ps_dg_fp4_band; // net946
extern ECORE_API int ps_dg_horizon; // net954
extern ECORE_API int ps_dg_rcube_capture; // net695
extern ECORE_API int ps_dg_rcube_gpu; // net699
extern ECORE_API float ps_dg_terrain_hblend, ps_dg_terrain_hblend_depth; // net705
extern ECORE_API float ps_dg_terrain_hmap, ps_dg_terrain_seams_wet, ps_dg_terrain_seams_level; // net1011
extern ECORE_API int ps_dg_terrain_debug;
extern ECORE_API float ps_dg_terrain_slope; // net707
extern ECORE_API float ps_dg_terrain_far, ps_dg_terrain_far_start, ps_dg_terrain_far_length,
    ps_dg_terrain_far_scale; // net909
extern ECORE_API float ps_dg_interior; // net706
extern ECORE_API int ps_dg_interior_debug;
extern ECORE_API float ps_dg_interior_lights, ps_dg_interior_glow; // net708
extern ECORE_API float ps_dg_interior_wall, ps_dg_interior_floor, ps_dg_interior_ceil, ps_dg_interior_depth; // net710
extern ECORE_API float ps_dg_interior_curtains, ps_dg_interior_furniture; // net712
extern ECORE_API float ps_dg_lens, ps_dg_lens_depth, ps_dg_lens_gauge_depth; // net714
extern ECORE_API int ps_dg_lens_debug;
extern ECORE_API int ps_dg_rcube_budget, ps_dg_rcube_debug; // net686
extern ECORE_API float ps_dg_curtain, ps_dg_curtain_dist; // net624
extern ECORE_API int ps_dg_curtain_steps;
extern ECORE_API float ps_dg_clouds_pattern, ps_dg_clouds_pattern_scale; // net588
extern ECORE_API int ps_dg_clouds_manual; // net585
extern ECORE_API float ps_dg_dlss_sky; // net586
extern ECORE_API float ps_dg_clouds_shafts; // net581
extern ECORE_API float ps_dg_epi, ps_dg_epi_dist, ps_dg_epi_sky; // net583
extern ECORE_API float ps_dg_epi_high; // net610
extern ECORE_API float ps_dg_epi_contrast; // net592
extern ECORE_API int ps_dg_epi_slices, ps_dg_epi_samples, ps_dg_epi_steps;
extern ECORE_API bool g_dg_epi_ready;
extern ECORE_API bool g_dg_plight_ready; // net718
extern ECORE_API float ps_dg_particle_light, ps_dg_particle_light_gain;
extern ECORE_API int ps_dg_particle_light_debug;
extern ECORE_API float ps_dg_cirrus_veil, ps_dg_cirrocumulus, ps_dg_halo; // net570
extern ECORE_API float g_dg_bolt[5], ps_dg_clouds_flash, ps_dg_clouds_flash_rate, ps_dg_clouds_flash_radius; // net575
extern ECORE_API float ps_dg_clouds_storm, ps_dg_clouds_storm_top, ps_dg_clouds_nimbo, ps_dg_clouds_rainshafts; // net571
extern ECORE_API float ps_dg_alto, ps_dg_alto_height, ps_dg_alto_thick, ps_dg_alto_type, ps_dg_alto_density,
    ps_dg_alto_scale, ps_dg_alto_wind; // net569
extern ECORE_API float ps_dg_moon_bright, ps_dg_moon_size; // net556
extern ECORE_API float ps_dg_sky_night, ps_dg_stars; // net557
extern ECORE_API bool g_dg_stars_ready;
extern ECORE_API float g_dg_star_lines[2];
extern ECORE_API int ps_dg_stars_lines;
extern ECORE_API float g_dg_clouds[4];
extern ECORE_API float g_dg_clouds2[4]; // net588
extern ECORE_API bool g_dg_sky_ready; // net537
extern ECORE_API float g_dg_sky[8]; // net537
extern ECORE_API float ps_dg_ssr_water; // net480
extern ECORE_API float ps_dg_water, ps_dg_water_turbidity, ps_dg_water_refract, ps_dg_water_caustics,
    ps_dg_water_surface; // net666
extern ECORE_API int ps_dg_water_debug; // net666
extern ECORE_API int ps_dg_portal_dbg; // net683
extern ECORE_API float ps_dg_light_shadow_dist, ps_dg_light_shadow_screen; // net669
extern ECORE_API Fvector ps_dg_water_absorb, ps_dg_water_color; // net666
extern ECORE_API float ps_dg_water_algae, ps_dg_water_weeds, ps_dg_water_algae_size; // net667
extern ECORE_API float ps_dg_adapt_bright, ps_dg_adapt_dark; // net473
extern ECORE_API float ps_dg_exposure_low, ps_dg_exposure_high, ps_dg_exposure_key, ps_dg_tonemap_exposure; // net472
extern ECORE_API float ps_dg_exposure_max; // net553
extern ECORE_API int ps_dg_dlss; // net443
extern ECORE_API float ps_dg_render_scale; // net444
extern ECORE_API int ps_dg_dlss_preset; // net443
extern ECORE_API int ps_dg_dlss_jitter; // net443
extern ECORE_API int ps_dg_dlss_mode; // net445
extern ECORE_API float ps_dg_dlss_mip; // net959
extern ECORE_API bool dg_mip_bias_dlss; // net959
extern ECORE_API int ps_dg_gtao; // net448
extern ECORE_API float ps_dg_gtao_radius; // net448
extern ECORE_API float ps_dg_gtao_power; // net448
extern ECORE_API int ps_dg_gtao_quality; // net448
extern ECORE_API float ps_dg_gtao_blend; // net449
extern ECORE_API float ps_dg_gtao_spec; // net449
extern ECORE_API float ps_dg_gtao_bounce; // net449
// net776 (A3.2a, doc/architecture_plan.md): конвейер кадра модуля DG - 0 «классика» (картинка R4), 1 «новый» (DG).
// Пока - при создании рендера (перезапуск игры); мгновенно - A3.2b
extern ECORE_API int ps_r_pipeline;
extern ECORE_API int ps_r_pipeline_active; // net778: конвейер этой сессии (-1 - ещё не выбран)
extern ECORE_API int ps_r_pipeline_start;
extern ECORE_API int ps_r_compare_request; // net785
extern ECORE_API float ps_r_compare_split; // net785
extern ECORE_API int ps_r_keep_inactive; // net788 // net782: конвейер режима модуля (renderer_r4 - 0, renderer_dg - 1)
void dg_pipeline_apply(bool classic); // xrRender_console.cpp: корневые настройки dg_* - нейтральные / как у игрока
// net426: r__step_compare "А Б" (папки в captures) - и из рендера (r__step_pair, net428)
void r_step_compare_action(pcstr args);
// net435: то же, итог: true - differ 0, missing 0, broken 0
bool r_step_compare(pcstr args);
extern ECORE_API int ps_r__step_keep; // net435
extern ECORE_API int ps_r2_sun_old_mt; // net348
extern ECORE_API float ps_r2_sun_tsm_projection; // 0.2f
extern ECORE_API float ps_r2_sun_tsm_bias; // 0.0001f
extern ECORE_API float ps_r2_sun_depth_far_scale; // 1.00001f
extern ECORE_API float ps_r2_sun_depth_far_bias; // -0.0001f
extern ECORE_API float ps_r2_sun_depth_near_scale; // 1.00001f
extern ECORE_API float ps_r2_sun_depth_near_bias; // -0.0001f
extern ECORE_API float ps_r2_sun_lumscale; // 0.5f
extern ECORE_API float ps_r2_sun_lumscale_hemi; // 1.0f
extern ECORE_API float ps_r2_sun_lumscale_amb; // 1.0f
extern ECORE_API float ps_r2_zfill; // .1f

extern ECORE_API float ps_r2_dhemi_sky_scale; // 1.5f
extern ECORE_API float ps_r2_dhemi_light_scale; // 1.f
extern ECORE_API float ps_r2_dhemi_light_flow; // .1f
extern ECORE_API int ps_r2_dhemi_count; // 5
extern ECORE_API float ps_r2_slight_fade; // 1.f
extern ECORE_API int ps_r2_wait_sleep;
extern ECORE_API int ps_r2_occq_async; // net900
extern ECORE_API int ps_r2_wait_timeout;

//	x - min (0), y - focus (1.4), z - max (100)
extern ECORE_API Fvector3 ps_r2_dof;
extern ECORE_API float ps_r2_dof_sky; //	distance to sky
extern ECORE_API float ps_r2_dof_kernel_size; //	7.0f

extern ECORE_API float ps_r3_dyn_wet_surf_near; // 10.0f
extern ECORE_API float ps_r3_dyn_wet_surf_far; // 30.0f
extern ECORE_API int ps_r3_dyn_wet_surf_sm_res; // 256

enum
{
    R2FLAG_SUN = (1 << 0),
    R2FLAG_SUN_FOCUS = (1 << 1),
    R2FLAG_SUN_TSM = (1 << 2),
    R2FLAG_SUN_DETAILS = (1 << 3),
    R2FLAG_TONEMAP = (1 << 4),
    R2FLAG_AA = (1 << 5),
    R2FLAG_GI = (1 << 6),
    R2FLAG_FASTBLOOM = (1 << 7),
    R2FLAG_GLOBALMATERIAL = (1 << 8),
    R2FLAG_ZFILL = (1 << 9),
    R2FLAG_R1LIGHTS = (1 << 10),
    R2FLAG_SUN_IGNORE_PORTALS = (1 << 11),

    //	R2FLAG_SUN_STATIC			= (1<<12),

    R2FLAG_EXP_SPLIT_SCENE = (1 << 13),
    R2FLAG_EXP_DONT_TEST_UNSHADOWED = (1 << 14),
    R2FLAG_EXP_DONT_TEST_SHADOWED = (1 << 15),

    R2FLAG_USE_NVDBT = (1 << 16),
    R2FLAG_USE_NVSTENCIL = (1 << 17),

    R2FLAG_EXP_MT_CALC = (1 << 18),

    R2FLAG_SOFT_WATER = (1 << 19), //	Igor: need restart
    R2FLAG_SOFT_PARTICLES = (1 << 20), //	Igor: need restart
    R2FLAG_VOLUMETRIC_LIGHTS = (1 << 21),
    R2FLAG_STEEP_PARALLAX = (1 << 22),
    R2FLAG_DOF = (1 << 23),

    R1FLAG_DETAIL_TEXTURES = (1 << 24),

    R2FLAG_DETAIL_BUMP = (1 << 25),

    R3FLAG_DYN_WET_SURF = (1 << 26),
    R3FLAG_VOLUMETRIC_SMOKE = (1 << 27),

    // R3FLAG_MSAA					= (1<<28),
    R3FLAG_MSAA_HYBRID = (1 << 28),
    R3FLAG_MSAA_OPT = (1 << 29),
    R3FLAG_GBUFFER_OPT = (1 << 30),
    R3FLAG_USE_DX10_1 = (1 << 31),
    // R3FLAG_MSAA_ALPHATEST		= (1<<31),
};

enum
{
    R2FLAGEXT_SSAO_BLUR = (1 << 0),
    R2FLAGEXT_SSAO_OPT_DATA = (1 << 1),
    R2FLAGEXT_SSAO_HALF_DATA = (1 << 2),
    R2FLAGEXT_SSAO_HBAO = (1 << 3),
    R2FLAGEXT_SSAO_HDAO = (1 << 4),
    R2FLAGEXT_ENABLE_TESSELLATION = (1 << 5),
    R2FLAGEXT_WIREFRAME = (1 << 6),
    R_FLAGEXT_HOM_DEPTH_DRAW = (1 << 7),
    R2FLAGEXT_SUN_ZCULLING = (1 << 8),
    R2FLAGEXT_SUN_OLD = (1 << 9),
    R3FLAGEXT_SSR_HALF_DEPTH = (1 << 10),
    R3FLAGEXT_SSR_JITTER = (1 << 11),
    // Отладочные виды SDK. LIGHT_ONLY гасит альбедо, FLAT_NORMALS вдобавок
    // распрямляет нормали - по умолчанию второе выключено, потому что свет без
    // нормалей перестаёт лепить форму, а её и хотят видеть.
    R2FLAGEXT_LIGHT_ONLY = (1 << 12),
    R2FLAGEXT_FLAT_NORMALS = (1 << 13),
};

extern void xrRender_initconsole();
extern BOOL xrRender_test_hw();
} // namespace xray::render::RENDER_NAMESPACE
