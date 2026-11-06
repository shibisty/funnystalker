# План: один фреймворк вместо xrEngine/xrCore/xrAPI, два рендера, консольный сервер, кадр без видеокарты

Решение пользователя 01.11.2026 (после переноса дерева `src/` по папкам решения, net1161). Это план и рекомендации;
шаги — F1…F8 ниже, записи в `roadmap.md` по мере выполнения. Смежные документы: `architecture_plan.md` (A.5/A.6 —
слои и модули, откуда вырос этот план), `vulkan_plan.md` (V4–V6 — условие для снятия D3D11), `status-2026-11-01.md`.

## 1. Что просят

1. **Один фреймворк.** `xrEngine`, `xrCore`, `xrAPI` (+ `Include/*`, `Common`, `xrCommon`, `xrMiscMath`, `xrCDB`) —
   свести к одному фреймворку над слоями и библиотеками. То, что отвечает за память, сеть, очереди — низкий уровень,
   ему место в нижних слоях, а не в `xrEngine`/`xrNetServer`.
2. **Рендер: 8 каталогов → DG + Null.** Сейчас `xrRender`, `xrRender_R2`, `xrRenderDX11`, `xrRenderPC_DG`,
   `xrRenderPC_R4`, `xrRenderPC_GL`, `xrRenderGL`, `xrRenderNull`.
3. **Звук и физика** — так же: один модуль с бэкендами внутри, не по DLL на бэкенд.
4. **UI:** `xrUICore` → `xrUI`.
5. **Apps проще.** Preview должен уметь: отдать модель, применить анимации, получить на выходе нужный вид (view).
6. **Консольная версия** (дополнение 01.11): получать кадр по параметрам, как в Godot (`--headless`), на сервере
   **без видеокарты**.
7. **Сервер — консольное приложение** с выводом в консоль (дополнение 01.11).

## 2. Что есть (опись 01.11, файлов/строк)

| Слой сейчас | Модули | Размер | Замечание |
|---|---|---|---|
| Core | `xrCore` 205/44 810, `xrCDB` 26/6 238, `Common` 33/6 496, `xrCommon` 15/305, `xrMiscMath` 7/1 444, `Include/xrAPI` 1/48, `Include/xrEngine` 26/1 491, `Include/xrRender` 33/2 332, `Include/editor` 4/554 | ~63 700 | 9 каталогов, 3 вида «общих заголовков» |
| Engine | `xrEngine` 167/34 215, `xrAnimation` 14/3 740, `xrMaterialSystem` 5/719, `xrNetServer` 23/4 845, `xrParticles` 16/4 120, `xrResources` 4/591, `xrScriptEngine` 36/5 901 | ~54 100 | 7 DLL/lib; `xrNetServer` — транспорт (`transport/`, GNS) **и** протокол игры в одном |
| Render | `xrRender` 310/59 099, `xrRender_R2` 35/18 633, `xrRenderDX11` 57/15 647, `xrRenderPC_DG` 22/26 583, `xrRenderPC_R4` 13/7 017, `xrRenderPC_GL` 12/4 294, `xrRenderGL` 22/4 552, `xrRenderNull` 5/1 891 | ~137 700 | `USE_OGL` — 54 файла/202 строки, `USE_DX11` — 341 строка, `XR_RENDER_DG` — 606 строк; вне Render этих макросов нет |
| Sound / Physics / UI | `xrSound` 55/10 558 (Core, CoreNull, Miniaudio в одном), `xrPhysics` 108/22 640 (+ `jolt/`, отдельный `xrPhysicsJolt.vcxproj`), `xrUICore` 124/21 253 | ~54 400 | звук уже «ядро + вывод»; физика — ядро + Jolt отдельным проектом |
| Game | `xrGame` 2 210/339 675, `xrAICore` 96/10 325, `xrServerEntities` 111/20 522 (папка без проекта, в `xrGame`) | ~370 500 | не трогаем структурно — только пути `#include` |
| Apps | `xr_3da` 4/195, `xrSdk` 4/2 053, `xrPreview` 6/1 909 (свой разбор OGF: `ogf.cpp/h`, `xrp_reader.h`, `xrp_math.h`) | ~4 200 | Preview читает OGF сам, минуя движок — потому и не умеет анимаций |

