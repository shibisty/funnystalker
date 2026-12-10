# Інструменти, SDK, тестування та CI

> **Стан:** активно; покриття тестами зростає знизу вгору за шарами модулів, SDK і бенчі щоденно використовуються · **Оновлено:** 2026-12-10 · **Останній крок:** net1443 (2026-11-20)
> Мови: [English](../en/tools.md) · [Русский](../ru/tools.md) · **Українська**
> Переклад з англійського оригіналу; у разі розбіжностей правильний англійський.

## Коротко

Усе навколо рушія, що не є самим рушієм: SDK на Python/PyQt6, що вбудовує рушій у вікно Qt
(`sdk-python/` + бібліотеки з C ABI `xrSdk` і `xrPreview`), консольний сервер `xrServer`, інструмент кадру
без екрана `xrFrame` (одиночний кадр, режим кадру на вимогу `--serve`, скриптові стенди `--bench`), PyQt5 `NewLauncher`,
юніт-тести (`xrTests`, doctest), статичні гейти та CI на GitHub Actions, стенди-бенчі рендеру/UI (`stand*.bat`,
`tools/bench`) і сканери залежностей/шарів (`tools/deps`).

Основні вибори: головна платформа — Windows x64, Visual Studio 2022 (v143), збірка через `src/engine.sln`; стороній код
— git-сабмодулі в `Externals/`; CMake збережено для Linux, це ручне, неблокувальне завдання CI. Тести — єдиний
виконуваний файл doctest, розбитий на іменовані набори (`-ts=...`). Усе, що потребує GPU, ігрових даних чи запущеного рівня, —
бенч або ручний чекліст, а не CI. Від net1402 покриття піднімається знизу вгору шарами модулів (xrCore,
xrEngine, xrAICore, xrGame поза `mp/`, xrRenderNG); помилки рушія, знайдені під час написання тестів, виправляються на тому самому кроці.

## Мапа коду

| Шлях | Що |
|---|---|
| `src/engine.sln` | Головне рішення Windows (45 проєктів після net773, 28 з них власні). Корінь CMake: `CMakeLists.txt`, `cmake/` |
| `src/Apps/xrSdk/` | `xrSdk.dll` - C ABI (`xrSdk.h`, 136 згадок `xrsdk_*`), що дозволяє хосту (Python/ctypes) володіти вікном і циклом кадрів |
| `src/Apps/xrPreview/` | `xrPreview` - бібліотека перегляду моделей (`ogf.cpp`, `xrPreview.h`, `xrp_*`): розбирає .ogf/.omf, скелет, анімацію, дані GPU; нічого не малює |
| `src/Apps/xrServer/` | `xrServer.exe` - консольний сервер (net1172): без вікна, нульовий рендерер, лог у stdout, консольні команди зі stdin |
| `src/Apps/xrFrame/` | `xrFrame.exe` - кадр без екрана (net1173, F5.2): `--level --pos --hpb --look --npc --visual --serve --bench --hud` |
| `src/Apps/xr_3da/` | виконуваний файл гри (`xrEngine`), режим SDK `-sdk` (панель ImGui та інструменти редагування) |
| `src/Apps/editors/xrSdkControls/` | старі елементи керування редактора на C#; редактор погоди на C++/CLI (`xrWeatherEditor`, `xrWeatherEngine`) вилучено з рішення в net773 |
| `src/Tests/xrTests/` | тести doctest: 57 файлів `.cpp`, 473 входження `TEST_CASE` за grep (пораховано 2026-12-10, не результат запуску); `main.cpp`, `ai_test_data.h`, `ai_test_space.h` |
| `sdk-python/` | SDK на PyQt6: `main.py`, `xray_sdk.py` (ctypes над xrSdk), `xray_preview.py`, `selfcheck.py`, `sdk/` (панелі, зони, меню етапів, GL-перегляд моделей, кеш завантаження), `tests/` |
| `NewLauncher/` | лаунчер на PyQt5 (`main.py`, `config.py`, `ui/`, `resources/`, `launcher.spec` для PyInstaller) |
| `stand.bat`, `stand_diag.bat`, `stand_hang.bat`, `stand_tests.bat`, `stand_ui.bat` | стенди однією командою (корінь репозиторію) |
| `tools/bench/` | скрипти `*.bench`, `bench_report.py`, `pair_check.py`, `ui_check.py`, звіти `last_*.txt` |
| `tools/ci/` | `gates.py`, `sdk_abi_gate.py`, `luacheck_gate.py`, `run_checks.py`, `baseline/` (`gates.json`, `luacheck.txt`) |
| `tools/deps/` | сканери включень/шарів: `scan_includes.py`, `game_layers.py`, `world_layers.py`, `vcxproj_graph.py`, `link_deps.py`, `ui_census.py`, базові лінії |
| `tools/state/`, `tools/metrics/`, `tools/lua/`, `tools/assets/` | інвентар полів стану (`scan_state.py`), переписи даних, генератор luacheckrc, помічники для ассетів |
| `.github/workflows/` | `build.yml`, `checks.yml`, `cmake.yml` |
| `Externals/` | сабмодулі та вендорені копії; закріплені версії в `Externals/README.md` |
| `doc/launch_params.md`, `doc/console_commands.md` | довідкові списки ключів запуску та консольних команд (російською) |

