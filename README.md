# xray-1.7

Движок для игр серии S.T.A.L.K.E.R. (Тень Чернобыля, Чистое небо, Зов
Припяти). Основа — X-Ray 1.6.02 в редакции [OpenXRay](https://github.com/OpenXRay/xray-16)
через форк [TmLev/xray-16](https://github.com/TmLev/xray-16). С сентября 2026
проект развивается своим путём и в привычном смысле уже не форк OpenXRay:
архитектура выполнения, сеть, сборка и часть подсистем переписаны под одну
цель.

> **English.** xray-1.7 is an engine for the S.T.A.L.K.E.R. games (SoC, CS,
> CoP), derived from X-Ray 1.6.02 by way of OpenXRay and the TmLev/xray-16
> fork. Since September 2026 it follows its own design: the whole A-Life
> world runs on a headless server, clients only present it, and a second
> player is simply another client of the same simulation. Documentation and
> commit history are in Russian.

Проект любительский и не связан с GSC Game World. Моды и сборки на его основе
должны соблюдать [EULA](https://www.gsc-game.com/eula/) и
[правила фанатского контента](https://www.gsc-game.com/guidelines/) GSC.

## Цель

**Весь A-Life живёт в симуляции; онлайн — только уровень детализации в кадре
игрока. Клиент проигрывает мир, а не думает за него. Второй игрок — ещё один
клиент той же симуляции.**

Отсюда всё остальное: мир и его логика (A-Life, ИИ, скрипты, физика с
авторитетом, инвентарь, задания) — на сервере; клиент получает виды,
интерполирует и отправляет намерения игрока. Одиночная игра — тот же сервер
и один клиент.

## Архитектура

### Выполнение: сервер и клиенты

```
            ┌──────────────── сервер (-headless) ────────────────┐
            │ A-Life · ИИ сталкеров и монстров · Lua-схемы       │
            │ физика · инвентарь, торговля, задания · события    │
            │ звука для ИИ · mp/server: намерения → проверка →   │
            │ мир; виды и проекция ПДА → владельцу               │
            └───────────────┬─────────────────────▲──────────────┘
     кадры позы (ненадёжный │                     │ намерения игрока
     канал), спавн, события │  GameNetworking-    │ (use, talk, trade,
     и виды (надёжный)      ▼  Sockets, 2 канала  │  upgrade)
            ┌──────────────── клиент (игрок) ────┴───────────────┐
            │ рендер · звук · UI · ввод                          │
            │ НПС и монстры — марионетки: очередь кадров,        │
            │ интерполяция 100 мс, кодек анимаций                │
            │ mp/client: применение видов, отправка намерений    │
            └────────────────────────────────────────────────────┘
```

* **Бесголовый сервер** (`-headless`): без окна и картинки, без звукового
  устройства; A-Life и ИИ работают как в игре. Освещённость для зрения НПС
  на сервере оценивается по погоде и геометрии, а не по рендеру.
* **Клиент-марионетка.** Мозг сталкера вызывается только на сервере (шов
  `stalker_sim::tick`); на клиенте НПС и монстры проигрывают кадры позы и
  анимаций.
* **Модуль `src/xrGame/mp/`** — вся логика многопользовательской модели, со
  строгими флагами компилятора:
  * `protocol/` — сообщения игрока (`GE_PLAYER_*`) с единой функцией
    `serialize()` для записи, чтения и размера, реестр сообщений, разделы ПДА;
    полностью покрыт тестами;
  * `core/` — роли процесса и «жетоны полномочий» (`ServerAuthority`,
    `ClientView`: серверную логику нельзя вызвать из клиентского пути — не
    соберётся), сессия «клиент ↔ актёр», строгие id;
  * `server/` — диспетчер намерений с проверками (`intent_guard`), разговор,
    торговля, апгрейды, вид игрока, сбор ПДА;
  * `client/` — применение видов и отправка намерений; UI зовёт только его;
  * `diag/` — переписи по ключу `-mp_diag`, сторож зависаний.
* **SDK** (`-sdk`) — привилегированный клиент с инструментами (`xrSdk`,
  редактор погоды) поверх того же мира.

### Сборка: слои

Проекты разложены по слоям (платформа → ядро → подсистемы → каркас →
службы → игра → точки входа), и зависимость «вверх» запрещена:
`tools/deps/scan_includes.py` проверяет это при каждой сборке `xrCore`
(сейчас восходящих зависимостей 0). Схема —
[`doc/architecture-layers.svg`](doc/architecture-layers.svg), время
выполнения — [`doc/architecture-runtime.svg`](doc/architecture-runtime.svg).

### Подсистемы

| Каталог `src/` | Что внутри |
|---|---|
| `xrCore` | память, строки, файловая система, `xrJobs` — граф кадра со стадиями и зависимостями |
| `xrEngine` | устройство, кадр, консоль, уровень, ввод; контракты рендера в `Include/` |
| `Layers/` | рендеры: R2 (r2/r2.5), R4 (r3/r4, DX11), GL, null (сервер); переключение на загруженном уровне (`doc/renderer-hot-switch.md`). **DG** (`-rdg`, Diligent Engine поверх DX11) — свой набор шейдеров `gamedata/shaders/dg`: G-буфер с линейной глубиной, TAA, DLSS-SR/DLAA, GTAO, AgX и экспозиция по гистограмме, PBR-lite (GGX, металл), SSR, вода с поглощением и каустикой, 4 каскада солнца с кэшем и контактные тени, атмосфера Hillaire, объёмные облака, объёмный туман и эпиполярные лучи, зонды отражённого света и SSGI (`doc/dg_plan.md`) |
| `xrNetServer` | транспорт на GameNetworkingSockets (надёжный и ненадёжный каналы), клиент и сервер протокола |
| `xrGame` | игра: A-Life, ИИ, актёр, инвентарь, UI; `mp/` — многопользовательская модель |
| `xrSound` | звук: miniaudio (свой микшер; OpenAL убран, net626), без устройства — null (сервер, рассылает звук мира клиентам); `.ogg`, `.wav`, `.flac`, `.mp3`, вывод до 7.1; среда слушателя по геометрии — реверб, эхо, окклюзия, оглушение (`doc/sound_plan.md`, `doc/modding_sound.md`) |
| `xrPhysics` | физика на Jolt (ODE в игре не используется): предметы, суставы, рэгдоллы и «сбит с ног», машины, разрушение; актёр и НПС — `CharacterVirtual` по правилам Source (ступеньки, прижатие к полу, лестницы) (`doc/physics_plan.md`, `doc/modding_physics.md`) |
| `xrAnimation` | скелет и поза без GPU, ozz-animation |
| `xrEngine/world` | мир без рендера: погода и условия в точке, «внутри/снаружи», ветер, одинаковые у сервера и клиентов (`doc/world_plan.md`) |
| `xrCDB`, `xrAICore`, `xrServerEntities`, `xrScriptEngine`, `xrUICore`, `xrParticles`, `xrMaterialSystem` | коллизии, навигация, серверные объекты, Lua (LuaJIT + luabind), UI, частицы, материалы |
| `xrSdk`, `sdk-python/`, `editors/` | SDK: движок в окне PyQt6 (`sdk-python`, `xrSdk.dll` через ctypes) — выбор и перенос объектов, спавн, погода, время, съёмка; редактор погоды |
| `xrTests` | модульные тесты (doctest): протокол, ПДА, правила намерений, роли, строки, диагностика |

## Состояние

На 7 октября 2026 (правки до net685):

* **Мир и сеть.** Сервер `-headless` (null-рендер, без окна и звукового
  устройства) и клиент на одной машине — проверено на ЗП и ТЧ; кооператив
  (`/listen`): машины, лечение, сон, двери. НПС и монстры на клиенте —
  марионетки; бой, разговор, торговля, апгрейды и ПДА идут через сервер.
  Рефакторинг сетевого слоя (R0–R6) закончен.
* **Физика** — Jolt у сервера и клиента; движение актёра на `CharacterVirtual`
  доводится по прогонам (ступени, перемычки, пороги, присед в прыжке).
* **Звук** — miniaudio с акустикой сред; план `sound_plan.md` закрыт.
* **Рендер DG** — основная работа сейчас: ступени 1–3 `dg_plan.md` (основа,
  DLSS, материал и атмосфера) сделаны; свет — тени источников по дальности и
  размеру на экране; идёт ступень 5 «окружение» (зонды учат цвет стен с экрана).
  ТЧ и ЧН на DG — после ЗП.
* **SDK** — хост на PyQt6 с захватом мыши через Raw Input.

Дальше — по [`doc/roadmap.md`](doc/roadmap.md) и [`doc/dg_plan.md`](doc/dg_plan.md):
окружение DG (локальные отражения, защита от протечек света), кэш теней
источников и кластерный свет, вывод `db.actor` из мировых скриптов (игрок как
контекст, а не глобальная переменная). Известное: на трапе к люку баржи
(Затон) на кадр-два пропадают стены за порталом сектора — отложено.

## Документация

| Файл | О чём |
|---|---|
| [`doc/roadmap.md`](doc/roadmap.md) | дорожная карта и журнал правок (`netNNN`): замер, причина, исправление |
| [`doc/status-2026-10-01.md`](doc/status-2026-10-01.md) | сводка на 01.10: сделано, где стоим, что осталось (прежняя — [`status-2026-09-23.md`](doc/status-2026-09-23.md)) |
| [`doc/dg_plan.md`](doc/dg_plan.md) | рендер DG: что устарело, что добавить, порядок ступеней, ход работ |
| [`doc/render_plan.md`](doc/render_plan.md) | рендер: фазы кадра, конвейер ресурсов (B3), переход на Diligent (B4) |
| [`doc/diligent_components.md`](doc/diligent_components.md) | что есть в Diligent Core/FX/Samples и что из этого брать |
| [`doc/physics_plan.md`](doc/physics_plan.md), [`doc/modding_physics.md`](doc/modding_physics.md) | физика на Jolt: план и настройка для модов |
| [`doc/world_plan.md`](doc/world_plan.md) | мир без рендера: погода, свет, ветер, поле облаков |
| [`doc/fx_plan.md`](doc/fx_plan.md), [`doc/modding_fire.md`](doc/modding_fire.md) | эффекты и огонь |
| [`doc/assets_plan.md`](doc/assets_plan.md), [`doc/modding_assets.md`](doc/modding_assets.md) | конвейер ресурсов (`xrAssets`, `*.b3`) |
| [`doc/modding_sound.md`](doc/modding_sound.md) | звук для модов: среды, параметры, диагностика |
| [`doc/threads_plan.md`](doc/threads_plan.md), [`doc/ui_plan.md`](doc/ui_plan.md), [`doc/xrgame_layout.md`](doc/xrgame_layout.md) | потоки, интерфейс, раскладка `xrGame` по доменам |
| [`doc/console_commands.md`](doc/console_commands.md), [`doc/launch_params.md`](doc/launch_params.md) | консольные команды и ключи запуска |
| [`sdk-python/README.md`](sdk-python/README.md) | SDK на PyQt6: установка, запуск, инструменты |
| [`doc/refactor_mp.md`](doc/refactor_mp.md) | многопользовательская модель и её рефакторинг (R0–R7) |
| [`doc/step3-network-plan.md`](doc/step3-network-plan.md) | сеть: транспорт, каналы, часы |
| [`doc/sound_plan.md`](doc/sound_plan.md) | звук: бэкенды, форматы, акустика (S0–S7) |
| [`doc/renderer-hot-switch.md`](doc/renderer-hot-switch.md) | смена рендера на лету: инварианты |
| `doc/procedure/` | правила кода, комментариев и коммитов |

## Сборка

**Windows** (основная платформа): Visual Studio 2022 (v143), x64.

```
git clone --recursive https://github.com/shibisty/funnystalker.git
nuget restore src\engine.sln
msbuild src\engine.sln /m /p:Configuration=Release /p:Platform=x64
bin\x64\Release\xrTests.exe
```

GameNetworkingSockets и protobuf собираются как проекты решения. Бинарники —
в `bin\x64\<конфигурация>`.

**CMake** (Linux): поддерживается; в CI — ночная сборка, не блокирующая.
Основная проверка — Windows.

**CI** (`.github/workflows`): сборка и `xrTests` на каждый push; проверки —
пробелы и кодировка, clang-format для `src/xrGame/mp` и `src/xrTests`,
luacheck по скриптам,
«ворота» (`tools/ci/gates.py`: в `mp/` нет проверок режима игры и `VERIFY`,
не растёт число `db.actor` в скриптах мира).

## Запуск

Нужна установленная игра (ресурсы GSC); ключ игры — `-soc`, `-cs` или `-cop`.

```
:: сервер
xrEngine.exe -cop -headless -i -nosound -noprefetch -nosplash -start server(all/single/alife/listen) client(localhost)
:: клиент (свой fsgame с отдельной папкой _appdata_client)
xrEngine.exe -cop -nosplash -start client(127.0.0.1) -fsltx fsgame_client.ltx
```

Рендер: `-r4` (DX11) или `-rdg` (новый рендер DG; шейдеры — `gamedata/shaders/dg`,
кэш — `_appdata_/shader_cache/dg`), `-rgl`. SDK: `python sdk-python/main.py`
(см. [`sdk-python/README.md`](sdk-python/README.md)). Полный список ключей —
[`doc/launch_params.md`](doc/launch_params.md), команд консоли —
[`doc/console_commands.md`](doc/console_commands.md).

Диагностика: `-mp_diag all` (переписи сети и кадра, строки `~ diag.*`),
`-snd_diag` (перепись звука), `-hang_ms <мс>` / `-no_hang_watchdog` (сторож
зависаний).

## Как ведётся работа

* Замер до правки; признак приёмки называется до правки.
* Каждая правка — номер `netNNN` в коде (короткая ссылка) и запись в
  `doc/roadmap.md` (история, замер, причина).
* `VERIFY` в Release пуст и проверкой не считается; в `mp/` — `XR_EXPECT`.
* Этап рефакторинга не меняет поведения: сборка, тесты и прогон «сервер +
  клиент» до начала следующего.

## Лицензия

[`License.txt`](License.txt): проект — производная работа на основе исходного
кода X-Ray Engine (GSC Game World) и не является официальным продуктом GSC.
Изменения и новый код OpenXRay и участников — под лицензией MIT; при
создании модификаций соблюдайте EULA и правила фанатского контента GSC.
Сторонние библиотеки в `Externals/` — под своими лицензиями (например,
miniaudio — public domain или MIT No Attribution).

## Thanks
* [OpenXRay](https://github.com/OpenXRay/xray-16) – for the engine this project grew out of: x64, years of fixes and refactoring, the build system and the renderers. Everything listed below is their work and their community.
* [TmLev](https://github.com/TmLev) and the [TmLev/xray-16](https://github.com/TmLev/xray-16) fork – the direct starting point of this repository.
* [GSC Game World](https://gsc-game.com/) – for creating S.T.A.L.K.E.R. and supporting the community.
* Loxotron – for making the engine sources available.
* [All the OpenXRay contributors](https://github.com/OpenXRay/xray-16/graphs/contributors) – for making the project what it is:
  * The OpenXRay team:
    * [nitrocaster](https://github.com/nitrocaster) – original project founder and former project leader (2014-2018).
    * [Kaffeine](https://github.com/Kaffeine) – initial work on the Linux port, refactoring, polishing.
    * [CrossVR](https://github.com/CrossVR) (Armada651) – creation of the OpenGL renderer, work on the build system, other project maintenance work.
    * [andrew-boyarshin](https://github.com/andrew-boyarshin) – work on the build system.
    * [CasualDev242](https://github.com/CasualDev242) (Swartz27) – work on renderer features.
    * [awdavies](https://github.com/awdavies) – project maintenance work.
    * [Xottab_DUTY](https://github.com/Xottab-DUTY) – former project leader (2018-2026), gathering a new team, creation of the community (GitHub, Discord, VK), defining project guiding principles and goals, working on many areas of tasks (core, renderering, AI, gameplay, UI), SOC/CS/COC support.
    * [intorr](https://github.com/intorr) – work on the project quality, memory leaks, refactoring and optimizations.
    * [eagleivg](https://github.com/eagleivg) – main part of the work on Linux port.
    * [q4a](https://github.com/q4a) – main part of the work on Linux port.
    * [SkyLoader](https://github.com/SkyLoaderr) – OpenGL renderer improvements, stabilization and polishing, other project work.
    * [qweasdd136963](https://github.com/qweasdd136963) – supporting the [OXR_COC](https://github.com/qweasdd136963/OXR_CoC) project (Call of Chernobyl port to latest OpenXRay), other project work on new features, refactoring and bug fixing.
    * [JohnDoe_71Rus](https://github.com/johndoe71rus) – our regular tester.
    * [Chip_exe](https://github.com/007exe) – work on Linux port, maintaining AUR package, our regular tester.
    * [a1batross](https://github.com/a1batross) – work on Linux port.
    * [The Sin!](https://github.com/FreeZoneMods) – new features, refactoring, bug fixing polishing.
    * [Zegeri](https://github.com/Zegeri) – work on Linux port, code quality, fixes, polishing.
    * [drug007](https://github.com/drug007) – work on Linux port.
    * [vTurbine](https://github.com/vTurbine) – work on renderer multithreading, improvements and refactoring.
    * [Zigatun](https://github.com/Zigatun) – work on ARM port.
    * [Masterkatze](https://github.com/Masterkatze) – work on the build system, bug fixing.
    * [Chugunov Roman](https://github.com/ChugunovRoman) – work on [porting Call of Chernobyl to latest OpenXRay](https://github.com/ChugunovRoman/xray-16), extending functionality for modmakers.
    * [yohjimane](https://github.com/yohjimane) – lead developer (2026-current), work on introducing many new features, fixing original engine bugs
  * Other contributors:
    * [alexgdi](https://github.com/alexgdi) – work on organizing project infrastructure, external dependencies.
    * [Shoker](https://github.com/ShokerStlk) – contributing new features, bug fixing.
    * [Alundaio](https://github.com/revolucas) – useful new features, bug fixes and optimizations.
    * [NeoAnomaly](https://github.com/NeoAnomaly) – help with debug functionality on Windows.
    * [RainbowZerg](https://github.com/RainbowZerg) – work on the renderer features, bug fixing.
    * [FozeSt](https://github.com/FozeSt) – help with some fixes and features.
    * [justtails](https://github.com/justtails) (mrnotbadguy) – work on gamepads support and bug fixing.
    * [devnexen](https://github.com/devnexen) – work on FreeBSD support and portability.
    * [vamit611](https://github.com/vamit611) – work on code quality and bug fixes.
    * [ZeeWanderer](https://github.com/ZeeWanderer) – work on the build system.
    * [GeorgeIvlev](https://github.com/GeorgeIvlev) – work on the build system, bug fixing.
    * [r-a-sattarov](https://github.com/r-a-sattarov) – work on portability and E2K support.
    * [TmLev](https://github.com/TmLev) – work on code quality and Docker support.
    * [Plotja](https://github.com/Plotja) – work on new gameplay features, bug fixes, portability, polishing.
    * [jjdredd](https://github.com/jjdredd) – work on various useful features.
    * [dimhotepus](https://github.com/dimhotepus) – work on code quality.
    * [HeapRaid](https://github.com/HeapRaid) – work on renderer cleanup, code quality, portability.
    * [OPNA2608](https://github.com/OPNA2608) – maintaining NixOS package, work on portability.
    * [kosumosu](https://github.com/kosumosu) – work on portability, including E2K support, and renderer features.
    * [Graff46](https://github.com/Graff46) – work on various scripting features.
    * [vertver](https://github.com/vertver) – work on macOS support.
    * [Lnd-stoL](https://github.com/Lnd-stoL) – work on macOS support.
    * [GermanAizek](https://github.com/GermanAizek) – work on code quality, finding and fixing vanilla bugs.
    * [dasehak](https://github.com/dasehak) – work on FreeBSD support, finding and fixing vanilla bugs.
    * [Hrust](https://github.com/Hrusteckiy) – work various features, including UI, CS/SOC support and bug fixes.
    * [johncurley](https://github.com/johncurley) – work on EFX, bugs and portability.
    * [v2v3v4](https://github.com/v2v3v4) – work on physics, useful help with the engine and showing sexy screenshots and videos about his X-Ray fork, but refusing to send pull requests :D
    * [Neloreck](https://github.com/Neloreck) – work on extending Lua scripting features.
    * [sobkas](https://github.com/sobkas) – work on code quality and bug fixing.
    * [AMS21](https://github.com/AMS21) – work on CMake, code quality, and project standards and infrastructure.
    * [olefirenque](https://github.com/olefirenque) – work on multithreading and code optimization.
    * [tsmp](https://github.com/tsmp) – work on performance and code optimization.
  * Individuals, whose work was used, merged or imported:
    * [Im-Dex](https://github.com/Im-dex/xray-162) – x64 support, work on the engine.
    * [tamlin-mike](https://github.com/tamlin-mike) – work on the build system.
    * [Vincent](https://github.com/0xBADEAFFE) – work on the Linux port.
    * [abramcumner](https://github.com/abramcumner) – useful fixes and additions.
    * [Morrey](https://github.com/morrey) (nouverbe, [viventaje](https://github.com/viventaje)) – work on DX12 renderer, Clear Sky support and his Return to Clear Sky mod.
    * [avoitishin](https://github.com/avoitishin) – work on scripting features expansion, other improvements and fixes.
  * Financial supporters:
    * [nitrocaster](https://github.com/nitrocaster), Lukas Friedrich, Luke Jones, NekoIt, Igor Polyakov,
    * Incognito, PJ, RazDva, astral jellybean, Kirill Reprintsev,
    * [John Curley](https://github.com/johncurley), The ParaziT, [clayne](https://github.com/clayne), [sobkas](https://github.com/sobkas), MANfromMOON,
    * Valevicor, Nac, Midiy, Vadim Balashov, Jacob Arms,
    * CatWMuttonChops, Reed777, Interpreter_, nexusasx10, [Egor Olefirenko](https://github.com/olefirenque),
    * Igor Zharenko, SLF, Dmitriy Terletskiy, Alex Brodskiy, Neizvestniy Chelovek,
    * LinuxNerd, [tyabus](https://github.com/tyabus), [Sevenfortyseven](https://github.com/Sevenfortyseven), 777yur0k, ItzVladik,
    * @psistore, @forealdo25, Tech Racoon
* Particular projects and their contributors:
  * [Oxygen](https://github.com/xrOxygen) – for being our friends and giving tips and help with new features, optimizations, bug fixes, etc.
  * [Shoker Weapon Mod](https://github.com/ShokerStlk/xray-16-SWM) – for first introducing 3D (PiP) scopes and implementing new features to overall improve the weaponry of the game.
  * [OGSR](https://github.com/OGSR/OGSR-Engine) – for amazing work on Shadow of Chernobyl.
  * [Call of Chernobyl](https://github.com/revolucas/CoC-Xray) – for useful new features, bug fixes and optimizations.
    * [Anomaly](https://www.moddb.com/mods/stalker-anomaly) – for pushing the boundaries, adding new features and enhancing player experience.
  * [Lost Alpha](https://www.moddb.com/mods/lost-alpha) – for their effort on restoring the old game concept.
    * Lost Alpha DC – for continuing work on Lost Alpha and mastering it.
  * [Living Zone](https://vk.com/projektx) – for pushing the limits of our engine past the edge.
  * [OpenXRay Gunslinger](https://www.moddb.com/mods/openxray-gunslinger) – for introducing new fascinating features and enhancing the game experience with players-approved weapon pack on top of OpenXRay.
  * [IX-Ray](https://github.com/ixray-team) – for being at the edge of technology.
* Companies:
  * [CoderGears](https://www.cppdepend.com) – thanks for providing a [free Pro Licence for CppDepend](https://www.cppdepend.com/cppdependfoross), an amazing and powerful tool for C and C++. <br>
    [![CppDepend logo](https://www.cppdepend.com/images/cppdependlogo.png)](https://www.cppdepend.com)
  * [PVS-Studio LLC](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) – thanks for proving us a [free licence](https://pvs-studio.ru/ru/order/open-source-license/?utm_source=website&utm_medium=github&utm_campaign=open_source) for PVS-Studio, a static analyzer for C, C++, C#, and Java code.

If your work is being used in this project and you are not mentioned here or in the [OpenXRay contributors page](https://github.com/OpenXRay/xray-16/graphs/contributors), please open an issue or send a pull request adding yourself to this list.
