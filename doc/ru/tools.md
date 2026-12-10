# Инструменты, SDK, тестирование и CI

> **Состояние:** активно; покрытие тестами растёт снизу вверх по слоям модулей, SDK и бенчи используются ежедневно · **Обновлено:** 2026-12-10 · **Последний шаг:** net1443 (2026-11-20)
> Языки: [English](../en/tools.md) · **Русский** · [Українська](../ua/tools.md)
> Перевод с английского оригинала; при расхождении верен английский.

## Кратко

Всё вокруг движка, что не является самим движком: SDK на Python/PyQt6, встраивающий движок в окно Qt
(`sdk-python/` + библиотеки C ABI `xrSdk` и `xrPreview`), консольный сервер `xrServer`, инструмент кадра без экрана
`xrFrame` (один кадр, режим кадра по запросу `--serve`, скриптовые стенды `--bench`), лаунчер на PyQt5 `NewLauncher`,
модульные тесты (`xrTests`, doctest), статические ворота и CI на GitHub Actions, стенды-бенчи рендера/UI (`stand*.bat`,
`tools/bench`) и сканеры зависимостей/слоёв (`tools/deps`).

Основные решения: основная платформа — Windows x64, Visual Studio 2022 (v143), сборка через `src/engine.sln`; сторонний код
— git-субмодули в `Externals/`; CMake сохранён для Linux и является ручным, не блокирующим заданием CI. Тесты — один
исполняемый файл doctest, разбитый на именованные наборы (`-ts=...`). Всё, что требует GPU, игровых данных или запущенного уровня, —
бенч или ручной чек-лист, а не CI. Начиная с net1402 покрытие повышается снизу вверх по слоям модулей (xrCore,
xrEngine, xrAICore, xrGame вне `mp/`, xrRenderNG); ошибки движка, найденные при написании тестов, исправляются в том же шаге.

## Карта кода

| Путь | Что |
|---|---|
| `src/engine.sln` | Основное решение Windows (45 проектов после net773, 28 из них собственные). Корень CMake: `CMakeLists.txt`, `cmake/` |
| `src/Apps/xrSdk/` | `xrSdk.dll` — C ABI (`xrSdk.h`, 136 упоминаний `xrsdk_*`), позволяющий хосту (Python/ctypes) владеть окном и циклом кадров |
| `src/Apps/xrPreview/` | `xrPreview` — библиотека предпросмотра моделей (`ogf.cpp`, `xrPreview.h`, `xrp_*`): разбирает .ogf/.omf, скелет, анимацию, данные GPU; ничего не рисует |
| `src/Apps/xrServer/` | `xrServer.exe` — консольный сервер (net1172): без окна, нулевой рендерер, лог в stdout, консольные команды из stdin |
| `src/Apps/xrFrame/` | `xrFrame.exe` — кадр без экрана (net1173, F5.2): `--level --pos --hpb --look --npc --visual --serve --bench --hud` |
| `src/Apps/xr_3da/` | исполняемый файл игры (`xrEngine`), режим SDK `-sdk` (панель ImGui и инструменты редактирования) |
| `src/Apps/editors/xrSdkControls/` | старые C#-элементы редактора; редактор погоды на C++/CLI (`xrWeatherEditor`, `xrWeatherEngine`) удалён из решения в net773 |
| `src/Tests/xrTests/` | тесты doctest: 57 файлов `.cpp`, 473 вхождения `TEST_CASE` по grep (подсчитано 2026-12-10, не результат прогона); `main.cpp`, `ai_test_data.h`, `ai_test_space.h` |
| `sdk-python/` | SDK на PyQt6: `main.py`, `xray_sdk.py` (ctypes поверх xrSdk), `xray_preview.py`, `selfcheck.py`, `sdk/` (панели, зоны, меню стадий, GL-просмотр модели, кэш загрузки), `tests/` |
| `NewLauncher/` | лаунчер на PyQt5 (`main.py`, `config.py`, `ui/`, `resources/`, `launcher.spec` для PyInstaller) |
| `stand.bat`, `stand_diag.bat`, `stand_hang.bat`, `stand_tests.bat`, `stand_ui.bat` | стенды в одну команду (корень репозитория) |
| `tools/bench/` | скрипты `*.bench`, `bench_report.py`, `pair_check.py`, `ui_check.py`, отчёты `last_*.txt` |
| `tools/ci/` | `gates.py`, `sdk_abi_gate.py`, `luacheck_gate.py`, `run_checks.py`, `baseline/` (`gates.json`, `luacheck.txt`) |
| `tools/deps/` | сканеры включений/слоёв: `scan_includes.py`, `game_layers.py`, `world_layers.py`, `vcxproj_graph.py`, `link_deps.py`, `ui_census.py`, базовые линии |
| `tools/state/`, `tools/metrics/`, `tools/lua/`, `tools/assets/` | инвентаризация полей состояния (`scan_state.py`), переписи данных, генератор luacheckrc, помощники по ассетам |
| `.github/workflows/` | `build.yml`, `checks.yml`, `cmake.yml` |
| `Externals/` | субмодули и вендорные копии; закреплённые версии в `Externals/README.md` |
| `doc/launch_params.md`, `doc/console_commands.md` | справочные списки ключей запуска и консольных команд (на русском) |

