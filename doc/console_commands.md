# Консольные команды

Все команды консоли движка этой ветки (xray-1.7) на 25.09.2026 — снято с исходников:
`xrEngine/xr_ioc_cmd.cpp`, `xrEngine/xr_level_controller.cpp`, `xrGame/console_commands.cpp`,
`xrGame/console_commands_net.cpp`, `Layers/xrRender/xrRender_console.cpp`. Ключи запуска —
`doc/launch_params.md`, звук подробно — `doc/modding_sound.md`.

## Как пользоваться

- Консоль — клавиша `~`. `help` печатает все команды с текущим значением; `Tab` дополняет имя и
  значение.
- `команда` без аргумента печатает значение, `команда значение` — меняет. Флаги (`on/off`)
  принимают также `1/0`.
- Почти все настройки сохраняются в `user.ltx` при выходе (или `cfg_save`), при старте файл
  выполняется как список команд. Имя файла меняет ключ `-ltx`.
- Строка в `user.ltx`, которой больше нет, даёт в логе `! Unknown command: …` и пропадает при
  следующем сохранении.

**Доступность.** Пустая колонка — во всех сборках. «не в Retail» — нет в сборке `MASTER_GOLD`
(в Release и Debug есть). Команды только Debug-сборки — в конце одним списком. В Release —
372, ещё 207 — только в Debug.

