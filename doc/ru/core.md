# Ядро, фреймворк и потоки

> **Состояние:** консолидация фреймворка (F1–F5) и блок перехвата ошибок (E0–E6) завершены; стадии кадра xrJobs T0–T3 и xrResources RS0–RS2 завершены; T4–T7, RS3.1+, F6–F8 и компоненты xrCompute открыты · **Обновлено:** 2026-12-10 · **Последний шаг:** net1443 (2026-11-20)
> Языки: [English](../en/core.md) · **Русский** · [Українська](../ua/core.md)
> Перевод с английского оригинала; при расхождении верен английский.

## Кратко

Самые нижние слои движка. `xrCore` — платформенная библиотека: память (`xrMemory` на основе mimalloc), строки и
контейнеры, файловая система (`CLocatorAPI`, `.ini`, XML, сжатие), лог, коллизии CDB, математика, сетевой транспорт
игры (`net/`, GameNetworkingSockets), менеджер ресурсов (`resources/`) и потоки (`Threading/`: `TaskManager`
и граф кадра `xrJobs`, блокировки с рангами, реестр потоков, бортовой самописец, охранники владения). Над ним
`xrEngine` — единая DLL фреймворка: заголовки публичного API (`api/`), устройство и кадр, консоль, материалы, анимация
(ozz), частицы, скриптовый движок, игровой протокол и API встраивания (`embed/`). Рендер, звук, физика и UI —
модули поверх фреймворка; игра (`xrGame`, `xrAICore`) и приложения стоят выше.

1 ноября 2026 (net1161–net1178) дерево исходников было реорганизовано по папкам решения, а число проектов сокращено:
`xrCDB`, `xrMiscMath`, `Common`, `xrCommon`, `xrNetServer` (транспорт) и `xrResources` переехали в
`xrCore`; `xrMaterialSystem`, `xrAnimation`, `xrParticles`, `xrScriptEngine` и заголовки `Include/*` переехали в
`xrEngine`. Правило именования (net1165): префикс `xr` носит только проект решения, который собирается в `.dll`/`.exe` с тем же
именем; всё остальное — папки. Зависимости слоёв охраняются: `tools/deps/scan_includes.py` запускается как PreBuildEvent
для `xrCore`, базовая линия — 0 включений вверх. Приложения — небольшие хосты над одним API встраивания: `xr_3da` (игра),
`xrServer` (консольный сервер, без окна, null-рендер), `xrFrame` (кадр по параметрам, скрытое окно или программный
адаптер), `xrSdk`.

Перехват ошибок встроен в сборку: Crashpad (через sentry-native) с аннотациями и вложениями, покадровый бортовой
самописец на каждый поток, ранги блокировок в стиле lockdep, охранники владения/фаз, бисекция `-jobs_serial`, конфигурация ASan, TSan
в CMake и Tracy в сборках Mixed. Тяжёлые вычисления вне кадра запланированы как `xrCompute` (бэкенды CPU / Diligent GPU / CUDA
за одним интерфейсом); база CPU, GPU и диспетчера готова, потребители пока не подключены.

## Карта кода