Точка связи всего — `GEnv` (`Include/xrAPI/xrAPI.h`): `Render, DRender, DU, UIRender, RenderFactory, ScriptEngine,
AISpace, Sound, UI, isDedicatedServer, RenderHost`. Это и есть «фреймворк» сегодня — 48 строк глобальных указателей.
Сервер без окна уже есть: `-headless` (net142) — null-рендер (`xrRender_Null`, net366), текстовая консоль, `-rgpu`
поднимает настоящий рендер со скрытым окном; но процесс по-прежнему оконный (`xr_3da`, SDL, SUBSYSTEM:WINDOWS).

## 3. Целевая картина

**Правило именования (решение 01.11):** префикс `xr` носит только **проект решения**, и он собирается в `.dll` или
`.exe` своего имени (`xrCore.dll`, `xrRender.dll`, `xrServer.exe`). Всё остальное — папки и подпапки внутри решения
и внутри проекта — **без префикса** (`Core/`, `Engine/Render/`, `xrEngine/api/`, `xrRender/dg/`). Отсюда: статических
библиотек-проектов нет — то, что не живёт отдельной DLL, становится папкой: транспорт сети — `xrCore/net/` (а не
`xrNet`), серверные сущности — `xrGame/entities/` (сейчас `Game/xrServerEntities` — уже только папка без своего
проекта, компилируется в `xrGame`), Jolt — `xrPhysics/jolt/`. Имена проектов выравниваются по файлу:
`xrRender_Null` → `xrRenderNull`, `xrRender_DG` → `xrRender`; `xr_3da` и `xrLC_Light` остаются (исторические имена).

Схема: `doc/architecture-target.svg` (net1164, `tools/deps/render_target.py`) — слои, модули, подмодули как папки решения и `src/`.

```
Apps     xr_3da (игра)  ·  xrServer (консоль)  ·  xrFrame (кадр по параметрам)  ·  xrPreview  ·  xrSdk  ·  Tools/xr*  ·  Tests/xrTests
           └──────────────────────────── все через xrEngine/embed (один API встраивания) ────────────────────────────┘
Game     xrGame (+ entities/ ← xrServerEntities) · xrAICore          (структура без изменений, только #include)
Engine   xrEngine — ОДИН фреймворк: API (бывш. Include/xrAPI,xrEngine,xrRender) · ресурсы · материалы · анимация ·
         частицы · скрипты · протокол игры (NET_Client/Server/Messages/Rights) · устройство кадра · embed
           ├─ Render:  xrRender (DG: Diligent → D3D12/Vulkan; конвейер R2/DG; проходы) · xrRenderNull
           ├─ Sound:   xrSound   (ядро; output/ miniaudio · null — выбор при запуске)
           ├─ Physics: xrPhysics (ядро; backend/ jolt · null — выбор при запуске)
           └─ UI:      xrUI      (бывш. xrUICore)
Core     xrCore — платформа: memory/ · strings, containers · fs/ · log/ · threading/ (xrJobs, очереди) · math/
         (← xrMiscMath) · cdb/ (← xrCDB) · net/ (транспорт ← xrNetServer: transport/, GNS, сжатие, порты, ip_filter)
```

Правила (из A.5, остаются): бэкенд выбирается при запуске, не при компиляции; игра держит нейтральные дескрипторы;
бэкенд не хранит игрового состояния; зависимости — только вниз (`scan_includes.py`: восходящих 0 — уже ворота CI).

### 3.1 Core: что спускается вниз

- **`xrCDB`, `xrMiscMath`, `Common`, `xrCommon`** → внутрь `xrCore` (подкаталоги `cdb/`, `math/`, `common/`). Это
  всё без состояния движка; отдельные DLL им не нужны (`xrCDB` экспортирует ~20 типов, компилируется за секунды).
  Экспорт — `XRCORE_API` вместо `XRCDB_API`.
- **Очереди/потоки.** `xrCore/Threading` (`xrJobs`, `ScopeLock`, `Event`) — уже внизу; добавить сюда всё, что
  сейчас дублируется выше (пулы задач рендера `dg_passes` для асинхронных компиляций PSO, очередь загрузки ресурсов
  `xrResources`): один планировщик задач в Core, выше — только постановка задач.
