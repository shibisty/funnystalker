// net994: расширенные настройки графики («Графика: все») - группы и что не показывать. Строки строятся сами: все
// включённые переменные консоли с префиксами ADV_PREFIXES (ui.cvar.list), вид поля - по типу (ui.cvar.info), подпись
// и описание - options_docs.js (генерируется из doc/console_commands.md). Моды правят этот файл: свои группы, префиксы.
export const ADV_PREFIXES = ['dg_', 'r_', 'r1_', 'r2_', 'r3_', 'r4_', 'rs_', 'texture_'];

// отладка, замеры, снимки, служебное - не настройки
export const ADV_HIDE = [/debug/, /census/, /dump/, /_test\b/, /^r__step/, /_step_/, /compare/, /stat/, /_log$/,
    /wireframe/, /_show/, /trace/, /_dbg/, /_print/, /^rs_editor/, /^r_pso_/, /^r_targets/, /^r_pipeline/,
    /^r_keep_inactive/, /_freeze/, /_lock/, /_pause/, /^r__gpu_passes/, /_benchmark/, /_capture/, /_profile/];

// группа - по первому совпавшему префиксу (порядок важен: частные раньше общих)
export const ADV_GROUPS = [
    { id: 'aa', label: 'Сглаживание и разрешение', p: ['dg_taa', 'dg_dlss', 'dg_render_scale', 'dg_alpha', 'r2_aa', 'r3_msaa', 'r__tf', 'r2_tf', 'texture_lod', 'r__supersample'] },
    { id: 'exp', label: 'Экспозиция и цвет', p: ['dg_exposure', 'dg_adapt', 'dg_tonemap', 'dg_luminance', 'r2_tonemap', 'r2_ls_bloom', 'dg_bloom', 'dg_halo', 'r2_exp'] },
    { id: 'mat', label: 'Материалы и поверхности', p: ['dg_pbr', 'dg_foliage', 'dg_skin', 'dg_albedo', 'dg_terrain', 'r_pom', 'r2_steep', 'r2_parallax', 'r2_gloss', 'dg_lens', 'dg_gbuffer', 'r3_gbuffer'] },
    { id: 'sun', label: 'Солнце и тени', p: ['r2_sun', 'dg_sun', 'dg_contact', 'r2_smap', 'r2_shadow', 'r2_soft', 'r2_slight', 'r__detail_spot', 'dg_gd_sun', 'dg_gd_lights', 'dg_light', 'r2_ls', 'r4_light'] },
    { id: 'gi', label: 'Непрямой свет и затенение', p: ['dg_ssgi', 'dg_probe', 'dg_gtao', 'dg_ambient', 'r2_ssao', 'r2_gi', 'r2_dhemi', 'dg_rcube'] },
    { id: 'refl', label: 'Отражения', p: ['dg_ssr'] },
    { id: 'sky', label: 'Небо, облака, звёзды', p: ['dg_sky', 'dg_clouds', 'dg_cirr', 'dg_alto', 'dg_moon', 'dg_stars'] },
    { id: 'fog', label: 'Туман и лучи', p: ['dg_fog', 'dg_epi', 'dg_motes', 'r2_volumetric', 'r3_volumetric', 'r3_fog', 'r2_sun_shafts'] },
    { id: 'water', label: 'Вода, дождь, лужи', p: ['dg_water', 'dg_rain', 'dg_splash', 'dg_puddle', 'dg_wet', 'dg_dew', 'r3_dynamic', 'r3_water', 'r3_rain'] },
    { id: 'veg', label: 'Трава и деревья', p: ['r__detail', 'r2_detail', 'rs_detail', 'dg_tree', 'dg_grass', 'dg_wind'] },
    { id: 'far', label: 'Дальность и упрощение', p: ['rs_vis', 'rs_far', 'r__lod', 'r__geometry', 'dg_horizon', 'dg_fp', 'dg_far', 'r__ssa', 'r2_ssa', 'r__dtex'] },
    { id: 'fx', label: 'Частицы и эффекты', p: ['dg_particle', 'dg_dust', 'dg_impact', 'dg_curtain', 'r2_dof', 'r2_mblur', 'r__actor'] },
    { id: 'interior', label: 'Окна и интерьеры', p: ['dg_interior'] },
    { id: 'perf', label: 'Производительность', p: ['dg_gd', 'r__gpu', 'dg_resources', 'r__tex', 'r2_mt', 'r2_wait', 'r2_zfill', 'r2_occq', 'rs_hom', 'r2_allow', 'r3_minmax', 'r3_use', 'r4_enable', 'r__clear'] },
    { id: 'screen', label: 'Экран', p: ['rs_'] },
    { id: 'other', label: 'Прочее', p: [''] },
];