| Путь | Что |
|---|---|
| `src/Core/xrCore/` | Платформенная DLL: `xrMemory.*` (mimalloc; режимы `-mem_check`, `-sysalloc`), `xrstring.*`/`shared_str`, `xr_ini.*`, `xr_trims.*`, `FS.*`/`LocatorAPI.*` (виртуальная файловая система, пути `$alias$`), `log.*`, `xrDebug.*`, `CrashReport.*`, `xrCore.cpp` (инициализация), `xrAPI.*` (`GEnv`, глобальная таблица окружения) |
| `src/Core/xrCore/Threading/` | `TaskManager`, `Jobs.*` (`xrJobs::Graph`: стадии, зависимости, аффинность), `ParallelFor*`, `Lock` (имя + ранг, lockdep), `Guards.*` (`XR_EXCLUSIVE`, `XR_ASSERT_MAIN`, проверки фаз), `ThreadRegistry.*`, `FlightRecorder.*`, `ThreadSafety.h` (аннотации Clang) |
| `src/Core/xrCore/Memory/`, `Containers/`, `Text/`, `Compression/`, `Crypto/`, `XML/` | Помощники аллокатора, ассоциативные контейнеры, преобразование строк, LZ/lzo/ppmd, обёртка XML |
| `src/Core/xrCore/cdb/` | База коллизий и пространственное дерево (бывший `xrCDB`; OPCODE — статическая библиотека, слинкованная в xrCore) |
| `src/Core/xrCore/Math/`, `common/` | Векторная/матричная математика (бывший `xrMiscMath`), `Noise.hpp`, `PriorityFlood.hpp`, общие заголовки, определения форматов файлов (`B3Format.hpp`, `VgFormat.hpp`), платформенные макросы |
| `src/Core/xrCore/net/`, `net/transport/` | Сетевой транспорт: клиент/сервер, транспорт GNS, сжатие, порты, IP-фильтр, права (бывший транспорт `xrNetServer`) |
| `src/Core/xrCore/resources/` | Модуль `xrResources`: единая точка входа для текстур, моделей, звука, асинхронного прогрева и файлового кэша (перенесён из `Engine/` в net1169) |
| `src/Core/xrMiscMath/`, `src/Core/xrCommon/`, `src/Core/Include/` | Оставшиеся папки старого слоя Core (часть содержимого уже перенесена в `xrCore` и `xrEngine/api`; проверяйте перед правкой) |
| `src/Engine/xrEngine/` | DLL фреймворка: `device*`, `x_ray.cpp`, `XR_IOConsole*`, `xr_object*`, `xrSheduler.*`, `IGame_*`, `world/`, `materials/`, `animation/`, `particles/`, `script/` |
| `src/Engine/xrEngine/api/{engine,render,sound,editor}` | Публичные контракты (бывшие `Include/xrEngine`, `xrRender`, `xrAPI`), `ISoundModule` |
| `src/Engine/xrEngine/embed/` | API встраивания: `xr::EngineDesc`, `xr::Engine` |
| `src/Engine/xrCompute/` | `Compute.hpp` (`ICompute`, `CpuCompute`, `KernelRegistry`), `JobsCompute.hpp` (адаптер xrJobs), `Dispatcher.hpp`, `gpu/GpuCompute.*`, `gpu/GpuApi.hpp` |
| `src/Apps/xr_3da`, `xrServer`, `xrFrame`, `xrSdk`, `xrPreview` | Хосты на основе API встраивания (у `xrPreview` пока свой читатель OGF) |
| `src/Tests/xrTests/` | Наборы doctest; `test_core_*` (строки, ini, потоки, сжатие, fs, xml, cdb), `test_compute*`, `test_gpu_compute`, `test_noise`, `test_priority_flood`, `test_frame_census`, `test_diag` |
| `tools/deps/` | `scan_includes.py` (охрана слоёв, `upward_baseline.json`), `vcxproj_graph.py` (-> `doc/modules.md`), `render_svg.py`/`render_target.py`/`render_runtime.py` (диаграммы), `link_deps.py`, `game_layers.py` |
| `tools/ci/` | `gates.py`, `run_checks.py`, `sdk_abi_gate.py`; базовая линия в `tools/ci/baseline/` |
| `tools/restructure/` | `move_src.py` и разовые скрипты net1161–net1175 (повторяемые, `--dry-run`) |
| `Externals/` | Сторонние библиотеки (см. «Сторонние библиотеки» ниже); `Externals/README.md` — список лицензий |

## Сделано

### Слои и охрана зависимостей
- **Сканер слоёв и охрана зависимостей** — `scan_includes.py` с таблицей по слоям, базовой линией, PreBuildEvent в `xrCore`; раздел 1 roadmap (сделано первыми осенними шагами; 0 включений вверх после отвязки рендера, раздел 2).
- **Рендер отвязан от движка** — контракты `IRenderHost`, `RenderView`, `RenderFrame`, `RenderCVar`, `IEnvironmentState` в заголовках API; включения вверх 24 пары / 204 включения -> 0 (roadmap, раздел 2).
- **Папки решения по слоям** — A1 (net755); инвентаризация модулей и граф `doc/modules.md`, генерируются из `.vcxproj` (A0, net773).
- **Уборка** — удалены `dummy`, `xrWeatherEditor`, `xrWeatherEngine`; `xrAPI` упразднён, `GEnv` живёт в xrCore (A2, net773). Discord оставлен, но только с `-discord` (решение 12.10).
- **Дерево исходников следует папкам решения** — `src/Core`, `Engine`, `Game`, `Apps`, `Tools`, `Tests`; один корень включений (`$(SolutionDir)`) с полными путями (A6, net1161; скрипт `tools/restructure/move_src.py`).
- **Скрипт уборки репозитория** (net1162) и диаграммы архитектуры `doc/architecture-target.svg` (net1164), обновлены 2026-11-01 (net1142).
- **Правило именования** — `xr*` = проект решения = `.dll`/`.exe`; остальное — папки (net1165).

