# План архитектуры: слои и модули, ловля ошибок в потоках

10.10.2026. Две части: **A** — раскладка проекта «Слой.Модуль[.Бэкенд]» под смену бэкендов на лету;
**E** — ловля ошибок, в первую очередь в потоках (замена BugTrap, проверки потоков в коде, санитайзеры).
Связанные планы: `threads_plan.md` (T0–T6), `render_plan.md` (hot switch H1–H4), `physics_plan.md`,
`sound_plan.md`, `ui_plan.md`.

**Решения (10.10):** имена — с префиксом `xr` (`xrEngine.Render.DG`); имена DLL не меняются (A7 снят);
отчёты о падениях — sentry-native с Crashpad, «чем полнее, тем лучше» (E0 — net755).

**Статус:** A1 — net755 (папки решения); **E0–E2 закрыты** (net755–net764): Crashpad проверен на Windows,
реестр потоков с «для кого» у задач, конфигурация `Debug ASan` нашла пять ошибок (net760–net763), отчёт ASan —
окном и дампом. E3 — net765 (самописец), E4 — net769 (`-jobs_serial`), E5 — net770 (владение и фазы), E6 — net771 (`Lock` с именем и рангом, lockdep, Tracy, Thread Safety, TSan): **блок E закрыт**. A0, A2 — net773 (опись `doc/modules.md`, убраны dummy, редактор погоды, xrAPI → xrCore, Discord по ключу). Дальше — A3.

## A. Слои и модули

### A.1 Что есть сейчас (снято с `src/engine.sln` и папок)

| Сейчас | Что это на деле |
|---|---|
| `Include/xrRender`, `Include/xrEngine`, `Include/xrAPI`, `Include/editor` | интерфейсы между модулями (заголовки) |
| `Layers/xrAPI` (проект `xrAPI`) | одна глобальная структура `GEnv` (указатели на Render, Sound, UI, ScriptEngine…). Он один; «несколько xrAPI» — это проект `Layers/xrAPI` плюс заголовок `Include/xrAPI/xrAPI.h`. net773: проекта больше нет, `GEnv` — в xrCore |
| `Layers/xrRender` (305 файлов), `Layers/xrRender_R2` (35), `Layers/xrRenderDX11` (51), `Layers/xrRenderGL` (22) | **не проекты, а наборы исходников**: общий рендер, конвейер R2-семьи, бэкенд DX11, бэкенд GL. Каждый файл компилируется заново в каждой DLL рендера (~200 единиц × 3) — отсюда долгая сборка и «много xrRender» |
| `Layers/xrRenderPC_R4`, `…_DG`, `…_GL`, `xrRenderNull` | DLL рендеров. DG — тот же код кадра R4 (`XR_RENDER_DG`) плюс Diligent. Все DLL рендеров грузятся при старте неявно (импорт), список модулей отдаёт `xr_3da` (`GetRendererModule`) |
| `xrPhysics` + `xrPhysics/jolt` (`xrPhysicsJolt`, static lib) | игровая физика (оболочки, персонажи, машины, контакты) + мир Jolt. ODE удалён. Бэкенд вшит статически |
| `xrSound` | звук целиком: сцена, эмиттеры, среда, плюс вывод miniaudio (`SoundRender_Miniaudio*`) и Null в одном проекте |
| `xrUICore` + `xrUI` | старый интерфейс X-Ray и новый на RmlUi |
| `xrCore`, `xrCommon`, `Common` (Utility), `utils/xrMiscMath`, `xrCDB` | основа: память, ФС, потоки, отладка, математика, коллизии |
| `xrEngine`, `xrScriptEngine`, `xrNetServer`, `xrParticles`, `xrAnimation`, `xrMaterialSystem` | движок и его системы |
| `xrAICore`, `xrServerEntities`, `xrGame` | игра |
| `xr_3da`, `xrSdk`, `xrPreview`, `editors/*` | приложения |
| `utils/*`, `xrTests` | инструменты и тесты |
| `dummy` (DLL), `editors/xrWeatherEditor`, `editors/xrWeatherEngine`, `DiscordGameSDK` | кандидаты на удаление (проверить ссылки) |

### A.2 Цель: `xrСлой.Модуль[.Бэкенд]`

Одно имя на папку, проект в решении и папку решения. Префикс `xr` остаётся: `xrEngine.Render.DG`,
`xrEngine.Physics.Jolt`, `xrEngine.Sound.Miniaudio`, `xrCore.Math`, `xrGame.AI`. Имена DLL не меняются
(`xrRender_DG.dll`, `xrPhysics.dll`…): в `.vcxproj` — `TargetName` старый.