- **Сеть: разделить `xrNetServer`.** Транспорт (`transport/transport.h`, `transport_gns.cpp`, `NET_Compressor`,
  `NET_Ports`, `ip_filter`, `NET_Log`) не знает ни об объектах, ни о сессии — это **`xrCore/net/`** (папка в
  xrCore; зависимость xrCore от GameNetworkingSockets). Протокол игры (`NET_Client/Server/Common`, `NET_Messages`,
  `NET_Rights`, `NET_AuthCheck`) знает о `CSE_Abstract` и сессии — остаётся в `Engine` как часть фреймворка
  (`xrEngine/net/`). Граница — `INetTransport` (уже есть `transport.h`, 129 строк).
- **Память** — уже в `xrCore` (`xrMemory*`, `xalloc`); из `xrEngine` вниз спускается `xr_aligned`, `xrCache` и
  пулы, если они там дублируются (проверить при F1).

### 3.2 Engine: один фреймворк `xrEngine`

- `Include/xrAPI`, `Include/xrEngine`, `Include/xrRender`, `Include/editor` → `Engine/xrEngine/api/` (публичные
  интерфейсы фреймворка: `IRender*`, `ISound*`, `IPhysics*`, `IUI*`, `IGame`). `GEnv` сохраняется как объект
  `xr::Engine` (п. 3.5) — глобальный указатель остаётся совместимости ради, но наполняется движком, а не каждым DLL
  «вручную».
- `xrResources`, `xrMaterialSystem`, `xrAnimation`, `xrParticles`, `xrScriptEngine` → подкаталоги `xrEngine/`
  (`resources/`, `materials/`, `animation/`, `particles/`, `script/`) и **один `xrEngine.dll`**. Сейчас это 5 DLL с
  5 наборами экспортов, у каждого свой `stdafx`; граница между ними — только историческая (апстрим), ни один из них
  не заменяется бэкендом и не живёт без `xrEngine`. Lua/скрипты — не бэкенд, а часть фреймворка.
- Что **не** сливается: `Render/Sound/Physics/UI` — это модули с бэкендами, им нужна граница (DLL или static lib с
  фабрикой) ради выбора при запуске и тестов без устройства.

### 3.3 Render: `xrRender` (DG) + `xrRenderNull`

Сейчас одна картина кадра собирается из четырёх каталогов (`xrRender` общий код, `xrRender_R2` сцена и проходы R2,
`xrRenderDX11` ресурсы D3D11, `xrRenderPC_DG` проходы DG), а DLL-ы R4/GL/DG — разные наборы `#ifdef` из тех же
исходников. Цель: **один каталог `Engine/Render/xrRender`**, одна DLL `xrRender` (DG), плюс `xrRenderNull`.

| Каталог сейчас | Куда | Что сделать |
|---|---|---|
| `xrRender` (310 файлов) | `xrRender/` (ядро: ресурсы, визуалы, сцена, dsgraph, свет, частицы, деревья, трава, UI-рендер) | снять `USE_OGL`/`USE_DX11`/`XR_RENDER_DG` — оставить DG-ветку как единственную |
| `xrRender_R2` (35) | `xrRender/pipeline/` | конвейер кадра (`r2*.cpp`, проходы R2 — это и есть сцена DG, net-история начиная с A3.5) |
| `xrRenderDX11` (57) | `xrRender/rhi/` | слой ресурсов поверх Diligent (`dx11*` переименовать в `rhi_*` — после снятия D3D11, V6) |
| `xrRenderPC_DG` (22) | `xrRender/dg/` | проходы DG, `dg_pso`, `dg_diligent`, `dg_passes`, imgui/rml |
| `xrRenderPC_R4` (13) | в `xrRender/` как режим `r_mode classic`, **или снять** | решение по картинке при F4: если «классика» нужна для сравнения (решение 12.10) — конвейер внутри той же DLL, не DLL |
| `xrRenderPC_GL`, `xrRenderGL` (34) | снять | Linux закрывает Vulkan через Diligent (V3 уже рисует); отдельный GL не нужен |
| `xrRenderNull` (5) | `xrRenderNull/` | как есть; `NullModels` — модели на ЦП для сервера |