### Один фреймворк (framework_plan.md, F1–F5)
- **F1a** — `xrCDB`, `xrMiscMath`, `Common`, `xrCommon` внутри `xrCore` (net1166); **F1b** — `Include/*` -> `xrEngine/api`, `xrNetServer` -> `xrCore/net`, `xrServerEntities` -> `xrGame/entities` (net1167).
- **F2** — `xrAnimation`, `xrParticles`, `xrScriptEngine`, `xrMaterialSystem` влиты в `xrEngine` (net1168).
- **F3** — `xrResources` -> `xrCore/resources`, `xrPhysicsJolt` внутри `xrPhysics`, `xrUICore` -> `xrUI` (net1169). **F3b** — звук — модуль над фреймворком: `ISoundModule`, `xrSound_Module()`, `xrEngine` не линкует `xrSound` (net1175).
- **F4a/F4b** — рендер сведён к двум проектам `xrRender` (DG) и `xrRenderNull`; из кода убраны `USE_OGL` и `XR_RENDER_DG`, 780 блоков / -4124 строки (net1170, net1171). `USE_DX11` остаётся до шага Vulkan V6.
- **F5.1** — API встраивания `xrEngine/embed` (`xr::EngineDesc`, `xr::Engine`) и консольный сервер `xrServer` (`CStdioConsole`, `-console_stdio`) (net1172).
- **F5.2** — `-hidden`, `-dg_software`, `xrFrame` (камера + скриншот; скрытое окно / WARP) (net1173); **F5.3** — `xrFrame --npc/--anim` (net1174), `--visual <ogf>` сырой OGF на стендовой секции (net1176), `--serve` (кадры по консольным командам, уровень остаётся загруженным) (net1177).
- **Измеренный результат, ожидаемый планом** — ~30 собственных проектов -> ~18; 22 собственные DLL -> 11 (оценка плана от 2026-11-01; фактический список — в `doc/modules.md`).
- **Слои расширены для новых приложений** — `xrServer` и `xrFrame` помещены в слой `entry` сканера (net1172/1173).

### Потоки и стадии кадра (threads_plan.md)
- **Граф кадра xrJobs** — стадии с зависимостями, разбиение на уровни по самому длинному пути, обнаружение циклов с именами виновников, аффинность главного потока, `AssertMainThreadStage`, замер времени по стадиям, дамп расписания; первый потребитель — `parallel_seq` + `render [main]` (roadmap, раздел 3).
- **T0** — перепись и инвентаризация кадра: кто что и когда делает (net400). **T1** — игровая логика разбита на стадии графа, названные по реальному порядку `seqFrame` (net401).
- **T2** — шаг Jolt на xrJobs (P6); A/B-бенч `ph_jolt_ab`, пороги по числу тел (<48 один поток, 48–191 четыре, от 192 до восьми; `ph_jolt_threads 0` = авто) (net402–net405, закрыто).
- **T3 шаг 1** — стадия `poses` между `move_late` и `render` в главном потоке; позы вынесены из рендерера (net406–net407, принято 2026-10-01: 0,12–0,18 мс на кадр). **T3b** — частицы как стадия `particles` (net408).
- **Работа с костями теней** вынесена из рендера; прогрев звука на воркерах убрал 200-мс подвисания NPC (roadmap, «Сделано»).
- **Решение по deferred-контекстам** — deferred-контексты DX11 выиграли только для старых карт солнца (net348) и проиграли для травы (net349, откат).
- **Инструментирование кадра** — зоны `FrameProfile`, статистика планировщика по объектам, дискриминатор `QueryThreadCycleTime`, панель кадра SDK, `stat_dump`, `frame_census` (net224 и далее).