## Сделано

### SDK (Python, PyQt6)
- **Движок встроен в окно Qt** — игра рендерится в HWND виджета, цикл кадров ведёт Qt; один движок на
  процесс, пока загружен `xrSdk.dll`; перезапуск движка = переключение набора ресурсов (`sdk-python/README.md`, ENGINE-CHANGES).
- **C ABI `xrSdk` и `xrPreview`** — `xrSdk.h` (115 функций на net1403) и `xrPreview.h` (16 функций, +7 для GPU в
  net1404); указатель во владении хоста, собственная камера (`SdkCamera`), пауза, время/погода, спавн, свет, постановка.
- **Вкладки панели ресурсов** — gamedata, настройки (консольные переменные), мир (время, погода), бюджет кадра, свет, постановка,
  отношения, профилировщик Lua, документация, уровни, актор, сохранения; панели Spawner, Locations, Resources.
- **Раскладка зон** (net1406) — доки на панель, зоны слева/справа/снизу, раскладка автосохраняется в `settings.ini`
  (`[window]`, `[zones]`), меню «Windows»; `sdk/zones.py`.
- **Вкладки сохранений и уровней** (net1406) — сохранения `.sav` и `.scop`; уровни только на диске (`mp_*`) перечислены с пометкой «нет игры».
- **Меню стадий кадра** (net1407, net1410) — флажки на стадию из переменных `r_stage_*` (31 стадия в порядке кадра),
  `ps_r_stage`/`ps_r_stage2`, пропуск фаз в `run_frame_phases`; `sdk/stages_menu.py`.
- **Просмотр буферов кадра** (net1409) — `r_view 0..6` (кадр, альбедо, нормали, глубина, глянец, свет, тень) через
  проход `dg::frame_view`.
- **Уровень без симуляции** (net1411, net1413–net1418, net1423) — свободная камера и загрузка сохранений на mp-картах, актор на
  уровне без A-Life, стартовый набор, автозакрытие экрана загрузки, пустой граф уровня (`CLevelGraph(no_ai_tag)`), уровни с диска
  добавлены в игровой граф (`game_graph_extend`).
- **Погода принадлежит миру** (net1427, net1429) — скриптовая погода применяется на mp-картах и под SDK, пока
  погода не выбрана вручную на вкладке World.
- **Профиль игрока** (net1430–net1433) — `<save>.player.ltx` плюс `players\<name>.player.ltx`, повторный вход в кооператив из
  профиля, профиль сохраняется при отключении и каждые 5 минут (ручные чек-листы в `test_plan.md`, разделы 14–17).
- **Загрузка данных вкладок** (net1412) — фоновая загрузка, индикатор прогресса, дисковый кэш `sdk-python/cache/`, перечитывание при изменении файла.
- **Предпросмотр модели на OpenGL 4.1** (net1404) — скиннинг в шейдере, DXT с мипами, bump-карты X-Ray, MSAA, каркас,
  скелет, сетка; `sdk/model_view_gl.py`; исправление: прогрессивные части рисовали все LOD сразу.