Условие: `USE_DX11`-ветки (341 строка) снимаются, когда Vulkan/D3D12 через Diligent — единственный путь (V6 в
`vulkan_plan.md`). До того D3D11 остаётся **внутри** `xrRender` как бэкенд Diligent, не как отдельный каталог. GL
можно снимать уже сейчас (`XR_RENDERERS` без GL уже собирается).

### 3.4 Sound, Physics, UI

- **`xrSound`:** `SoundRender_Core*` → `xrSound/core/`, `SoundRender_CoreNull` → `xrSound/output/null/`,
  `Miniaudio*` → `xrSound/output/miniaudio/`; граница `ISoundOutput` (A.5), выбор `snd_output miniaudio|null`,
  `-nosound` = null. Одна DLL.
- **`xrPhysics`:** `jolt/` → `xrPhysics/backend/jolt/`, `xrPhysicsJolt.vcxproj` убрать — Jolt компилируется в тот
  же `xrPhysics` (ODE уже снят; `ph::IWorld` — граница). Null-бэкенд — для тестов и `xrFrame` без столкновений.
- **`xrUI`:** каталог `Engine/UI/xrUI`, проект `xrUI.vcxproj`, макрос `XRUICORE_API` → `XRUI_API`, пространство имён
  без изменений (чтобы не трогать 2 210 файлов `xrGame`); переименование — скриптом `move_src.py` (MOVES + правило
  переписывания `xrUICore` → `xrUI` в `#include`, `.vcxproj`, `.sln`, CMake).

### 3.5 API встраивания `xrEngine/embed` — то, что делает Apps простыми

Сейчас запуск — `xr_3da` → `EngineAPI` → `Startup()` с чтением командной строки, окном SDL, глобальным `Device` и
`GEnv`. Preview обходит всё это и читает OGF сам. Нужен один слой, через который работают **все** приложения:

```cpp
namespace xr {
struct EngineDesc {
    enum class Window  { Native, Hidden, None };   // None — без SDL и без окна вовсе
    enum class Render  { DG, Null };                // DG — Diligent (d3d12|vulkan|software), Null — без устройства
    enum class Device  { Auto, Hardware, Software };// Software — WARP (Windows) / lavapipe (Linux) / SwiftShader
    Window window = Window::Native; Render render = Render::DG; Device device = Device::Auto;
    bool sound = true, physics = true, scripts = true, ui = true;
    const char* fs_root = nullptr;                  // fsgame.ltx / -fsltx
    int width = 1280, height = 720;
};
class Engine {                                      // владеет тем, что сейчас GEnv + Device
public:
    static Engine* Create(const EngineDesc&);       // поднимает Core, модули по описанию
    Visual*   LoadVisual(const char* ogf);          // через ресурсы рендера (а не свой разбор OGF)
    void      Play(Visual*, const char* anim, float t, bool loop);  // xrAnimation: кинематика, время
    Frame     Render(const View& cam, const Lighting&);             // кадр в текстуру → Image (RGBA8/EXR), глубина
    void      Tick(float dt);                       // шаг мира без игры (анимация, частицы, физика)
    bool      LoadLevel(const char* name);          // для сервера/кадра уровня
    ~Engine();                                      // корректный разбор — в обратном порядке
};
}
```

- **Preview** становится: `Create({Hidden, DG})` → `LoadVisual` → `Play` → `Render` → показать/сохранить. Свой
  разбор OGF (`ogf.cpp`, `xrp_reader.h`) снимается — модель читает движок, анимации идут через `xrAnimation`
  (`IKinematicsAnimated`), значит в Preview появляются **скелетные анимации, бленды, LOD, материалы DG** бесплатно.
- **SDK** — тот же API плюс редакторские окна; `xr_3da` — `Create({Native, DG})` + `RunGame()`.
- Внутри: `Startup()` разрезается на `Core::Init` / `Engine::Create` / `Game::Run`; командная строка переводится в
  `EngineDesc` в одном месте (`xr_3da`), а не читается по модулям (сейчас `strstr(Core.Params, ...)` в десятках
  файлов — опись при F5).

### 3.6 Консольный сервер `xrServer` и кадр без видеокарты `xrFrame`