### Перехват ошибок (architecture_plan.md, блок E, закрыт)
- **E0** — sentry-native + Crashpad как основной обработчик падений, BugTrap оставлен как запасной (`-bugtrap` или нет `sentry.dll`); проверено на Windows, дампы зависаний (net755, net764). BugTrap **не** удаляется, пока sentry-native не собирается на каждой платформе (ARM64).
- **E1** — роли и имена потоков, аннотации Crashpad; задача показывает, «для какой стадии» она работает (`Task::Data::origin`) (net758, net764).
- **E2** — конфигурация решения `Debug ASan`; первый запуск нашёл падение каскада солнца (гонка костей в DG), лёгкую статическую инициализацию, cp1251 `isctype`, компараторы и другое (net759–net764). Отчёт ASan попадает в лог, окно «Fatal error» и дамп Crashpad.
- **E3** — бортовой самописец `Threading/FlightRecorder.{h,cpp}`: кольцевые буферы по потокам, без блокировок, сбрасывается при падении/зависании (`crashdb\local\flight_recorder.txt`), консольная команда `flight_dump [N]`, отключается `-no_flight` (net765–net766).
- **E4** — `-jobs_serial`: все пулы в одном потоке, немедленное выполнение задач, Jolt в одном потоке (net769).
- **E5** — охранники владения и фаз: `ExclusiveGuard`/`XR_EXCLUSIVE`, `XR_ASSERT_FREE`, `XR_ASSERT_MAIN`, `XR_ASSERT_NOT_DURING_RENDER`, `-strict_phase` (net770). Расставлены на списке контекстов рендера, мире Jolt, регистрации/перемещении в пространственной структуре, списке объектов.
- **E6** — `Lock(name, rank)`: lockdep (инверсия порядка, инверсия рангов, `-strict_locks`), lockable-объекты Tracy в Mixed, макросы Clang Thread Safety `XR_GUARDED_BY`/`XR_REQUIRES`/`XR_ACQUIRE`, CMake `-Wthread-safety` и `-DXRAY_USE_TSAN=ON` (net771).
- **Диагностика аллокатора** — по умолчанию mimalloc; `-mem_check` (освобождение чужого указателя пишется в лог со стеком и пропускается), `-sysalloc` / `XRAY_MEM=sys` (куча Windows, можно использовать с PageHeap) (net507, net545).
- **Исправления падений при reset и потере устройства**, найденные этими инструментами (например, мёртвый ресурс в отложенном списке DG, net1021).

### Менеджер ресурсов xrResources (resources_plan.md)
- **План и принцип** — «лучше поздно появиться, чем подвесить кадр»: после загрузки уровня кадр никогда не читает диск синхронно (net910, решение 2026-10-17).
- **RS0/RS1** — модуль `xrResources`, единая точка для текстур, моделей и звука, только синхронно (net911).
- **RS2** — файловый кэш и упреждающий прогрев объектов до выхода в онлайн (net918); асинхронные текстуры с заглушкой, звуки монстров после прогрева (net919); HUD-модели заранее (net921, net922, net929); кадры precache считаются загрузкой (net923); фоновое сохранение (сжатие, запись, картинка) (net925–net928); одноразовые звуки: источник строится в фоне, проигрывается, когда готов (net930).
- **RS3.0 / RS4.0** — измерение: на Затоне 1563 текстуры, 770 МБ, 21 из них 2048 px; ограничение в 1024 освободило бы только 41 МБ; строка замера загрузки модели `~ model load` (net932–net933).
- **RS4.1** — базовые модели строятся в фоне (`CModelPool::AsyncRequest`, `AsyncPoll`; GPU-буферы, геометрия, шейдеры и движения достраиваются в главном потоке); стоимость HUD-моделей в кадре упала до 1–4 мс (net934–net936).

### Тесты и гейты для ядра (test_plan.md §19, net1435)
- **Покрытие xrCore** — пакеты 1–5: строки/списки, `CInifile` из памяти, потоки (18 случаев), сжатие и crc (10), файловая система на временной папке (8), XML и лог (8), CDB (7). Исправлена настоящая ошибка (`CLocatorAPI::Register` терял букву диска).
- **Покрытие xrEngine** — консоль (12), планировщик и камера (15), события (9; `MessageRegistry::Resort` теперь `std::stable_sort`), ввод (8).
- **Тестовый стенд одной командой** — `stand_tests.bat` (xrTests + гейты + Python-тесты SDK) (net1405).
- **Гейты CI** — `tools/ci/gates.py` (без ODE, правила mp, базовые линии namespace/db.actor), `sdk_abi_gate.py`.