- **Ворота ABI** (net1403) — `tools/ci/sdk_abi_gate.py` сверяет `xrSdk.h`/`xrPreview.h` с определениями в .cpp и
  `argtypes`/`restype` ctypes.
- **Набор тестов SDK** — Python unittest в `sdk-python/tests` (зоны, панели сессий, меню стадий, загрузка, уровни
  движка, просмотр модели); `selfcheck.py` проверяет переводы.

### xrServer, xrFrame, лаунчер
- **xrServer** (net1172, F5.1) — консольное приложение, тот же движок и игра, что и `xr_3da -headless`, нулевой рендерер.
- **xrFrame** (net1173–net1177, F5.2) — кадр без экрана: уровень, точка камеры, прогрев, PNG; `--software` (WARP);
  `--npc`/`--anim`/`--visual` (net1174, net1176); `--serve` кадр по запросу через stdin (net1177).
- **Скрипты бенчей** (net1382, `--bench`) — места камеры, консольные команды, прогрев/замер, `r__step_pair`, снимки.
- **`stand.bat`** (net1383) и набор бенчей: `ng3b`, `ng_combine`, `ng_spot`, `dg_spot`, `dg_spot2`, `ng_shadow` (net1389,
  net1394), `hang_base` (net1396), `ng_shadow_cache2` (net1397), `ng_shadow_cache_pair` (net1398).
- **Диагностика зависаний GPU** (net1396) — `stand_hang.bat`, `stand_diag.bat`, ключи `-dg_no_capture`, `-dg_no_fp4`,
  `-dg_no_probe`, `-dg_dred`, `-dg_gpu_serial`.
- **Стенд UI** (net1439–net1443) — `stand_ui.bat` + `ui_screens.bench` + `ui_check.py`; PASS 17/17 на net1443.
- **NewLauncher** — лаунчер на PyQt5 со страницей «PDA»: одиночная игра, продолжить (последний `.scop`/`.sav`), настройки, `ru/ua/eng`.

### Тесты и CI
- **Инфраструктура модульных тестов** (net185, R0) — doctest `xrTests`, запускается в `build.yml` и (CMake) через `ctest`.
- **План тестов и оценка покрытия** (net1402) — `doc/test_plan.md`; инструмента построчного покрытия пока нет.
- **`stand_tests.bat`** (net1405) — xrTests, ворота, `sdk_abi_gate.py`, luacheck (если есть), `selfcheck.py`, Python unittest;
  сводка в `tools/bench/last_tests.txt`; отсутствующие инструменты считаются «пропущенными».
- **Тесты SDK, часть C++** (net1403–net1404) — `test_sdk_preview.cpp` (25 случаев, 528 проверок); исправлены две ошибки безопасности памяти в
  `xrPreview/ogf.cpp` (индекс кости вне диапазона, переполнение u32 в длине списка индексов).
- **Пакеты покрытия** (net1434, net1435), снизу вверх по слоям — см. таблицу ниже.
- **Статические ворота** (`tools/ci/gates.py`) — `mp/` без `IsPuppetClient`/`IsGameTypeSingle`/`VERIFY`, никаких новых `namespace netNNN`
  вне `mp/diag`, `db.actor` по файлам не растёт, ODE отсутствует (net744).
- **CI заменён** (net174, I1) — унаследованный рабочий процесс OpenXRay на ~50 заданий заменён одной сборкой Windows x64 Release;
  GNS/protobuf стали проектами решения (net176); `checks.yml` (пробелы, кодировка, clang-format, ворота, luacheck);
  `cmake.yml` Ubuntu x86_64 и ARM64 (net177), ручной.
- **Исправления рабочего процесса** — серия коммитов «fix actions» в истории git, плюс net1358 (правка путей `Externals/xrLuaFix`
  на чистом чекауте) и net1403 (шаг ABI SDK).
- **Охрана слоёв** (`tools/deps/scan_includes.py --check`) — PreBuildEvent `xrCore.vcxproj`; базовая линия включений вверх
  пуста со второго шага архитектуры; `game_layers.py --check` (net1179, G1a) для границы механизм/предметная область xrGame.