**Сервер.** `-headless` уже делает почти всё (null-рендер, A-Life, ИИ, физика Jolt, текстовая консоль). Остаётся
сделать **процесс консольным**: отдельный `Apps/xrServer` (SUBSYSTEM:CONSOLE на Windows, обычный бинарник на Linux),
`Create({Window::None, Render::Null})` без SDL, лог и консоль движка — на `stdout`/`stdin` (строки `xrConsole` →
`std::getline`, подсветка по уровню, `--log-json` для оркестратора), код возврата по итогу, сигналы `SIGINT`/`Ctrl+C`
→ корректное завершение (`save` + разбор). Ключи `-headless -nosound -i` становятся умолчанием приложения — не
набором флагов. Это закрывает п. 7; `-headless` в `xr_3da` остаётся для совместимости.

**Кадр по параметрам без видеокарты** (п. 6, «как в Godot `--headless` + `--render`»). Два пути, оба через один
`xrRender` (DG), без нового рендера:

| Путь | Как | Цена кадра (оценка, 1280×720, Затон) | Для чего |
|---|---|---|---|
| **Software-устройство через Diligent** | `Device::Software`: Windows — D3D12 **WARP** (есть в системе), Linux — Vulkan **lavapipe** (Mesa, `VK_ICD_FILENAMES`) или **SwiftShader**. Тот же конвейер DG, те же шейдеры DXC → SPIR-V/DXIL, цели → `ReadBack` → PNG/EXR | 1–10 с на кадр (у DG тяжёлые проходы — GI/GTAO/TAA; в `-frame` их отключать: `dg_gi 0`, `dg_gtao 0`, 1 кадр TAA) | **та же картинка, что на GPU** — пиксельные тесты в CI (`tools/ci/gates.py`), превью моделей на сервере, снимки уровня по координатам, модерация модов |
| **Null** | `Render::Null`, модели на ЦП (`NullModels`) | ~0 | когда картинка не нужна: кости, границы, столкновения — уже сейчас у `-headless` |

Отдельный «софтверный растеризатор» писать не надо — WARP/lavapipe уже полная реализация D3D12/Vulkan 1.3 с compute,
и Diligent видит их как обычные адаптеры (у `-dg_adapter`/`tier_setup_vk` появится выбор `software`). Приложение
`Apps/xrFrame` (консольное): `xrFrame --model actor.ogf --anim walk --t 1.5 --cam 0,1.7,-3 --look 0,1,0 --size
1280x720 --out frame.png`, `xrFrame --level zaton --pos … --out …`, режим службы `--serve stdin` (JSON-строка → PNG в
файл/`stdout`) для обвязки с Python/HTTP. Это же — замена отдельной «Godot-песочнице» для просмотра: кадр отдаёт сам
движок, с настоящими материалами и анимациями.

Что мешает сегодня (снять в F6): `Device` создаёт окно SDL всегда (`Device_create.cpp:36/48` — обход только для
`g_headless`, но тогда рендер null); swapchain обязателен для `xrRender` (кадр рисуется в back buffer — нужна цель
«offscreen» `RT_frame` и `Present` → `ReadBack`); `dg_diligent.cpp` отбрасывает software-адаптеры (проверить
`tier_setup_vk`, `EnumerateAdapters`); DLSS/NGX и `dg_gpu`-таймеры на WARP недоступны — отключать по описанию.

## 4. Шаги