| Слой | Модуль | Бэкенды (смена на лету) | Сейчас |
|---|---|---|---|
| **Core** | `xrCore` | — | xrCore, xrCommon, Common |
| | `xrCore.Math` | — | utils/xrMiscMath |
| | `xrCore.Collision` | — | xrCDB, OPCODE |
| **Engine** | `xrEngine` | — | xrEngine (устройство, граф кадра, мир, консоль), `GEnv` из xrAPI переезжает сюда |
| | `xrEngine.Render` | `.R4`, `.DG`, `.GL`, `.Null` | Include/xrRender + Layers/* |
| | `xrEngine.Physics` | `.Jolt`, `.Rapier` (позже), `.Null` | xrPhysics + xrPhysicsJolt |
| | `xrEngine.Sound` | `.Miniaudio`, `.Null` | xrSound |
| | `xrEngine.UI` | `.Classic` (xrUICore), `.Rml` (xrUI) | xrUICore + xrUI |
| | `xrEngine.Script` | — | xrScriptEngine |
| | `xrEngine.Net` | — | xrNetServer |
| | `xrEngine.Animation`, `xrEngine.Particles`, `xrEngine.Materials` | — | xrAnimation, xrParticles, xrMaterialSystem |
| **Game** | `xrGame.AI`, `xrGame.Entities`, `xrGame` | — | xrAICore, xrServerEntities, xrGame |
| **Apps** | `xrApp.Launcher`, `xrApp.Sdk`, `xrApp.Preview` | — | xr_3da, xrSdk, xrPreview |
| **Tools** | `xrTools.Assets`, `xrTools.AssetsBuild`, `xrTools.Compress` | — | utils/* |
| **Tests** | `xrTests` | — | xrTests |
| **Externals** | как есть | — | Externals/* |

Папки: `src/xrEngine/Render/` (интерфейс и общий код), `src/xrEngine/Render/R4/`, `src/xrEngine/Render/DG/`…
Папки решения повторяют слои (A1, net755: Core, Engine/{Render, Physics, Sound, UI}, Game, Apps, Tools, Tests,
Externals, Obsolete).

### A.3 Устройство модуля с бэкендами

Модуль — три части. Тогда смена на лету — замена одной части, а не всего модуля.

1. **Интерфейс** (`Engine/Render/Include`): то, что видят остальные (`IRender`, `IRenderFactory`, `ISoundManager`,
   `IPHWorld`). Без зависимостей от бэкенда.
2. **Ядро модуля** — статическая библиотека, которая **переживает смену бэкенда**: у рендера — менеджер ресурсов,
   визуалы, граф кадра, общие проходы (сейчас `Layers/xrRender` + `xrRender_R2`, компилируемые трижды); у звука — сцена,
   эмиттеры, источники, среда; у физики — оболочки, персонажи, машины, колбэки игры.
3. **Бэкенд** — DLL с узким интерфейсом (`IRenderBackend`, `ISoundOutput`, `IPhysicsBackend`), которую грузят по имени
   (`LoadLibrary`, а не неявный импорт, как сейчас у рендеров). Бэкенд не хранит игровое состояние: только то, что
   можно пересоздать из ядра.

Смена на лету = ядро сохраняет описание своих объектов → выгрузка бэкенда → загрузка нового → ядро пересоздаёт
объекты бэкенда. Для рендера это H1–H4 из `render_plan.md` (реестр `FactoryPtr`-обёрток, пересоздание через новую
фабрику). Для звука — дешевле всего: выход miniaudio и Null уже отделены по коду. Для физики — честно: с загруженным
уровнем это пересоздание всех тел из снимка (положения, скорости, суставы); первый шаг — смена только при загрузке
уровня.

### A.4 Шаги A

- **A0** — опись: таблица выше в `doc/xrgame_layout.md`-стиле на каждый модуль (кто от кого зависит, что экспортирует).
  Граф зависимостей проектов из `.vcxproj` — скриптом, в `doc/`. **Сделано — net773**: `tools/deps/vcxproj_graph.py` →
  `doc/modules.md` (модули по папкам решения: тип, бинарник, .cpp/.h, зависит от / им пользуются; граф mermaid;
  проекты без ссылок на них) и `tools/deps/out/projects.json`. Слои по include'ам — прежний `scan_includes.py`.
- **A1** — папки решения по слоям (`engine.sln`: Solution Folders), без переноса файлов. **Сделано — net755.**
- **A2** — удаление лишнего: `dummy`, `xrWeatherEditor`/`xrWeatherEngine` (если не используются), `DiscordGameSDK`
  (решение отдельно), `xrAPI` → `GEnv` в xrEngine. **Сделано — net773**: `dummy`, `xrWeatherEditor`, `xrWeatherEngine`
  убраны из решения (папки — `_to_delete/net773`); `xrAPI` упразднён, `GEnv` — в **xrCore** (`xrCore/xrAPI.cpp`), а не
  в xrEngine: им пользуются xrCore, xrCDB, xrSound, xrMaterialSystem, xrScriptEngine — модули ниже xrEngine;
  заголовок `Include/xrAPI/xrAPI.h` остался. Discord — решение 12.10: оставить, но только по ключу `-discord`.
- **A3** — рендер: общий код (`Layers/xrRender`, `xrRender_R2`, `xrRenderDX11`) — статические библиотеки, собираются
  один раз; DLL R4/DG/GL линкуют их. Сборка рендеров станет заметно быстрее.
- **A4** — звук: `Engine.Sound` (ядро) + `Engine.Sound.Miniaudio` + `Engine.Sound.Null`, выбор по имени.
- **A5** — физика: `Engine.Physics` (ядро) + `Engine.Physics.Jolt` (интерфейс `IPhysicsBackend`), заготовка под Rapier.
- **A6** — перенос папок и переименование проектов (`git mv` пачкой, правка путей в `.vcxproj`/CMake одним скриптом).
  Отдельным шагом, когда A3–A5 устоялись: перенос ломает все открытые ветки и `.bak`.
- ~~A7 — имена бинарников~~ — снято (10.10): DLL остаются с прежними именами.

## E. Ловля ошибок, особенно в потоках

Почему сейчас тяжело: вылет в каскаде солнца — use-after-free в списке `mapNormalItems`, но дамп показывает только
жертву, не виновника. BugTrap — внутрипроцессный: при порче кучи сам может не отработать; Windows-only; давно
не развивается. Сторож зависаний и минидампы есть, но кто, когда и с какого потока трогал данные, в отчёте нет.

### E.1 Отчёт о падении: Crashpad вместо BugTrap

- **Crashpad** (Google; Chromium, Unreal, sentry-native): **отдельный процесс-обработчик** — снимает дамп, даже когда
  куча испорчена, стек переполнен или поток завис. Windows, Linux, macOS. Можно не отправлять никуда: дампы и
  вложения — в `_appdata_/reports`, как сейчас.
- Аннотации в дамп (ключ — значение, обновляются на лету): рендер, уровень, кадр, фаза кадра (`frame_census::section`),
  стадия графа, имя задачи на каждом воркере, последние строки лога.
- Вложения: лог, `user.ltx`, «самописец» (E.4).
- Вариант: **sentry-native** (Crashpad внутри + свой сервер Sentry или self-hosted) — если понадобятся отчёты от
  тестеров с группировкой. Начать с чистого Crashpad.

### E.2 Модель потоков в коде (главное)

1. **Роли потоков.** Каждый поток создаётся через одну функцию xrCore с ролью (`main`, `render`, `job`, `sound`,
   `net`, `loader`, `watchdog`) и именем (для отладчика, Tracy, дампа). `this_thread::role()` — дёшево.
2. **Проверки владения** (Debug/Mixed, `XR_DIAG`): `XR_ASSERT_THREAD(main)`; у объекта — поле «владелец» (поток или
   контекст рендера) и проверка при доступе. Пример: список рендера (`mapNormalItems`) знает свой контекст и номер
   кадра; чужой контекст или старый кадр — assert с именами, а не мусор через 200 мс.
3. **Проверки фаз.** Граф кадра (T1) уже делит кадр на стадии. Таблица «стадия → что можно читать и писать»
   (`move` пишет мир, `render` читает только снимок) и `XR_ASSERT_PHASE(...)` в точках записи состояния мира.
4. **Порядок замков.** `Lock` с именем и рангом; в Debug — проверка порядка захвата (взаимная блокировка
   ловится до того, как случилась), в Mixed — `TracyLockable` (время ожидания на графике).
5. **Задачи xrJobs с паспортом.** Имя, родитель, место создания. Assert или исключение внутри задачи — с именем задачи
   и цепочкой родителей; сторож печатает задачи на воркерах, а не только стеки.
6. **Последовательный режим одним ключом** `-jobs_serial`: все пулы (xrJobs, Jolt, `r2_mt_*`, частицы) в один поток.
   Пропал вылет — гонка; не пропал — ошибка логики. Бисекция за один запуск, а не перебором переменных.
7. **Снимок мира для рендера** (T4 из `threads_plan.md`): рендер читает только неизменяемый снимок кадра — целый
   класс гонок «игра пишет, рендер читает» исчезает по построению.

### E.3 Инструменты, встроенные в сборку

- **ASan на Windows** — новая конфигурация `Debug ASan` (`/fsanitize=address`, MSVC). Use-after-free и выход за
  буфер ловятся **в момент записи**, с двумя стеками: где освободили и где пишут. Вылет каскада солнца нашёлся бы
  сразу. Нужны: без `/RTC`, без инкрементальной линковки; свой аллокатор xrMemory — в обход (`-mem_system`).
- **TSan на Linux** (CMake уже есть; на g++ им уже гоняли Jolt, net402): `xrTests` + безоконный сервер с ботами под
  TSan — гонки данных с двумя стеками доступа.
- **Аннотации Clang Thread Safety** (`GUARDED_BY`, `REQUIRES`, `ACQUIRE`): на `Lock` и данные под ним — гонку при
  забытом замке ловит **компилятор**. Работает в Linux-сборке (Clang) и в clang-cl; MSVC их пропускает.
- **Страж памяти** `-mem_guard` (Debug): выделения с охранными страницами (как PageHeap), освобождённое — заливка
  `0xDD` и задержка повторного использования.

### E.4 Самописец (flight recorder)

У каждого потока — кольцевой буфер последних N событий (лог, начало и конец стадии и задачи, захват замка, загрузка
ресурса) без замков. При падении или срабатывании сторожа — все буферы в отчёт по времени. Видно, что делали другие
потоки за мгновение до вылета. В Release — тоже (дёшево), это и есть данные для тестеров.

### E.5 Политика ошибок

- `R_ASSERT` — инвариант, падение со всеми данными (E.1, E.4).
- `XR_EXPECT` (уже есть) — мягкая ошибка: в лог, в счётчик, в отчёт при следующем падении; игра идёт.
- Ошибки данных (нет файла, кривой конфиг) — не падение, а запись и замена по умолчанию; список в конце сессии.

### E.6 Шаги E

- **E0** — sentry-native + Crashpad основным, BugTrap — запасным (`-bugtrap` или нет `sentry.dll`). **Закрыто — net755,
  net764**: проверено на Windows (дампы в `crashdb\reports`, вложения, дампы зависаний; в `local` хранятся 5 последних
  `hang_*.dmp`). Решение по BugTrap: **не удалять**, пока sentry-native не собирается под все платформы сборки
  (ARM64) — иначе там не останется никакого обработчика; запасной путь стоит один `#ifdef`.
- **E1** — роли и имена потоков; аннотации Crashpad (рендер, уровень, кадр, фаза, задачи воркеров). **Закрыто — net758,
  net764**: стадия xrJobs — в реестре; у задачи TaskManager имени нет, но она помнит слот постановщика
  (`Task::Data::origin`, в свободных байтах — размер задачи прежний), воркер на время выполнения «помогает» ему:
  `12345 job 'worker 3' - <- for main 'primary' render` — видно, для какой стадии крутится задача.
- **E2** — конфигурация `Debug ASan`; первый прогон — каскад солнца. **Закрыто — net759–net764**: отдельная конфигурация
  решения `Debug ASan` (переменная `XR_ASAN` не прижилась); Externals не инструментируются, аннотации STL выключены.
  Найдено: свет в статической инициализации (net760), `isctype` cp1251 (net761), загрузочный экран на сервере
  (net762), компаратор `AssociativeVector`, `CUIFocusSystem`, хвост пакета физобъекта, висячий индекс A*,
  **гонка костей DG в каскадах солнца** (тот самый вылет), компаратор проходов `cmp_pass`, пустой `NET` удалённого
  монстра (net763). Отчёт ASan — не «тихий вылет»: суть в лог и в окно «Fatal error» со стеком, отмена — дамп
  Crashpad с полным отчётом во вложении (net764). Чужой аллокатор `-mem_system` не понадобился: xrMemory под ASan
  идёт через `malloc`.
- **E3** — самописец. **Сделано — net765**: `xrCore/Threading/FlightRecorder.{h,cpp}`. Кольцо на слот реестра потоков
  (главный — 4096 записей, остальные — 1024, по 96 байт; выделяется при первой записи), один писатель, без замков.
  Пишутся: строки лога (`log.cpp`), смена работы (`Threading::SetCurrentWork` — стадии xrJobs), начало кадра
  (`Threading::SetFrame`), отметки `XR_FLIGHT(...)`/`XR_FLIGHTF(...)`. Слив — по времени, последние события всех потоков:
  при падении (Crashpad `on_crash`) и зависании (`CaptureHang`) — `crashdb\local\flight_recorder.txt`, вложение
  отчёта; при FATAL/VERIFY («Отмена») — 60 событий в лог; у сторожа — 80 в лог; консоль `flight_dump [N]`.
  Выключение — `-no_flight`. Захваты замков — с E6 (`Lock` с рангом); загрузки ресурсов видны по строкам лога.
  net766: строки лога сторожа в самописец не пишутся; дамп зависания снимает отдельный процесс (тот же exe с
  `-xr_dump_process`) — свой `MiniDumpWriteDump` вешал клиент при загрузке.
- **E4** — `-jobs_serial`. **Сделано — net769**: `TaskManager::SetSerial` до `SpawnThreads` (xrCore::Initialize):
  воркеров нет (`GetWorkersCount() == 1`), `PushTask` выполняет задачу сразу на ставящем потоке. Отсюда само собой:
  `ParallelFor` — одним куском, стадии xrJobs и `seqParallel` — на главном, Jolt — `JobSystemSingleThreaded`
  (n < 2), фазы рендера — по очереди. Свои потоки (сеть, звук, загрузчики, сторож) остаются — это не пулы.
- **E5** — проверки владения и фаз (`XR_ASSERT_THREAD`, `XR_ASSERT_PHASE`), начиная со списков рендера и мира физики.
  **Сделано — net770**: `xrCore/Threading/Guards.{h,cpp}` (Debug/Mixed, в Release макросы пустые).
  `ExclusiveGuard` + `XR_EXCLUSIVE(guard, "что")` — участок у одного потока за раз (вложенно — можно), второй поток —
  FATAL с обоими потоками из реестра; `XR_ASSERT_FREE` — только проверить, что не у другого. `XR_ASSERT_MAIN` —
  обёртка `xrJobs::AssertMainThreadStage`. Фаза: `Threading::RenderPhaseScope` в `CRenderDevice::StageRender`,
  `XR_ASSERT_NOT_DURING_RENDER("что")` — мягко (лог со стеком, самописец, один раз на место), `-strict_phase` — FATAL.
  Поставлено: контекст рендера `R_dsgraph_structure` (построение и все `render_*` — `m_excl`); мир Jolt (шаг —
  `XR_EXCLUSIVE`, добавление/удаление тел — `XR_ASSERT_FREE`); `SpatialBase::spatial_register/unregister/move` —
  не во время рендера; `CObjectList::net_Register/net_Unregister` — главный поток. Вместо отдельного
  `XR_ASSERT_THREAD(role)` — `XR_ASSERT_MAIN` (других ролей с собственными данными пока нет).
- **E6** — `Lock` с рангом и аннотациями Thread Safety; TSan-прогон `xrTests` на Linux. **Сделано — net771**:
  `Lock(name, rank, source_location)`; Debug — lockdep: потоковый стек держимых замков, общий набор пар «держу A —
  беру B», обратная пара — `! lock order: inversion` (один раз на пару, стек, самописец), ранг меньше держимого —
  `rank inversion`; `-strict_locks` — FATAL. Ранги `LockRank`: fs 300 < spatial 400 < log 1000 < containers 1100.
  Mixed с Tracy — именованные замки на графике (`tracy::LockableCtx`). `ThreadSafety.h` — `XR_GUARDED_BY`,
  `XR_REQUIRES`, `XR_ACQUIRE`… (clang; `Lock` — capability, `ScopeLock` — scoped); CMake: `-Wthread-safety` для clang,
  `-DXRAY_USE_TSAN=ON`. Пометка данных `XR_GUARDED_BY` — по модулям, по мере прогонов clang.

Порядок с A: E0–E2 не зависят от раскладки и дают пользу сразу; A1–A3 — параллельно.