### xrCompute (libs_plan.md §3b)
- **Решение** — тяжёлая работа вне кадра идёт в низкоуровневый модуль с несколькими путями выполнения; путь выбирает расположение данных, а не скорость ядра (2026-11-14).
- **C0** — перепись/измерение кадра, игра без SDK, `xrAssetsBuild`, облако, RmlUi (net1363–net1365); единственный найденный кандидат — запекание `vg`.
- **C1** — `ICompute`, `CpuCompute`, `KernelRegistry`, адаптер `JobsCompute`; `xrAssetsBuild` запекает окна `vg` порциями на `CpuCompute` с `-threads N` (56,4 с до этого, в 4,5 раза быстрее, байт-в-байт совпадает с `-threads 1`) (net1366–net1368). Общий заголовок шума CPU/GPU `Noise.hpp` + HLSL-двойник (net547).
- **C2** — `GpuCompute` поверх Diligent (HLSL compute, проверено на WARP против эталона CPU с точностью 2e-4) (net1369).
- **Ядро C4** — `Dispatcher` с режимами `Auto/Cpu/Gpu`, микробенчмарк при первом вызове, сериализация кэша, откат на CPU (net1370).
- **Первый потребитель** — Priority-Flood для карты высот земли: `Math/PriorityFlood.hpp`, глубина луж в канале G `$user$ground_h`, ~0,5 с на 1436² (net1371).

### Сторонние библиотеки (libs_plan.md)
- **Уже в `Externals`** — DiligentCore, JoltPhysics, meshoptimizer, Tracy, ozz-animation, doctest, sse2neon, DirectXTex, gli, GameNetworkingSockets, LuaJIT, luabind, RmlUi, imgui, miniaudio, quickjs-ng, protobuf, zlib, sentry-native, OPCODE, freetype, DiscordGameSDK, renderdoc, DLSS, AGS_SDK (список папок; проверка лицензий при подключении требуется планом).
- **Анализ 2026-10-27** — решения по каждой библиотеке: брать вместе с работой по разрушениям D3 (xatlas, Manifold, V-HACD, Eigen/libigl), zstd для новых кэшей, зоны Tracy, общий заголовок PCG; не нужны (FastNoise2, LERC, GDAL/PROJ, Landlab). Обзор FidelityFX SDK (net1091).

## В работе

- [ ] **Конвейер кадра для DG: T4–T6** — снимок мира рендера (`extract`), многопоточная запись команд, рендер N || игра N+1; планируется только внутри DG/NG, в старом рендерере не начато (T4–T6, `threads_plan.md`). Следующая работа над графом кадра происходит в NG (`ng_plan.md`, NG1b net1374: расширяемый граф кадра и времена жизни ресурсов).
- [ ] **Стриминг ресурсов: RS3.1–RS3.3 и RS4.2** — решено (net933), что стриминг мипов ждёт HD-текстур/FP4/большого мира; RS4 (модели в фоне) — активная линия, `request_model` с callback не закончен (RS4.2, `resources_plan.md`).
- [ ] **Фреймворк F6** — внеэкранный кадр без swapchain (`RT_frame`), `Device::Software` как вариант для серверного использования; `xrFrame` работает со скрытым окном и `-dg_software`, но гейт плана (PNG на машине без GPU, пиксельный тест в `gates.py` на WARP) не закрыт (F6, `framework_plan.md`).
- [ ] **Подключение xrCompute к движку** — намеренно отложено, пока первому компоненту не понадобятся вычисления вне кадра (`diligent_device()`, консольная команда `compute_backend`, кэш в `user.ltx`, асинхронный GPU-fence, второе ядро) (остаток C4, `libs_plan.md`).

## Планы

### Дальше
- [ ] Превью на `embed` и удаление собственного читателя OGF в `xrPreview.dll` (остаток F5) — просмотрщик на `xr::Engine`/`xrFrame --serve`; SDK уже рассчитывает на один `xrFrame --serve` (net1177).
- [ ] Инвентаризация `strstr(Core.Params, ...)` и переход на `EngineDesc` (остаток F5) — гейт: ноль вне `xr_3da`.
- [ ] F7 — перенести `xrLC_Light`, `xrAssets*`, `xrTests` на новые пути и, где им нужен движок, на `embed` (`gates.py` зелёный, `modules.md` и SVG пересобраны).
- [ ] F8 — обновить `modules.md`, `architecture-layers.svg`, README; удалить `.bak_*` перед F через `cleanup.py --keep-from` (скрипт net1162).
- [ ] Включить сборку под Linux в `checks.yml` до F6 (сервер и `xrFrame` по плану Linux-first; сейчас проверяется только Windows).
- [ ] T3 шаг 2 — пакетная обработка поз на xrJobs (`UCalc_Mutex` -> блокировка на скелет; собственный `Random` на каждый IK-контроллер); отложено по измерениям, пока в кадре не будут десятки NPC.