| Шаг | Содержание | Ворота | Зависимости |
|---|---|---|---|
| **F1 Core** | **Сделано: F1a net1166, F1b net1167.** `xrCDB`, `xrMiscMath`, `Common`, `xrCommon` → `xrCore/{cdb,math,common}`, OPCODE - static lib в xrCore; `xrNetServer` целиком → `xrCore/net` (протокол тоже зависел только от xrCore); `xr_area*/xrXRC*` → xrEngine. Было в плане: `Include/*` → `xrEngine/api`; `xrNetServer` → `xrCore/net` (транспорт) + `xrEngine/net` (протокол); `Game/xrServerEntities` → `xrGame/entities`. Всё — `move_src.py` (MOVES + правила экспорта `XRCDB_API→XRCORE_API`) | сборка всего решения + CMake; `scan_includes` восходящих 0; `xrTests`; прогон `-headless` 10 мин без расхождений | нет; делать первым — дальше всё опирается на новые пути |
| **F2 Engine** | **Сделано net1168** (кроме xrResources - ждёт F3: его линкует xrSound; и `GEnv` → `xr::Engine` - в F5 вместе с embed): `xrMaterialSystem`, `xrAnimation`, `xrParticles`, `xrScriptEngine` → `xrEngine/{materials,animation,particles,script}`, одна DLL | сборка; игра D3D12 и Vulkan; время сборки не хуже | F1 |
| **F3 Sound / Physics / UI** | **Сделано net1169**: `xrPhysicsJolt` внутри `xrPhysics` (`jolt/`), `xrUICore → xrUI`, плюс `xrResources → xrCore/resources` (очередь подгрузки - нижний слой; снимает блокер F2). **F3b сделано net1175**: звук - модуль над фреймворком (`ISoundModule`, `xrSound_Module()`, интерфейс в `xrEngine/api/sound`, `snd_*` регистрирует xrSound); не сделано: раскладка `xrSound/{core,output/...}` и `backend/null` у физики - косметика | сборка; звук и физика в игре; `snd_output null`, `-nosound` | F1 |
| **F4 Render** | **F4a сделано net1170**: GL и проект R4 сняты, `xrRender_R2`/`xrRenderPC_R4`/`xrRenderDX11`/`xrRenderPC_DG` → `xrRender/{pipeline,pipeline,rhi,dg}`, проекты `xrRender` (DG) и `xrRenderNull`. **F4b сделано net1171**: `USE_OGL` и `XR_RENDER_DG` сняты из кода (780 блоков, −4124 строки); осталось `USE_DX11` - после V6 | кадр D3D12/Vulkan бит-в-бит со снимками `status-2026-11-01`; fps не хуже | F2; снятие `USE_DX11` — после V6 |
| **F5 embed** | **F5.1 сделано net1172**: `xrEngine/embed` (`xr::EngineDesc`, `xr::Engine` над `CApplication`), `xr_3da`/`xrSdk` на нём, `CStdioConsole`, консольный **`xrServer`** (п. 3.6 - сервер готов). **F5.2 сделано net1173**: `-hidden`, `-dg_software`, `xrFrame` (камера SdkCamera + SdkScreenshot; без размера кадра/PNG/`--serve`); **F5.3 шаг 1 net1174**: `xrFrame --npc/--anim` (объект игры с циклом перед камерой на уровне - API сцены xrGame); **F5.3 шаг 2 net1176**: `xrFrame --visual <ogf>` - сырой OGF на подставке-секции (`xrGameNpcSetVisual`, `.omf` по ссылкам из `.ogf`); **net1177**: `xrFrame --serve` - уровень остаётся, кадры по командам консоли `frame ...` из stdin (п. 3.6 `--serve` закрыт); **дальше**: Preview на embed (снять `xrPreview.dll`); опись `strstr(Core.Params)` → `EngineDesc` | Preview показывает модель с анимацией из `omf`; `xr_3da` без изменений поведения; `strstr(Core.Params)` вне `xr_3da` → 0 | F2 |
| **F6 xrServer, xrFrame** | консольный `xrServer` (п. 3.6); offscreen-кадр (`RT_frame`, без swapchain), `Device::Software` (WARP/lavapipe), `xrFrame` CLI + `--serve` | сервер на Linux/Windows из консоли, кооператив 2 клиента; `xrFrame` даёт PNG на машине без GPU; пиксельный тест в `gates.py` на WARP | F5; F4 желательно (меньше `#ifdef` в offscreen-пути) |
| **F7 Tools/Tests** | `xrLC_Light`, `xrAssets*`, `xrTests` на новые пути и на embed, где им нужен движок | `gates.py` зелёный; `modules.md`, SVG перестроены | F1–F5 |
| **F8 Документация и чистка** | `modules.md`, `architecture-layers.svg`, `README`, снять `.bak_*` до F (`cleanup.py --keep-from`) | — | все |

Порядок относительно Vulkan: **F1–F3 и F5 можно делать сейчас** — они не трогают рендер. F4 частично (GL, слияние
каталогов) — сейчас; `USE_DX11` — после V6. F6 (software-устройство) лучше после V4 (снятие `InvalidateState`-швов,
таймеры) — на WARP/lavapipe швы с `Flush+WaitForIdle` стоят секунды.

