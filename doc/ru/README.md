# Документация xray-1.7

> Языки: [English](../en/README.md) (основной) · **Русский** · [Українська](../ua/README.md)
> Перевод с английского оригинала; при расхождении верен английский.

Начните с чекпоинта: **[TODO.md](TODO.md)** — текущий фокус, состояние каждой области, что дальше,
непроверенные шаги и кандидаты на уборку.

## Документы по областям

У каждого документа области одинаковые разделы: Кратко · Карта кода · Сделано · В работе · Планы (Дальше / Позже /
Идеи) · Известные проблемы и долги · Как запускать и проверять · Подробные документы · Заметки для AI-агентов (чекпоинт).

| Область | Документ |
|---|---|
| Ядро, фреймворк, потоки, ресурсы, перехват ошибок | [core.md](core.md) |
| Рендер: DG, NG, бэкенды Diligent, GPU-driven, VG, GI | [render.md](render.md) |
| Физика и разрушения (Jolt) | [physics.md](physics.md) |
| Анимация (ozz) | [animation.md](animation.md) |
| Звук (miniaudio, акустика) | [audio.md](audio.md) |
| Сеть и мультиплеер (сервер, puppet-клиенты, `mp/`) | [network.md](network.md) |
| ИИ и A-Life | [ai.md](ai.md) |
| Игра (xrGame, `xrGameplay`, блюпринты) | [game.md](game.md) |
| Мир (погода, условия, слои, вода, растительность) | [world.md](world.md) |
| UI (RmlUi + QuickJS, блюпринты экранов) | [ui.md](ui.md) |
| Эффекты (частицы, огонь, дождь, следы на поверхностях) | [fx.md](fx.md) |
| Ассеты, импорт и моддинг (B3, `level.vg`, glTF, форматы модов) | [assets.md](assets.md) |
| Инструменты, SDK, тесты и CI | [tools.md](tools.md) |

## Подробные документы (на русском)

Документы областей ссылаются на них. Они остаются по своим путям в `doc/`, потому что на них ссылается исходный код.

* **Журнал работ** — [`roadmap.md`](../roadmap.md): каждый шаг `netNNN` с измерением, причиной, исправлением и результатом.
* **Планы** — `*_plan.md` (по одному на направление: `render_plan`, `dg_plan`, `ng_plan`, `gpu_driven_plan`, `vulkan_plan`,
  `gi_plan`, `physics_plan`, `sound_plan`, `ui_plan`, `ui_split_plan`, `game_plan`, `world_layers_plan`,
  `framework_plan`, `architecture_plan`, `threads_plan`, `test_plan`, …).
* **Для моддеров** — `modding_physics.md`, `modding_sound.md`, `modding_fire.md`, `modding_ui.md`,
  `modding_assets.md`.
* **Справочники** — [`console_commands.md`](../console_commands.md), [`launch_params.md`](../launch_params.md),
  [`modules.md`](../modules.md) (генерируется).
* **Диаграммы** — [`architecture-layers.svg`](../architecture-layers.svg),
  [`architecture-runtime.svg`](../architecture-runtime.svg), [`architecture-render.svg`](../architecture-render.svg),
  [`architecture-target.svg`](../architecture-target.svg), [`world_layers.svg`](../world_layers.svg)
  (генерируются скриптами в `tools/deps`).