### Пакеты покрытия (net1434 – net1435)

| Слой | Пакеты | Случаи | Ошибки движка, исправленные по пути |
|---|---|---:|---|
| xrCore | 1-5 | 53 | `_TrimRight`; блокировка ppmd (ppmd отключён на x64); экспорт `_compressLZ`; `Register` (буква диска); `XMLDocument::Set`; `Collector::add_face` |
| xrEngine | 6-9 | 44 | `CCC_Token::Info`; `RemoveCamEffector`, деструктор `CCameraManager`; `MessageRegistry::Resort`; `CEvent::Signal`; границы в `IsBinded`/`GetActionDik` |
| xrAICore | 10-13 | 32 | `CPatrolPathStorage` (второе имя пути: плохой итератор, двойное удаление; утечка при перезагрузке); `CPatrolPoint` незаполненная вершина графа |
| xrGame вне `mp/` | 14-16 | 27 | `split_time` (последний день 400-летнего цикла); `CQuadTree::clear` (узлы из освобождённой памяти) |
| xrRenderNG | 17-18 | 12 | - |
| xrRender | 19 | 5 | - (аллокатор shadow-map, 359 проверок) |

Плюс `game_graph_extend` (net1434, 7 случаев, 86 проверок) и `ui_screen` (net1437, 5 случаев, 86 проверок).

## В работе

- [ ] Покрытие xrAICore/xrGame сверх сделанного — следующий порядок пакетов: остаток xrAICore, затем xrGame вне `mp/`
  (`doc/test_plan.md`, раздел 19, «Дальше по порядку слоёв»); пакета после 19 в журнале нет.
- [ ] Ручная проверка изменений движка для SDK, сделанных без сборки: стадии кадра (net1407, net1410), `r_view` (net1409), свободная
  камера на уровнях без симуляции (net1411/net1413), актор на уровне без симуляции (net1414–net1418), mp-карта в сюжетном режиме (net1423), погода
  (net1427), профили (net1430–net1433) — чек-листы в `doc/test_plan.md`, разделы 9–17.
- [ ] Тесты рендерера UI — стенд UI (`stand_ui.bat`) зелёный на net1443; шаги UI3+ продолжаются в `doc/ui_split_plan.md` (см. `ui.md`).

## Планы

### Дальше
- [ ] Дымовой прогон всех 5 уровней x DG/NG одной командой (загрузка, N кадров, выход; падение при `device removed`, `FATAL`, ошибке Lua, новых строках лога `!`) — первый пункт `test_plan.md`, раздел 3.
- [ ] Бенчи как регрессия: один запуск всех `.bench` с кодом возврата, `r__step_compare`/`pair_check.py` как pass/fail, времена `rp_*` против эталона с допуском.
- [ ] Модульные тесты рендера на WARP D3D12: привязка SRB (незаданный слот получает `default_srv()`), ключ PSO, `SMAP_Allocator`, упаковка света.
- [ ] Тесты логики NG без GPU: `batch_hash`, поиск/вытеснение слотов кэша, режимы 2 и 3 (нужно выделить `ng_lights.cpp` из `RImplementation`).
- [ ] Тесты рантайма Lua: загрузить все 334 скрипта в LuaJIT с заглушками API движка; сценарий «смена уровня» для менеджеров.
- [ ] Измерение построчного покрытия (OpenCppCoverage поверх xrTests в CI).
- [ ] Остальные пробелы из test_plan: свободная камера без актора (`CCameraManager` Attach -> Get до первого Update), тест пустой сетки уровня (сделан в пакете 11), храповик `tools/deps/world_layers.py` (как `game_layers.py --check`).
### Позже
- [ ] Тесты моста C++ SDK: поведение `xrsdk_*` до запуска движка, контракт буфера `xrsdk_*_list`/`_dump`, форматы `SdkDumpSettings`/`SdkConsoleList`.
- [ ] Тесты Python SDK: pytest + pytest-qt, `ogf.py`, `dds.py`, `gamedata.py`, настройки, панели с заглушкой `XRaySdk`.
- [ ] Предпросмотр модели (уровень gmv): анимации частей тела вместе, PBR, уровни (`level` + `level.geom`), преломляющее стекло, выбор лучом.
- [ ] Рендер вне экрана в `xrRenderPC_R4`: фиксированное разрешение записи и покадровый захват из заднего буфера (заменяет запись gdigrab).
- [ ] Вкладки SDK: просмотрщики скриптов и XML, редакторы миссий/диалогов; повторное использование редактирования погоды (см. Открытые вопросы).
- [ ] Поэтапный план режима редактора `-sdk` (ImGui-IDE) в `sdk-python/SDK-EDITORS.md`: этап 0 ключ и режим (дни), этап 1 редактор объектов (недели), этап 2 rawdata и геометрия (месяцы).
### Идеи / не взято в работу
- [ ] Архитектура «движок как хост модулей» (`sdk-python/ARCHITECTURE.md`): контекст вместо глобальных переменных, ABI модулей, сцена как источник истины, кадр как граф проходов, хуки — направление, не запланировано.
- [ ] Дымовой прогон CI с WARP D3D12 (открытый вопрос: нужны GPU/WARP и игровые данные; может остаться только локальным).
- [ ] Эталоны бенчей по машинам против сравнения A/B только внутри одного прогона.

