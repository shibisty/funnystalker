# Расхождения R4/DG — опись к слиянию в один модуль

Сгенерировано `tools/deps/dg_blocks.py` (net775, A3.1 `architecture_plan.md`): каждый блок
`#if XR_RENDER_DG` в общем коде (`Layers/xrRender`, `xrRender_R2`, `xrRenderDX11`, `xrRenderPC_R4`).
Цель A3.2: R4 и DG — одна DLL, «классика» и «новый» — конвейеры кадра; класс говорит, что станет с блоком.

| Класс | Что делаем | Блоков |
|---|---|---:|
| R | ресурсный слой (Diligent-обёртки, устройство) — общий, всегда включён | 18 |
| D | объявления, включения, функции целиком — компилируются всегда | 43 |
| O | настройки и консоль `ps_dg_*` — всегда в модуле, действуют в конвейере «новый» | 5 |
| G | уже под проверкой при работе — к исходной опции добавить «конвейер = новый» | 65 |
| S | шейдеры — свой набор у каждого конвейера (путь `dg`/`r3`, опции сборки) | 15 |
| T | цели кадра — свои у конвейера | 4 |
| U | безусловное отличие — нужна явная проверка конвейера (разобрать руками) | 7 |

Всего блоков: 157.

## Выводы разбора (12.10)

1. **Ресурсный слой уже общий.** Обёртки Diligent (буферы, текстуры, цели, 3D-жидкость, устройство — класс R)
   не меняют картинку: в объединённом модуле включены всегда, и классика рисует из тех же объектов.
2. **Почти всё новое уже включается при работе** (класс G): `o.dg_gbuffer`, `o.dg_gtao`, `dg_scaled()`,
   `taa().on`, `ps_dg_*`. Конвейер «классика» = эти опции выключены: одна точка — вычисление опций в
   `CRender::create`/`reset` (`r2.cpp`): `o.dg_* = ... && pipeline == new`, `m_taa.on`, масштаб сцены, экспозиция
   (`ps_dg_luminance`), туман, облака, зонды — через одну функцию `pipeline_new()`.
3. **Безусловных отличий — 7** (класс U): MSAA (DG выключает), размер карты дождя, мокрость вместо силы дождя
   (два места), проекция HUD без дрожания, карта травы вдали при загрузке. Каждое — явная проверка конвейера.
4. **Главное — шейдеры** (класс S): у DG свой каталог `gamedata/shaders/dg` и кэш (`getShaderPath`, `r4_shaders.cpp`),
   опция `DG_VELOCITY` всегда. Значит, элементы шейдеров (`Shader::E[]` у каждого визуала) — свои у конвейера:
   `Shader` держит наборы элементов на конвейер; неактивный набор собирается при первом переключении (или
   заранее по `r_keep_inactive`) и остаётся. Это ключевая правка A3.2: остальное — опции и проверки.
5. **Цели кадра** (класс T + опции) — свой `CRenderTarget` у конвейера: `Target` выбирается по конвейеру;
   цели неактивного держатся или отпускаются по `r_keep_inactive`.
6. Классы O и D (настройки, объявления, регистрация констант) — просто компилируются всегда.

## Блоки