Каждый шаг — отдельная запись `netNNNN` + `.bak_netNNNN`, по образцу net1161: скрипт переноса повторяемый
(`--dry-run`), сборка всего решения после каждого, запись в `roadmap.md`.

## 5. Риски и как их гасить

- **Объём правок путей.** `xrGame` — 2 210 файлов; каждый шаг F1–F3 меняет `#include`. Решено net1161: `move_src.py`
  переписывает за минуту; проверка — сборка. Правила переименования (`xrUICore→xrUI`, `XRCDB_API→XRCORE_API`) — туда же.
- **Границы DLL и экспорт.** Слияние 5 DLL в `xrEngine` меняет набор экспортов и порядок статической инициализации
  (у `xrScriptEngine` — регистрация классов Lua в статиках). Проверять: порядок `Create` в `xr::Engine`, тесты `xrTests`.
- **Время сборки.** Один большой `xrEngine` и один `xrRender` дольше собираются целиком, но быстрее инкрементально
  (нет цепочки DLL). `XR_UNITY=1` остаётся.
- **Классика R4 (решение 12.10 «не удалять»).** Противоречит п. 2 («только DG и Null»). Рекомендация: оставить
  **как конвейер** `r_mode classic` внутри `xrRender`, пока он нужен для сравнения картинки; отдельного каталога и
  DLL — нет. Снять совсем — отдельным решением по картинке после F4.
- **D3D11.** До V6 это бэкенд Diligent внутри `xrRender`; `dx11*`-файлы переименовываются в `rhi_*` только когда
  исчезнут их D3D11-ветки — иначе два переименования.
- **Software-устройство.** WARP нет на Linux, lavapipe — нет на Windows по умолчанию (есть сборки Mesa для
  Windows); `xrFrame` на сервере — это Linux + lavapipe, значит Linux-сборка `xrRender` (CMake, Vulkan) должна быть
  зелёной — сейчас проверяется только Windows. Включить Linux-сборку в `checks.yml` до F6.
- **Детерминизм кадра для тестов.** WARP/lavapipe против GPU — не бит-в-бит (точность FP, фильтрация). Пиксельные
  тесты — с допуском и на одном устройстве (эталон тоже с WARP), как в `dg_plan.md` для шума.

## 6. Рекомендации (коротко)

1. Начать с **F1 (Core)** — это чисто переносы, даёт `Core/xrNet` и один `xrCore`, ломает меньше всего и фиксирует
   правило «вниз».
2. **F5 (embed) раньше F4 (рендер):** API встраивания можно сделать поверх текущих модулей, а Preview с анимациями —
   видимый результат, который сразу проверяет, что фреймворк «один». Рендер потом подкладывается под тот же API.
3. GL снять сразу (в F4 первым), R4 — как конвейер, D3D11 — по V6. Не писать софт-растеризатор: WARP/lavapipe.
4. Сервер — отдельное консольное приложение `xrServer`, а не флаг у `xr_3da`; `xrFrame` — второе консольное
   приложение на том же embed; оба — Linux-first.
5. `GEnv` не выкидывать, а наполнить из `xr::Engine` — иначе правки в 340 тыс. строк `xrGame` ради переименования.

## 7. Оценка: насколько это наводит порядок (решения, проекты, DLL)

Факт на 01.11 (`engine.sln`, `bin/x64`): в решении **58 узлов** — 11 папок решения, ~16 проектов внешних библиотек
(`Externals`: LuaJIT, luabind, OPCODE, jolt, diligent, rmlui, quickjs, freetype, protobuf, GNS, ozz, imgui, sentry,
DiscordGameSDK, xrLuaFix) и **~30 наших проектов**; в `bin` лежат **22 наших DLL** (+ `xrRender_R4` при сборке с ней):
`xrCore, xrCDB, xrEngine, xrNetServer, xrParticles, xrAnimation, xrMaterialSystem, xrResources, xrScriptEngine,
xrSound, xrPhysics, xrRender_DG, xrRender_GL, xrRender_Null, xrUICore, xrAICore, xrGame, xrPreview, xrSdk` и три
внешних (`LuaJIT, luabind, OPCODE`).