**Разделы:** [Общее](#общее) · [Окно и видео](#окно-и-видео) · [Рендер: общее](#рендер-общее) · [Рендер: R1](#рендер-r1) · [Рендер: R2 и выше](#рендер-r2-и-выше) · [Рендер: R3/R4](#рендер-r3r4) · [Звук](#звук) · [Ввод и привязки](#ввод-и-привязки) · [Камера и HUD](#камера-и-hud) · [Игра](#игра) · [Интерфейс](#интерфейс) · [ИИ и A-Life](#ии-и-a-life) · [Скрипты Lua](#скрипты-lua) · [Физика](#физика) · [Сеть](#сеть) · [SDK](#sdk) · [Статистика и диагностика](#статистика-и-диагностика)

## Общее

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `help` | — | Список всех команд с текущими значениями и подсказкой, плюс горячие клавиши консоли. |  |
| `quit` | — | Выйти из игры. |  |
| `start` | `server(...) client(...)` | Запустить сервер и/или клиент: `start server(<spawn>/single/alife[/listen]) client(localhost)`, загрузка сейва — `server(<сейв>/single/alife/load)`, второй игрок — `start client(<адрес>)`. Этой же командой работает ключ запуска `-start`. |  |
| `disconnect` | — | Отключиться от сервера / выгрузить уровень и вернуться в меню. |  |
| `cfg_save` | [имя файла] | Сохранить все настройки в файл (по умолчанию — текущий `user.ltx`, путь от `$app_data_root$`). |  |
| `cfg_load` | имя файла | Выполнить команды из файла конфигурации. |  |
| `hide` | — | Спрятать консоль. |  |
| `g_language` | языки из `string_table` | Язык игры (строки перечитываются сразу, имена предметов обновляются). |  |
| `g_language_ltx` | строка | Язык, записанный в `.ltx` (служебная строка для `g_language`). |  |
| `save` | [имя сейва] | Сохранить игру (только одиночная игра, актёр жив). Без имени — быстрое сохранение. |  |
| `load` | имя сейва | Загрузить сохранение по имени. |  |
| `load_last_save` | [имя сейва] | Загрузить последнее сохранение; с аргументом — запомнить имя как «последнее». |  |
| `flush` | — | Сбросить лог на диск. |  |
| `clear_log` | — | Очистить лог в консоли. |  |
| `main_menu` | [on/off] | Открыть/закрыть главное меню (без аргумента — переключить). |  |

## Окно и видео

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `rs_editor` | — | Открыть встроенную ImGui-панель движка. |  |
| `rs_fps_limit` | 30…501 | Ограничение FPS в игре. |  |
| `rs_fps_limit_in_menu` | 30…501 | Ограничение FPS в меню. |  |
| `rs_always_active` | on/off | Не ставить игру на паузу, когда окно теряет фокус. |  |
| `rs_v_sync` | on/off | Вертикальная синхронизация. |  |
| `rs_fullscreen` | on/off | Старый переключатель полноэкранного режима (on — полный экран, off — окно без рамки). Для совместимости с `vid_window_mode`. |  |
| `rs_refresh_60hz` | on/off | Частота 60 Гц (off — частоту выбирает устройство). |  |
| `rs_vis_distance` | 0.4…1.5 | Множитель дальности видимости. |  |
| `rs_c_gamma` | 0.5…1.5 | Гамма. |  |
| `rs_c_brightness` | 0.5…1.5 | Яркость. |  |
| `rs_c_contrast` | 0.5…1.5 | Контраст. |  |
| `texture_lod` | 0…4 | Пропуск старших мип-уровней текстур (0 — полное качество). |  |
| `vid_monitor` | список мониторов | Монитор, на котором открывается окно. |  |
| `vid_mode` | `ШxВ (Гц)` | Разрешение экрана. |  |
| `vid_window_mode` | `st_opt_windowed`, `st_opt_windowed_borderless`, `st_opt_fullscreen`, `st_opt_fullscreen_borderless` | Режим окна. |  |
| `vid_restart` | — | Пересоздать устройство рендера с новыми настройками окна/разрешения. |  |
| `renderer` | `renderer_r1`, `renderer_r2a`, `renderer_r2`, `renderer_r2.5`, `renderer_r3`, `renderer_r4`, `renderer_rgl` (какие есть — зависит от собранных модулей) | Рендер. Меняется на лету, на загруженном уровне (шаг 13a). Ключ запуска `-r1…-rgl` важнее значения из `user.ltx`. |  |
| `renderer_switch` | имя режима рендера | Поставить смену рендера в очередь (то же, что `renderer`, без записи в конфиг). |  |
| `disable_lens_flare` | 0/1 | Выключить блики солнца (lens flare). |  |

## Рендер: общее

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `rs_detail` | on/off | Рисовать траву/детали. | не в Retail |
| `rs_render_statics` | on/off | Рисовать статическую геометрию. | не в Retail |
| `rs_render_dynamics` | on/off | Рисовать динамические объекты. | не в Retail |
| `rs_render_particles` | on/off | Рисовать частицы. | не в Retail |
| `rs_wireframe` | on/off | Каркасный режим. | не в Retail |
| `r__supersample` | 1…8 | Суперсэмплинг (множитель разрешения рендера). |  |
| `r__wallmarks_on_skeleton` | 0/1 | Следы попаданий (декали) на персонажах. |  |
| `_preset` | `Minimum`, `Low`, `Default`, `High`, `Extreme` | Пресет качества графики (выставляет набор настроек). |  |
| `rs_skeleton_update` | 2…128 | Как часто обновлять скелеты далёких моделей (кадров). |  |
| `dump_resources` | — | Вывести в лог ресурсы рендера (шейдеры, текстуры, буферы). | не в Retail |
| `stat_motions` | — | Вывести в лог статистику анимаций. | не в Retail |
| `stat_textures` | — | Вывести в лог статистику текстур. | не в Retail |
| `r__dtex_range` | 5…175 | Дальность детальных текстур, м. |  |
| `screenshot` | [0/1/2/…] | Снимок экрана в `$screenshots$`. |  |
| `r__wallmark_ttl` | 1…600 | Время жизни следов попаданий, с. |  |
| `r__geometry_lod` | 0.1…2 | Множитель дальности LOD геометрии. |  |
| `r__detail_density` | 0.1…0.99 | Плотность травы (меньше — гуще). |  |
| `r__detail_radius` | 49…300 | Радиус травы, м. |  |
| `r__detail_height` | 1…2 | Высота травы. |  |
| `r__actor_shadow` | on/off | Тень актёра от первого лица. |  |
| `r__reset_refs_watch` | on/off | Раз в 300 кадров печатать число живых ссылок на устройство — поиск утечек при смене рендера. |  |
| `r__tf_aniso` | 1…16 | Анизотропная фильтрация. |  |
| `r1_tf_mipbias` | −3…3 | Сдвиг мип-уровней текстур (минус — резче). |  |
| `r2_tf_mipbias` | −3…3 | То же, что `r1_tf_mipbias` (одна переменная). |  |
| `r__clear_models_on_unload` | 0/1 | Выгружать модели при выгрузке уровня. |  |
| `rs_hom_depth_draw` | on/off | Показать буфер глубины окклюдеров (HOM). | не в Retail |
| `render_memory_stats` | — | Вывести в лог память рендера. |  |

## Рендер: R1

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `r1_ssa_lod_a` | 16…96 | Порог переключения LOD по экранной площади (A). |  |
| `r1_ssa_lod_b` | 16…64 | Порог переключения LOD по экранной площади (B). |  |
| `r1_lmodel_lerp` | 0…0.333 | Смешивание освещения моделей. |  |
| `r1_dlights` | on/off | Динамические источники света. |  |
| `r1_dlights_clip` | 10…150 | Дальность динамического света, м. |  |
| `r1_pps_u` | −1…1 | Сдвиг «двоения» постэффекта по U. |  |
| `r1_pps_v` | −1…1 | Сдвиг «двоения» постэффекта по V. |  |
| `r1_force_geomx` | 0/1 | Всегда рисовать упрощённую геометрию (geomx). |  |
| `r1_glows_per_frame` | 2…32 | Сколько ореолов (glow) проверять за кадр. |  |
| `r1_detail_textures` | on/off | Детальные текстуры. |  |
| `r1_fog_luminance` | 0.2…5 | Яркость тумана. |  |
| `r1_software_skinning` | 0/1/2 | Скиннинг: 0 — выбирает рендер, 1 — программный, 2 — всегда аппаратный. |  |
| `r1_ffp` | on/off | Фиксированный конвейер (без шейдеров). |  |
| `r1_ffp_lightmaps` | on/off | Лайтмапы в фиксированном конвейере. |  |

## Рендер: R2 и выше

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `r2_ssa_lod_a` | 16…96 | Порог переключения LOD по экранной площади (A). |  |
| `r2_ssa_lod_b` | 32…64 | Порог переключения LOD по экранной площади (B). |  |
| `r2em` | 0…4 | Глобальная модель материала (oren, blin, phong, metal) и её параметр. |  |
| `r2_tonemap` | on/off | Тональная компрессия (HDR → экран). |  |
| `r2_tonemap_middlegray` | 0…2 | Тонмаппинг: средний серый. |  |
| `r2_tonemap_adaptation` | 0.01…10 | Тонмаппинг: скорость адаптации глаза. |  |
| `r2_tonemap_lowlum` | 0.0001…1 | Тонмаппинг: нижняя яркость. |  |
| `r2_tonemap_amount` | 0…1 | Тонмаппинг: сила. |  |
| `r2_ls_bloom_kernel_scale` | 0.5…2 | Bloom: масштаб ядра. |  |
| `r2_ls_bloom_kernel_g` | 1…7 | Bloom: ширина гаусса. |  |
| `r2_ls_bloom_kernel_b` | 0.01…1 | Bloom: вес ядра. |  |
| `r2_ls_bloom_threshold` | 0…1 | Bloom: порог яркости. |  |
| `r2_ls_bloom_speed` | 0…100 | Bloom: скорость адаптации. |  |
| `r2_ls_bloom_fast` | on/off | Упрощённый bloom. |  |
| `r2_ls_dsm_kernel` | 0.1…3 | Размытие теней направленного света. |  |
| `r2_ls_psm_kernel` | 0.1…3 | Размытие теней точечного света. |  |
| `r2_ls_ssm_kernel` | 0.1…3 | Размытие теней прожекторов. |  |
| `r2_ls_squality` | 0.5…1 | Качество теней (масштаб карты). |  |
| `r2_zfill` | on/off | Предварительный проход глубины. |  |
| `r2_zfill_depth` | 0.001…0.5 | Глубина предварительного прохода. |  |
| `r2_allow_r1_lights` | on/off | Использовать источники света R1. |  |
| `r2_gloss_factor` | 0…10 | Множитель блеска. |  |
| `r2_sun` | on/off | Солнце (направленный свет). |  |
| `r2_sun_details` | on/off | Тени от травы. |  |
| `r2_sun_focus` | on/off | Фокусировка карты теней солнца. |  |
| `r2_exp_donttest_shad` | on/off | Экспериментальное: не проверять затенённые источники. |  |
| `r2_sun_tsm` | on/off | Трапециевидные карты теней солнца (TSM). |  |
| `r2_sun_tsm_proj` | 0.001…0.8 | TSM: проекция. |  |
| `r2_sun_tsm_bias` | −0.5…0.5 | TSM: смещение. |  |
| `r2_sun_near` | 1…150 | Ближний каскад теней солнца, м. |  |
| `r2_sun_far` | 51…180 | Дальний каскад теней солнца, м. | не R1 |
| `r2_sun_near_border` | 0.5…1 | Граница ближнего каскада. |  |
| `r2_sun_depth_far_scale` | 0.5…1.5 | Смещение глубины дальних теней солнца: масштаб. |  |
| `r2_sun_depth_far_bias` | −0.5…0.5 | Смещение глубины дальних теней солнца: сдвиг. |  |
| `r2_sun_depth_near_scale` | 0.5…1.5 | Смещение глубины ближних теней солнца: масштаб. |  |
| `r2_sun_depth_near_bias` | −0.5…0.5 | Смещение глубины ближних теней солнца: сдвиг. |  |
| `r2_sun_lumscale` | −1…3 | Яркость солнца. |  |
| `r2_sun_lumscale_hemi` | 0…3 | Яркость рассеянного света неба. |  |
| `r2_sun_lumscale_amb` | 0…3 | Яркость фонового света. |  |
| `r2_aa` | on/off | Сглаживание по краям (edge AA). |  |
| `r2_aa_kernel` | 0.3…0.7 | Ширина сглаживания. |  |
| `r2_mblur` | 0…1 | Размытие в движении (нужен ключ `-mblur`). |  |
| `r2_gi` | on/off | Экспериментальное глобальное освещение. |  |
| `r2_gi_clip` | ε…0.1 | GI: отсечение. |  |
| `r2_gi_depth` | 1…5 | GI: глубина отражений. |  |
| `r2_gi_photons` | 8…256 | GI: число фотонов. |  |
| `r2_gi_refl` | ε…0.99 | GI: отражательная способность. |  |
| `r2_wait_sleep` | 0/1 | Спать при ожидании GPU-запросов. |  |
| `r2_wait_timeout` | 100…1000 | Таймаут ожидания GPU-запросов, мс. |  |
| `r2_dhemi_count` | 4…25 | Рассеянный свет динамики: число выборок. | не в Retail |
| `r2_dhemi_sky_scale` | 0…100 | Рассеянный свет динамики: вклад неба. | не в Retail |
| `r2_dhemi_light_scale` | 0…100 | Рассеянный свет динамики: вклад источников. | не в Retail |
| `r2_dhemi_light_flow` | 0…1 | Рассеянный свет динамики: перетекание. | не в Retail |
| `r2_dhemi_smooth` | 0…10 | Рассеянный свет динамики: сглаживание. | не в Retail |
| `r2_shadow_cascede_zcul` | on/off | Z-отсечение каскадов теней солнца. | не в Retail |
| `r2_shadow_cascede_old` | on/off | Старая схема каскадов теней. | не в Retail |
| `r2_ls_depth_scale` | 0.5…1.5 | Смещение глубины теней: масштаб. |  |
| `r2_ls_depth_bias` | −0.5…0.5 | Смещение глубины теней: сдвиг. |  |
| `r2_parallax_h` | 0…0.5 | Высота параллакса. |  |
| `r2_slight_fade` | 0.2…1 | Затухание мелких источников света. |  |
| `r2_smap_size` | 256…16384 (шаг ~1024) | Размер карты теней (игнорируется, если задан ключ `-smapNNNN`). |  |
| `r2_aa_break` | x, y, z | Edge AA: порог разрыва (вектор). |  |
| `r2_aa_weight` | x, y, z | Edge AA: веса (вектор). |  |
| `r2_dof` | near, focus, far | Глубина резкости: ближняя граница, фокус, дальняя граница разом (не сохраняется). |  |
| `r2_dof_near` | в пределах `r2_dof` | Глубина резкости: ближняя граница. |  |
| `r2_dof_focus` | в пределах `r2_dof` | Глубина резкости: фокус. |  |
| `r2_dof_far` | в пределах `r2_dof` | Глубина резкости: дальняя граница. |  |
| `r2_dof_kernel` | 0…10 | Глубина резкости: размер ядра. |  |
| `r2_dof_sky` | −10000…10000 | Глубина резкости: дистанция неба. |  |
| `r2_dof_enable` | on/off | Глубина резкости. |  |
| `r2_volumetric_lights` | on/off | Объёмный свет. |  |
| `r2_sun_shafts` | `st_opt_off/low/medium/high` | Солнечные лучи. |  |
| `r2_ssao_mode` | `disabled`, `default`, `hdao`, `hbao` | Алгоритм SSAO. |  |
| `r2_ssao` | `st_opt_off/low/medium/high/ultra` | Качество SSAO. |  |
| `r2_ssao_blur` | on/off | SSAO: размытие (нужен перезапуск). |  |
| `r2_ssao_opt_data` | on/off | SSAO: оптимизированные данные (нужен перезапуск). |  |
| `r2_ssao_half_data` | on/off | SSAO: половинное разрешение (нужен перезапуск). |  |
| `r2_ssao_hbao` | on/off | SSAO: HBAO (нужен перезапуск). |  |
| `r2_ssao_hdao` | on/off | SSAO: HDAO (нужен перезапуск). |  |
| `r2_steep_parallax` | on/off | Крутой параллакс (steep parallax). |  |
| `r2_detail_bump` | on/off | Рельеф детальных текстур. |  |
| `r2_sun_quality` | `st_opt_low/medium/high/ultra/extreme` | Качество теней солнца. |  |
| `r2_soft_water` | on/off | Мягкие края воды (нужен перезапуск). |  |
| `r2_soft_particles` | on/off | Мягкие частицы (нужен перезапуск). |  |
| `r2_mt_calculate` | 0/1 | Расчёт видимости в отдельной задаче. |  |
| `r2_mt_render` | 0/1 | Многопоточная запись команд рендера (только R4). | только R4 |

## Рендер: R3/R4

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `r4_enable_tessellation` | on/off | Тесселяция (нужен перезапуск). |  |
| `r4_wireframe` | on/off | Каркас основного прохода (на лету). |  |
| `r4_light_only` | on/off | Показывать только освещение. |  |
| `r4_flat_normals` | on/off | Плоские нормали (без карт нормалей). |  |
| `r3_water_refl` | `st_opt_off/low/medium/high/ultra` | Качество отражений в воде. |  |
| `r3_water_refl_half_depth` | on/off | Отражения: глубина в половинном разрешении. |  |
| `r3_water_refl_jitter` | on/off | Отражения: дрожание выборки. |  |
| `r3_msaa` | `st_opt_off`, `2x`, `4x`, `8x` | MSAA. |  |
| `r3_gbuffer_opt` | on/off | Упакованный G-буфер. |  |
| `r3_use_dx10_1` | on/off | Возможности DX10.1. |  |
| `r3_msaa_alphatest` | `st_opt_off`, `st_opt_atest_msaa_dx10_0`, `st_opt_atest_msaa_dx10_1` | MSAA для альфа-теста. |  |
| `r3_minmax_sm` | `off`, `on`, `auto`, `autodetect` | Min/max-оптимизация карт теней. |  |
| `r3_fog_reload` | — | Перечитать настройки объёмного тумана на ходу. | не в Retail, R3/R4 |
| `r3_dynamic_wet_surfaces` | on/off | Мокрые поверхности в дождь. |  |
| `r3_dynamic_wet_surfaces_near` | 5…70 | Мокрые поверхности: ближняя граница, м. |  |
| `r3_dynamic_wet_surfaces_far` | 20…100 | Мокрые поверхности: дальняя граница, м. |  |
| `r3_dynamic_wet_surfaces_sm_res` | 64…2048 | Мокрые поверхности: разрешение карты. |  |
| `r3_volumetric_smoke` | on/off | Объёмный дым. |  |

## Звук

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `snd_volume_eff` | 0…1 | Громкость эффектов. |  |
| `snd_volume_music` | 0…1 | Громкость музыки. |  |
| `snd_restart` | — | Пересоздать звуковое устройство; играющие звуки продолжаются. |  |
| `snd_efx` | on/off | EFX/EAX на OpenAL. |  |
| `snd_use_float32` | on/off | 32-битный float PCM вместо 16-битного. |  |
| `snd_voices` | 0…512 | Голосов одновременно; 0 — сколько даст устройство (до 128). |  |
| `snd_backend` | `miniaudio` (по умолчанию), `openal`, `null` | Бэкенд звука; применяется `snd_restart` (на уровне тоже). Не открылся — следующий по цепочке miniaudio → openal → null. См. `doc/modding_sound.md`. |  |
| `snd_env_probe` | 0/1 | Среда слушателя по геометрии уровня там, где нет `level.snd_env`. |  |
| `snd_env_gain` | −20…20 | Громкость реверба поверх пресета, дБ. |  |
| `snd_echo_gain` | −40…20 | Громкость эха громких звуков снаружи, дБ; −40 — выкл (miniaudio). |  |
| `snd_deafness` | 0…3 | Множитель дозы оглушения игрока; 0 — выкл (miniaudio). |  |
| `snd_propagation` | 0/1 | Задержка звука с расстоянием, d/343 с (miniaudio). |  |
| `snd_channels` | 0, 2, 4, 6, 8 | Каналы выхода miniaudio: 0 — как у устройства, 2 — стерео, 4 — квадро, 6 — 5.1, 8 — 7.1. Нужен `snd_restart`. |  |
| `snd_env_force` | имя пресета / `off` | Принудительная среда по имени пресета (проверить реверб на слух); `off` — снять. |  |
| `snd_device` | список устройств | Устройство вывода. |  |

## Ввод и привязки

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `mouse_invert` | on/off | Инверсия мыши по вертикали. |  |
| `mouse_sens` | 0.001…0.6 | Чувствительность мыши. |  |
| `gamepad_invert_x` | on/off | Геймпад: инверсия по X. |  |
| `gamepad_invert_y` | on/off | Геймпад: инверсия по Y. |  |
| `gamepad_stick_sens_x` | 0.00001…2 | Геймпад: чувствительность стика по X. |  |
| `gamepad_stick_sens_y` | 0.00001…2 | Геймпад: чувствительность стика по Y. |  |
| `gamepad_stick_inner_deadzone` | 0…1 | Геймпад: внутренняя мёртвая зона стика. |  |
| `gamepad_stick_outer_deadzone` | 0…1 | Геймпад: внешняя мёртвая зона стика. |  |
| `gamepad_sensor_sens` | 0.01…3 | Геймпад: чувствительность гироскопа. |  |
| `gamepad_sensor_deadzone` | 0.001…1 | Геймпад: мёртвая зона гироскопа. |  |
| `gamepad_sensors_enable` | on/off | Геймпад: гироскоп. |  |
| `gamepad_cursor_autohide_time` | 0.5…3 | Геймпад: через сколько секунд прятать курсор. |  |
| `input_exclusive_mode` | on/off | Эксклюзивный захват ввода. |  |
| `bind` | действие клавиша | Назначить действию основную клавишу: `bind <действие> <клавиша>`. |  |
| `bind_sec` | действие клавиша | Назначить действию вторую клавишу. |  |
| `bind_gpad` | действие кнопка | Назначить действию кнопку геймпада. |  |
| `unbind` | клавиша | Снять основную клавишу. |  |
| `unbind_sec` | клавиша | Снять вторую клавишу. |  |
| `unbind_gpad` | кнопка | Снять кнопку геймпада. |  |
| `unbindall` | — | Снять все привязки. |  |
| `default_controls` | — | Вернуть привязки по умолчанию. |  |
| `list_actions` | — | Список действий, которые можно привязать. |  |
| `bind_list` | — | Список текущих привязок. |  |
| `bind_console` | команда клавиша | Привязать консольную команду к клавише: `bind_console <команда…> <клавиша>`. |  |
| `unbind_console` | клавиша | Снять консольную команду с клавиши. |  |
| `con_sensitive` | 0.01…1 | Чувствительность мыши в консоли. |  |

## Камера и HUD

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `cam_inert` | 0…1 | Инерция камеры. |  |
| `cam_slide_inert` | 0…1 | Инерция камеры при скольжении. |  |
| `hud_weapon` | on/off | Показывать оружие в руках. |  |
| `hud_info` | on/off | Подписи над объектами. |  |
| `hud_draw` | on/off | Показывать HUD. |  |
| `hud_crosshair` | on/off | Прицел. |  |
| `hud_crosshair_dist` | on/off | Дистанция под прицелом. |  |
| `hud_left_handed` | on/off | Оружие в левой руке. |  |
| `hud_fov` | 0.1…1 | Угол обзора HUD (рук и оружия), доля. |  |
| `fov` | 5…180 | Угол обзора, градусы. |  |
| `demo_play` | имя[,повторы] | Проиграть запись камеры; после запятой — число повторов. |  |
| `demo_record` | имя | Записать полёт камеры в `$game_saves$/<имя>.xrdemo` (нужен загруженный уровень). |  |
| `demo_set_cam_position` | x, y, z | Поставить камеру записи в точку. |  |
| `cl_dynamiccrosshair` | on/off | Динамический прицел (расходится при движении). |  |
| `psp_cam_offset` | x, y, z | Смещение камеры от третьего лица (x, y, z). | не в Retail |

## Игра

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `g_crouch_toggle` | on/off | Присед переключением, а не удержанием. |  |
| `g_game_difficulty` | `gd_novice`, `gd_stalker`, `gd_veteran`, `gd_master` | Сложность. |  |
| `g_backrun` | on/off | Бег назад. |  |
| `g_multi_item_pickup` | on/off | Подбирать несколько предметов разом. |  |
| `jump_to_level` | имя уровня | Перейти на уровень (нужен A-Life). | не в Retail |
| `g_god` | on/off | Бессмертие. | не в Retail |
| `g_no_clip` | — | Полёт сквозь стены (переключатель). | не в Retail |
| `g_unlimitedammo` | on/off | Бесконечные патроны. | не в Retail |
| `g_spawn` | секция | Заспавнить объект по секции перед актёром. | не в Retail |
| `g_spawn_to_inventory` | секция | Заспавнить предмет в инвентарь актёра. | не в Retail |
| `time_factor` | 0.001…1000 | Скорость хода времени движка (всё, включая физику). | не в Retail |
| `g_autopickup` | on/off | Автоподбор предметов. |  |
| `g_dynamic_music` | on/off | Динамическая музыка боя. |  |
| `g_important_save` | on/off | Автосохранение в важные моменты сюжета. |  |
| `g_loading_stages` | on/off | Показывать стадии загрузки. |  |
| `g_always_use_attitude_sensors` | on/off | Гироскоп геймпада всегда, а не только в прицеле. |  |
| `g_use_tracers` | on/off | Трассеры пуль. |  |
| `g_inv_highlight_equipped` | 0/1 | Подсветка надетых предметов в инвентаре. |  |
| `g_first_person_death` | 0/1 | Смерть от первого лица. |  |
| `g_unload_ammo_after_pick_up` | 0/1 | Разряжать подобранное оружие. |  |
| `g_normalize_mouse_sens` | 0/1 | Одинаковая чувствительность мыши при разном FOV. |  |
| `g_normalize_upgrade_mouse_sens` | 0/1 | То же для прицелов с апгрейдами. |  |
| `g_p2_respawn_at_start` | 0/1 | Где возрождать второго игрока после смерти: 0 — рядом с актёром хоста, 1 — в стартовой точке уровня. Читается на хосте. |  |
| `g_look_intensity_min` | 10…100 | Геймпад: минимальная скорость обзора. |  |
| `g_look_intensity_max` | 10…100 | Геймпад: максимальная скорость обзора. |  |
| `g_look_intensity_step` | 0…10 | Геймпад: шаг ускорения обзора. |  |
| `g_cursor_intensity_min` | 1…100 | Геймпад: минимальная скорость курсора. |  |
| `g_cursor_intensity_max` | 1…100 | Геймпад: максимальная скорость курсора. |  |
| `g_cursor_intensity_step` | 0…10 | Геймпад: шаг ускорения курсора. |  |
| `dbg_cleanup_tasks` | — | Убрать завершённые и проваленные задания из ПДА. |  |
| `start_time_single` | `Г.М.Д ч:м:с.мс` | Начальная дата и время игры. | не в Retail |
| `time_factor_single` | 0…1000 | Скорость игрового времени (сутки) в одиночной игре. | не в Retail |
| `wpn_aim_toggle` | 0/1 | Прицеливание переключением, а не удержанием. |  |
| `g_sleep_time` | 1…24 | Длительность сна по умолчанию, ч. |  |
| `slot_0` | секция | Предмет быстрого слота 1 (секция). |  |
| `slot_1` | секция | Предмет быстрого слота 2. |  |
| `slot_2` | секция | Предмет быстрого слота 3. |  |
| `slot_3` | секция | Предмет быстрого слота 4. |  |
| `keypress_on_start` | 0/1 | Ждать нажатия клавиши после загрузки уровня. |  |

## Интерфейс

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `ui_style` | список стилей | Стиль интерфейса. |  |
| `ui_restart` | — | Перезагрузить интерфейс. |  |
| `ui_time_factor` | 0.001…1 | Замедление времени, пока открыт интерфейс. |  |
| `time_dilation_inventory` | on/off | Замедлять время в инвентаре. |  |
| `time_dilation_pda` | on/off | Замедлять время в ПДА. |  |
| `mm_net_player_name` | строка до 64 символов | Имя игрока в сетевом меню. |  |

## ИИ и A-Life

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `al_time_factor` | число | Скорость времени A-Life. | не в Retail |
| `al_switch_distance` | число | Радиус перехода объектов в онлайн, м (не меньше 2). | не в Retail |
| `al_process_time` | число | Время на обновление A-Life за кадр, мс. | не в Retail |
| `al_objects_per_update` | число | Объектов A-Life за одно обновление. | не в Retail |
| `al_switch_factor` | число | Гистерезис перехода онлайн/офлайн. | не в Retail |
| `mt_ai_vision` | on/off | Зрение ИИ в отдельной задаче. | не в Retail |
| `mt_level_path` | on/off | Поиск пути по уровню в отдельной задаче. | не в Retail |
| `mt_detail_path` | on/off | Детальный путь в отдельной задаче. | не в Retail |
| `mt_object_handler` | on/off | Обработчик объектов ИИ в отдельной задаче. | не в Retail |
| `mt_sound_player` | on/off | Звуки НПС в отдельной задаче. | не в Retail |
| `mt_bullets` | on/off | Пули в отдельной задаче. | не в Retail |
| `mt_script_gc` | on/off | Сборка мусора Lua в отдельной задаче. | не в Retail |
| `mt_level_sounds` | on/off | Звуки уровня в отдельной задаче. | не в Retail |
| `mt_alife` | on/off | A-Life в отдельной задаче. | не в Retail |
| `mt_map` | on/off | Карта (метки) в отдельной задаче. | не в Retail |
| `ai_obstacles_avoiding` | on/off | Обход препятствий. | не в Retail |
| `ai_obstacles_avoiding_static` | on/off | Обход статических препятствий. | не в Retail |
| `ai_use_smart_covers` | on/off | Смарт-укрытия. | не в Retail |
| `ai_use_smart_covers_animation_slots` | on/off | Слоты анимаций смарт-укрытий. | не в Retail |
| `ai_smart_factor` | 0…1000000 | Вес выбора смарт-укрытия. | не в Retail |
| `ai_ignore_actor` | on/off | ИИ не замечает актёра. | не в Retail |
| `ai_use_torch_dynamic_lights` | on/off | Фонари НПС дают динамический свет. |  |
| `ai_trace` | 1/0 | Писать решения ИИ в `logs/xray_ai_trace.txt` (сравнение до/после правки). |  |
| `alife_online_update` | 1/0 | Держать онлайновые объекты в расписании A-Life (выбор работы без офлайн-движения, шаг 4a). |  |
| `ai_stalker_remote` | 0/1/2 | Сталкеры на клиенте: 0 — как есть; 1 — марионетка, никто не думает; 2 — марионетка, думает сторона симуляции (шов в одном процессе, шаг 8a). |  |
| `ai_use_old_vision` | 0/1 | Старая модель зрения НПС. |  |
| `ai_die_in_anomaly` | 0/1 | НПС могут погибнуть в аномалии. |  |
| `ai_aim_predict_time` | 0…10 | Упреждение прицеливания НПС, с. |  |
| `ai_aim_use_smooth_aim` | 0/1 | Плавное наведение НПС. |  |
| `ai_aim_min_speed` | 0…10π | Наведение: минимальная скорость. |  |
| `ai_aim_min_angle` | 0…10π | Наведение: минимальный угол. |  |
| `ai_aim_max_angle` | 0…10π | Наведение: максимальный угол. |  |

## Скрипты Lua

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `lua_debug` | on/off | Отладочный режим Lua. |  |
| `lua_dump_depth` | 0…16 | Глубина вывода таблиц в лог. |  |
| `lua_gc_method` | `gc_disable`, `gc_step`, `gc_timeout`, `gc_full` | Сборка мусора Lua: выкл, по шагам, по таймауту; `gc_full` — полный цикл сейчас. |  |
| `lua_gcstep` | 1…1000 | Размер шага сборки мусора. |  |
| `lua_gc_timeout` | 1000…16000 | Бюджет сборки мусора, мкс. |  |
| `run_script` | имя скрипта | Выполнить скрипт из `$game_scripts$`. | не в Retail |
| `run_string` | код | Выполнить строку Lua. | не в Retail |
| `lua_profiler_status` | — | Состояние профайлера Lua. |  |
| `lua_profiler_start` | — | Запустить профайлер Lua (режим по умолчанию — hook). |  |
| `lua_profiler_start_sampling_mode` | [интервал] | Запустить профайлер в режиме выборки (LuaJIT). |  |
| `lua_profiler_start_hook_mode` | — | Запустить профайлер в режиме hook. |  |
| `lua_profiler_stop` | — | Остановить профайлер. |  |
| `lua_profiler_reset` | — | Сбросить собранное. |  |
| `lua_profiler_log` | [число строк] | Вывести отчёт в лог. |  |
| `lua_profiler_save` | — | Сохранить отчёт в файл. |  |

## Физика

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `ph_frequency` | 50…200 | Частота шага физики, Гц. |  |
| `ph_iterations` | 15…50 | Итераций решателя ODE за шаг. |  |
| `ph_backend` | `ode`, `jolt` | Бэкенд физики (net244). Применяется при загрузке уровня, не на лету. `jolt` — пока мир Jolt со статикой уровня и капсулами персонажей рядом с ODE (P2.3), предметы ещё на ODE. Ключ `-ph_jolt` включает независимо от сохранённого. По умолчанию `ode`. |  |
| `ph_actor_smooth` | 0, 1 | Плавное движение актёра (net247): без обрыва скорости после полёта, мягкий предел скорости по горизонтали, приземление без трения, подъём на ступеньку до 0.4 м, прижатие к земле при сходе с уступа до 0.4 м, прыжок не множит скорость. 0 — как в оригинале. По умолчанию 0 (с net247b: разгон до 10–14 м/с). |  |
| `ph_actor_move` | 0, 1 | Движение актёра (net248): 1 — капсула Jolt CharacterVirtual и правила Source/CS (скольжение, ступенька, прижатие к полу, банни-хоп во всех режимах); С net249 — и на лестнице, в воде, в зоне без гравитации. 0 — персонаж ODE, как в оригинале. Мир Jolt со статикой уровня создаётся и при `ph_backend ode`. Включать до загрузки уровня. По умолчанию 1. |  |
| `ph_mv_accel` | 0…50 | Разгон на земле, 1/с (`sv_accelerate`). По умолчанию 5.5. |  |
| `ph_mv_friction` | 0…50 | Трение на земле, 1/с (`sv_friction`). По умолчанию 5.2. |  |
| `ph_mv_stopspeed` | 0…10 | Скорость, ниже которой трение гасит как на ней, м/с (`sv_stopspeed`). По умолчанию 1.5. |  |
| `ph_mv_airaccel` | 0…200 | Разгон в воздухе (`sv_airaccelerate`). По умолчанию 12. |  |
| `ph_mv_aircap` | 0…20 | Потолок проекции скорости на желаемое направление в воздухе, м/с (30 u/s в CS): чем больше, тем щедрее разгон стрейфом. По умолчанию 0.76. |  |
| `ph_mv_step` | 0…1 | Высота ступеньки, которую берёт шаг, м. По умолчанию 0.45. |  |
| `ph_mv_stick` | 0…1 | Прижатие к полу при сходе с опоры (спуск, край ступеньки), м. По умолчанию 0.35. |  |
| `ph_mv_maxspeed` | 1…50 | Предел скорости по горизонтали, м/с. По умолчанию 15. |  |
| `ph_mv_smooth` | 0…0.5 | Сглаживание камеры на ступеньке, с (0 — без). По умолчанию 0.06. |  |
| `ph_mv_grace` | 0…20 | Шагов физики (по 10 мс) без трения после приземления — прыжок в следующий кадр не теряет скорость. По умолчанию 4. |  |
| `ph_mv_water` | 0…1 | Замедление в воде и болоте (net249): желаемая скорость × (1 − значение × (1 − flotation материала) × глубина); глубина считается от 15 см (лужа не замедляет) до 60 см над ступнями. 0 — без замедления. По умолчанию 0.5. |  |
| `ph_car_wheel_fix` | 0, 1 | Мягкость контакта колеса машины (net253): 1 — по задумке (cfm и erp из `spring_factor`/`damping_factor` колеса), 0 — как в оригинале (cfm делится на `damping_factor` дважды, erp не меняется). По умолчанию 0. |  |
| `g_spawn_vehicle` | секция [м] | Транспорт перед актёром по взгляду, на земле (net253–254), через ALife — только в процессе-сервере (одиночная игра без `-headless`); у клиента удалённого сервера — сообщение в лог, спавн — ключом `-spawn_vehicle` у сервера. Расстояние 2…50 м, по умолчанию 6. |  |

## Сеть

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `net_dedicated_sleep` | 0…64 | Сон выделенного сервера за кадр, мс. |  |
| `net_dbg_dump_export_obj` | 0/1 | Дамп экспорта объектов. |  |
| `net_dbg_dump_import_obj` | 0/1 | Дамп импорта объектов. |  |
| `sv_console_update_rate` | 1…100 | Частота обновления текстовой консоли сервера (Windows). | Windows |
| `sv_dedicated_server_update_rate` | 1…1000 | Частота обновления выделенного сервера, Гц. |  |
| `net_cl_interpolation` | −1…1 | Интерполяция позиций на клиенте. |  |
| `net_cl_icurvetype` | 0/1/2 | Тип кривой интерполяции. |  |
| `net_cl_icurvesize` | 0…2000 | Размер кривой интерполяции, точек. |  |
| `net_cl_resync` | — | Пересинхронизировать клиента. |  |
| `net_cl_clearstats` | — | Сбросить сетевую статистику клиента. |  |
| `net_sv_clearstats` | — | Сбросить сетевую статистику сервера. |  |
| `net_sv_update_rate` | 1…100 | Частота обновлений сервера. |  |
| `net_sv_pending_lim` | 0…10 | Предел неподтверждённых пакетов сервера. |  |
| `net_sv_gpmode` | 0/1/2 | Режим гарантированной доставки. |  |
| `net_sv_log_data` | on/off | Лог пакетов сервера. |  |
| `net_cl_log_data` | on/off | Лог пакетов клиента. |  |
| `g_eventdelay` | 0…1000 | Задержка игровых событий, мс. |  |
| `sv_kick_id` | ID | Отключить игрока по ID сессии (список — `sv_listplayers`). |  |
| `sv_listplayers` | — | Список игроков. |  |
| `cl_cod_pickup_mode` | 0/1 | Подбор предметов в стиле CoD (наследие мультиплеера). |  |
| `sv_remove_weapon` | −1…1 | Удаление брошенного оружия (наследие мультиплеера). |  |
| `sv_remove_corpse` | −1…1 | Удаление трупов (наследие мультиплеера). |  |
| `sv_no_auth_check` | 0/1 | Не проверять геймдату клиента. | не в Retail |
| `sv_ignore_version_mismatch` | 0/1 | Пускать клиента другой версии. | не в Retail |
| `net_dbg_dump_update_write` | 0/1 | Дамп записи обновлений объектов. |  |
| `net_dbg_dump_update_read` | 0/1 | Дамп чтения обновлений объектов. |  |
| `get_server_address` | — | Адрес сервера. |  |
| `sv_client_reconnect_time` | 0…60 | Время на переподключение клиента, с. |  |
| `sv_max_ping_limit` | 1…2000 | Предел пинга клиента, мс. |  |
| `net_compressor_status` | `info`, `info_full`, `on`, `off` | Состояние сжатия трафика. |  |
| `net_compressor_enabled` | 0/1 | Сжатие трафика. |  |
| `net_compressor_gather_stats` | 0/1 | Собирать статистику сжатия. |  |
| `sv_write_update_bin` | 0/1 | Писать обновления сервера в файл. |  |
| `sv_traffic_optimization_level` | 0…7 | Уровень оптимизации трафика (битовая маска доступных). |  |

## SDK

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `sdk_trace` | 0/1 | Диагностика SDK в лог. |  |
| `sdk_spawn_budget` | 0…200 | Бюджет разбора спавнов за кадр в SDK, мс (0 — как в оригинале). |  |
| `g_sdk_throw_speed` | 0.5…60 | Скорость броска предмета из руки SDK, м/с (одна для всех масс). |  |

## Статистика и диагностика

| Команда | Значения | Что делает | Сборка |
|---|---|---|---|
| `rs_stats` | on/off | Статистика кадра на экране. |  |
| `stat_dump` | [N] (1…2000, 120) | Вывести покадровую статистику в лог за N кадров. |  |
| `rs_fps` | on/off | FPS на экране. |  |
| `rs_fps_graph` | on/off | График FPS. |  |
| `rs_cam_pos` | on/off | Координаты камеры на экране. |  |
| `stat_memory` | — | Статистика памяти в лог. |  |

## Только в Debug-сборке

Есть только при `DEBUG` (конфигурация Debug). Имена — для поиска в `help` и исходниках.

- **Потоки движка.** Частицы, звук, физика, сеть в отдельных задачах. `mt_particles`, `mt_sound`, `mt_physics`, `mt_network`.
- **Строки и события.** Проверка и дамп пула строк; список событий движка и отправка события. `dbg_str_check`, `dbg_str_dump`, `e_list`, `e_signal`.
- **Рендер.** Очистка back buffer, показ окклюзии, служебные параметры LOD/декалей/травы, статистика моделей, NV depth bounds, многопоточный расчёт R2. `rs_clear_bb`, `rs_occ_draw`, `build_ssa`, `r__lsleep_frames`, `r__ssa_glod_start`, `r__ssa_glod_end`, `r__wallmark_shift_pp`, `r__wallmark_shift_v`, `stat_models`, `r__detail_l_ambient`, `r__detail_l_aniso`, `r2_use_nvdbt`, `r2_mt`.
- **Звук.** Отрисовка звуков на экране: радиусы и подписи. `snd_stats`, `snd_stats_min_dist`, `snd_stats_max_dist`, `snd_stats_ai_dist`, `snd_stats_info_name`, `snd_stats_info_object`.
- **Прочее движка.** Яркость солнечных лучей, глубина цвета, строк в окне ошибки, открытые файлы, лог уничтожения объектов, красный текст статистики. `r__sunshafts_intensity`, `vid_bpp`, `error_line_count`, `dump_open_files`, `debug_destroy`, `debug_show_red_text`.
- **A-Life.** Построить путь A-Life. `al_path`.
- **ИИ: отладка.** Отладочные флаги и рисование ИИ: мозг, движение, зрение, GOAP, укрытия, анимации, граф игры, узлы, двери, взгляд. `ai_debug`, `ai_dbg_brain`, `ai_dbg_motion`, `ai_dbg_frustum`, `ai_dbg_funcs`, `ai_dbg_alife`, `ai_dbg_goap`, `ai_dbg_goap_script`, `ai_dbg_goap_object`, `ai_dbg_cover`, `ai_dbg_anim`, `ai_dbg_vision`, `ai_dbg_monster`, `ai_dbg_stalker`, `ai_stats`, `ai_dbg_destroy`, `ai_dbg_serialize`, `ai_dbg_dialogs`, `ai_dbg_infoportion`, `ai_draw_game_graph`, `ai_draw_game_graph_stalkers`, `ai_draw_game_graph_objects`, `ai_draw_game_graph_real_pos`, `ai_draw_visibility_rays`, `ai_animation_stats`, `ai_draw_game_graph_all`, `ai_draw_game_graph_current_level`, `ai_draw_game_graph_level`, `ai_dbg_inactive_time`, `ai_dbg_node`, `ai_monster_info`, `ai_show_animation_stats`, `ai_smart_cover_animation_speed_factor`, `ai_dbg_sight`, `ai_debug_doors`.
- **Скриптовый отладчик.** Внешний отладчик Lua (сборка с `USE_DEBUGGER`). `script_debug_break`, `script_debug_stop`, `script_debug_restart`.
- **Физика.** Гравитация, масштаб времени физики, разрушение, отрисовка контактов, AABB, треугольников, центров масс, IK, машин, взрывов. `ph_gravity`, `ph_timefactor`, `ph_break_common_factor`, `ph_rigid_break_weapon_factor`, `ph_tri_clear_disable_count`, `ph_tri_query_ex_aabb_rate`, `dbg_draw_ph_contacts`, `dbg_draw_ph_enabled_aabbs`, `dbg_draw_ph_intersected_tries`, `dbg_draw_ph_saved_tries`, `dbg_draw_ph_tri_trace`, `dbg_draw_ph_positive_tries`, `dbg_draw_ph_negative_tries`, `dbg_draw_ph_tri_test_aabb`, `dbg_draw_ph_tries_changes_sign`, `dbg_draw_ph_tri_point`, `dbg_draw_ph_explosion_position`, `dbg_draw_ph_statistics`, `dbg_draw_ph_mass_centres`, `dbg_draw_ph_death_boxes`, `dbg_draw_ph_hit_app_pos`, `dbg_draw_ph_cashed_tries_stats`, `dbg_draw_ph_car_dynamics`, `dbg_draw_ph_car_plots`, `dbg_ph_ladder`, `dbg_draw_ph_explosions`, `dbg_draw_car_plots_all_trans`, `dbg_draw_ph_zbuffer_disable`, `dbg_ph_obj_collision_damage`, `dbg_ph_ik`, `dbg_ph_ik_off`, `dbg_draw_ph_ik_goal`, `dbg_ph_ik_limits`, `dbg_ph_character_control`, `dbg_draw_ph_ray_motions`, `dbg_ph_vel_collid_damage_to_display`, `dbg_draw_bullet_hit`, `dbg_draw_fb_crosshair`, `dbg_track_obj`, `dbg_ph_actor_restriction`, `dbg_draw_ph_hit_anims`, `dbg_draw_ph_ik_limits`, `dbg_draw_ph_ik_predict`, `dbg_draw_ph_ik_collision`, `dbg_draw_ph_ik_shift_object`, `dbg_draw_ph_ik_blending`, `dbg_ph_cashed_clear`, `air_resistance_epsilon`, `g_bullet_time_factor`.
- **Анимации и IK.** Хит-анимации, IK ног и камеры, отслеживание блендов объекта, анимации смерти, дамп костей. `hit_anims_power`, `hit_anims_rotational_power`, `hit_anims_side_sensitivity_threshold`, `hit_anims_channel_factor`, `hit_anims_block_blend`, `hit_anims_reduce_blend`, `hit_anims_reduce_blend_factor`, `hit_anims_tune`, `debug_dump_model_bones`, `dbg_draw_character_bones`, `dbg_draw_character_physics`, `dbg_draw_character_binds`, `dbg_draw_character_physics_pones`, `ik_cam_shift`, `ik_cam_shift_tolerance`, `ik_cam_shift_speed`, `ik_cam_shift_interpolation`, `dbg_draw_doors`, `ik_allign_free_foot`, `ik_local_blending`, `ik_blend_free_foot`, `ik_collide_blend`, `dbg_draw_ragdoll_spawn`, `debug_step_info`, `debug_step_info_load`, `debug_character_material_load`, `dbg_draw_camera_collision`, `camera_collision_character_shift_z`, `camera_collision_character_skin_depth`, `dbg_draw_animation_movement_controller`, `dbg_track_obj_blends_bp_0`, `dbg_track_obj_blends_bp_1`, `dbg_track_obj_blends_bp_2`, `dbg_track_obj_blends_bp_3`, `dbg_track_obj_blends_motion_name`, `dbg_track_obj_blends_time`, `dbg_track_obj_blends_ammount`, `dbg_track_obj_blends_mix_params`, `dbg_track_obj_blends_flags`, `dbg_track_obj_blends_state`, `dbg_track_obj_blends_dump`, `stalker_death_anim`, `death_anim_debug`, `death_anim_velocity`, `dbg_imotion_draw_velocity`, `dbg_imotion_collide_debug`, `dbg_imotion_draw_skeleton`, `dbg_imotion_draw_velocity_scale`, `dbg_show_ani_info`, `dbg_dump_physics_step`, `dbg_bones_snd_player`.
- **Сетевая отладка.** Частота клиента, размеры пакетов, число объектов, эмуляция пинга. `net_cl_update_rate`, `net_cl_pending_lim`, `net_dump_size`, `net_dbg_objects`, `cl_dbg_min_ping`, `cl_dbg_max_ping`, `rank_for_buymenu`.
- **Дампы и прочее.** Отрисовка актёров, зон, предметов, точек возрождения; статистика smart_cast; дампы инфопорций, заданий, меток карты, существ и объектов; падение по команде (`crash`); шрифты; апгрейды; `dbg_var`. `debug_fonts`, `dbg_adjust_attachable_item`, `show_smart_cast_stats`, `clear_smart_cast_stats`, `dbg_draw_actor_alive`, `dbg_draw_actor_dead`, `dbg_draw_customzone`, `dbg_draw_teamzone`, `dbg_draw_invitem`, `dbg_draw_actor_phys`, `dbg_draw_customdetector`, `dbg_destroy`, `dbg_draw_autopickupbox`, `dbg_draw_rp`, `dbg_draw_climbable`, `dbg_draw_skeleton`, `dbg_var`, `dbg_text_height_scale`, `dump_infos`, `dump_tasks`, `dump_map`, `dump_creatures`, `crash`, `dump_all_objects`, `inv_upgrades_hierarchy`, `inv_upgrades_cur_item`, `inv_upgrades_log`, `inv_drop_all_items`.
