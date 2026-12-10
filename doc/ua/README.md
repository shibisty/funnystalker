# Документація xray-1.7

> Мови: [English](../en/README.md) (основна) · [Русский](../ru/README.md) · **Українська**
> Переклад з англійського оригіналу; у разі розбіжностей правильний англійський.

Почніть із чекпоінта: **[TODO.md](TODO.md)** — поточний фокус, стан кожної області, що далі,
неперевірені кроки та кандидати на прибирання.

## Документи за областями

Кожен документ області має однакові розділи: Коротко · Мапа коду · Зроблено · В роботі · Плани (Далі / Пізніше /
Ідеї) · Відомі проблеми та борги · Як запускати й перевіряти · Детальні документи · Нотатки для AI-агентів (чекпоінт).

| Область | Документ |
|---|---|
| Ядро, фреймворк, потоки, ресурси, перехоплення помилок | [core.md](core.md) |
| Рендер: DG, NG, бекенди Diligent, GPU-driven, VG, GI | [render.md](render.md) |
| Фізика та руйнування (Jolt) | [physics.md](physics.md) |
| Анімація (ozz) | [animation.md](animation.md) |
| Аудіо (miniaudio, акустика) | [audio.md](audio.md) |
| Мережа та мультиплеєр (сервер, puppet-клієнти, `mp/`) | [network.md](network.md) |
| ШІ та A-Life | [ai.md](ai.md) |
| Гра (xrGame, `xrGameplay`, блюпринти) | [game.md](game.md) |
| Світ (погода, умови, шари, вода, рослинність) | [world.md](world.md) |
| UI (RmlUi + QuickJS, блюпринти екранів) | [ui.md](ui.md) |
| Ефекти (частинки, вогонь, дощ, сліди на поверхнях) | [fx.md](fx.md) |
| Асети, імпорт і моддинг (B3, `level.vg`, glTF, формати модів) | [assets.md](assets.md) |
| Інструменти, SDK, тестування та CI | [tools.md](tools.md) |

## Глибші документи (російською)

Документи областей посилаються на них. Вони лишаються за своїми шляхами в `doc/`, бо на них посилається вихідний код.

* **Журнал робіт** — [`roadmap.md`](../roadmap.md): кожен крок `netNNN` із вимірюванням, причиною, виправленням і результатом.
* **Плани** — `*_plan.md` (по одному на напрям: `render_plan`, `dg_plan`, `ng_plan`, `gpu_driven_plan`, `vulkan_plan`,
  `gi_plan`, `physics_plan`, `sound_plan`, `ui_plan`, `ui_split_plan`, `game_plan`, `world_layers_plan`,
  `framework_plan`, `architecture_plan`, `threads_plan`, `test_plan`, …).
* **Для модерів** — `modding_physics.md`, `modding_sound.md`, `modding_fire.md`, `modding_ui.md`,
  `modding_assets.md`.
* **Довідники** — [`console_commands.md`](../console_commands.md), [`launch_params.md`](../launch_params.md),
  [`modules.md`](../modules.md) (генерується).
* **Діаграми** — [`architecture-layers.svg`](../architecture-layers.svg),
  [`architecture-runtime.svg`](../architecture-runtime.svg), [`architecture-render.svg`](../architecture-render.svg),
  [`architecture-target.svg`](../architecture-target.svg), [`world_layers.svg`](../world_layers.svg)
  (генеруються скриптами в `tools/deps`).