### Позже
- [ ] T7 часть A — классы приоритета (`Critical`/`Frame`/`Background`) и LIFO-задачи в xrJobs, когда появится первый потребитель (стриминг или прогрев PSO); сначала измерить (p95 `parallel_seq` не должен расти при полной фоновой нагрузке).
- [ ] Стриминг мипов RS3 (логическая текстура, слоистый кэш, приоритет на CPU + обратная связь GPU `CalculateLevelOfDetail`) вместе с HD-текстурами и импосторами FP4.
- [ ] RS5 ячейки мира (страницы геометрии + лайтмапы/пробы + трава + звук, привязка к онлайну/офлайну A-Life) вместе с GPU-driven GD6 и большим миром.
- [ ] Миграция `GEnv` -> `xr::Engine` (заполнять из движка, а не убирать; план F2/F5, рекомендация 5).
- [ ] Удалить `USE_DX11` после шага Vulkan V6; переименовывать файлы `dx11*` в `rhi_*` только тогда (остаток F4).
- [ ] Косметика раскладки из F3b: папки `xrSound/{core,output/...}` и `backend/null` для физики.
- [ ] xrCompute C3 (пилот CUDA), когда появится тяжёлая задача вне кадра (SDF/AO через OptiX, кластеризация, инференс); C5 (HIP) только при наличии карты AMD; пробные одно-исходные ядра на Slang.
- [ ] Продолжения Priority-Flood: текстура накопления потока для ручьёв и луж в статических трещинах (заметка net1371); порядок по библиотекам в `libs_plan.md` §4 (zstd для новых кэшей, пирамиды SPD, ранговые тайлы cyCodeBase для GPU-травы).
- [ ] Аннотации `XR_GUARDED_BY` модуль за модулем по мере прогонов Clang (остаток E6).

### Идеи / не взято в работу
- [ ] Сборка под WASM/браузер и бэкенды WebGPU/WebGL2 (architecture_plan §G, решено 2026-10-15, только анализ; детали ведёт документ по рендеру).
- [ ] Тюнинг mimalloc, xxHash/BLAKE3 вместо MD5 для проверок `.b3`, плоские хеш-таблицы вместо горячих `xr_map` (libs_plan §3, только по профилю).
- [ ] Highway SIMD, Clipper2, nanoflann, Recast/Detour, Embree (с запеканием B7), tinyexr — «только по профилю или задаче» (libs_plan §4).
- [ ] Устройства для вычислений на втором GPU — отклонено для задач кадра (стоимость PCIe), только асинхронно/офлайн (threads_plan T7 часть B).
- [ ] Точность мировых координат для большой карты (двойная точность в Jolt, рендер относительно камеры) — нужно решение до слияния уровней (таблица «Дальше» в roadmap).
- [ ] Бэкенд Rust/Rapier за `ph::IWorld`, альтернативы miniaudio — заглушки в architecture A.5.

## Известные проблемы и долги

- Старые документы всё ещё используют пути до net1161 (`Layers/xrRender`, `xr_3da`...); читайте их через таблицу в `architecture_plan.md` A6 или `git log` для `move_src.py` (net1161).
- `src/Core/xrMiscMath`, `src/Core/xrCommon`, `src/Core/Include` всё ещё существуют как папки; есть ли в них что-то сверх перенесённого, здесь не проверено (net1166–net1167).
- Файлы `.bak_netNNNN` лежат рядом с исходниками по всему дереву (сотни); уборка — F8 (скрипт net1162).
- Запасной BugTrap остаётся в коде, пока не заработает sentry-native на ARM64 (net755/net764).
- `-strict_phase` / `-strict_locks` включаются по желанию; по умолчанию поведение — записать в лог один раз и продолжить (net770, net771).
- Пакеты 3 и 5 xrTests (`CLocatorAPI`, CDB) были написаны в песочнице, не умевшей собирать код для Windows; позже проверены на MSVC (net1435: файловая система, CDB 16 из 17, затем исправлено).
- Старый рендерер до DG читает живые игровые объекты в главном потоке по решению 2026-09-30; работа со снимками/потоком рендера туда не попадёт (threads_plan §2).
- Несколько чтений параметров командной строки всё ещё происходит во многих модулях (`strstr(Core.Params, ...)`, framework_plan §5).
- `UCalc_Mutex` — глобальная блокировка в расчёте костей; IK-пробы земли нужно перенести в стадию `game` до пакетной обработки поз (threads_plan §3a).
- Риск источника истины: шейдеры в `res/gamedata/shaders/dg` и копия в игре расходились дважды (net998, net1069; статус 2026-11-01) — см. документ по рендеру.
- Утверждения Linux-first для `xrServer`/`xrFrame` пока не подкреплены зелёной сборкой в Linux CI (framework_plan §5).

## Как запускать и проверять

