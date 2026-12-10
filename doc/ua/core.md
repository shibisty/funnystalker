# Ядро, фреймворк і багатопотоковість

> **Стан:** консолідацію фреймворку (F1–F5) і блок перехоплення помилок (E0–E6) зроблено; етапи кадру xrJobs T0–T3 і xrResources RS0–RS2 зроблено; T4–T7, RS3.1+, F6–F8 і компоненти xrCompute відкриті · **Оновлено:** 2026-12-10 · **Останній крок:** net1443 (2026-11-20)
> Мови: [English](../en/core.md) · [Русский](../ru/core.md) · **Українська**
> Переклад з англійського оригіналу; у разі розбіжностей правильний англійський.

## Коротко

Найнижчі шари рушія. `xrCore` — платформна бібліотека: пам'ять (`xrMemory` на основі mimalloc), рядки та
контейнери, файлова система (`CLocatorAPI`, `.ini`, XML, стиснення), лог, колізії CDB, математика, мережевий
транспорт гри (`net/`, GameNetworkingSockets), менеджер ресурсів (`resources/`) і багатопотоковість (`Threading/`: `TaskManager`
і граф кадру `xrJobs`, блокування з рангами, реєстр потоків, польотний рекордер, охоронці володіння). Над ним
`xrEngine` — єдина DLL фреймворку: заголовки публічного API (`api/`), пристрій і кадр, консоль, матеріали, анімація
(ozz), частинки, скриптовий рушій, ігровий протокол і API вбудовування (`embed/`). Рендер, звук, фізика та UI —
модулі над фреймворком; гра (`xrGame`, `xrAICore`) і застосунки лежать зверху.

2026-11-01 (net1161–net1178) дерево джерел реорганізували за папками рішення (solution), а кількість проєктів
скоротили: `xrCDB`, `xrMiscMath`, `Common`, `xrCommon`, `xrNetServer` (транспорт) і `xrResources` перейшли в
`xrCore`; `xrMaterialSystem`, `xrAnimation`, `xrParticles`, `xrScriptEngine` і заголовки `Include/*` перейшли в
`xrEngine`. Правило іменування (net1165): префікс `xr` має лише проєкт рішення, що збирається в `.dll`/`.exe` з тим самим
ім'ям; усе інше — папки. Залежності шарів охороняються: `tools/deps/scan_includes.py` запускається як PreBuildEvent
для `xrCore` з базовою лінією 0 висхідних інклюдів. Застосунки — малі хости над одним API вбудовування: `xr_3da` (гра),
`xrServer` (консольний сервер, без вікна, null-рендер), `xrFrame` (кадр за параметрами, приховане вікно або програмний
адаптер), `xrSdk`.

Перехоплення помилок вбудоване в збірку: Crashpad (через sentry-native) з анотаціями та вкладеннями, польотний рекордер
на потік, ранги блокувань у стилі lockdep, охоронці володіння/фаз, бісекція `-jobs_serial`, конфігурація ASan, TSan
у CMake і Tracy у Mixed-збірках. Важкі обчислення поза кадром заплановано як `xrCompute` (бекенди CPU / GPU Diligent / CUDA
за одним інтерфейсом); база CPU, GPU та диспетчера зроблена, споживачі ще не підключені.

## Мапа коду