## Зроблено

### SDK (Python, PyQt6)
- **Рушій вбудовано у вікно Qt** - гра рендериться в HWND віджета, цикл кадрів веде Qt; один рушій на
  процес, поки завантажено `xrSdk.dll`; перезапуск рушія = перемикання набору ресурсів (`sdk-python/README.md`, ENGINE-CHANGES).
- **C ABI `xrSdk` і `xrPreview`** - `xrSdk.h` (115 функцій на net1403) і `xrPreview.h` (16 функцій, +7 для GPU в
  net1404); вказівник у власності хоста, власна камера (`SdkCamera`), пауза, час/погода, спавн, світло, стейджинг.
- **Вкладки панелі ресурсів** - gamedata, налаштування (консольні змінні), світ (час, погода), бюджет кадру, світло, стейджинг,
  відносини, профайлер Lua, документація, рівні, актор, збереження; панелі Spawner, Locations, Resources.
- **Розкладка зон** (net1406) - док на панель, ліва/права/нижня зони, розкладка автоматично зберігається в `settings.ini`
  (`[window]`, `[zones]`), меню «Windows»; `sdk/zones.py`.
- **Вкладки збережень і рівнів** (net1406) - збереження `.sav` і `.scop`; рівні лише на диску (`mp_*`) у списку з позначкою «no game».
- **Меню етапів кадру** (net1407, net1410) - прапорці на етап зі змінних `r_stage_*` (31 етап у порядку кадру),
  `ps_r_stage`/`ps_r_stage2`, пропуск фаз у `run_frame_phases`; `sdk/stages_menu.py`.
- **Перегляд буфера кадру** (net1409) - `r_view 0..6` (кадр, альбедо, нормалі, глибина, глянець, світло, тінь) через прохід
  `dg::frame_view`.
- **Рівень без симуляції** (net1411, net1413-net1418, net1423) - вільна камера та завантаження збережень на mp-мапах, актор на
  рівні без A-Life, стартовий набір, автозакриття екрана завантаження, порожній граф рівня (`CLevelGraph(no_ai_tag)`), рівні з диска
  додаються в ігровий граф (`game_graph_extend`).
- **Погода належить світу** (net1427, net1429) - скриптова погода застосовується на mp-мапах і під SDK, доки
  погоду не вибрано вручну на вкладці World.
- **Профіль гравця** (net1430-net1433) - `<save>.player.ltx` плюс `players\<name>.player.ltx`, повторний вхід у кооперативі з
  профілю, профіль зберігається при відключенні та кожні 5 хвилин (ручні чеклісти в `test_plan.md`, розділи 14-17).
- **Завантаження даних вкладок** (net1412) - фонове завантаження, індикатор прогресу, кеш на диску `sdk-python/cache/`, перечитування при зміні файлу.
- **Перегляд моделей на OpenGL 4.1** (net1404) - скінінг у шейдері, DXT з mip, bump-мапи X-Ray, MSAA, каркас,
  скелет, сітка; `sdk/model_view_gl.py`; виправлення: прогресивні частини малювали всі LOD одночасно.