## Известные проблемы и долги

- ppmd не работает на x64 и отключён; lzo со словарём (`rtc9`) не покрыт (net1435).
- Ключи анимации в `xrPreview/ogf.cpp` читаются через невыровненный `int16_t*` (UBSan: невыровненная загрузка; на x86 нормально, формально UB) (net1403).
- `selfcheck.py` нашёл 7 непереведённых строк до net1404; исправлено в net1405. Строки ошибок xrPreview читаются в Python как cp1251 (net1404).
- Несколько изменений движка net1407–net1418 и net1423–net1433 были собраны/протестированы только вручную или вообще не собирались на момент записи в журнал (см. «В работе»).
- Деструктор `CGameLevelCrossTable` вызывает `FS.r_close` даже для таблицы, прочитанной из памяти; `CGraphEngine::search` (перегрузка с const-ссылкой) проверяет id вершин по сетке уровня независимо от того, какой граф ищется; `CPathManager<CGameVertexParams>::setup` читает `m_start_is_accessible` до присваивания — замечено, не протестировано/не исправлено (net1435, пакеты 10 и 12).
- Отчёты бенчей `last_*.txt` некоторых стендов были пусты; сравнение пары 3 в `ng_shadow_cache_pair` не перепроверено; `FATAL: Too many lmap-textures` на проходах Jupiter остаётся незамеченным (net1402).
- Времена бенчей зависят от машины; нужны GPU и игровые данные (`STAND_GAME`, по умолчанию `C:\games\stalker\Call of Pripyat`), поэтому бенчей в CI нет.
- Ловушки PreBuildEvent в `xrCore.vcxproj`: `&` должно быть `&amp;`; избегайте имён переменных, у которых второй символ после `%` — шестнадцатеричная цифра (`%DE...`), отсюда имена `GUARD_*` (`tools/deps/README.md`).
- `sdk-python/README.md` и `AUDIT.md` содержат жёстко заданные пути (`BIN_DIR`, `GAME_DIR` в `main.py`) и снимок аудита 2026-09-04; оба предшествуют реорганизации исходников net1161.
- Встроенный режим SDK рендерит только DX11 (`renderer_r4` в `user.ltx`); запись SDK — это захват экрана gdigrab, а не захват движка.
- Раздел 2 test-plan всё ещё показывает оценку net1402 (32 файла/263 случая); в текущем дереве 57 тестовых файлов.

## Как запускать и проверять

**Сборка (Windows, основная):**
```
git clone --recursive https://github.com/shibisty/funnystalker.git
nuget restore src\engine.sln
msbuild src\engine.sln /m /p:Configuration=Release /p:Platform=x64
bin\x64\Release\xrTests.exe
```
После получения изменений субмодулей: `git submodule update --init --recursive`. Конфигурации: Debug, Mixed (Debug + оптимизация + Tracy,
использовать для замеров времени), Release, Release Master Gold; `XR_DIAG` включён только в Debug и Mixed. Переменные окружения сборки: `XR_UNITY=1` (unity-сборка, в CI всегда включена),
`XR_RENDERERS=DG;Null` (какие модули рендера собирать), `XR_CL_MP=N` (процессы cl в Debug). CMake (Linux):
`cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_UNITY_BUILD=ON && cmake --build build && ctest --test-dir build`.