| Файл:строка | Строк | else | Класс | Начало блока |
|---|---:|:-:|:-:|---|
| `xrRender/Blender_Recorder_R2.cpp:12` | 13 |  | D | namespace · { · class cl_dg_fog_mode : public R_constant_setup |
| `xrRender/Blender_Recorder_R2.cpp:234` | 40 |  | S | if (ref_constant F = ctable.get("s_dg_fog", ctable.dx9compatibility ? RC_dx11texture : u16(-1)); · F && F->type == RC_dx11texture) · { — сэмплер s_dg_fog - только если шейдер его объявил |
| `xrRender/Blender_Recorder_StandartBinding.cpp:43` | 22 |  | D | class cl_tree_wave_prev : public R_constant_setup · { · void setup(CBackend& cmd_list, R_constant* C) override |
| `xrRender/Blender_Recorder_StandartBinding.cpp:418` | 3 |  | D | r_Constant("wave_prev", &tree_binder_wave_prev); // net439 · r_Constant("wind_prev", &tree_binder_wind_prev); // net439 — регистрация констант wave_prev/wind_prev - безвредна без шейдеров DG |
| `xrRender/DetailManager.cpp:11` | 7 |  | D |  |
| `xrRender/DetailManager.cpp:280` | 24 |  | U | dg_grass_far_build(); // net459 · { · dg_ground_valid = false; — карта травы вдали строится при загрузке - строить только для конвейера «новый» (или по запросу при переключении) |
| `xrRender/DetailManager.cpp:346` | 9 |  | D | if (m_dg_grass_far._get()) · m_dg_grass_far->surface_set(nullptr); // net459 · m_dg_grass_far = nullptr; — освобождение - безвредно |
| `xrRender/DetailManager.cpp:652` | 3 |  | G | if (dg_gpu_drawing()) · return; // net508: трава с GPU - кэш и видимость на ЦП не нужны |
| `xrRender/DetailManager.cpp:687` | 425 |  | D | DgGrassFar dg_grass_far_params; · namespace · { — реализация травы DG целиком |
| `xrRender/DetailManager.h:53` | 8 |  | D | struct DgGrassFar · { · float su{}, ou{}, sv{}, ov{}; |
| `xrRender/DetailManager.h:172` | 20 |  | D | ref_texture m_dg_grass_far; · void dg_grass_far_build(); · float dg_ground_low{}; — поля |
| `xrRender/R_Backend.h:536` | 4 |  | D | ICF void RenderIndirectDG(ID3D11Buffer* args, u32 args_offset, ID3D11ShaderResourceView* vs_inst, · ID3D11ShaderResourceView* vs_base); |
| `xrRender/SkeletonX.cpp:67` | 10 |  | S | static shared_str s_w_prev("m_W_prev"); · if (R_constant* c = cmd_list.get_c(s_w_prev)._get()) · { — только если шейдер просит m_W_prev |
| `xrRender/SkeletonX.cpp:136` | 36 |  | S | static shared_str s_prev_array("sbones_prev_array"); · if (R_constant* prev = cmd_list.get_c(s_prev_array)._get()) · { — только если шейдер просит sbones_prev_array |
| `xrRender/blenders/Blender_BmmD_deferred.cpp:229` | 2 |  | S | C.r_dx11Texture("s_grass_far", "$user$grass_far"); // net459 (G2): трава в цвете земли — текстура в сборке шейдера |
| `xrRender/blenders/blender_combine.cpp:176` | 2 |  | S | C.r_dx11Texture("s_dg_fog", "$user$dg_fog"); // net491: объёмный туман (3D) — текстура в сборке шейдера |
| `xrRender/blenders/dx11RainBlender.cpp:85` | 5 |  | G | if (RImplementation.o.dg_gbuffer) · C.r_ColorWriteEnable(true, true, false, false); |
| `xrRender/blenders/dx11RainBlender.cpp:214` | 3 |  | G | if (RImplementation.o.dg_gbuffer) // net482: как выше · C.r_ColorWriteEnable(true, true, false, false); |
| `xrRender/blenders/uber_deffer.cpp:8` | 113 |  | D | struct DgSurfaceClass · { · xr_string name, define; |
| `xrRender/blenders/uber_deffer.cpp:224` | 22 |  | G | const DgSurfaceClass* dg_cls = RImplementation.o.dg_gbuffer ? dg_surface_class(fname, _vspec) : nullptr; · const bool dg_skin = dg_cls && dg_cls->define == "DG_ |
| `xrRender/blenders/uber_deffer.cpp:254` | 7 |  | G | if (dg_cls) // net489, net703: класс поверхности · { · RImplementation.addShaderOption(dg_cls->define.c_str(), "1"); — dg_cls есть только при o.dg_gbuffer |
| `xrRender/blenders/uber_deffer.cpp:321` | 13 |  | G | if (dg_cls) // net703: любой класс поверхности · { · RImplementation.addShaderOption(dg_cls->define.c_str(), "1"); — dg_cls есть только при o.dg_gbuffer |
| `xrRender/blenders/uber_deffer.cpp:357` | 31 |  | G | if (dg_cls && dg_cls->define == "DG_SURF_WINDOW") · { · string_path glass, fn; — dg_cls есть только при o.dg_gbuffer |
| `xrRender/dxRainRender.cpp:64` | 5 |  | G | if (RImplementation.o.dg_gbuffer && ps_dg_rain_drops > 0.f && ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF)) · return; |
| `xrRender/dxThunderboltRender.cpp:7` | 2 |  | D |  |
| `xrRender/dxThunderboltRender.cpp:41` | 15 |  | G | if (g_dg_clouds[0] > 0.f) · { · const float t = dg::cloud_shadow_at(owner.lightning_center.x, owner.lightning_center.z); |
| `xrRender/light.cpp:374` | 17 |  | G | if (shadow && ps_dg_light_shadow_dist > 0.f && !flags.bHudMode) · { · const Fvector& cam = RHost().View().vCameraPosition; |
| `xrRender/r__dsgraph_build.cpp:824` | 21 |  | G | if ((ps_dg_portal_dbg & 4) && o.is_main_pass) · { · string512 list{}; |
| `xrRender/r__dsgraph_render.cpp:57` | 59 |  | D | static bool dg_is_tree(const dxRender_Visual* v) · { · return v && (v->Type == MT_TREE_ST \|\| v->Type == MT_TREE_PM); |
| `xrRender/r__dsgraph_render.cpp:165` | 4 |  | G | if (ps_dg_tree_inst && !items.empty() && dg_is_tree(items.front().pVisual)) · dg_render_trees(cmd_list, items, o.phase == CRender::PHASE_SMAP); // net471 · else |
| `xrRender/r__dsgraph_render.cpp:217` | 2 |  | S | RImplementation.dg_object_prev(cmd_list, item.pVisual, item.pObject); // net441 — ставит m_W_prev, если шейдер просит |
| `xrRender/r__dsgraph_render.cpp:288` | 4 |  | U | RImplementation.dg_hud_project(prj_new); · cmd_list.dg_hud = true; — проекция HUD без дрожания TAA - проверять конвейер (или taa().on) |
| `xrRender/r__dsgraph_render.cpp:305` | 2 |  | U | cmd_list.dg_hud = false; // net447 — пара к :288 |
| `xrRender/r__dsgraph_render.cpp:343` | 2 |  | S | RImplementation.dg_object_prev(dsgraph.cmd_list, item.second.pVisual, item.second.pObject); // net441 — ставит m_W_prev, если шейдер просит |
| `xrRender/r__dsgraph_render.cpp:445` | 3 |  | G | if (RImplementation.dg_scaled()) · zb = RImplementation.Target->rt_MSAADepth; // net444: глубина сцены |
| `xrRender/r__sector_traversal.cpp:10` | 4 | да | G | static int portal_dbg() { return ps_dg_portal_dbg; } · static int portal_dbg() { return 0; } |
| `xrRender/xrRender_console.cpp:269` | 273 |  | O | int ps_dg_luminance = 2; // net434: экспозиция на Diligent - 0 нет, 1 всегда, 2 в кадре Б r__step_pair · int ps_dg_taa = 1; // net437: TAA на Diligent (дрожание |
| `xrRender/xrRender_console.cpp:1215` | 321 |  | O | CV.push_back(RenderCVar::I("dg_luminance", &ps_dg_luminance, 0, 2)); // net434 · CV.push_back(RenderCVar::I("dg_taa", &ps_dg_taa, 0, 1)); // net437 · CV.push_ba |
| `xrRender/xrRender_console.h:173` | 177 |  | O | extern ECORE_API int ps_dg_luminance; // net434 · extern ECORE_API int ps_dg_taa; // net437 · extern ECORE_API float ps_dg_taa_blend; // net437 |
| `xrRender_R2/r2.cpp:14` | 2 |  | D |  |
| `xrRender_R2/r2.cpp:124` | 429 |  | G | static class cl_dg_tonemap : public R_constant_setup · { · void setup(CBackend& cmd_list, R_constant* C) override |
| `xrRender_R2/r2.cpp:862` | 9 |  | U | if (o.msaa) · Msg("~ DG: r3_msaa %d ignored - DG uses TAA/DLSS instead of MSAA", ps_r3_msaa); · o.msaa = false; — MSAA выключается для DG - в классике MSAA остаётся: проверять конвейер |
| `xrRender_R2/r2.cpp:881` | 4 | да | G | dg_gtao_options(); // net448 · o.dg_gtao = 0; |
| `xrRender_R2/r2.cpp:913` | 8 | да | G | o.dg_gbuffer = ps_dg_gbuffer != 0 && !o.msaa; · if (o.dg_gbuffer) · o.gbuffer_opt = true; |
| `xrRender_R2/r2.cpp:967` | 49 |  | D | Resources->RegisterConstantSetup("dg_gtao_params", &binder_dg_gtao_params); // net449 · Resources->RegisterConstantSetup("dg_tonemap", &binder_dg_tonemap); // n — регистрация установщиков констант - безвредна |
| `xrRender_R2/r2.cpp:1040` | 4 | да | G | FluidManager.SetScreenSize(dg_render_w(), dg_render_h()); · FluidManager.SetScreenSize(RHost().Frame().dwWidth, RHost().Frame().dwHeight); — dg_render_w/h = полный размер, когда сцена не масштабирована |
| `xrRender_R2/r2.cpp:1156` | 13 |  | G | void CRender::dg_gtao_options() · { · o.dg_gtao = o.msaa ? 0 : u32(std::clamp(ps_dg_gtao, 0, 2)); |
| `xrRender_R2/r2.cpp:1177` | 2 |  | G | dg_gtao_options(); // net448: dg_gtao меняется через vid_restart (цели и шейдеры сборки - заново) — опции GTAO из ps_dg_gtao |
| `xrRender_R2/r2.cpp:1194` | 4 | да | G | FluidManager.SetScreenSize(dg_render_w(), dg_render_h()); · FluidManager.SetScreenSize(RHost().Frame().dwWidth, RHost().Frame().dwHeight); — как :1040 |
| `xrRender_R2/r2.cpp:1415` | 2 |  | G | dg_dust_add(P, s, u16(T->material)); // net544: попадание по стене - облако пыли в туман — внутри - ps_dg_fog_dust/ps_dg_fog |
| `xrRender_R2/r2.cpp:1420` | 562 |  | G | bool CRender::impact_particles(const Fvector& P, const Fvector& axis, float s, u16 material) · { · if (ps_dg_impact <= 0.f \|\| !o.dg_gbuffer) |
| `xrRender_R2/r2.cpp:1984` | 80 |  | G | void CRender::dg_dust_add(const Fvector& P, float s, u16 material) · { · if (ps_dg_fog_dust <= 0.f \|\| !ps_dg_fog) |
| `xrRender_R2/r2.h:126` | 6 |  | O | extern float g_dg_wet, g_dg_puddle, g_dg_rain_now; // net614: r3_R_rain.cpp · extern float g_dg_dew, g_dg_frost, g_dg_dew_base; // net640: роса (0..1), иней (0. |
| `xrRender_R2/r2.h:146` | 2 |  | D | ref_shader dg_sorted_smap; // net617: элемент глубины для воды и стёкол в карте дождя (освобождается в level_Unload) — поле |
| `xrRender_R2/r2.h:514` | 5 | да | S | pcstr getShaderPath() override { return "dg\\"; } · pcstr getShaderPath() override { return "r3\\"; } |
| `xrRender_R2/r2.h:675` | 118 |  | D | struct taa_frame · { · bool on{}; // дрожание этого кадра стоит, проход ждут |
| `xrRender_R2/r2.h:829` | 3 |  | D | void dg_capture(); // net694: окружение E4.0 - захват граней куба G-буфера (проба); net695 - рабочий (E4.1) · bool dg_capture_face(const Fvector& at, int face,  — объявления |
| `xrRender_R2/r2_R_calculate.cpp:173` | 4 |  | G | taa_begin(); — taa_begin - по m_taa.on |
| `xrRender_R2/r2_R_lights.cpp:2` | 2 |  | D |  |
| `xrRender_R2/r2_R_lights.cpp:73` | 27 |  | G | void light_dump(const light_Package& LP) · { · if (ps_dg_light_dump <= 0) |
| `xrRender_R2/r2_R_lights.cpp:105` | 2 |  | G | light_dump(LP); // net693 — по ps_dg_light_dump |
| `xrRender_R2/r2_R_lights.cpp:382` | 23 |  | G | if (ps_dg_fog && ps_dg_fog_light_shadows && !m_dg_fog_lsm_want.empty()) · { · bool copied = false; |
| `xrRender_R2/r2_R_render.cpp:11` | 2 |  | D |  |
| `xrRender_R2/r2_R_render.cpp:243` | 4 | да | G | return o.dg_gbuffer && ps_dg_gbuffer_depth != 0; · return false; |
| `xrRender_R2/r2_R_render.cpp:254` | 21 |  | G | const auto& view = RHost().View(); · dg::LinearDepthInputs in; · in.depth = Target->rt_MSAADepth->pSurface; — вызывается при o.dg_gbuffer && ps_dg_gbuffer_depth (:243) |
| `xrRender_R2/r2_R_render.cpp:325` | 4 |  | G | taa_begin(); — taa_begin - по m_taa.on |
| `xrRender_R2/r2_R_render.cpp:501` | 159 |  | G | { · light_Package& LP = Lights.package; · const Fvector& cam = RHost().View().vCameraPosition; |
| `xrRender_R2/r2_R_render.cpp:737` | 200 |  | D | namespace · { · struct DgCaptureRT |
| `xrRender_R2/r2_R_render.cpp:943` | 2 |  | G | dg_capture(); // net694 — захват зондов - по ps_dg_probe |
| `xrRender_R2/r2_R_render.cpp:1004` | 3 |  | G | Target->dg_fog_dispatch(); — туман - по ps_dg_fog |
| `xrRender_R2/r2_R_render.cpp:1139` | 9 |  | G | dg_scene_frame(true); // net444: сцена - в своём разрешении (до растяжки в phase_combine) · if (Details && !RHost().MainMenuActiveOrLevelNotExist()) · { — по dg_scaled() |
| `xrRender_R2/r2_R_render.cpp:1150` | 3 |  | G | dg_scene_frame(false); // net444: на случай, если до растяжки не дошли · taa_end(); // net437: проекция без дрожания, прошлый кадр — по dg_scaled() и m_taa.on |
| `xrRender_R2/r2_R_render.cpp:1202` | 245 |  | G | void CRender::taa_begin() · { · if (m_taa.on) |
| `xrRender_R2/r2_loader.cpp:19` | 2 |  | D | void dg_probe_wait(); // net635: r4_rendertarget_phase_combine.cpp — объявление |
| `xrRender_R2/r2_loader.cpp:134` | 2 |  | D | r_rain.dg_sorted_smap.destroy(); // net617 — освобождение |
| `xrRender_R2/r2_loader.cpp:149` | 2 |  | D | dg_probe_wait(); // net635: лучи зондов в фоне - по статике уровня — ожидание фоновых лучей зондов - безвредно |
| `xrRender_R2/r2_rendertarget.cpp:25` | 6 | да | G |  — dg_render_w/h = полный размер без масштаба |
| `xrRender_R2/r2_rendertarget.cpp:220` | 5 |  | U | RImplementation.o.rain_smapsize = std::max<u32>(RImplementation.o.rain_smapsize, · u32(std::clamp(ps_r3_dyn_wet_surf_far * 20.f, 256.f, 2048.f))); — размер карты дождя увеличен для DG - в классике прежний: проверять конвейер |
| `xrRender_R2/r2_rendertarget.cpp:287` | 10 | да | G | RImplementation.dg_render_dims_update(); · const bool dg_scaled = RImplementation.dg_scaled(); · if (dg_scaled) |
| `xrRender_R2/r2_rendertarget.cpp:304` | 9 |  | T | if (options.dg_gbuffer) · { · rt_Position.create(r2_RT_P, w, h, D3DFMT_R32F, 1); |
| `xrRender_R2/r2_rendertarget.cpp:354` | 7 |  | T | if (!options.msaa) · rt_Velocity.create(r2_RT_velocity, w, h, D3DFMT_A16B16G16R16F, 1); · rt_dg_scene.create(r2_RT_dg_scene, w, h, D3DFMT_A8R8G8B8, 1); |
| `xrRender_R2/r2_rendertarget.cpp:471` | 6 | да | S | const bool dg_vol = !options.oldshadowcascades; · s_accum_direct_volumetric.create(dg_vol ? "accum_volumetric_sun_nomsaa_vol" : "accum_volumetric_sun_nomsaa");  — шейдер объёмного солнца - по конвейеру |
| `xrRender_R2/r2_rendertarget.cpp:482` | 5 | да | S | s_accum_direct_volumetric_minmax.create( · dg_vol ? "accum_volumetric_sun_nomsaa_minmax_vol" : "accum_volumetric_sun_nomsaa_minmax"); · s_accum_direct_volumetri — как :471 |
| `xrRender_R2/r2_rendertarget.cpp:646` | 4 |  | T | if (options.dg_gtao) · rt_ssao_temp.create(r2_RT_ssao_temp, DG_SCENE_W, DG_SCENE_H, D3DFMT_R16F); |
| `xrRender_R2/r2_rendertarget.cpp:699` | 10 |  | T | t_dg_fog.create("$user$dg_fog"); // net491: поверхность ставит проход тумана (phase_combine) · t_dg_epi.create("$user$dg_epi"); // net583: эпиполярные лучи (про |
| `xrRender_R2/r2_rendertarget.cpp:759` | 4 | да | G | if (!options.msaa && !RImplementation.dg_scaled()) // net444: сцена в своём разрешении - сборка 2 в rt_Generic · if (!options.msaa) |
| `xrRender_R2/r2_rendertarget.cpp:877` | 5 |  | G | if (ps_dg_fog && g_dg_fog_ready && !ps_dg_fog_old_shafts) · return false; |
| `xrRender_R2/r2_rendertarget_phase_luminance.cpp:3` | 2 |  | D |  |
| `xrRender_R2/r2_rendertarget_phase_luminance.cpp:54` | 28 |  | G | if (ps_dg_luminance == 1 \|\| (ps_dg_luminance == 2 && RImplementation.step_variant() == 1)) · { · dg::LuminanceTargets t; |
| `xrRender_R2/r3_R_rain.cpp:7` | 2 |  | D |  |
| `xrRender_R2/r3_R_rain.cpp:53` | 112 |  | O | float g_dg_wet = 0.f, g_dg_puddle = 0.f, g_dg_rain_now = 0.f; · float g_dg_dew = 0.f, g_dg_frost = 0.f, g_dg_dew_base = 0.f; // net640 · float g_dg_mist = 0.f;  |
| `xrRender_R2/r3_R_rain.cpp:167` | 24 |  | D | namespace · { · float dgp_frac(float x) { return x - std::floor(x); } |
| `xrRender_R2/r3_R_rain.cpp:195` | 11 | да | G | if (!out4) · return 0; · out4[0] = g_dg_wet; |
| `xrRender_R2/r3_R_rain.cpp:211` | 11 | да | G | if (ps_dg_wet_time <= 0.f \|\| ps_dg_puddles <= 0.f \|\| g_dg_puddle <= 0.f) · return 0.f; · const float s = std::max(ps_dg_puddle_size, 0.1f); |
| `xrRender_R2/r3_R_rain.cpp:228` | 7 |  | U | dg_wet_update(); · rain_factor = std::max(g_dg_wet, g_dg_puddle); // net614: после дождя - сохнет, проход мокрого идёт дальше · rain_factor = std::max(rain_fact — мокрость копится и сохнет (DG) вместо силы дождя - в классике прежний rain_factor: проверять конвейер |
| `xrRender_R2/r3_R_rain.cpp:469` | 10 |  | G | if (ps_r3_rain_dynamic == 0) · dsgraph.o.spatial_types = 0; · if (ps_dg_rain_water && dg_sorted_smap._get()) |
| `xrRender_R2/r3_R_rain.cpp:483` | 7 |  | G | if (dbg_log && ps_dg_rain_debug > 0) // net622: строка разбора - только при показе · DiagMsg("~ dg: rain smap: camera [%.1f %.1f %.1f], res %u, water elem %s (s |
| `xrRender_R2/r3_rendertarget_draw_rain.cpp:8` | 2 |  | U | fRainFactor = g_dg_wet; // net614: мокрость (копится и сохнет), не сила дождя — fRainFactor = мокрость DG - в классике сила дождя |
| `xrRender_R2/r3_rendertarget_draw_rain.cpp:91` | 3 |  | G | g_dg_rain_proj = xf_project; // net624: мир -> карта дождя (завеса капель в combine_1) · g_dg_rain_valid = true; |
| `xrRender_R2/r3_rendertarget_phase_scene.cpp:29` | 3 |  | G | if (RImplementation.o.dg_gbuffer) · RCache.ClearRT(rt_Normal, color); // net467: нормаль и hemi у неба - 0, как прежде в rt_Position |
| `xrRender_R2/r3_rendertarget_phase_scene.cpp:38` | 3 |  | G | if (RImplementation.dg_scaled()) · RCache.ClearZB(rt_MSAADepth, 1.0f, 0); // net444: у сцены своя глубина |
| `xrRender_R2/r3_rendertarget_phase_scene.cpp:58` | 4 |  | G | if (rt_Velocity._get()) · RCache.ClearRT(rt_Velocity, Fcolor{}); |
| `xrRender_R2/r3_rendertarget_phase_scene.cpp:99` | 7 |  | G | if (rt_Velocity._get()) · RCache.set_RT(rt_Velocity->pRT, RImplementation.o.gbuffer_opt && !RImplementation.o.dg_gbuffer ? 2 : 3); · if (RImplementation.o.dg_gb |
| `xrRender_R2/r3_rendertarget_phase_scene.cpp:121` | 3 |  | G | if (rt_Velocity._get()) · RCache.set_RT(nullptr, RImplementation.o.gbuffer_opt && !RImplementation.o.dg_gbuffer ? 2 : 3); // net439 |
| `xrRender_R2/render_phase_sun.cpp:539` | 6 |  | D | target->dg_sun_cascade = cascade_ind; // net453: для r2_sun_cascade_debug · target->dg_sun_next_ok = cascade_ind + 1 < R__NUM_SUN_CASCADES; · if (target->dg_sun — поля отладки каскадов - безвредно |
| `xrRenderDX11/3DFluid/dx113DFluidData.cpp:6` | 2 |  | D |  |
| `xrRenderDX11/3DFluid/dx113DFluidData.cpp:76` | 2 |  | R | xray::render::dg::wrap_texture(m_pRTTextures[rtIndex]); // net425: обёртка Diligent |
| `xrRenderDX11/3DFluid/dx113DFluidManager.cpp:7` | 2 |  | D |  |
| `xrRenderDX11/3DFluid/dx113DFluidManager.cpp:203` | 2 |  | R | xray::render::dg::wrap_texture(pRT); // net425: обёртка Diligent |
| `xrRenderDX11/3DFluid/dx113DFluidRenderer.cpp:7` | 2 |  | D |  |
| `xrRenderDX11/3DFluid/dx113DFluidRenderer.cpp:203` | 2 |  | R | xray::render::dg::wrap_texture(NoiseTexture); // net425: обёртка Diligent |
| `xrRenderDX11/3DFluid/dx113DFluidRenderer.cpp:262` | 2 |  | R | xray::render::dg::wrap_texture(HHGGTexture); // net425: обёртка Diligent |
| `xrRenderDX11/Blender_Recorder_R3.cpp:63` | 19 |  | G | if (RImplementation.o.dg_gbuffer && 0 == xr_strcmp(ResourceName, "s_position")) · { · const auto bind_also = [&](pcstr name, pcstr rt) { |
| `xrRenderDX11/dx11BufferUtils.cpp:7` | 2 |  | D |  |
| `xrRenderDX11/dx11BufferUtils.cpp:42` | 12 |  | R | { · const dg::buffer_kind kind = bufferType == D3D_BIND_VERTEX_BUFFER ? dg::buffer_kind::vertex : · bufferType == D3D_BIND_INDEX_BUFFER                          |
| `xrRenderDX11/dx11BufferUtils.cpp:66` | 6 |  | R | if (buffer && dg::release_buffer(buffer)) · { · buffer = nullptr; |
| `xrRenderDX11/dx11DetailManager_VS.cpp:6` | 2 |  | D |  |
| `xrRenderDX11/dx11DetailManager_VS.cpp:64` | 18 |  | S | { · const u32 frame = RHost().Frame().dwFrame; · if (frame != m_dg_frame) — прошлый ветер травы - для векторов движения DG |
| `xrRenderDX11/dx11DetailManager_VS.cpp:87` | 9 | да | G | dg::GrassGpuDraw gdraw; · const bool gpu = dg_gpu_drawing() && dg::grass_gpu_draw_info(gdraw); · (gpu ? hw_Render_gpu(cmd_list, consts_, wave_, wind_, var_, lod |
| `xrRenderDX11/dx11DetailManager_VS.cpp:182` | 10 |  | S | { · static shared_str strWavePrev("wave_prev"); · static shared_str strDirPrev("dir2D_prev"); — константы *_prev - если шейдер просит |
| `xrRenderDX11/dx11DetailManager_VS.cpp:194` | 5 |  | S | { · static shared_str strDgGrass("dg_grass"); // net508: экземпляры из массива констант, не из буфера · cmd_list.set_c(strDgGrass, Fvector4{0.f, 0.f, 0.f, 0.f}) — константа dg_grass - шейдеры DG |
| `xrRenderDX11/dx11DetailManager_VS.cpp:287` | 38 |  | D | void CDetailManager::hw_Render_gpu(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave, · const Fvector4& wind, u32 var_id, u32 lod_id, const void* |
| `xrRenderDX11/dx11HW.cpp:7` | 2 |  | D |  |
| `xrRenderDX11/dx11HW.cpp:275` | 3 |  | R | if (ThisInstanceIsGlobal()) · dg::on_device_created(pDevice, get_context(CHW::IMM_CTX_ID)); // net421 |
| `xrRenderDX11/dx11HW.cpp:527` | 3 |  | R | if (ThisInstanceIsGlobal()) · dg::on_device_destroy(); // net421: Diligent держит устройство и контекст - отпустить первым |
| `xrRenderDX11/dx11HW.cpp:650` | 2 |  | R | dg::on_frame_end(); // net421 |
| `xrRenderDX11/dx11R_Backend_Runtime.h:380` | 20 |  | D | IC void CBackend::RenderIndirectDG(ID3D11Buffer* args, u32 args_offset, ID3D11ShaderResourceView* vs_inst, · ID3D11ShaderResourceView* vs_base) · { |
| `xrRenderDX11/dx11SH_RT.cpp:7` | 2 |  | D |  |
| `xrRenderDX11/dx11SH_RT.cpp:151` | 2 |  | R | xray::render::dg::wrap_texture(pSurface); // net425: своя цель (не базовая - буфер цепочки обмена Diligent держать не должен) |
| `xrRenderDX11/dx11SH_RT.cpp:281` | 2 |  | R | xray::render::dg::forget_texture(pSurface); // net425: обёртку - сразу, не ждать прохода (смена разрешения) |
| `xrRenderDX11/dx11SH_Texture.cpp:9` | 2 |  | D |  |
| `xrRenderDX11/dx11SH_Texture.cpp:394` | 2 |  | R | xray::render::dg::wrap_texture(pSurface); // net425: видео (theora/avi) |
| `xrRenderDX11/dx11SH_Texture.cpp:444` | 2 |  | R | xray::render::dg::wrap_texture(pSurface); // net425: видео (theora/avi) |
| `xrRenderDX11/dx11Texture.cpp:6` | 2 |  | D |  |
| `xrRenderDX11/dx11Texture.cpp:193` | 2 |  | R | dg::wrap_texture(pTexture2D); // net424: пока её никто не держит - обёртка Diligent |
| `xrRenderPC_R4/r4_rendertarget.h:78` | 3 |  | D | u32 m_dg_fog_frame{u32(-1)}; // net520: кадр, в котором туман посчитан · void dg_fog_dispatch(); // net520: после rp_sun (ближний каскад ещё цел), запасной - в  — поля |
| `xrRenderPC_R4/r4_rendertarget.h:315` | 4 |  | D | u32 dg_sun_cascade{}; // net453: номер каскада, который сейчас накапливается (render_sun::accumulate_cascade) - для r2_sun_cascade_debug · Fmatrix dg_sun_next{} — поля |
| `xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:39` | 2 |  | G | dg_cloud_shadow_constants(); // net558 — тень облаков - по g_dg_clouds |
| `xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:356` | 2 |  | G | dg_cloud_shadow_constants(); // net558: тень облаков в sunmask — как :39 |
| `xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:636` | 14 |  | G | cmd_list.set_c("dg_sun_debug", float(ps_r2_sun_cascade_debug), float(dg_sun_cascade), dg_sun_next_ok ? 1.f : 0.f, 0.f); · cmd_list.set_c("dg_contact", ps_dg_con |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp:5` | 2 |  | D |  |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp:141` | 2 |  | R | xray::render::dg::wrap_texture(t_material_surf); // net425: обёртка Diligent |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp:202` | 2 |  | R | xray::render::dg::wrap_texture(t_noise_surf[it]); // net425: обёртка Diligent |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp:258` | 2 |  | R | xray::render::dg::wrap_texture(t_noise_surf[it]); // net425: обёртка Diligent |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp:285` | 2 |  | R | xray::render::dg::wrap_texture(t_noise_surf_mipped); // net425: обёртка Diligent |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:3` | 7 |  | D |  |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:19` | 1999 |  | D | namespace · { · constexpr int kInW = 32, kInH = 8; |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:2253` | 51 |  | G | if (RImplementation.o.dg_gtao) · { · steps.next("cb_ao"); |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:2472` | 13 |  | G | { · Fmatrix m_rain; · m_rain.mul(g_dg_rain_proj, RHost().View().mInvView); |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:2523` | 235 |  | G | if (RImplementation.o.dg_gbuffer && ps_dg_probe > 0.f && !_menu_pp) · { · steps.next("cb_probe"); |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:2792` | 79 |  | G | bool dg_upscaled = false; // net445: DLSS-SR уже вывел кадр в rt_Generic_0 (полный) · if (RImplementation.taa().on && !_menu_pp) · { |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:2872` | 210 |  | G | if (RImplementation.dg_scaled()) · { · steps.next("cb_upscale"); |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:3104` | 4 |  | G | if (RImplementation.dg_scaled()) · RImplementation.dg_scene_frame(true); |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:3110` | 7 |  | G | if (RImplementation.dg_scaled()) · { · RImplementation.dg_scene_frame(false); |
| `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:3134` | 4 | да | G | if (RImplementation.o.msaa \|\| RImplementation.dg_scaled()) // net444: rt_Color - цель сцены, итог - в rt_Generic · if (RImplementation.o.msaa) |
| `xrRenderPC_R4/r4_shaders.cpp:251` | 10 |  | S | appendShaderOption(true, "DG_VELOCITY", "1"); · appendShaderOption(RImplementation.o.dg_gtao != 0, "DG_GTAO", "1"); · appendShaderOption(RImplementation.o.dg_gt |
| `xrRenderPC_R4/r4_shaders.cpp:523` | 2 |  | S | renderer = "dg" DELIMITER; // net438: свой кэш - исходники свои (gamedata/shaders/dg) |

## Настройки `dg_*` (консоль)

Читаются ли вне кода DG (вне `#if XR_RENDER_DG` и `xrRenderPC_DG`). «Только DG» — в конвейере «классика»
их код не должен исполняться: проверка конвейера ставится в корне функции (обычно там, где уже есть
`if (ps_dg_… > 0)` или опция `o.dg_*`), а не на каждое чтение; сами значения остаются как у игрока.

Только DG: 282 из 283.

| Команда | Переменная | Тип | По умолчанию | Мин | Макс | Чтений в DG | Вне DG |
|---|---|:-:|---|---|---|---:|---:|
| `dg_adapt` | `ps_dg_adapt` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_adapt_bright` | `ps_dg_adapt_bright` | F | 0.6f | 0.05f | 10.f | 1 | 0 |
| `dg_adapt_dark` | `ps_dg_adapt_dark` | F | 3.f | 0.05f | 30.f | 1 | 0 |
| `dg_albedo_debug` | `ps_dg_albedo_debug` | I | ? | 0 | 2 | 1 | 0 |
| `dg_albedo_gain` | `ps_dg_albedo_gain` | F | 1.f | 0.f | 4.f | 1 | 0 |
| `dg_albedo_learn` | `ps_dg_albedo_learn` | I | 1, ps_dg_albedo_samples = 256, ps_dg_albedo_debug = 0 | 0 | 1 | 2 | 0 |
| `dg_albedo_samples` | `ps_dg_albedo_samples` | I | ? | 16 | 2048 | 1 | 0 |
| `dg_alpha_ref` | `ps_dg_alpha_ref` | F | 200.f / 255.f | 0.2f | 0.95f | 1 | 0 |
| `dg_alpha_smooth` | `ps_dg_alpha_smooth` | I | 1 | 0 | 2 | 1 | 0 |
| `dg_alto` | `ps_dg_alto` | F | -1.f, ps_dg_alto_height = 4.5f, ps_dg_alto_thick = 0.6f, ps_dg_alto_type = -1.f,
      ps_dg_alto_density = 12.f, ps_dg_alto_scale = 2.f, ps_dg_alto_wind = 1.6f | -1.f | 1.f | 1 | 0 |
| `dg_alto_density` | `ps_dg_alto_density` | F | ? | 0.f | 60.f | 1 | 0 |
| `dg_alto_height` | `ps_dg_alto_height` | F | ? | 2.f | 8.f | 1 | 0 |
| `dg_alto_scale` | `ps_dg_alto_scale` | F | ? | 0.3f | 12.f | 1 | 0 |
| `dg_alto_thick` | `ps_dg_alto_thick` | F | ? | 0.1f | 2.f | 1 | 0 |
| `dg_alto_type` | `ps_dg_alto_type` | F | ? | -1.f | 1.f | 1 | 0 |
| `dg_alto_wind` | `ps_dg_alto_wind` | F | ? | 0.f | 10.f | 1 | 0 |
| `dg_ambient_lod` | `ps_dg_ambient_lod` | F | 0.f | 0.f | 5.f | 1 | 0 |
| `dg_capture_test` | `ps_dg_capture_test` | I | 0 | 0 | 1 | 2 | 0 |
| `dg_cirrocumulus` | `ps_dg_cirrocumulus` | F | ? | -1.f | 1.f | 1 | 0 |
| `dg_cirrus` | `ps_dg_cirrus` | F | -1.f, ps_dg_cirrus_height = 9.f, ps_dg_cirrus_depth = 0.4f, ps_dg_cirrus_scale = 6.f,
      ps_dg_cirrus_wind = 3.f, ps_dg_cirrus_dir = 30.f | -1.f | 1.f | 1 | 0 |
| `dg_cirrus_depth` | `ps_dg_cirrus_depth` | F | ? | 0.f | 3.f | 1 | 0 |
| `dg_cirrus_dir` | `ps_dg_cirrus_dir` | F | ? | -180.f | 180.f | 1 | 0 |
| `dg_cirrus_height` | `ps_dg_cirrus_height` | F | ? | 5.f | 14.f | 1 | 0 |
| `dg_cirrus_scale` | `ps_dg_cirrus_scale` | F | ? | 1.f | 30.f | 2 | 0 |
| `dg_cirrus_veil` | `ps_dg_cirrus_veil` | F | -1.f, ps_dg_cirrocumulus = -1.f, ps_dg_halo = 1.f | -1.f | 1.f | 1 | 0 |
| `dg_cirrus_wind` | `ps_dg_cirrus_wind` | F | ? | 0.f | 20.f | 1 | 0 |
| `dg_clouds` | `ps_dg_clouds` | F | 1.f | 0.f | 1.f | 2 | 0 |
| `dg_clouds_ambient` | `ps_dg_clouds_ambient` | F | 1.f | 0.f | 4.f | 1 | 0 |
| `dg_clouds_bottom` | `ps_dg_clouds_bottom` | F | 1.5f | 0.3f | 6.f | 1 | 0 |
| `dg_clouds_cache` | `ps_dg_clouds_cache` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_clouds_checker` | `ps_dg_clouds_checker` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_clouds_cover` | `ps_dg_clouds_cover` | F | -1.f | -1.f | 1.f | 1 | 0 |
| `dg_clouds_density` | `ps_dg_clouds_density` | F | 30.f | 1.f | 300.f | 1 | 0 |
| `dg_clouds_detail` | `ps_dg_clouds_detail` | F | 1.f | 0.1f | 5.f | 1 | 0 |
| `dg_clouds_env` | `ps_dg_clouds_env` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_clouds_erosion` | `ps_dg_clouds_erosion` | F | 0.5f | 0.f | 1.f | 1 | 0 |
| `dg_clouds_flash` | `ps_dg_clouds_flash` | F | 1.f, ps_dg_clouds_flash_rate = -1.f, ps_dg_clouds_flash_radius = 1.5f | 0.f | 20.f | 1 | 0 |
| `dg_clouds_flash_radius` | `ps_dg_clouds_flash_radius` | F | ? | 0.2f | 6.f | 1 | 0 |
| `dg_clouds_flash_rate` | `ps_dg_clouds_flash_rate` | F | ? | -1.f | 5.f | 1 | 0 |
| `dg_clouds_haze` | `ps_dg_clouds_haze` | F | 40.f | 5.f | 200.f | 1 | 0 |
| `dg_clouds_manual` | `ps_dg_clouds_manual` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_clouds_nimbo` | `ps_dg_clouds_nimbo` | F | ? | -1.f | 1.f | 1 | 0 |
| `dg_clouds_pattern` | `ps_dg_clouds_pattern` | F | 1.f, ps_dg_clouds_pattern_scale = 0.6f | 0.f | 3.f | 1 | 0 |
| `dg_clouds_pattern_scale` | `ps_dg_clouds_pattern_scale` | F | ? | 0.1f | 5.f | 1 | 0 |
| `dg_clouds_rainshafts` | `ps_dg_clouds_rainshafts` | F | ? | -1.f | 1.f | 1 | 0 |
| `dg_clouds_res` | `ps_dg_clouds_res` | I | 1 | 1 | 4 | 1 | 0 |
| `dg_clouds_scale` | `ps_dg_clouds_scale` | F | 8.f | 1.f | 40.f | 1 | 0 |
| `dg_clouds_shadow` | `ps_dg_clouds_shadow` | F | 0.85f | 0.f | 1.f | 3 | 0 |
| `dg_clouds_shadow_size` | `ps_dg_clouds_shadow_size` | F | 16.f | 2.f | 64.f | 1 | 0 |
| `dg_clouds_shafts` | `ps_dg_clouds_shafts` | F | 1.f | 0.f | 4.f | 1 | 0 |
| `dg_clouds_sharp` | `ps_dg_clouds_sharp` | F | 3.f | 0.5f | 10.f | 1 | 0 |
| `dg_clouds_steps` | `ps_dg_clouds_steps` | I | 48 | 8 | 256 | 1 | 0 |
| `dg_clouds_storm` | `ps_dg_clouds_storm` | F | -1.f, ps_dg_clouds_storm_top = 9.f, ps_dg_clouds_nimbo = -1.f, ps_dg_clouds_rainshafts = -1.f | -1.f | 1.f | 1 | 0 |
| `dg_clouds_storm_top` | `ps_dg_clouds_storm_top` | F | ? | 4.f | 14.f | 1 | 0 |
| `dg_clouds_sun` | `ps_dg_clouds_sun` | F | 2.f | 0.f | 8.f | 1 | 0 |
| `dg_clouds_temporal` | `ps_dg_clouds_temporal` | F | 0.97f | 0.f | 0.97f | 1 | 0 |
| `dg_clouds_thick` | `ps_dg_clouds_thick` | F | 2.5f | 0.2f | 8.f | 1 | 0 |
| `dg_clouds_type` | `ps_dg_clouds_type` | F | -1.f | -1.f | 1.f | 1 | 0 |
| `dg_clouds_vary` | `ps_dg_clouds_vary` | F | 0.8f | 0.f | 1.f | 1 | 0 |
| `dg_clouds_wind` | `ps_dg_clouds_wind` | F | 1.f | 0.f | 20.f | 1 | 0 |
| `dg_contact` | `ps_dg_contact` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_contact_dist` | `ps_dg_contact_dist` | F | 40.f | 1.f | 200.f | 1 | 0 |
| `dg_contact_len` | `ps_dg_contact_len` | F | 0.3f | 0.02f | 2.f | 1 | 0 |
| `dg_contact_thick` | `ps_dg_contact_thick` | F | 0.25f | 0.02f | 2.f | 1 | 0 |
| `dg_curtain` | `ps_dg_curtain` | F | 1.f, ps_dg_curtain_dist = 12.f | 0.f | 10.f | 2 | 0 |
| `dg_curtain_dist` | `ps_dg_curtain_dist` | F | ? | 1.f | 40.f | 1 | 0 |
| `dg_curtain_steps` | `ps_dg_curtain_steps` | I | 32 | 4 | 64 | 1 | 0 |
| `dg_dew` | `ps_dg_dew` | F | 1.f, ps_dg_dew_time = 1.f | 0.f | 2.f | 4 | 0 |
| `dg_dew_time` | `ps_dg_dew_time` | F | ? | 0.05f | 12.f | 1 | 0 |
| `dg_dlss` | `ps_dg_dlss` | I | 0 | 0 | 1 | 2 | 0 |
| `dg_dlss_jitter` | `ps_dg_dlss_jitter` | I | 0 | 0 | 3 | 1 | 0 |
| `dg_dlss_mode` | `ps_dg_dlss_mode` | I | 0 | 0 | 4 | 2 | 0 |
| `dg_dlss_preset` | `ps_dg_dlss_preset` | I | 0 | 0 | 15 | 1 | 0 |
| `dg_dlss_sky` | `ps_dg_dlss_sky` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_epi` | `ps_dg_epi` | F | 1.f, ps_dg_epi_dist = 400.f, ps_dg_epi_sky = 800.f | 0.f | 30.f | 2 | 0 |
| `dg_epi_contrast` | `ps_dg_epi_contrast` | F | 3.f | 1.f | 10.f | 1 | 0 |
| `dg_epi_dist` | `ps_dg_epi_dist` | F | ? | 50.f | 3000.f | 1 | 0 |
| `dg_epi_high` | `ps_dg_epi_high` | F | 0.35f | 0.f | 1.f | 2 | 0 |
| `dg_epi_samples` | `ps_dg_epi_samples` | I | ? | 32 | 1024 | 1 | 0 |
| `dg_epi_sky` | `ps_dg_epi_sky` | F | ? | 100.f | 20000.f | 1 | 0 |
| `dg_epi_slices` | `ps_dg_epi_slices` | I | 512, ps_dg_epi_samples = 256, ps_dg_epi_steps = 64 | 64 | 2048 | 1 | 0 |
| `dg_epi_steps` | `ps_dg_epi_steps` | I | ? | 8 | 128 | 1 | 0 |
| `dg_exposure` | `ps_dg_exposure` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_exposure_high` | `ps_dg_exposure_high` | F | 0.95f | 0.01f | 1.f | 1 | 0 |
| `dg_exposure_key` | `ps_dg_exposure_key` | F | 1.f | 0.1f | 10.f | 1 | 0 |
| `dg_exposure_low` | `ps_dg_exposure_low` | F | 0.5f | 0.f | 0.99f | 1 | 0 |
| `dg_exposure_max` | `ps_dg_exposure_max` | F | 1.6f | 0.f | 10.f | 1 | 0 |
| `dg_fog` | `ps_dg_fog` | I | 1 | 0 | 1 | 4 | 0 |
| `dg_fog_aerial` | `ps_dg_fog_aerial` | F | 1.f | 0.f | 4.f | 1 | 0 |
| `dg_fog_aerial_sat` | `ps_dg_fog_aerial_sat` | F | 0.35f | 0.f | 1.f | 1 | 0 |
| `dg_fog_ambient` | `ps_dg_fog_ambient` | F | 0.5f | 0.f | 4.f | 3 | 0 |
| `dg_fog_aniso` | `ps_dg_fog_aniso` | F | 0.6f | -0.9f | 0.95f | 1 | 0 |
| `dg_fog_base` | `ps_dg_fog_base` | F | 2.f | -50.f | 200.f | 2 | 0 |
| `dg_fog_blend` | `ps_dg_fog_blend` | F | 0.15f | 0.02f | 1.f | 1 | 0 |
| `dg_fog_debug` | `ps_dg_fog_debug` | I | 0 | 0 | 4 | 1 | 0 |
| `dg_fog_density` | `ps_dg_fog_density` | F | 0.004f | 0.f | 0.1f | 1 | 0 |
| `dg_fog_dust` | `ps_dg_fog_dust` | F | 1.f | 0.f | 10.f | 2 | 0 |
| `dg_fog_dust_time` | `ps_dg_fog_dust_time` | F | 10.f | 0.5f | 60.f | 1 | 0 |
| `dg_fog_far` | `ps_dg_fog_far` | F | 400.f | 20.f | 500.f | 5 | 0 |
| `dg_fog_ground` | `ps_dg_fog_ground` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_fog_height` | `ps_dg_fog_height` | F | 0.05f | 0.f | 1.f | 2 | 0 |
| `dg_fog_indoor_ambient` | `ps_dg_fog_indoor_ambient` | F | 0.25f | 0.f | 1.f | 2 | 0 |
| `dg_fog_indoor_dust` | `ps_dg_fog_indoor_dust` | F | 4.f | 0.f | 20.f | 2 | 0 |
| `dg_fog_indoor_map` | `ps_dg_fog_indoor_map` | I | 64 | 0 | 1024 | 3 | 0 |
| `dg_fog_iso` | `ps_dg_fog_iso` | F | 0.4f | 0.f | 1.f | 1 | 0 |
| `dg_fog_light_shadows` | `ps_dg_fog_light_shadows` | I | 1 | 0 | 1 | 3 | 0 |
| `dg_fog_lights` | `ps_dg_fog_lights` | F | 1.f | 0.f | 50.f | 2 | 0 |
| `dg_fog_lights_fade` | `ps_dg_fog_lights_fade` | F | 0.5f | 0.f | 3.f | 2 | 0 |
| `dg_fog_lights_pick` | `ps_dg_fog_lights_pick` | I | 1 | 0 | 2 | 2 | 0 |
| `dg_fog_lights_skip_vol` | `ps_dg_fog_lights_skip_vol` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_fog_mist` | `ps_dg_fog_mist` | F | 0.06f, ps_dg_fog_mist_height = 3.f, ps_dg_fog_mist_light = 2.f | 0.f | 0.5f | 4 | 0 |
| `dg_fog_mist_height` | `ps_dg_fog_mist_height` | F | ? | 0.3f | 30.f | 1 | 0 |
| `dg_fog_mist_light` | `ps_dg_fog_mist_light` | F | ? | 0.f | 20.f | 1 | 0 |
| `dg_fog_move` | `ps_dg_fog_move` | F | 1.f | 0.f | 2.f | 1 | 0 |
| `dg_fog_noise` | `ps_dg_fog_noise` | F | 0.6f | 0.f | 1.f | 1 | 0 |
| `dg_fog_noise_size` | `ps_dg_fog_noise_size` | F | 30.f | 2.f | 500.f | 1 | 0 |
| `dg_fog_old_shafts` | `ps_dg_fog_old_shafts` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_fog_rain` | `ps_dg_fog_rain` | F | 0.03f | 0.f | 0.3f | 1 | 0 |
| `dg_fog_res` | `ps_dg_fog_res` | I | 1 | 0 | 2 | 1 | 0 |
| `dg_fog_spot_boost` | `ps_dg_fog_spot_boost` | F | 3.f | 0.f | 20.f | 1 | 0 |
| `dg_fog_strength` | `ps_dg_fog_strength` | F | 1.f | 0.f | 4.f | 1 | 0 |
| `dg_fog_sun` | `ps_dg_fog_sun` | F | 1.f | 0.f | 10.f | 1 | 0 |
| `dg_fog_tint` | `ps_dg_fog_tint` | F | 0.5f | 0.f | 1.f | 1 | 0 |
| `dg_fog_weather` | `ps_dg_fog_weather` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_fog_wind` | `ps_dg_fog_wind` | F | 1.f | 0.f | 10.f | 5 | 0 |
| `dg_foliage` | `ps_dg_foliage` | I | 1 | 0 | 2 | 1 | 0 |
| `dg_foliage_diffuse` | `ps_dg_foliage_diffuse` | F | 0.85f | 0.f | 2.f | 1 | 0 |
| `dg_foliage_rough` | `ps_dg_foliage_rough` | F | 0.7f | 0.f | 1.f | 1 | 0 |
| `dg_foliage_spec` | `ps_dg_foliage_spec` | F | 0.25f | 0.f | 1.f | 1 | 0 |
| `dg_foliage_trans` | `ps_dg_foliage_trans` | F | 0.6f | 0.f | 2.f | 1 | 0 |
| `dg_foliage_wrap` | `ps_dg_foliage_wrap` | F | 0.5f | 0.f | 1.f | 1 | 0 |
| `dg_gbuffer` | `ps_dg_gbuffer` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_gbuffer_depth` | `ps_dg_gbuffer_depth` | I | 1 | 0 | 1 | 2 | 0 |
| `dg_gtao` | `ps_dg_gtao` | I | 0 | 0 | 2 | 1 | 0 |
| `dg_gtao_blend` | `ps_dg_gtao_blend` | F | 0.2f | 0.05f | 1.f | 1 | 0 |
| `dg_gtao_bounce` | `ps_dg_gtao_bounce` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_gtao_power` | `ps_dg_gtao_power` | F | 2.2f | 0.5f | 4.f | 1 | 0 |
| `dg_gtao_quality` | `ps_dg_gtao_quality` | I | 2 | 0 | 3 | 1 | 0 |
| `dg_gtao_radius` | `ps_dg_gtao_radius` | F | 0.5f | 0.1f | 3.f | 1 | 0 |
| `dg_gtao_spec` | `ps_dg_gtao_spec` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_halo` | `ps_dg_halo` | F | ? | 0.f | 5.f | 1 | 0 |
| `dg_impact` | `ps_dg_impact` | F | 1.f | 0.f | 4.f | 2 | 0 |
| `dg_interior` | `ps_dg_interior` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_interior_ceil` | `ps_dg_interior_ceil` | F | ? | 0.f | 3.f | 1 | 0 |
| `dg_interior_curtains` | `ps_dg_interior_curtains` | F | 1.f, ps_dg_interior_furniture = 1.f | 0.f | 1.f | 1 | 0 |
| `dg_interior_debug` | `ps_dg_interior_debug` | I | 0 | 0 | 2 | 1 | 0 |
| `dg_interior_depth` | `ps_dg_interior_depth` | F | ? | 0.5f | 20.f | 1 | 0 |
| `dg_interior_floor` | `ps_dg_interior_floor` | F | ? | 0.f | 3.f | 1 | 0 |
| `dg_interior_furniture` | `ps_dg_interior_furniture` | F | ? | 0.f | 1.f | 1 | 0 |
| `dg_interior_glow` | `ps_dg_interior_glow` | F | ? | 0.f | 10.f | 1 | 0 |
| `dg_interior_lights` | `ps_dg_interior_lights` | F | 0.f, ps_dg_interior_glow = 1.5f | 0.f | 1.f | 1 | 0 |
| `dg_interior_wall` | `ps_dg_interior_wall` | F | 0.8f, ps_dg_interior_floor = 1.1f, ps_dg_interior_ceil = 0.35f, ps_dg_interior_depth = 4.5f | 0.f | 5.f | 1 | 0 |
| `dg_lens` | `ps_dg_lens` | F | 1.f, ps_dg_lens_depth = 0.7f, ps_dg_lens_gauge_depth = 0.12f | 0.f | 1.f | 1 | 0 |
| `dg_lens_debug` | `ps_dg_lens_debug` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_lens_depth` | `ps_dg_lens_depth` | F | ? | 0.f | 2.f | 1 | 0 |
| `dg_lens_gauge_depth` | `ps_dg_lens_gauge_depth` | F | ? | 0.f | 1.f | 1 | 0 |
| `dg_light_debug` | `ps_dg_light_debug` | I | 0 | 0 | 9 | 1 | 0 |
| `dg_light_dump` | `ps_dg_light_dump` | I | 0 | 0 | 10 | 2 | 0 |
| `dg_light_shadow_dist` | `ps_dg_light_shadow_dist` | F | 25.f | 0.f | 500.f | 2 | 0 |
| `dg_light_shadow_screen` | `ps_dg_light_shadow_screen` | F | 0.04f | 0.f | 1.f | 1 | 0 |
| `dg_luminance` | `ps_dg_luminance` | I | 2 | 0 | 2 | 1 | 0 |
| `dg_moon_bright` | `ps_dg_moon_bright` | F | 4.f | 0.f | 50.f | 1 | 0 |
| `dg_moon_size` | `ps_dg_moon_size` | F | 1.f | 0.2f | 6.f | 1 | 0 |
| `dg_motes` | `ps_dg_motes` | F | 1.f, ps_dg_motes_cell = 0.12f, ps_dg_motes_density = 0.08f, ps_dg_motes_dist = 10.f,
      ps_dg_motes_size = 0.003f, ps_dg_motes_contrast = 4.f | 0.f | 20.f | 4 | 0 |
| `dg_motes_cap` | `ps_dg_motes_cap` | F | ? | 0.05f | 20.f | 1 | 0 |
| `dg_motes_cell` | `ps_dg_motes_cell` | F | ? | 0.03f | 1.f | 1 | 0 |
| `dg_motes_contrast` | `ps_dg_motes_contrast` | F | ? | 0.f | 50.f | 2 | 0 |
| `dg_motes_density` | `ps_dg_motes_density` | F | ? | 0.f | 1.f | 1 | 0 |
| `dg_motes_dist` | `ps_dg_motes_dist` | F | ? | 1.f | 40.f | 1 | 0 |
| `dg_motes_motion` | `ps_dg_motes_motion` | F | 1.f, ps_dg_motes_cap = 1.5f | 0.f | 10.f | 1 | 0 |
| `dg_motes_size` | `ps_dg_motes_size` | F | ? | 0.0005f | 0.05f | 1 | 0 |
| `dg_motes_sun` | `ps_dg_motes_sun` | F | 0.5f, ps_dg_motes_sun_dist = 6.f | 0.f | 10.f | 3 | 0 |
| `dg_motes_sun_dist` | `ps_dg_motes_sun_dist` | F | ? | 0.5f | 20.f | 1 | 0 |
| `dg_particle_light` | `ps_dg_particle_light` | F | 1.f, ps_dg_particle_light_gain = 1.f | 0.f | 1.f | 1 | 0 |
| `dg_particle_light_debug` | `ps_dg_particle_light_debug` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_particle_light_gain` | `ps_dg_particle_light_gain` | F | ? | 0.f | 4.f | 1 | 0 |
| `dg_particles_fields` | `ps_dg_particles_fields` | F | ? | 0.f | 4.f | 2 | 0 |
| `dg_particles_haze` | `ps_dg_particles_haze` | F | 1.f | 0.f | 4.f | 1 | 0 |
| `dg_particles_test` | `ps_dg_particles_test` | I | 0 | 0 | 14 | 2 | 0 |
| `dg_particles_wind` | `ps_dg_particles_wind` | F | 1.f, ps_dg_particles_fields = 1.f | 0.f | 4.f | 1 | 0 |
| `dg_pbr` | `ps_dg_pbr` | I | 1 | 0 | 1 | 3 | 0 |
| `dg_pbr_env` | `ps_dg_pbr_env` | F | 1.f | 0.f | 8.f | 1 | 0 |
| `dg_pbr_metal` | `ps_dg_pbr_metal` | F | 1.f | 0.f | 1.f | 3 | 0 |
| `dg_pbr_metal_diffuse` | `ps_dg_pbr_metal_diffuse` | F | 0.3f | 0.f | 1.f | 1 | 0 |
| `dg_pbr_ref` | `ps_dg_pbr_ref` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_pbr_rough0` | `ps_dg_pbr_rough0` | F | 0.85f | 0.04f | 1.f | 3 | 0 |
| `dg_pbr_rough1` | `ps_dg_pbr_rough1` | F | 0.25f | 0.04f | 1.f | 3 | 0 |
| `dg_pbr_spec` | `ps_dg_pbr_spec` | F | 1.f | 0.f | 8.f | 1 | 0 |
| `dg_portal_dbg` | `ps_dg_portal_dbg` | I | 0 | 0 | 7 | 2 | 1 |
| `dg_probe` | `ps_dg_probe` | F | 1.f, ps_dg_probe_albedo = 0.35f, ps_dg_probe_sky = 1.f | 0.f | 8.f | 2 | 0 |
| `dg_probe_albedo` | `ps_dg_probe_albedo` | F | ? | 0.f | 1.f | 3 | 0 |
| `dg_probe_budget` | `ps_dg_probe_budget` | I | 64, ps_dg_probe_debug = 0 | 1 | 512 | 1 | 0 |
| `dg_probe_debug` | `ps_dg_probe_debug` | I | ? | 0 | 3 | 2 | 0 |
| `dg_probe_fade` | `ps_dg_probe_fade` | F | 1.f | 0.f | 5.f | 1 | 0 |
| `dg_probe_lights` | `ps_dg_probe_lights` | F | 1.f | 0.f | 8.f | 2 | 0 |
| `dg_probe_sky` | `ps_dg_probe_sky` | F | ? | 0.f | 4.f | 3 | 0 |
| `dg_probe_vis` | `ps_dg_probe_vis` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_puddle_size` | `ps_dg_puddle_size` | F | ? | 0.5f | 30.f | 2 | 0 |
| `dg_puddles` | `ps_dg_puddles` | F | 0.45f, ps_dg_puddle_size = 4.f | 0.f | 1.f | 4 | 0 |
| `dg_rain_cover` | `ps_dg_rain_cover` | F | 0.35f | 0.f | 3.f | 1 | 0 |
| `dg_rain_debug` | `ps_dg_rain_debug` | I | 0 | 0 | 8 | 4 | 0 |
| `dg_rain_drips` | `ps_dg_rain_drips` | F | 4096.f | 0.f | 8192.f | 2 | 0 |
| `dg_rain_drop_size` | `ps_dg_rain_drop_size` | F | ? | 0.2f | 4.f | 1 | 0 |
| `dg_rain_drops` | `ps_dg_rain_drops` | F | 20000.f, ps_dg_rain_drop_size = 1.f | 0.f | 29000.f | 3 | 0 |
| `dg_rain_hemi` | `ps_dg_rain_hemi` | F | 0.4f, ps_dg_rain_hemi_width = 0.2f | 0.f | 1.f | 1 | 0 |
| `dg_rain_hemi_width` | `ps_dg_rain_hemi_width` | F | ? | 0.01f | 1.f | 1 | 0 |
| `dg_rain_water` | `ps_dg_rain_water` | I | 1 | 0 | 1 | 2 | 0 |
| `dg_rcube` | `ps_dg_rcube` | F | 1.f | 0.f | 4.f | 3 | 0 |
| `dg_rcube_budget` | `ps_dg_rcube_budget` | I | 2, ps_dg_rcube_debug = 0 | 1 | 16 | 1 | 0 |
| `dg_rcube_capture` | `ps_dg_rcube_capture` | I | 1 | 0 | 1 | 3 | 0 |
| `dg_rcube_debug` | `ps_dg_rcube_debug` | I | ? | 0 | 3 | 3 | 0 |
| `dg_rcube_gpu` | `ps_dg_rcube_gpu` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_render_scale` | `ps_dg_render_scale` | F | 1.f | 0.33f | 1.f | 1 | 0 |
| `dg_skin` | `ps_dg_skin` | I | 1 | 0 | 2 | 1 | 0 |
| `dg_skin_rough` | `ps_dg_skin_rough` | F | 0.45f | 0.f | 1.f | 1 | 0 |
| `dg_skin_scatter` | `ps_dg_skin_scatter` | F | 0.8f | 0.f | 1.f | 1 | 0 |
| `dg_skin_spec` | `ps_dg_skin_spec` | F | 0.6f | 0.f | 2.f | 1 | 0 |
| `dg_skin_wrap` | `ps_dg_skin_wrap` | F | 0.5f | 0.f | 3.f | 1 | 0 |
| `dg_sky_ambient` | `ps_dg_sky_ambient` | F | 1.f | 0.f | 1.f | 3 | 0 |
| `dg_sky_glow` | `ps_dg_sky_glow` | F | 0.85f | 0.5f | 0.98f | 1 | 0 |
| `dg_sky_haze` | `ps_dg_sky_haze` | F | 1.f | 0.f | 10.f | 1 | 0 |
| `dg_sky_land` | `ps_dg_sky_land` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_sky_land_debug` | `ps_dg_sky_land_debug` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_sky_mix` | `ps_dg_sky_mix` | F | 0.f | 0.f | 1.f | 3 | 0 |
| `dg_sky_night` | `ps_dg_sky_night` | F | 1.f | 0.f | 20.f | 2 | 0 |
| `dg_sky_scale` | `ps_dg_sky_scale` | F | 8.f | 0.f | 50.f | 3 | 0 |
| `dg_sky_tone` | `ps_dg_sky_tone` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_splash` | `ps_dg_splash` | F | 1.f, ps_dg_splash_rate = 60.f, ps_dg_splash_dist = 18.f, ps_dg_splash_size = 1.f | 0.f | 4.f | 1 | 0 |
| `dg_splash_debug` | `ps_dg_splash_debug` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_splash_dist` | `ps_dg_splash_dist` | F | ? | 2.f | 40.f | 1 | 0 |
| `dg_splash_rate` | `ps_dg_splash_rate` | F | ? | 0.f | 400.f | 1 | 0 |
| `dg_splash_size` | `ps_dg_splash_size` | F | ? | 0.2f | 4.f | 1 | 0 |
| `dg_ssgi` | `ps_dg_ssgi` | F | 1.f, ps_dg_ssgi_radius = 3.f, ps_dg_ssgi_thick = 0.5f | 0.f | 8.f | 2 | 0 |
| `dg_ssgi_debug` | `ps_dg_ssgi_debug` | I | ? | 0 | 1 | 1 | 0 |
| `dg_ssgi_half` | `ps_dg_ssgi_half` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_ssgi_radius` | `ps_dg_ssgi_radius` | F | ? | 0.2f | 20.f | 1 | 0 |
| `dg_ssgi_rays` | `ps_dg_ssgi_rays` | I | 6, ps_dg_ssgi_steps = 10, ps_dg_ssgi_debug = 0 | 1 | 32 | 1 | 0 |
| `dg_ssgi_steps` | `ps_dg_ssgi_steps` | I | ? | 2 | 64 | 1 | 0 |
| `dg_ssgi_thick` | `ps_dg_ssgi_thick` | F | ? | 0.02f | 4.f | 1 | 0 |
| `dg_ssr` | `ps_dg_ssr` | F | 1.f | 0.f | 4.f | 2 | 0 |
| `dg_ssr_debug` | `ps_dg_ssr_debug` | I | 0 | 0 | 4 | 2 | 0 |
| `dg_ssr_dist` | `ps_dg_ssr_dist` | F | 40.f | 1.f | 300.f | 2 | 0 |
| `dg_ssr_gloss` | `ps_dg_ssr_gloss` | F | 4.f | 0.5f | 8.f | 2 | 0 |
| `dg_ssr_glossy` | `ps_dg_ssr_glossy` | F | 0.7f | 0.f | 1.f | 2 | 0 |
| `dg_ssr_hiz` | `ps_dg_ssr_hiz` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_ssr_rough` | `ps_dg_ssr_rough` | F | 0.6f | 0.05f | 1.f | 1 | 0 |
| `dg_ssr_steps` | `ps_dg_ssr_steps` | I | 24 | 4 | 96 | 2 | 0 |
| `dg_ssr_thick` | `ps_dg_ssr_thick` | F | 0.5f | 0.01f | 5.f | 2 | 0 |
| `dg_ssr_water` | `ps_dg_ssr_water` | F | 1.f | 0.f | 4.f | 3 | 0 |
| `dg_ssr_wet` | `ps_dg_ssr_wet` | F | 1.f | 0.f | 1.f | 2 | 0 |
| `dg_ssr_wet_boost` | `ps_dg_ssr_wet_boost` | F | 3.f | 0.f | 10.f | 2 | 0 |
| `dg_stars` | `ps_dg_stars` | F | 10.f | 0.f | 30.f | 1 | 0 |
| `dg_stars_lines` | `ps_dg_stars_lines` | I | 0 | 0 | 1 | 1 | 0 |
| `dg_sun_soft` | `ps_dg_sun_soft` | F | 3.f | 0.f | 20.f | 1 | 0 |
| `dg_taa` | `ps_dg_taa` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_taa_antiflicker` | `ps_dg_taa_antiflicker` | F | 1.f | 0.f | 1.f | 1 | 0 |
| `dg_taa_blend` | `ps_dg_taa_blend` | F | 0.1f | 0.02f | 1.f | 2 | 0 |
| `dg_taa_clip` | `ps_dg_taa_clip` | F | 2.5f | 1.f | 6.f | 1 | 0 |
| `dg_taa_debug` | `ps_dg_taa_debug` | I | 0 | 0 | 6 | 2 | 0 |
| `dg_taa_jitter` | `ps_dg_taa_jitter` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_taa_pass` | `ps_dg_taa_pass` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_taa_reactive` | `ps_dg_taa_reactive` | F | 0.6f | 0.f | 1.f | 2 | 0 |
| `dg_taa_unjitter` | `ps_dg_taa_unjitter` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_taa_velocity` | `ps_dg_taa_velocity` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_terrain_debug` | `ps_dg_terrain_debug` | I | 0 | 0 | 2 | 1 | 0 |
| `dg_terrain_hblend` | `ps_dg_terrain_hblend` | F | 1.f, ps_dg_terrain_hblend_depth = 0.15f | 0.f | 1.f | 1 | 0 |
| `dg_terrain_hblend_depth` | `ps_dg_terrain_hblend_depth` | F | ? | 0.01f | 1.f | 1 | 0 |
| `dg_terrain_slope` | `ps_dg_terrain_slope` | F | 0.75f | 0.f | 1.f | 1 | 0 |
| `dg_tonemap` | `ps_dg_tonemap` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_tonemap_exposure` | `ps_dg_tonemap_exposure` | F | 1.f | 0.1f | 8.f | 1 | 0 |
| `dg_tree_inst` | `ps_dg_tree_inst` | I | 1 | 0 | 1 | 1 | 0 |
| `dg_water` | `ps_dg_water` | F | 1.f | 0.f | 1.f | 2 | 0 |
| `dg_water_absorb` | `ps_dg_water_absorb` | V3 | ? | lo | hi | 1 | 0 |
| `dg_water_algae` | `ps_dg_water_algae` | F | 0.35f | 0.f | 1.f | 1 | 0 |
| `dg_water_algae_size` | `ps_dg_water_algae_size` | F | 6.f | 0.5f | 50.f | 1 | 0 |
| `dg_water_caustics` | `ps_dg_water_caustics` | F | 0.4f | 0.f | 5.f | 1 | 0 |
| `dg_water_color` | `ps_dg_water_color` | V3 | ? | lo | hi | 1 | 0 |
| `dg_water_debug` | `ps_dg_water_debug` | I | 0 | 0 | 3 | 1 | 0 |
| `dg_water_refract` | `ps_dg_water_refract` | F | 1.f | 0.f | 5.f | 1 | 0 |
| `dg_water_surface` | `ps_dg_water_surface` | F | 0.3f | 0.f | 1.f | 1 | 0 |
| `dg_water_turbidity` | `ps_dg_water_turbidity` | F | 1.5f | 0.f | 20.f | 1 | 0 |
| `dg_water_weeds` | `ps_dg_water_weeds` | F | 0.6f | 0.f | 1.f | 1 | 0 |
| `dg_wet_time` | `ps_dg_wet_time` | F | 2.f | 0.f | 48.f | 4 | 0 |