- **Сборка:** решение `src/engine.sln`, конфигурации Debug, Mixed (сборка с Tracy, упоминаемая в планах), Release, Master Gold, `Debug ASan`; параллельно CMake (`src/CMakeLists.txt`). `XR_UNITY=1` для unity-сборок; `XR_RENDERERS` выбирает DLL рендера (net774).
- **Тесты:** `bin\x64\Release\xrTests.exe` (doctest); набор: `xrTests.exe -ts=<suite>`, случай: `-tc="name*"`; все виды тестов вместе: `stand_tests.bat` (`cpp [ключи doctest]`, `py`, `checks`; отчёт в `tools\bench\last_tests.txt`). Наборы, относящиеся к ядру: `core_*` (строки, ini, потоки, compress, fs, xml, cdb), `compute*`, `gpu_compute`, `noise`, `priority_flood`, `frame_census`.
- **Гейты:** `python tools/ci/run_checks.py` (gates.py, sdk_abi_gate.py, luacheck, clang-format, xrTests); охрана слоёв `python tools/deps/scan_includes.py --check`; граф модулей `python tools/deps/vcxproj_graph.py` (пишет `doc/modules.md`).
- **Консольный сервер:** `xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)` (`doc/launch_params.md`); старая форма — `xrEngine.exe -cop -headless -nosound -i -start ...`; `-rgpu` даёт headless-серверу настоящий рендерер.
- **Кадр по параметрам:** `xrFrame` с `--level`, `--pos`, `--hpb`, `--npc`, `--anim`, `--visual <ogf>`, `--out <png>`, `--hud`, `--serve` (затем строки в stdin, например `frame --pos x,y,z --out 2.png`, `frame quit`); `-hidden`, `-dg_software` (WARP).
- **Диагностика потоков:** `-jobs_serial` (бисекция гонок), `-strict_phase`, `-strict_locks`, `-no_flight`, консольные команды `flight_dump [N]`, `stat_dump`, `-frame_diag` / `-frame_diag_all`; Tracy в Mixed.
- **Анализ падений:** дампы и вложения в `crashdb\reports` (Windows); дампы зависаний `hang_*.dmp` (хранятся последние пять); `-bugtrap` для старого обработчика. ASan: конфигурация сборки `Debug ASan`. TSan: CMake `-DXRAY_USE_TSAN=ON` в Linux с `xrTests` и headless-сервером с ботами.
- **Режимы памяти:** `-mem_check` или `XRAY_MEM=check`, `-sysalloc` или `XRAY_MEM=sys`; активный режим пишется в лог при старте.
- **Ресурсы:** `-res_sync` и `res_dump` были спроектированы (resources_plan §3) — перед использованием сверьтесь с `doc/console_commands.md`; `r_tex_report`/`t-report` печатают инвентарь текстур (RS3.0).
- **Стендовые скрипты в корне репозитория:** `stand.bat <step>`, `stand_diag.bat`, `stand_hang.bat`, `stand_ui.bat` (UI), `stand_tests.bat`.

## Подробные документы (на русском)