| Шлях | Що |
|---|---|
| `src/Core/xrCore/` | Платформна DLL: `xrMemory.*` (mimalloc; режими `-mem_check`, `-sysalloc`), `xrstring.*`/`shared_str`, `xr_ini.*`, `xr_trims.*`, `FS.*`/`LocatorAPI.*` (віртуальна файлова система, шляхи `$alias$`), `log.*`, `xrDebug.*`, `CrashReport.*`, `xrCore.cpp` (ініціалізація), `xrAPI.*` (`GEnv`, глобальна таблиця середовища) |
| `src/Core/xrCore/Threading/` | `TaskManager`, `Jobs.*` (`xrJobs::Graph`: етапи, залежності, афінність), `ParallelFor*`, `Lock` (ім'я + ранг, lockdep), `Guards.*` (`XR_EXCLUSIVE`, `XR_ASSERT_MAIN`, перевірки фаз), `ThreadRegistry.*`, `FlightRecorder.*`, `ThreadSafety.h` (анотації Clang) |
| `src/Core/xrCore/Memory/`, `Containers/`, `Text/`, `Compression/`, `Crypto/`, `XML/` | Допоміжні засоби алокатора, асоціативні контейнери, перетворення рядків, LZ/lzo/ppmd, обгортка XML |
| `src/Core/xrCore/cdb/` | База колізій і просторове дерево (колишній `xrCDB`; OPCODE — статична бібліотека, злінкована в xrCore) |
| `src/Core/xrCore/Math/`, `common/` | Векторна/матрична математика (колишній `xrMiscMath`), `Noise.hpp`, `PriorityFlood.hpp`, спільні заголовки, визначення форматів файлів (`B3Format.hpp`, `VgFormat.hpp`), платформні макроси |
| `src/Core/xrCore/net/`, `net/transport/` | Мережевий транспорт: клієнт/сервер, транспорт GNS, стиснення, порти, IP-фільтр, права (колишній транспорт `xrNetServer`) |
| `src/Core/xrCore/resources/` | Модуль `xrResources`: єдина точка входу для текстур, моделей, звуку, асинхронного прогріву та файлового кешу (перенесено з `Engine/` у net1169) |
| `src/Core/xrMiscMath/`, `src/Core/xrCommon/`, `src/Core/Include/` | Решта папок старого шару Core (частину вмісту вже перенесено в `xrCore` і `xrEngine/api`; перевіряйте перед редагуванням) |
| `src/Engine/xrEngine/` | DLL фреймворку: `device*`, `x_ray.cpp`, `XR_IOConsole*`, `xr_object*`, `xrSheduler.*`, `IGame_*`, `world/`, `materials/`, `animation/`, `particles/`, `script/` |
| `src/Engine/xrEngine/api/{engine,render,sound,editor}` | Публічні контракти (колишні `Include/xrEngine`, `xrRender`, `xrAPI`), `ISoundModule` |
| `src/Engine/xrEngine/embed/` | API вбудовування: `xr::EngineDesc`, `xr::Engine` |
| `src/Engine/xrCompute/` | `Compute.hpp` (`ICompute`, `CpuCompute`, `KernelRegistry`), `JobsCompute.hpp` (адаптер xrJobs), `Dispatcher.hpp`, `gpu/GpuCompute.*`, `gpu/GpuApi.hpp` |
| `src/Apps/xr_3da`, `xrServer`, `xrFrame`, `xrSdk`, `xrPreview` | Хости на основі API вбудовування (`xrPreview` досі має власний читач OGF) |
| `src/Tests/xrTests/` | набори doctest; `test_core_*` (рядки, ini, потоки, стиснення, fs, xml, cdb), `test_compute*`, `test_gpu_compute`, `test_noise`, `test_priority_flood`, `test_frame_census`, `test_diag` |
| `tools/deps/` | `scan_includes.py` (охоронець шарів, `upward_baseline.json`), `vcxproj_graph.py` (-> `doc/modules.md`), `render_svg.py`/`render_target.py`/`render_runtime.py` (діаграми), `link_deps.py`, `game_layers.py` |
| `tools/ci/` | `gates.py`, `run_checks.py`, `sdk_abi_gate.py`; базова лінія в `tools/ci/baseline/` |
| `tools/restructure/` | `move_src.py` і одноразові скрипти net1161–net1175 (повторювані, `--dry-run`) |
| `Externals/` | Сторонні бібліотеки (див. «Сторонні бібліотеки» нижче); `Externals/README.md` — перелік ліцензій |

## Зроблено

### Шари та охоронець залежностей
- **Сканер шарів і охоронець залежностей** — `scan_includes.py` з таблицею за шарами, базова лінія, PreBuildEvent у `xrCore`; розділ 1 roadmap (зроблено першими осінніми кроками; 0 висхідних інклюдів від часу відв'язування рендера, розділ 2).
- **Рендер відв'язано від рушія** — контракти `IRenderHost`, `RenderView`, `RenderFrame`, `RenderCVar`, `IEnvironmentState` у заголовках API; висхідні інклюди 24 пари / 204 інклюди -> 0 (розділ 2 roadmap).
- **Папки рішення за шарами** — A1 (net755); інвентар модулів і граф `doc/modules.md` генеруються з `.vcxproj` (A0, net773).
- **Прибирання** — видалено `dummy`, `xrWeatherEditor`, `xrWeatherEngine`; `xrAPI` скасовано, `GEnv` живе в xrCore (A2, net773). Discord залишено, але лише з `-discord` (рішення 12.10).
- **Дерево джерел відповідає папкам рішення** — `src/Core`, `Engine`, `Game`, `Apps`, `Tools`, `Tests`; один корінь інклюдів (`$(SolutionDir)`) з повними шляхами (A6, net1161; скрипт `tools/restructure/move_src.py`).
- **Скрипт прибирання репозиторію** (net1162) і діаграми архітектури `doc/architecture-target.svg` (net1164), оновлені 2026-11-01 (net1142).
- **Правило іменування** — `xr*` = проєкт рішення = `.dll`/`.exe`; решта — папки (net1165).

### Один фреймворк (framework_plan.md, F1–F5)
- **F1a** — `xrCDB`, `xrMiscMath`, `Common`, `xrCommon` усередині `xrCore` (net1166); **F1b** — `Include/*` -> `xrEngine/api`, `xrNetServer` -> `xrCore/net`, `xrServerEntities` -> `xrGame/entities` (net1167).
- **F2** — `xrAnimation`, `xrParticles`, `xrScriptEngine`, `xrMaterialSystem` влито в `xrEngine` (net1168).
- **F3** — `xrResources` -> `xrCore/resources`, `xrPhysicsJolt` усередині `xrPhysics`, `xrUICore` -> `xrUI` (net1169). **F3b** — звук є модулем над фреймворком: `ISoundModule`, `xrSound_Module()`, `xrEngine` не лінкує `xrSound` (net1175).
- **F4a/F4b** — рендер скорочено до двох проєктів `xrRender` (DG) і `xrRenderNull`; `USE_OGL` і `XR_RENDER_DG` прибрано з коду, 780 блоків / -4124 рядки (net1170, net1171). `USE_DX11` лишається до кроку Vulkan V6.
- **F5.1** — API вбудовування `xrEngine/embed` (`xr::EngineDesc`, `xr::Engine`) і консольний сервер `xrServer` (`CStdioConsole`, `-console_stdio`) (net1172).
- **F5.2** — `-hidden`, `-dg_software`, `xrFrame` (камера + скріншот; приховане вікно / WARP) (net1173); **F5.3** — `xrFrame --npc/--anim` (net1174), `--visual <ogf>` сирий OGF на секції стенда (net1176), `--serve` (кадри за консольними командами, рівень лишається завантаженим) (net1177).
- **Виміряний результат, очікуваний планом** — ~30 власних проєктів -> ~18; 22 власні DLL -> 11 (оцінка плану від 2026-11-01; фактичний список у `doc/modules.md`).
- **Шари розширено для нових застосунків** — `xrServer` і `xrFrame` поміщено в шар `entry` сканера (net1172/1173).

### Багатопотоковість і етапи кадру (threads_plan.md)
- **Граф кадру xrJobs** — етапи із залежностями, розбиття на рівні за найдовшим шляхом, виявлення циклів з іменами винуватців, афінність головного потоку, `AssertMainThreadStage`, таймінг на етап, дамп розкладу; перший споживач — `parallel_seq` + `render [main]` (розділ 3 roadmap).
- **T0** — перепис та інвентар кадру, хто що і коли робить (net400). **T1** — ігрова логіка розбита на етапи графа з іменами за реальним порядком `seqFrame` (net401).
- **T2** — крок Jolt на xrJobs (P6); A/B-бенч `ph_jolt_ab`, пороги за кількістю тіл (<48 один потік, 48–191 чотири, від 192 до восьми; `ph_jolt_threads 0` = авто) (net402–net405, закрито).
- **T3 крок 1** — етап `poses` між `move_late` і `render` у головному потоці; пози винесено з рендера (net406–net407, прийнято 2026-10-01: 0.12–0.18 мс на кадр). **T3b** — частинки як етап `particles` (net408).
- **Робота над кістками тіней** винесена з рендера; прогрів звуку на воркерах прибрав 200-мс завмирання NPC (roadmap «Done»).
- **Рішення щодо deferred-контекстів** — відкладені контексти DX11 виграли лише для старих сонячних мап (net348) і програли для трави (net349, відкочено).
- **Інструментування кадру** — зони `FrameProfile`, статистика планувальника на об'єкт, дискримінатор `QueryThreadCycleTime`, панель кадру SDK, `stat_dump`, `frame_census` (net224 і далі).

### Перехоплення помилок (architecture_plan.md, блок E, закрито)
- **E0** — sentry-native + Crashpad як основний обробник збоїв, BugTrap лишено запасним (`-bugtrap`, або немає `sentry.dll`); перевірено на Windows, дампи зависань (net755, net764). BugTrap **не** прибрано, доки sentry-native не збудується на кожній цілі (ARM64).
- **E1** — ролі та імена потоків, анотації Crashpad; завдання показує, «для якого етапу» воно працює (`Task::Data::origin`) (net758, net764).
- **E2** — конфігурація рішення `Debug ASan`; перший запуск знайшов збій сонячного каскаду (гонка кісток у DG), легку статичну ініціалізацію, cp1251 `isctype`, компаратори та інше (net759–net764). Звіт ASan іде в лог, вікно «Fatal error» і дамп Crashpad.
- **E3** — польотний рекордер `Threading/FlightRecorder.{h,cpp}`: кільцеві буфери на потік, lock-free, скидається при збої/зависанні (`crashdb\local\flight_recorder.txt`), консоль `flight_dump [N]`, вимикається `-no_flight` (net765–net766).
- **E4** — `-jobs_serial`: усі пули в одному потоці, негайне виконання завдань, Jolt однопотоковий (net769).
- **E5** — охоронці володіння та фаз: `ExclusiveGuard`/`XR_EXCLUSIVE`, `XR_ASSERT_FREE`, `XR_ASSERT_MAIN`, `XR_ASSERT_NOT_DURING_RENDER`, `-strict_phase` (net770). Розставлено на список контекстів рендера, світ Jolt, реєстрацію/переміщення в просторовій структурі, список об'єктів.
- **E6** — `Lock(name, rank)`: lockdep (інверсія порядку, інверсія рангів, `-strict_locks`), lockables Tracy у Mixed, макроси Clang Thread Safety `XR_GUARDED_BY`/`XR_REQUIRES`/`XR_ACQUIRE`, CMake `-Wthread-safety` і `-DXRAY_USE_TSAN=ON` (net771).
- **Діагностика алокатора** — mimalloc за замовчуванням; `-mem_check` (звільнення чужого вказівника логується зі стеком і пропускається), `-sysalloc` / `XRAY_MEM=sys` (купа Windows, придатна для PageHeap) (net507, net545).
- **Виправлення збоїв при скиданні та втраті пристрою**, знайдені цими інструментами (наприклад, мертвий ресурс у відкладеному списку DG, net1021).

### Менеджер ресурсів xrResources (resources_plan.md)
- **План і принцип** — «краще запізніле появлення, ніж завмирання кадру»: після завантаження рівня кадр ніколи не читає диск синхронно (net910, рішення 2026-10-17).
- **RS0/RS1** — модуль `xrResources`, єдина точка для текстур, моделей і звуку, лише синхронно (net911).
- **RS2** — файловий кеш і випереджальний прогрів об'єктів до виходу в онлайн (net918); асинхронні текстури із заглушкою, звуки монстрів після прогріву (net919); HUD-моделі наперед (net921, net922, net929); кадри precache рахуються як завантаження (net923); фонове збереження (стиснення, запис, картинка) (net925–net928); одноразові звуки: джерело будується у фоні, відтворюється, коли готове (net930).
- **RS3.0 / RS4.0** — вимірювання: у Затоні 1563 текстури, 770 МБ, 21 на 2048 px; ліміт 1024 звільнив би лише 41 МБ; рядок часу завантаження моделі `~ model load` (net932–net933).
- **RS4.1** — базові моделі будуються у фоні (`CModelPool::AsyncRequest`, `AsyncPoll`; GPU-буфери, геометрія, шейдери та рухи добудовуються в головному потоці); вартість HUD-моделей у кадрі впала до 1–4 мс (net934–net936).

### Тести та гейти для ядра (test_plan.md §19, net1435)
- **Покриття xrCore** — пакети 1–5: рядки/списки, `CInifile` з пам'яті, потоки (18 кейсів), стиснення й crc (10), файлова система на тимчасовій папці (8), XML і лог (8), CDB (7). Виправлено реальну помилку (`CLocatorAPI::Register` втрачав літеру диска).
- **Покриття xrEngine** — консоль (12), планувальник і камера (15), події (9; `MessageRegistry::Resort` тепер `std::stable_sort`), введення (8).
- **Стенд тестів однією командою** — `stand_tests.bat` (xrTests + гейти + Python-тести SDK) (net1405).
- **Гейти CI** — `tools/ci/gates.py` (без ODE, правила mp, базові лінії namespace/db.actor), `sdk_abi_gate.py`.

### xrCompute (libs_plan.md §3b)
- **Рішення** — важку роботу поза кадром віддано низькорівневому модулю з кількома шляхами виконання; шлях обирає розташування даних, а не швидкість ядра (2026-11-14).
- **C0** — перепис/вимірювання кадру, гри без SDK, `xrAssetsBuild`, хмари, RmlUi (net1363–net1365); єдиний знайдений кандидат — запікання `vg`.
- **C1** — `ICompute`, `CpuCompute`, `KernelRegistry`, адаптер `JobsCompute`; `xrAssetsBuild` запікає вікна `vg` шматками на `CpuCompute` з `-threads N` (було 56.4 с, у 4.5 раза швидше, побайтово ідентично `-threads 1`) (net1366–net1368). Спільний заголовок шуму CPU/GPU `Noise.hpp` + двійник на HLSL (net547).
- **C2** — `GpuCompute` над Diligent (HLSL compute, перевірено на WARP відносно еталона CPU в межах 2e-4) (net1369).
- **Ядро C4** — `Dispatcher` з режимами `Auto/Cpu/Gpu`, мікробенчмарк при першому виклику, серіалізація кешу, відкат на CPU (net1370).
- **Перший споживач** — Priority-Flood для карти висот землі: `Math/PriorityFlood.hpp`, глибина калюж у каналі G `$user$ground_h`, ~0.5 с для 1436² (net1371).

### Сторонні бібліотеки (libs_plan.md)
- **Уже в `Externals`** — DiligentCore, JoltPhysics, meshoptimizer, Tracy, ozz-animation, doctest, sse2neon, DirectXTex, gli, GameNetworkingSockets, LuaJIT, luabind, RmlUi, imgui, miniaudio, quickjs-ng, protobuf, zlib, sentry-native, OPCODE, freetype, DiscordGameSDK, renderdoc, DLSS, AGS_SDK (перелік папок; перевірка ліцензії під час підключення потрібна за планом).
- **Аналіз 2026-10-27** — рішення по бібліотеках: брати разом з роботою над руйнуванням D3 (xatlas, Manifold, V-HACD, Eigen/libigl), zstd для нових кешів, зони Tracy, спільний заголовок PCG; не потрібні (FastNoise2, LERC, GDAL/PROJ, Landlab). Огляд FidelityFX SDK (net1091).

## В роботі

- [ ] **Конвеєр кадру для DG: T4–T6** — знімок світу рендера (`extract`), багатопотоковий запис команд, рендер N || гра N+1; заплановано лише всередині DG/NG, у старому рендері не розпочато (T4–T6, `threads_plan.md`). Наступна робота над графом кадру — в NG (`ng_plan.md`, NG1b net1374: розширюваний граф кадру та часи життя ресурсів).
- [ ] **Стрімінг ресурсів: RS3.1–RS3.3 і RS4.2** — вирішено (net933), що стрімінг мипів чекає на HD-текстури/FP4/великий світ; RS4 (моделі у фоні) — активна лінія, `request_model` із колбеком не завершено (RS4.2, `resources_plan.md`).
- [ ] **Фреймворк F6** — позаекранний кадр без swapchain (`RT_frame`), `Device::Software` як опція для серверного використання; `xrFrame` працює з прихованим вікном і `-dg_software`, але гейт плану (PNG на машині без GPU, піксельний тест у `gates.py` на WARP) не закрито (F6, `framework_plan.md`).
- [ ] **Підключення xrCompute до рушія** — свідомо відкладено, доки першому компоненту не знадобляться обчислення поза кадром (`diligent_device()`, консоль `compute_backend`, кеш у `user.ltx`, асинхронний GPU-fence, друге ядро) (решта C4, `libs_plan.md`).

## Плани

### Далі
- [ ] Попередній перегляд на `embed` і видалення власного читача OGF у `xrPreview.dll` (решта F5) — переглядач на `xr::Engine`/`xrFrame --serve`; SDK уже має на увазі один `xrFrame --serve` (net1177).
- [ ] Інвентаризація `strstr(Core.Params, ...)` і перенесення в `EngineDesc` (решта F5) — гейт: нуль поза `xr_3da`.
- [ ] F7 — перенести `xrLC_Light`, `xrAssets*`, `xrTests` на нові шляхи й, де їм потрібен рушій, на `embed` (`gates.py` зелений, `modules.md` і SVG перебудовано).
- [ ] F8 — оновити `modules.md`, `architecture-layers.svg`, README; видалити `.bak_*` до F через `cleanup.py --keep-from` (скрипт net1162).
- [ ] Увімкнути збірку під Linux у `checks.yml` до F6 (сервер і `xrFrame` за планом спершу Linux; зараз перевіряється лише Windows).
- [ ] T3 крок 2 — пакетна обробка поз на xrJobs (`UCalc_Mutex` -> блокування на скелет; власний `Random` на контролер IK); відкладено за вимірюванням, доки в кадрі не буде десятків NPC.

### Пізніше
- [ ] T7 частина A — класи пріоритету (`Critical`/`Frame`/`Background`) і LIFO-завдання в xrJobs, коли з'явиться перший споживач (стрімінг або прогрів PSO); спершу виміряти (p95 `parallel_seq` не повинен зростати під повним фоновим навантаженням).
- [ ] RS3 стрімінг мипів (логічна текстура, шаровий кеш, пріоритет CPU + зворотний зв'язок GPU `CalculateLevelOfDetail`) разом з HD-текстурами та імпостерами FP4.
- [ ] RS5 комірки світу (сторінки геометрії + лайтмапи/проби + трава + звук, прив'язані до онлайн/офлайн A-Life) разом із GPU-driven GD6 і великим світом.
- [ ] Міграція `GEnv` -> `xr::Engine` (заповнювати з рушія замість видалення; план F2/F5, рекомендація 5).
- [ ] Прибрати `USE_DX11` після кроку Vulkan V6; перейменувати файли `dx11*` на `rhi_*` лише тоді (решта F4).
- [ ] Косметика розкладки з F3b: папки `xrSound/{core,output/...}` і `backend/null` для фізики.
- [ ] xrCompute C3 (пілот CUDA), коли з'явиться важка задача поза кадром (SDF/AO через OptiX, кластеризація, інференс); C5 (HIP) лише з картою AMD; пробна одноджерельних ядер на Slang.
- [ ] Продовження Priority-Flood: текстура накопичення потоку для струмків і калюж у статичних тріщинах (нотатка net1371); послідовність по бібліотеках у `libs_plan.md` §4 (zstd для нових кешів, піраміди SPD, тайли рангів cyCodeBase для GPU-трави).
- [ ] Анотації `XR_GUARDED_BY` модуль за модулем у міру прогонів Clang (залишок E6).

### Ідеї / не взято в роботу
- [ ] Збірка WASM/браузер і бекенди WebGPU/WebGL2 (architecture_plan §G, вирішено 2026-10-15, лише аналіз; подробиці веде документ по рендеру).
- [ ] Тонке налаштування mimalloc, xxHash/BLAKE3 замість MD5 для перевірок `.b3`, плоскі хеш-мапи на гарячих `xr_map` (libs_plan §3, лише за профілем).
- [ ] Highway SIMD, Clipper2, nanoflann, Recast/Detour, Embree (із запіканням B7), tinyexr — «лише за профілем або завданням» (libs_plan §4).
- [ ] Пристрої для обчислень на другому GPU — відхилено для завдань кадру (вартість PCIe), лише асинхронно/офлайн (threads_plan T7 частина B).
- [ ] Точність координат світу для великої карти (подвійна точність у Jolt, рендер відносно камери) — потрібне рішення до злиття рівнів (таблиця «Дальше» в roadmap).
- [ ] Бекенд Rust/Rapier за `ph::IWorld`, альтернативи miniaudio — заглушки в architecture A.5.

## Відомі проблеми та борги

- Старі документи досі використовують шляхи до net1161 (`Layers/xrRender`, `xr_3da`...); читайте їх за таблицею в `architecture_plan.md` A6 або через `git log` `move_src.py` (net1161).
- `src/Core/xrMiscMath`, `src/Core/xrCommon`, `src/Core/Include` досі існують як папки; чи містять вони щось понад перенесене, тут не перевірено (net1166–net1167).
- Файли `.bak_netNNNN` лежать поряд із джерелами по всьому дереву (сотні); прибирання — F8 (скрипт net1162).
- Запасний BugTrap лишається в коді, доки не запрацює sentry-native на ARM64 (net755/net764).
- `-strict_phase` / `-strict_locks` вмикаються за бажанням; за замовчуванням поведінка — залогувати один раз і продовжити (net770, net771).
- Пакети xrTests 3 і 5 (`CLocatorAPI`, CDB) написано в пісочниці, яка не могла збирати код Windows; пізніше перевірено на MSVC (net1435: файлова система, CDB 16 із 17, потім виправлено).
- Старий рендер до DG читає живі ігрові об'єкти в головному потоці за рішенням 2026-09-30; робота зі знімками/потоком рендера туди не потрапить (threads_plan §2).
- Кілька читань параметрів із командного рядка досі відбуваються в багатьох модулях (`strstr(Core.Params, ...)`, framework_plan §5).
- `UCalc_Mutex` — глобальне блокування в обчисленні кісток; проби землі IK треба перенести в етап `game` до пакетної обробки поз (threads_plan §3a).
- Ризик джерела істини: шейдери в `res/gamedata/shaders/dg` проти копії в грі розходилися двічі (net998, net1069; стан 2026-11-01) — див. документ по рендеру.
- Твердження «спершу Linux» для `xrServer`/`xrFrame` поки не підкріплені зеленою збіркою Linux у CI (framework_plan §5).

## Як запускати й перевіряти

- **Збірка:** рішення `src/engine.sln`, конфігурації Debug, Mixed (збірка з Tracy, названа в планах), Release, Master Gold, `Debug ASan`; паралельно CMake (`src/CMakeLists.txt`). `XR_UNITY=1` для unity-збірок; `XR_RENDERERS` обирає DLL рендера (net774).
- **Тести:** `bin\x64\Release\xrTests.exe` (doctest); набір: `xrTests.exe -ts=<suite>`, кейс: `-tc="name*"`; усі види тестів разом: `stand_tests.bat` (`cpp [ключі doctest]`, `py`, `checks`; звіт у `tools\bench\last_tests.txt`). Набори, пов'язані з ядром: `core_*` (рядки, ini, потоки, стиснення, fs, xml, cdb), `compute*`, `gpu_compute`, `noise`, `priority_flood`, `frame_census`.
- **Гейти:** `python tools/ci/run_checks.py` (gates.py, sdk_abi_gate.py, luacheck, clang-format, xrTests); охоронець шарів `python tools/deps/scan_includes.py --check`; граф модулів `python tools/deps/vcxproj_graph.py` (пише `doc/modules.md`).
- **Консольний сервер:** `xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)` (`doc/launch_params.md`); старіша форма — `xrEngine.exe -cop -headless -nosound -i -start ...`; `-rgpu` дає headless-серверу справжній рендерер.
- **Кадр за параметрами:** `xrFrame` з `--level`, `--pos`, `--hpb`, `--npc`, `--anim`, `--visual <ogf>`, `--out <png>`, `--hud`, `--serve` (далі рядки зі stdin на кшталт `frame --pos x,y,z --out 2.png`, `frame quit`); `-hidden`, `-dg_software` (WARP).
- **Діагностика потоків:** `-jobs_serial` (бісекція гонок), `-strict_phase`, `-strict_locks`, `-no_flight`, консоль `flight_dump [N]`, `stat_dump`, `-frame_diag` / `-frame_diag_all`; Tracy у Mixed.
- **Аналіз збоїв:** дампи та вкладення в `crashdb\reports` (Windows); дампи зависань `hang_*.dmp` (зберігаються останні п'ять); `-bugtrap` для старого обробника. ASan: конфігурація збірки `Debug ASan`. TSan: CMake `-DXRAY_USE_TSAN=ON` на Linux з `xrTests` і headless-сервером із ботами.
- **Режими пам'яті:** `-mem_check` або `XRAY_MEM=check`, `-sysalloc` або `XRAY_MEM=sys`; активний режим пишеться в лог на старті.
- **Ресурси:** `-res_sync` і `res_dump` було спроєктовано (resources_plan §3) — підтвердьте в `doc/console_commands.md` перед використанням; `r_tex_report`/`t-report` друкують інвентар текстур (RS3.0).
- **Скрипти стенда в корені репозиторію:** `stand.bat <step>`, `stand_diag.bat`, `stand_hang.bat`, `stand_ui.bat` (UI), `stand_tests.bat`.

## Детальні документи (російською)

| Документ | Зміст | Стан |
|---|---|---|
| [`framework_plan.md`](../framework_plan.md) | Один фреймворк замість xrEngine/xrCore/xrAPI, правило іменування, кроки F1–F8, embed API, xrServer, xrFrame, ризики, кількість проєктів/DLL | актуальний (F1–F5 зроблено; F6–F8 відкриті) |
| [`architecture_plan.md`](../architecture_plan.md) | Розділи A (шари, A.5 ціль, A.6 кроки, A.7 вказівник) і E (перехоплення помилок E0–E6), а також G (WASM) і H (шейдерні моделі) | A.1–A.4 замінено A.5/A.6; E довідка (закрито); G/H належать до області рендера |
| [`threads_plan.md`](../threads_plan.md) | Фізика, анімація та рендер на xrJobs; граф кадру T0–T7 | актуальний (T4–T7 відкриті) |
| [`resources_plan.md`](../resources_plan.md) | Менеджер ресурсів RS0–RS5, принцип, кеші, вимірювання | актуальний (RS3.1+, RS4.2, RS5 відкриті) |
| [`libs_plan.md`](../libs_plan.md) | Аналіз сторонніх бібліотек, FidelityFX (§3a), `xrCompute` (§3b, C0–C5, вимірювання) | §3b актуальний; §1–§3 довідка («не взято в роботу»); порядок у §4 частково застарів |
| [`modules.md`](../modules.md) | Згенерована таблиця модулів і граф залежностей | довідка, перегенеруйте через `tools/deps/vcxproj_graph.py` (згенерований файл, вручну не редагувати) |
| [`rhi_inventory.md`](../rhi_inventory.md) | Інвентар прямого використання D3D11 у модулі рендера (A3.5.0, net790) | замінено (типи D3D11 замінено на `rhi::*`, net840–net852); область рендера |
| [`roadmap.md`](../roadmap.md) | Журнал робіт; розділи «Сделано» 1–3 (шари, відв'язування рендера, xrJobs), записи net, «Дальше» | актуальний як журнал; верхнє «Дальше» історичне (вересень) |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | Останній підсумок за весь час | довідка; замінено знімком net1402 у `roadmap.md` і цим набором документів |
| [`status-2026-10-16.md`](../status-2026-10-16.md), [`status-2026-10-08.md`](../status-2026-10-08.md), [`status-2026-10-01.md`](../status-2026-10-01.md), [`status-2026-09-23.md`](../status-2026-09-23.md) | Попередні підсумки | замінено |
| [`launch_params.md`](../launch_params.md) | Ключі командного рядка (`-jobs_serial`, `-hidden`, `-console_stdio`...) | актуальний |
| [`console_commands.md`](../console_commands.md) | Консольні змінні та команди | актуальний |
| [`test_plan.md`](../test_plan.md) | Покриття за шарами модулів; пакети xrCore/xrEngine (§19) | актуальний |
| [`architecture-layers.svg`](../architecture-layers.svg), [`architecture-target.svg`](../architecture-target.svg) | Діаграми шарів і цілі (згенеровані) | довідка; SVG шарів старіший за net1161, доки не перебудований (F8) |
| [`architecture-runtime.svg`](../architecture-runtime.svg), [`architecture-render.svg`](../architecture-render.svg), [`architecture-step2-deps.svg`](../architecture-step2-deps.svg) | Діаграми залежностей виконання, рендера та кроку 2 | runtime/render: довідка; step2-deps: замінено |

## Нотатки для AI-агентів (чекпоінт)

- **Номери net наскрізні.** Кожен крок отримує наступний `netNNNN` і запис у `doc/roadmap.md`; зберігайте копії `.bak_netNNNN` файлів, які переписуєте (конвенція репозиторію). Після кроку оновіть Зроблено/В роботі цього документа та `doc/en/TODO.md`.
- **Шляхи:** дерево реорганізовано в net1161–net1175. Старі документи й старі записи roadmap використовують старі шляхи; зіставляйте їх за таблицею в `architecture_plan.md` A6. Інклюди використовують повні шляхи від `src/` (наприклад, `Core/xrCore/xrCore.h`, `Engine/xrEngine/...`).
- **Правило шарів:** модуль може включати лише свій шар або нижчі. Запускайте `scan_includes.py --check` після перенесення коду; не додавайте записів у `upward_baseline.json`, щоб приховати проблему. Нові хости йдуть у шар `entry`.
- **Жодних проєктів-статичних бібліотек** за правилом іменування: те, що не DLL, стає папкою. Ім'я проєкту рішення дорівнює імені його бінарника.
- **Типові налаштування потокобезпеки:** створюйте блокування через `Lock(name, rank)`, позначайте спільні дані `XR_GUARDED_BY`, захищайте зміну світу через `XR_EXCLUSIVE` / `XR_ASSERT_MAIN`; рендер не повинен змінювати просторову базу (`XR_ASSERT_NOT_DURING_RENDER`). Коли збій не відтворюється, спершу спробуйте `-jobs_serial`, потім конфігурацію ASan і `flight_recorder.txt`.
- **Жодного API без споживача** (пріоритети xrJobs, підключення xrCompute до рушія): спершу виміряйте, назвіть гейт приймання до редагування, збирайте й перевіряйте кожен крок перед наступним (домашні правила всіх планів).
- **Старий рендер не переробляється** під знімки чи багатопотоковий запис; вони живуть лише в DG/NG. Не додавайте роботу рендера по потоках до класичного шляху.
- **Командний рядок:** нові ключі належать до `EngineDesc`/`launch_params.md`, а не до нових читань `strstr(Core.Params, ...)`; документуйте кожен новий ключ у `doc/launch_params.md`.
- **Відкриті питання / неперевірене:** точний стан RS3.1+ і RS4.2 після net936 (для RS перевірено лише записи roadmap до net936); вміст `src/Core/xrMiscMath`, `src/Core/xrCommon`, `src/Core/Include` після F1; чи існують у коді `res_dump`/`-res_sync`; чи `xrPreview.dll` досі збирається на власному читачі (framework_plan зазначає це як відкритий пункт F5); переклади ru/ua мають створити інші агенти.