| | Сейчас | После F1–F6 |
|---|---|---|
| Наших проектов в `engine.sln` | ~30 | **~18** (−`xrCDB, Common, xrMiscMath, xrNetServer, xrParticles, xrAnimation, xrMaterialSystem, xrResources, xrScriptEngine, xrPhysicsJolt, xrRender_R4, xrRender_GL`; +`xrServer`, +`xrFrame`); каждый проект = одна `.dll`/`.exe` своего имени, статических lib-проектов нет |
| Наших DLL в `bin` | 22 | **11**: `xrCore, xrEngine, xrRender, xrRenderNull, xrSound, xrPhysics, xrUI, xrAICore, xrGame, xrPreview, xrSdk` (+ exe: `xr_3da, xrServer, xrFrame, xrTests, xrLC_Light, xrAssets, xrAssetsBuild, xrCompress`) |
| Каталогов рендера | 8 | 2 |
| Компиляций одного и того же общего кода рендера | 3 (R4, GL, DG — по 60 тыс. строк каждая под своим набором `#ifdef`) | 1 |
| Макросов экспорта `XR*_API` | 14 | ~8 |
| «Общих заголовков» (`Include/*`, `Common`, `xrCommon`) | 3 места | 1 (`xrEngine/api` + `xrCore`) |
| Точек, где читается командная строка (`strstr(Core.Params…)`) | десятки файлов во всех модулях | 1 (`xr_3da` → `EngineDesc`) |
| Способов поднять движок | 3 (`xr_3da`, `xrSdk`, Preview со своим OGF) | 1 (`embed`) |

**Что это даёт по существу**, помимо чисел. Сегодня граница DLL в `xrEngine ↔ xrResources ↔ xrMaterialSystem ↔
xrAnimation ↔ xrParticles ↔ xrScriptEngine` — не архитектурная, а историческая (апстримное деление): ни один из них
не заменяется, не выгружается и не тестируется отдельно, но каждый стоит своего `stdafx`, набора экспортов, порядка
инициализации и ссылки в 20 проектах. Убрать её — чистый выигрыш без потерь. Граница `Render/Sound/Physics` —
архитектурная (бэкенды, Null для сервера, тесты без устройства) и остаётся. Это и есть «фреймворк над слоями»: в
середине один `xrEngine`, у которого **модули — те, что действительно сменные**, а не те, что исторически лежали в
разных папках. Рендер перестаёт быть тремя сборками одного кода — исчезают 1 150 строк `#ifdef` (`USE_OGL/USE_DX11/
XR_RENDER_DG`), и правка в общем коде проверяется одной сборкой, а не тремя. Так устроены движки, на которые смотрим:
Godot — одна сборка с модулями, бэкенды рендера/звука/физики — классы за интерфейсом; Unreal — много модулей, но один
фреймворк (`Engine`) и платформенный слой (`Core`) внизу, бэкенды (`RHI`) — сменные.

**Чего план сам не исправит** — чтобы не ждать лишнего:

- `xrGame` (340 тыс. строк, 2 210 файлов) остаётся монолитом; план только переписывает в нём пути `#include`.
  Разбор `xrGame` на подсистемы — отдельная тема (там и `xrServerEntities`, и UI игры, и ИИ).
- `GEnv` как глобальный объект остаётся (наполняется `xr::Engine`); убрать глобалы совсем — значит трогать `xrGame`.
- `xrRender` после слияния — один каталог на 137 тыс. строк; порядок внутри него (`pipeline/dg/rhi`) — это
  структура каталогов, не переписывание кода. Код DG-проходов остаётся тем, что он есть.
- Меньше DLL — не быстрее работа движка (вызовы через границу DLL в кадре редки) и не короче полная сборка; выигрыш —
  инкрементальная сборка и отсутствие цепочки «поменял заголовок в `xrCDB` → пересобрались 20 проектов».
- Внешние проекты (16) остаются как есть: это подмодули, их число не зависит от нашей структуры.

Итог: архитектура становится правильнее там, где сейчас границы случайные (середина и рендер), и не меняет границ там,
где они нужны (бэкенды). По числам — на 40% меньше проектов, вдвое меньше DLL, рендер в одну сборку; главное — одно
правило, какие границы вообще бывают: слой (`Core → Engine → Game → Apps`) и сменный бэкенд. Всё остальное — папки.