| Документ | Содержание | Состояние |
|---|---|---|
| [`framework_plan.md`](../framework_plan.md) | Один фреймворк вместо xrEngine/xrCore/xrAPI, правило именования, шаги F1–F8, embed API, xrServer, xrFrame, риски, число проектов/DLL | активен (F1–F5 сделаны; F6–F8 открыты) |
| [`architecture_plan.md`](../architecture_plan.md) | Разделы A (слои, A.5 цель, A.6 шаги, A.7 указатель) и E (перехват ошибок E0–E6), а также G (WASM) и H (модели шейдеров) | A.1–A.4 заменены A.5/A.6; E — справочник (закрыт); G/H относятся к области рендера |
| [`threads_plan.md`](../threads_plan.md) | Физика, анимация и рендер на xrJobs; граф кадра T0–T7 | активен (T4–T7 открыты) |
| [`resources_plan.md`](../resources_plan.md) | Менеджер ресурсов RS0–RS5, принцип, кэши, измерения | активен (RS3.1+, RS4.2, RS5 открыты) |
| [`libs_plan.md`](../libs_plan.md) | Анализ сторонних библиотек, FidelityFX (§3a), `xrCompute` (§3b, C0–C5, измерения) | §3b активен; §1–§3 справочник («не взято в работу»); порядок в §4 частично устарел |
| [`modules.md`](../modules.md) | Сгенерированная таблица модулей и граф зависимостей | справочник, перегенерировать `tools/deps/vcxproj_graph.py` (сгенерированный файл, вручную не править) |
| [`rhi_inventory.md`](../rhi_inventory.md) | Инвентаризация прямого использования D3D11 в модуле рендера (A3.5.0, net790) | устарел (типы D3D11 заменены на `rhi::*`, net840–net852); область рендера |
| [`roadmap.md`](../roadmap.md) | Журнал работ; разделы «Сделано» 1–3 (слои, отвязка рендера, xrJobs), записи net, «Дальше» | активен как журнал; верхнее «Дальше» историческое (сентябрь) |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | Последняя сводка за всё время | справочник; заменён снимком net1402 в `roadmap.md` и этим набором документов |
| [`status-2026-10-16.md`](../status-2026-10-16.md), [`status-2026-10-08.md`](../status-2026-10-08.md), [`status-2026-10-01.md`](../status-2026-10-01.md), [`status-2026-09-23.md`](../status-2026-09-23.md) | Более ранние сводки | устарели |
| [`launch_params.md`](../launch_params.md) | Ключи командной строки (`-jobs_serial`, `-hidden`, `-console_stdio`...) | активен |
| [`console_commands.md`](../console_commands.md) | Консольные переменные и команды | активен |
| [`test_plan.md`](../test_plan.md) | Покрытие по слоям модулей; пакеты xrCore/xrEngine (§19) | активен |
| [`architecture-layers.svg`](../architecture-layers.svg), [`architecture-target.svg`](../architecture-target.svg) | Диаграммы слоёв и цели (генерируются) | справочник; SVG слоёв старше net1161 до пересборки (F8) |
| [`architecture-runtime.svg`](../architecture-runtime.svg), [`architecture-render.svg`](../architecture-render.svg), [`architecture-step2-deps.svg`](../architecture-step2-deps.svg) | Диаграммы времени выполнения, рендера и зависимостей шага 2 | runtime/render: справочник; step2-deps: устарела |

## Заметки для AI-агентов (чекпоинт)

- **Номера net сквозные.** Каждый шаг получает следующий `netNNNN` и запись в `doc/roadmap.md`; храните копии `.bak_netNNNN` файлов, которые переписываете (соглашение репозитория). После шага обновите Сделано/В работе этого документа и `doc/en/TODO.md`.
- **Пути:** дерево реорганизовано в net1161–net1175. Старые документы и старые записи roadmap используют старые пути; сопоставляйте их по таблице в `architecture_plan.md` A6. Включения используют полные пути от `src/` (например, `Core/xrCore/xrCore.h`, `Engine/xrEngine/...`).
- **Правило слоёв:** модуль может включать только свой слой или ниже. Запускайте `scan_includes.py --check` после переноса кода; не добавляйте записи в `upward_baseline.json`, чтобы скрыть проблему. Новые хосты идут в слой `entry`.
- **Никаких проектов статических библиотек** по правилу именования: то, что не DLL, становится папкой. Имя проекта решения равно имени его бинарника.
- **Умолчания безопасности потоков:** создавайте блокировки через `Lock(name, rank)`, помечайте общие данные `XR_GUARDED_BY`, защищайте изменение мира через `XR_EXCLUSIVE` / `XR_ASSERT_MAIN`; рендер не должен менять пространственную базу (`XR_ASSERT_NOT_DURING_RENDER`). Если падение не воспроизводится, сначала попробуйте `-jobs_serial`, затем конфигурацию ASan и `flight_recorder.txt`.
- **Никакого API без потребителя** (приоритеты xrJobs, подключение xrCompute к движку): сначала измеряйте, называйте гейт приёмки до правки, собирайте и проверяйте каждый шаг перед следующим (домашние правила всех планов).
- **Старый рендерер не переделывается** под снимки или многопоточную запись; это живёт только в DG/NG. Не добавляйте покадровую работу по потокам в классический путь.
- **Командная строка:** новые ключи идут в `EngineDesc`/`launch_params.md`, а не в новые чтения `strstr(Core.Params, ...)`; документируйте каждый новый ключ в `doc/launch_params.md`.
- **Открытые вопросы / непроверено:** точное состояние RS3.1+ и RS4.2 после net936 (для RS проверены только записи roadmap до net936); содержимое `src/Core/xrMiscMath`, `src/Core/xrCommon`, `src/Core/Include` после F1; существуют ли в коде `res_dump`/`-res_sync`; собирается ли `xrPreview.dll` по-прежнему на собственном читателе (framework_plan числит это открытым пунктом F5); переводы ru/ua должны создаваться другими агентами.