**Всё сразу:** `stand_tests.bat` (части: `cpp [doctest keys]`, `py`, `checks`); код выхода = число проваленных шагов; сводка в
`tools\bench\last_tests.txt`. Без сборки: `python tools/ci/run_checks.py`.

**Наборы xrTests (`xrTests.exe -ts=<suite>[,<suite>]`):** `core_strings`, `core_ini`, `core_streams`, `core_compress`, `core_hash`, `core_fs`
(Windows), `core_xml`, `core_log`, `core_cdb`, `engine_console`, `engine_sheduler`, `engine_camera`, `engine_messages`, `engine_events`,
`engine_input`, `engine_profile`, `ai_game_graph`, `ai_graph_abstract`, `ai_level_graph`, `ai_path_search`, `ai_patrol`, `ai_solver` (последние
четыре только для Windows), `game_profile`, `game_spawn_place`, `game_weather_rule`, `game_calendar`, `game_quadtree`, `game_cycle_storage`,
`game_ini_tables`, `game_matrix_utils`, `game_graph_extend`, `render_ng_cluster`, `render_ng_shadow_cache`, `render_smap`, `ui_screen`.
По тестовому случаю: `-tc="sdk preview*"`.

**Статические ворота:** `python tools/ci/gates.py [--update]`, `python tools/ci/sdk_abi_gate.py`, `python tools/ci/luacheck_gate.py` (базовая линия `tools/ci/baseline/luacheck.txt`),
`python tools/deps/scan_includes.py --check` (охрана слоёв, запускается в PreBuildEvent xrCore), `python tools/deps/game_layers.py --check`.

**Стенды рендера и UI** (нужны GPU и игровые данные; окружение `STAND_GAME`, `STAND_CFG` = Mixed, `STAND_LEVEL` = zaton, `STAND_RENDER` = -rng, `STAND_MODE` = -cop,
`STAND_DRED=1`, `STAND_DIAG=1`):
- `stand.bat` — список шагов; `stand.bat ng3b` запускает `tools\bench\ng3b.bench`, пишет `tools\bench\last_ng3b.txt` (`bench_report.py` + `pair_check.py`).
- `stand_diag.bat <step>`, `stand_hang.bat` (пять вариантов зависания GPU, сводка `last_hang.txt`), `stand_ui.bat` (экраны UI; отчёт `last_ui_screens.txt`, код возврата 0/1/2).
- Шаги (`*.bench`): `ng3b`, `ng_combine`, `ng_spot`, `dg_spot`, `dg_spot2`, `ng_shadow`, `ng_shadow_cache`, `ng_shadow_cache2`, `ng_shadow_cache_pair`, `ng_pair`, `ng_stress`, `dg_pair`, `hang_base`, `hang_min`, `ui_screens` и другие в `tools/bench/`.
- Команды скриптов бенчей: `cam`, `cmd`, `warm`, `wait`, `measure`, `mark`, `pair`, `shot`, `quit` (`tools/bench/README.md`).

**xrFrame / xrServer:**
```
xrFrame.exe -cop --level zaton --pos 10,2,-30 --hpb 90,0,0 --fov 75 --frames 60 --size 1280x720 --out C:\tmp\z.png
xrFrame.exe -cop --level zaton --serve --out C:\tmp\first.png      :: then stdin: frame --pos ... --out ... / frame quit
xrFrame.exe -cop -rng -frame_diag --level zaton --bench tools\bench\ng3b.bench
xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)
```
`--software --api d3d12` использует WARP; код возврата 2 = актор/уровень не поднялись за `--timeout`. `--hud` сохраняет интерфейс (нужен для `stand_ui.bat`).