- **Гейт ABI** (net1403) - `tools/ci/sdk_abi_gate.py` звіряє `xrSdk.h`/`xrPreview.h` з визначеннями в .cpp та
  `argtypes`/`restype` ctypes.
- **Набір тестів SDK** - Python unittest у `sdk-python/tests` (зони, панелі сесій, меню етапів, завантаження, рівні
  рушія, перегляд моделей); `selfcheck.py` перевіряє переклади.

### xrServer, xrFrame, лаунчер
- **xrServer** (net1172, F5.1) - консольний застосунок, той самий рушій і гра, що й `xr_3da -headless`, нульовий рендерер.
- **xrFrame** (net1173-net1177, F5.2) - кадр без екрана: рівень, точка камери, прогрів, PNG; `--software` (WARP);
  `--npc`/`--anim`/`--visual` (net1174, net1176); `--serve` кадр на вимогу через stdin (net1177).
- **Бенч-скрипти** (net1382, `--bench`) - місця камери, консольні команди, прогрів/вимір, `r__step_pair`, знімки.
- **`stand.bat`** (net1383) і набір бенчів: `ng3b`, `ng_combine`, `ng_spot`, `dg_spot`, `dg_spot2`, `ng_shadow` (net1389,
  net1394), `hang_base` (net1396), `ng_shadow_cache2` (net1397), `ng_shadow_cache_pair` (net1398).
- **Діагностика зависань GPU** (net1396) - `stand_hang.bat`, `stand_diag.bat`, ключі `-dg_no_capture`, `-dg_no_fp4`,
  `-dg_no_probe`, `-dg_dred`, `-dg_gpu_serial`.
- **Стенд UI** (net1439-net1443) - `stand_ui.bat` + `ui_screens.bench` + `ui_check.py`; PASS 17/17 на net1443.
- **NewLauncher** - лаунчер на PyQt5 зі сторінкою «PDA»: одиночна гра, продовження (останнє `.scop`/`.sav`), налаштування, `ru/ua/eng`.

### Тести та CI
- **Інфраструктура юніт-тестів** (net185, R0) - doctest `xrTests`, запускається в `build.yml` і (CMake) `ctest`.
- **План тестів і оцінка покриття** (net1402) - `doc/test_plan.md`; інструмента покриття рядків поки немає.
- **`stand_tests.bat`** (net1405) - xrTests, гейти, `sdk_abi_gate.py`, luacheck (якщо є), `selfcheck.py`, Python unittest;
  зведення в `tools/bench/last_tests.txt`; відсутні інструменти рахуються як «skipped».
- **Тести SDK, частина C++** (net1403-net1404) - `test_sdk_preview.cpp` (25 кейсів, 528 перевірок); виправлено дві помилки безпеки пам'яті в
  `xrPreview/ogf.cpp` (індекс кістки поза межами, переповнення u32 у довжині списку індексів).
- **Пакети покриття** (net1434, net1435), знизу вгору за шарами - див. таблицю нижче.
- **Статичні гейти** (`tools/ci/gates.py`) - `mp/` без `IsPuppetClient`/`IsGameTypeSingle`/`VERIFY`, жодного нового `namespace netNNN`
  поза `mp/diag`, `db.actor` на файл не зростає, ODE відсутній (net744).
- **CI замінено** (net174, I1) - успадкований від OpenXRay робочий процес на ~50 завдань замінено однією збіркою Windows x64 Release;
  GNS/protobuf стали проєктами рішення (net176); `checks.yml` (пробіли, кодування, clang-format, гейти, luacheck);
  `cmake.yml` Ubuntu x86_64 та ARM64 (net177), вручну.
- **Виправлення робочих процесів** - серія комітів «fix actions» в історії git, плюс net1358 (виправлення шляхів `Externals/xrLuaFix`
  на чистому checkout) і net1403 (крок SDK ABI).
- **Сторож шарів** (`tools/deps/scan_includes.py --check`) - PreBuildEvent `xrCore.vcxproj`; базова лінія висхідних включень
  порожня від кроку 2 архітектури; `game_layers.py --check` (net1179, G1a) для межі механізм/домен xrGame.

### Пакети покриття (net1434 - net1435)