**SDK:** `cd sdk-python && venv\Scripts\activate && pip install -r requirements.txt && python main.py`; тесты `python -m unittest discover -s tests -t .`, `python selfcheck.py`.
Движок запускается SDK как `-<mode> -sdk <extra_args> -start server(<spawn>/single/alife[/listen]) client(localhost)`; настройки берутся из `sdk.ini`. Отладка: консольная переменная `sdk_trace 0/1`; сторож зависаний в меню «Windows».
Консольные переменные SDK: `sdk_trace`, `sdk_spawn_budget`, `g_sdk_throw_speed`.

**Лаунчер:** `NewLauncher\venv\Scripts\python main.py`; exe через `pyinstaller launcher.spec`; конфиг `launcher_config.json`.

**Справочные списки:** ключи запуска — `doc/launch_params.md` (разделы: сборки и ключи отладки, игра и режим, сервер и сеть, звук, окно/ввод/лог, рендер, Lua, файловая система, инструменты, только Debug). Консольные команды — `doc/console_commands.md` (разделы: общие, окно/видео, рендер, звук, ввод/привязки, камера/HUD, игра, UI, ИИ/A-Life, Lua, физика, сеть, SDK, статистика/диагностика). Частые ключи: `-cop|-cs|-soc`, `-rdg`/`-r4`/`-rgl`/`-rng`, `-r_api d3d12|d3d11`, `-headless`, `-nosound`, `-mp_diag all`, `-snd_diag`, `-hang_ms`, `-no_hang_watchdog`, `-frame_diag`.

**CI (`.github/workflows`):**
- `build.yml` — на push в `main`, PR, вручную: Windows 2022, рекурсивные субмодули, правит пути `Externals/xrLuaFix`, `nuget restore`, `msbuild` Release x64, затем `xrTests.exe`.
- `checks.yml` — пробелы (табуляции, хвостовые пробелы, финальный перевод строки), кодировка (UTF-8, без BOM, LF), clang-format 21 (обязателен для `src/Game/xrGame/mp` и `src/Tests/xrTests`, рекомендательный для изменённых строк в остальных местах), ворота + ворота ABI SDK, luacheck 1.2.0 против базовой линии. `Externals`, `sdk`, `sdk-python`, `res` исключены из проверок пробелов/кодировки.
- `cmake.yml` — только вручную: Ubuntu 24.04 x86_64 и ARM64, `cmake` + `ctest`.

## Подробные документы (на русском)

| Документ | Содержание | Состояние |
|---|---|---|
| [`test_plan.md`](../test_plan.md) | Оценка покрытия по модулям (net1402), пробелы, разделы SDK 5–17 с ручными чек-листами, пакеты покрытия 1–19 (net1434–net1435) | актуален (единственный живой журнал тестов; таблица раздела 2 — снимок net1402) |
| [`launch_params.md`](../launch_params.md) | Все ключи запуска `xrEngine.exe`/`xrFrame`, переменные сборки, типичные запуски (снимок 2026-09-25 плюс более поздние добавления net) | справочный |
| [`console_commands.md`](../console_commands.md) | Все консольные команды по областям, столбцы сборки/доступа | справочный (большой; рядом много копий `.bak_net*`) |
| [`../sdk-python/README.md`](../../sdk-python/README.md) | Требования SDK, панели, правила (один поток GUI, один движок на процесс), недоделанные пункты, горячие клавиши, предпросмотр модели, сторож | актуален, частично устарел (пути, список вкладок предшествует зонам) |
| [`../sdk-python/ENGINE-CHANGES.md`](../../sdk-python/ENGINE-CHANGES.md) | Дневник изменений движка для SDK (14+ разделов) | справочный (история) |
| [`../sdk-python/AUDIT.md`](../../sdk-python/AUDIT.md) | Карта изменений движка для SDK по файлам, риску и порядку уборки (снимок 2026-09-04) | заменён (написан, когда работа не была закоммичена; совет «закоммитить базовую линию» неактуален) |
| [`../sdk-python/ARCHITECTURE.md`](../../sdk-python/ARCHITECTURE.md) | Движок как хост модулей: 7 слоёв, порядок работ, риски | справочный / идея (направление, не запланировано) |
| [`../sdk-python/SDK-EDITORS.md`](../../sdk-python/SDK-EDITORS.md) | Разведка режима редактора `-sdk` против IX-Ray, этапы и стоимость | справочный / идея (на тот момент ничего не написано) |
| [`../tools/bench/README.md`](../../tools/bench/README.md) | Команды скриптов бенчей, шаги, переменные стенда | актуален |
| [`../NewLauncher/README.md`](../../NewLauncher/README.md) | Кнопки лаунчера, ключи конфига, структура | актуален |
| [`../tools/deps/README.md`](../../tools/deps/README.md) | Сканер включений, таблица слоёв, ловушки PreBuildEvent, `game_layers.py` | актуален |
| [`../tools/state/README.md`](../../tools/state/README.md) | Инвентаризация полей состояния `scan_state.py` | справочный |
| [`../Externals/README.md`](../../Externals/README.md) | Субмодули, закреплённые версии, локальные изменения | актуален |
| [`architecture_plan.md`](../architecture_plan.md) | Слои, происхождение `tools/deps`, A0–A2 | актуален (см. документ области архитектуры) |
| [`roadmap.md`](../roadmap.md) | Журнал работ; записи net1402–net1443 охватывают тесты, SDK, стенды | актуален (журнал) |