| Шар | Пакети | Кейси | Помилки рушія, виправлені попутно |
|---|---|---:|---|
| xrCore | 1-5 | 53 | `_TrimRight`; блокування ppmd (ppmd вимкнено на x64); експорт `_compressLZ`; `Register` (літера диска); `XMLDocument::Set`; `Collector::add_face` |
| xrEngine | 6-9 | 44 | `CCC_Token::Info`; `RemoveCamEffector`, деструктор `CCameraManager`; `MessageRegistry::Resort`; `CEvent::Signal`; межі в `IsBinded`/`GetActionDik` |
| xrAICore | 10-13 | 32 | `CPatrolPathStorage` (друге ім'я шляху: поганий ітератор, подвійне видалення; витік при перезавантаженні); `CPatrolPoint` незаповнена вершина графа |
| xrGame поза `mp/` | 14-16 | 27 | `split_time` (останній день 400-річного циклу); `CQuadTree::clear` (вузли зі звільненої пам'яті) |
| xrRenderNG | 17-18 | 12 | - |
| xrRender | 19 | 5 | - (алокатор shadow-map, 359 перевірок) |

Плюс `game_graph_extend` (net1434, 7 кейсів, 86 перевірок) і `ui_screen` (net1437, 5 кейсів, 86 перевірок).

## В роботі

- [ ] Покриття xrAICore/xrGame поза вже зробленим - наступний порядок пакетів: залишок xrAICore, потім xrGame поза `mp/`
  (`doc/test_plan.md`, розділ 19, «Дальше по порядку слоёв»); жодного пакета після 19 не записано.
- [ ] Ручна перевірка змін рушія для SDK, зроблених без збірки: етапи кадру (net1407, net1410), `r_view` (net1409), вільна
  камера на рівнях без симуляції (net1411/net1413), актор на рівні без симуляції (net1414-net1418), mp-мапа в сюжетному режимі (net1423), погода
  (net1427), профілі (net1430-net1433) - чеклісти в `doc/test_plan.md`, розділи 9-17.
- [ ] Тести рендерера UI - стенд UI (`stand_ui.bat`) зелений на net1443; кроки UI3+ тривають у `doc/ui_split_plan.md` (див. `ui.md`).

## Плани

### Далі
- [ ] Димовий запуск усіх 5 рівнів x DG/NG однією командою (завантаження, N кадрів, вихід; падіння при `device removed`, `FATAL`, помилці Lua, нових рядках логу `!`) - верхній пункт `test_plan.md`, розділ 3.
- [ ] Бенчі як регресія: один запуск усіх `.bench` з кодом повернення, `r__step_compare`/`pair_check.py` як pass/fail, часи `rp_*` проти еталона з допуском.
- [ ] Тести рендеру на WARP D3D12: прив'язка SRB (незаданий слот отримує `default_srv()`), ключ PSO, `SMAP_Allocator`, пакування світла.
- [ ] Тести логіки NG без GPU: `batch_hash`, пошук/витіснення слотів кешу, режими 2 і 3 (потрібно відокремити `ng_lights.cpp` від `RImplementation`).
- [ ] Тести середовища Lua: завантажити всі 334 скрипти в LuaJIT із заглушками API рушія; сценарій «зміна рівня» для менеджерів.
- [ ] Вимір покриття рядків (OpenCppCoverage над xrTests у CI).
- [ ] Решта прогалин з test_plan: вільна камера без актора (`CCameraManager` Attach -> Get до першого Update), тест порожньої сітки рівня (зроблено в пакеті 11), храповик `tools/deps/world_layers.py` (як `game_layers.py --check`).
### Пізніше
- [ ] Тести C++-містка SDK: поведінка `xrsdk_*` до запуску рушія, контракт буфера `xrsdk_*_list`/`_dump`, формати `SdkDumpSettings`/`SdkConsoleList`.
- [ ] Тести Python SDK: pytest + pytest-qt, `ogf.py`, `dds.py`, `gamedata.py`, налаштування, панелі із заглушкою `XRaySdk`.
- [ ] Перегляд моделей (рівень gmv): анімації частин тіла разом, PBR, рівні (`level` + `level.geom`), заломлююче скло, вибір променем.
- [ ] Офскрін-рендер у `xrRenderPC_R4`: фіксована роздільність запису та покадровий захват з back buffer (замінює запис через gdigrab).
- [ ] Вкладки SDK: переглядачі скриптів і XML, редактори місій/діалогів; повторне використання редагування погоди (див. Відкриті питання).
- [ ] Поетапний план режиму редактора `-sdk` (ImGui-IDE) у `sdk-python/SDK-EDITORS.md`: етап 0 ключ і режим (дні), етап 1 редактор об'єктів (тижні), етап 2 rawdata та геометрія (місяці).
### Ідеї / не взято в роботу
- [ ] Архітектура «рушій як хост модулів» (`sdk-python/ARCHITECTURE.md`): контекст замість глобальних змінних, ABI модулів, сцена як джерело істини, кадр як граф проходів, хуки - напрямок, не заплановано.
- [ ] Димовий запуск CI з WARP D3D12 (відкрите питання: потрібні GPU/WARP та ігрові дані; може лишитися лише локальним).
- [ ] Еталони бенчів на машину проти порівняння A/B лише в межах одного запуску.

## Відомі проблеми та борги

- ppmd не працює на x64 й вимкнений; lzo зі словником (`rtc9`) не покрито (net1435).
- Ключі анімації в `xrPreview/ogf.cpp` читаються через невирівняний `int16_t*` (UBSan: невирівняне читання; на x86 нормально, формально UB) (net1403).
- `selfcheck.py` знайшов 7 неперекладених рядків до net1404; виправлено в net1405. Рядки помилок xrPreview читаються в Python як cp1251 (net1404).
- Кілька змін рушія net1407-net1418 і net1423-net1433 на момент запису були зібрані/протестовані лише вручну або взагалі не зібрані (див. «В роботі»).
- Деструктор `CGameLevelCrossTable` викликає `FS.r_close` навіть для таблиці, прочитаної з пам'яті; `CGraphEngine::search` (перевантаження з const-посиланням) звіряє id вершин із сіткою рівня незалежно від графа, у якому шукають; `CPathManager<CGameVertexParams>::setup` читає `m_start_is_accessible` до присвоєння - спостережено, не протестовано/не виправлено (net1435, пакети 10 і 12).
- Звіти бенчів `last_*.txt` деяких стендів були порожні; порівняння пари 3 в `ng_shadow_cache_pair` не перевірено повторно; `FATAL: Too many lmap-textures` на проходах Jupiter лишилося непоміченим (net1402).
- Часи бенчів залежать від машини; потрібні GPU та ігрові дані (`STAND_GAME`, типово `C:\games\stalker\Call of Pripyat`), тож бенчів у CI немає.
- Пастки PreBuildEvent у `xrCore.vcxproj`: `&` має бути `&amp;`; уникайте імен змінних, у яких другий символ після `%` — шістнадцяткова цифра (`%DE...`), звідси імена `GUARD_*` (`tools/deps/README.md`).
- `sdk-python/README.md` і `AUDIT.md` містять жорстко прошиті шляхи (`BIN_DIR`, `GAME_DIR` у `main.py`) і знімок аудиту від 2026-09-04; обидва старші за реорганізацію джерел net1161.
- Вбудований режим SDK рендерить лише DX11 (`renderer_r4` у `user.ltx`); запис SDK — це захват екрана gdigrab, а не захват рушія.
- Розділ 2 плану тестів досі показує оцінку net1402 (32 файли/263 кейси); поточне дерево має 57 тестових файлів.

## Як запускати й перевіряти

**Збірка (Windows, основна):**
```
git clone --recursive https://github.com/shibisty/funnystalker.git
nuget restore src\engine.sln
msbuild src\engine.sln /m /p:Configuration=Release /p:Platform=x64
bin\x64\Release\xrTests.exe
```
Після підтягування змін сабмодулів: `git submodule update --init --recursive`. Конфігурації: Debug, Mixed (Debug + оптимізація + Tracy,
використовуйте для вимірів часу), Release, Release Master Gold; `XR_DIAG` увімкнено лише в Debug і Mixed. Змінні середовища збірки: `XR_UNITY=1` (unity-збірка, у CI завжди ввімкнена),
`XR_RENDERERS=DG;Null` (які модулі рендеру збирати), `XR_CL_MP=N` (процеси cl у Debug). CMake (Linux):
`cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_UNITY_BUILD=ON && cmake --build build && ctest --test-dir build`.

**Усе разом:** `stand_tests.bat` (частини: `cpp [ключі doctest]`, `py`, `checks`); код виходу = кількість невдалих кроків; зведення в
`tools\bench\last_tests.txt`. Без збірки: `python tools/ci/run_checks.py`.

**Набори xrTests (`xrTests.exe -ts=<suite>[,<suite>]`):** `core_strings`, `core_ini`, `core_streams`, `core_compress`, `core_hash`, `core_fs`
(Windows), `core_xml`, `core_log`, `core_cdb`, `engine_console`, `engine_sheduler`, `engine_camera`, `engine_messages`, `engine_events`,
`engine_input`, `engine_profile`, `ai_game_graph`, `ai_graph_abstract`, `ai_level_graph`, `ai_path_search`, `ai_patrol`, `ai_solver` (останні
чотири лише для Windows), `game_profile`, `game_spawn_place`, `game_weather_rule`, `game_calendar`, `game_quadtree`, `game_cycle_storage`,
`game_ini_tables`, `game_matrix_utils`, `game_graph_extend`, `render_ng_cluster`, `render_ng_shadow_cache`, `render_smap`, `ui_screen`.
За тест-кейсом: `-tc="sdk preview*"`.

**Статичні гейти:** `python tools/ci/gates.py [--update]`, `python tools/ci/sdk_abi_gate.py`, `python tools/ci/luacheck_gate.py` (базова лінія `tools/ci/baseline/luacheck.txt`),
`python tools/deps/scan_includes.py --check` (сторож шарів, запускається в PreBuildEvent xrCore), `python tools/deps/game_layers.py --check`.

**Стенди рендеру та UI** (потрібні GPU та ігрові дані; змінні середовища `STAND_GAME`, `STAND_CFG` = Mixed, `STAND_LEVEL` = zaton, `STAND_RENDER` = -rng, `STAND_MODE` = -cop,
`STAND_DRED=1`, `STAND_DIAG=1`):
- `stand.bat` - перелік кроків; `stand.bat ng3b` запускає `tools\bench\ng3b.bench`, пише `tools\bench\last_ng3b.txt` (`bench_report.py` + `pair_check.py`).
- `stand_diag.bat <step>`, `stand_hang.bat` (п'ять варіантів зависання GPU, зведення `last_hang.txt`), `stand_ui.bat` (екрани UI; звіт `last_ui_screens.txt`, код повернення 0/1/2).
- Кроки (`*.bench`): `ng3b`, `ng_combine`, `ng_spot`, `dg_spot`, `dg_spot2`, `ng_shadow`, `ng_shadow_cache`, `ng_shadow_cache2`, `ng_shadow_cache_pair`, `ng_pair`, `ng_stress`, `dg_pair`, `hang_base`, `hang_min`, `ui_screens` та інші в `tools/bench/`.
- Команди бенч-скриптів: `cam`, `cmd`, `warm`, `wait`, `measure`, `mark`, `pair`, `shot`, `quit` (`tools/bench/README.md`).

**xrFrame / xrServer:**
```
xrFrame.exe -cop --level zaton --pos 10,2,-30 --hpb 90,0,0 --fov 75 --frames 60 --size 1280x720 --out C:\tmp\z.png
xrFrame.exe -cop --level zaton --serve --out C:\tmp\first.png      :: then stdin: frame --pos ... --out ... / frame quit
xrFrame.exe -cop -rng -frame_diag --level zaton --bench tools\bench\ng3b.bench
xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)
```
`--software --api d3d12` використовує WARP; код повернення 2 = актор/рівень не піднялися за `--timeout`. `--hud` зберігає інтерфейс (потрібен для `stand_ui.bat`).

**SDK:** `cd sdk-python && venv\Scripts\activate && pip install -r requirements.txt && python main.py`; тести `python -m unittest discover -s tests -t .`, `python selfcheck.py`.
SDK запускає рушій як `-<mode> -sdk <extra_args> -start server(<spawn>/single/alife[/listen]) client(localhost)`; налаштування беруться з `sdk.ini`. Налагодження: консольна змінна `sdk_trace 0/1`; сторож зависання в меню «Windows».
Консольні змінні SDK: `sdk_trace`, `sdk_spawn_budget`, `g_sdk_throw_speed`.

**Лаунчер:** `NewLauncher\venv\Scripts\python main.py`; exe через `pyinstaller launcher.spec`; конфіг `launcher_config.json`.

**Довідкові списки:** ключі запуску - `doc/launch_params.md` (розділи: збірки та ключі налагодження, гра та режим, сервер і мережа, звук, вікно/введення/лог, рендер, Lua, файлова система, інструменти, лише Debug). Консольні команди - `doc/console_commands.md` (розділи: загальні, вікно/відео, рендер, звук, введення/прив'язки, камера/HUD, гра, UI, AI/A-Life, Lua, фізика, мережа, SDK, статистика/діагностика). Поширені ключі: `-cop|-cs|-soc`, `-rdg`/`-r4`/`-rgl`/`-rng`, `-r_api d3d12|d3d11`, `-headless`, `-nosound`, `-mp_diag all`, `-snd_diag`, `-hang_ms`, `-no_hang_watchdog`, `-frame_diag`.

**CI (`.github/workflows`):**
- `build.yml` - при push у `main`, PR, вручну: Windows 2022, рекурсивні сабмодулі, виправлення шляхів `Externals/xrLuaFix`, `nuget restore`, `msbuild` Release x64, потім `xrTests.exe`.
- `checks.yml` - пробіли (табуляції, кінцеві пробіли, фінальний перенос рядка), кодування (UTF-8, без BOM, LF), clang-format 21 (обов'язковий для `src/Game/xrGame/mp` і `src/Tests/xrTests`, рекомендаційний для змінених рядків деінде), гейти + гейт SDK ABI, luacheck 1.2.0 проти базової лінії. `Externals`, `sdk`, `sdk-python`, `res` виключено з перевірок пробілів/кодування.
- `cmake.yml` - лише вручну: Ubuntu 24.04 x86_64 та ARM64, `cmake` + `ctest`.

## Детальні документи (російською)

| Документ | Зміст | Стан |
|---|---|---|
| [`test_plan.md`](../test_plan.md) | Оцінка покриття за модулями (net1402), прогалини, розділи SDK 5-17 з ручними чеклістами, пакети покриття 1-19 (net1434-net1435) | активний (єдиний живий журнал тестів; таблиця розділу 2 — знімок net1402) |
| [`launch_params.md`](../launch_params.md) | Усі ключі запуску `xrEngine.exe`/`xrFrame`, змінні збірки, типові запуски (знімок 2026-09-25 плюс пізніші доповнення net) | довідковий |
| [`console_commands.md`](../console_commands.md) | Усі консольні команди за областями, колонки збірки/доступу | довідковий (великий; поруч багато копій `.bak_net*`) |
| [`../sdk-python/README.md`](../../sdk-python/README.md) | Вимоги SDK, панелі, правила (один потік GUI, один рушій на процес), напівзроблені пункти, гарячі клавіші, перегляд моделей, сторож | активний, частково застарів (шляхи, перелік вкладок старший за зони) |
| [`../sdk-python/ENGINE-CHANGES.md`](../../sdk-python/ENGINE-CHANGES.md) | Щоденник змін рушія, зроблених для SDK (14+ розділів) | довідковий (історія) |
| [`../sdk-python/AUDIT.md`](../../sdk-python/AUDIT.md) | Мапа змін рушія для SDK за файлами, ризиком і порядком прибирання (знімок 2026-09-04) | замінений (написано, коли робота була незакоміченою; порада «закомітити базову лінію» втратила сенс) |
| [`../sdk-python/ARCHITECTURE.md`](../../sdk-python/ARCHITECTURE.md) | Рушій як хост модулів: 7 шарів, порядок робіт, ризики | довідковий / ідея (напрямок, не заплановано) |
| [`../sdk-python/SDK-EDITORS.md`](../../sdk-python/SDK-EDITORS.md) | Розвідка режиму редактора `-sdk` проти IX-Ray, етапи та вартість | довідковий / ідея (на той момент нічого не написано) |
| [`../tools/bench/README.md`](../../tools/bench/README.md) | Команди бенч-скриптів, кроки, змінні стенда | активний |
| [`../NewLauncher/README.md`](../../NewLauncher/README.md) | Кнопки лаунчера, ключі конфігу, структура | активний |
| [`../tools/deps/README.md`](../../tools/deps/README.md) | Сканер включень, таблиця шарів, пастки PreBuildEvent, `game_layers.py` | активний |
| [`../tools/state/README.md`](../../tools/state/README.md) | Інвентар полів стану `scan_state.py` | довідковий |
| [`../Externals/README.md`](../../Externals/README.md) | Сабмодулі, закріплені версії, локальні зміни | активний |
| [`architecture_plan.md`](../architecture_plan.md) | Шари, походження `tools/deps`, A0-A2 | активний (див. документ області архітектури) |
| [`roadmap.md`](../roadmap.md) | Журнал робіт; записи net1402-net1443 охоплюють тести, SDK, стенди | активний (журнал) |

## Нотатки для AI-агентів (чекпоінт)

- Номери `net` глобальні для всіх областей: кожен крок отримує наступний `netNNNN`, записується в `doc/roadmap.md`, а старі версії файлів зберігаються як `<file>.bak_netNNNN` поруч із файлом (під час пошуку ігноруйте `.bak_*`).
- Дерево джерел від net1161 — `src/Apps`, `src/Core`, `src/Engine`, `src/Game`, `src/Layers`, `src/Tests`; старі документи використовують шляхи до реорганізації (`src/xrGame`, `src/xrTests`). CI та гейти використовують нові.
- Новий тестовий файл треба додати і в `src/Tests/xrTests/xrTests.vcxproj`, і в `CMakeLists.txt`; використовуйте унікальне ім'я набору `-ts=` (doctest `TEST_SUITE`) і позначайте набори лише для Windows. При виправленні помилки рушія доводьте тестами на невиправленому коді (конвенція net1435); зміни рушія, зроблені без збірки, мають про це казати в записі roadmap.
- Новий код `mp/` і `xrTests` має бути чистим за clang-format 21; новий `namespace netNNN` поза `mp/diag` і нові використання `db.actor` блокуються `gates.py` (`--update` лише після свідомої зміни).
- Не виправляйте тести мовчазною зміною поведінки рушія: фіксуйте помічені дивацтва в `test_plan.md` («observed, not covered»), як це роблять пакети.
- Бенчі часу запускайте на Mixed (не на Debug); видаляйте застарілі `captures\step_*` (стенд робить це сам) - повний диск мовчки губить знімки пар (net1388).
- Додаючи стенд `.bench`: додайте крок у `tools/bench/`, а для екранів UI — рядок у `ui_screens.bench` на кожен новий запис у `res/gamedata/ui/screens.ltx` (інакше `ui_check.py` падає з «not checked»).
- Після кроку: оновіть Зроблено / В роботі в цьому документі, `doc/en/TODO.md`, `doc/test_plan.md` (новий пакет) і запис у roadmap.

## Відкриті питання / не перевірено

- Чи мають `xrServer` і `xrFrame` цілі CMake, що збираються в ручному завданні Ubuntu — обидва мають `CMakeLists.txt`, у CI не підтверджено.
- Чи відповідають коміти «fix actions» конкретним крокам — бачено лише їхні заголовки; вміст не переглядався.
- Редагування погоди в рушії (вкладка World SDK, інструменти ImGui) замінило вилучений `xrWeatherEditor` на C++/CLI; `sdk-python/README.md` досі перелічує повторне використання `xrWeatherEditor` як відкрите завдання, тож цей пункт застарів.
- Чи існують пакет 20+ або подальші кроки тестів після net1435 (у roadmap до net1443 не знайдено, крім `ui_screen`).
- Дві цифри doctest (57 файлів, 473 `TEST_CASE`) отримані за grep, а не із запуску тестів; справжня кількість може відрізнятися (параметризовані кейси, файли `.bak` виключено).