## Заметки для AI-агентов (чекпоинт)

- Номера `net` глобальны для всех областей: каждый шаг получает следующий `netNNNN`, записывается в `doc/roadmap.md`, а старые версии файлов сохраняются как `<file>.bak_netNNNN` рядом с файлом (при поиске игнорируйте `.bak_*`).
- Дерево исходников с net1161: `src/Apps`, `src/Core`, `src/Engine`, `src/Game`, `src/Layers`, `src/Tests`; старые документы используют пути до реорганизации (`src/xrGame`, `src/xrTests`). CI и ворота используют новые.
- Новый тестовый файл нужно добавить и в `src/Tests/xrTests/xrTests.vcxproj`, и в `CMakeLists.txt`; используйте уникальное имя набора `-ts=` (doctest `TEST_SUITE`) и помечайте наборы только для Windows. При исправлении ошибки движка доказывайте тесты на неисправленном коде (соглашение net1435); изменения движка, сделанные без сборки, должны быть отмечены в записи roadmap.
- Новый код `mp/` и `xrTests` должен проходить clang-format 21; новые `namespace netNNN` вне `mp/diag` и новые использования `db.actor` блокируются `gates.py` (используйте `--update` только после осознанного изменения).
- Не чините тесты молчаливым изменением поведения движка: записывайте замеченные странности в `test_plan.md` («замечено, не покрыто»), как это делают пакеты.
- Бенчи времени нужно запускать на Mixed (не Debug); удаляйте устаревшие `captures\step_*` (стенд это делает) — переполненный диск молча теряет снимки пар (net1388).
- Добавляя стенд `.bench`: добавьте шаг в `tools/bench/`, а для экранов UI добавьте строку в `ui_screens.bench` на каждую новую запись в `res/gamedata/ui/screens.ltx` (иначе `ui_check.py` падает с «not checked»).
- После шага: обновите Сделано / В работе в этом документе, `doc/en/TODO.md`, `doc/test_plan.md` (новый пакет) и запись roadmap.

## Открытые вопросы / не проверено

- Есть ли у `xrServer` и `xrFrame` цели CMake, собираемые в ручном задании Ubuntu — у обоих есть `CMakeLists.txt`, в CI не подтверждено.
- Соответствуют ли коммиты «fix actions» конкретным шагам — видны только их заголовки; содержимое не изучалось.
- Редактирование погоды в движке (вкладка World SDK, инструменты ImGui) заменило удалённый C++/CLI `xrWeatherEditor`; `sdk-python/README.md` всё ещё перечисляет повторное использование `xrWeatherEditor` как открытую задачу, так что этот пункт устарел.
- Существуют ли пакет 20+ или дальнейшие шаги тестов после net1435 (в roadmap до net1443 ничего не найдено, кроме `ui_screen`).
- Две цифры doctest (57 файлов, 473 `TEST_CASE`) получены grep, а не прогоном тестов; реальное число может отличаться (параметризованные случаи, файлы `.bak` исключены).
