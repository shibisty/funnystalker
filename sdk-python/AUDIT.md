# Ревизия изменений: что где лежит и что с этим делать

Снимок на 4 сентября 2026. Ветка `funny` стоит на апстримном коммите
`2e63688a04`, ВСЯ работа SDK — незакоммиченные изменения рабочего дерева:
68 изменённых файлов движка и три новых модуля (`xrSdk`, `xrPreview`,
`SdkCamera`) плюс `sdk-python/`. Это первое, что надо привести в порядок: без
коммита у изменений нет истории, а `.bak`-копии рядом с файлами — плохая её
замена (они собраны в `sdk-python/_to_delete/bak/`, см. ниже).

Подробные объяснения каждой правки — в `ENGINE-CHANGES.md` (это дневник, в
порядке появления). Здесь — карта: по файлам, с назначением, статусом и
риском, чтобы следующая правка знала, на что она наступает.

## Слои

```
sdk-python/          хост: PyQt6, панели, сторож фризов          (наш код целиком)
src/xrSdk/           C ABI + поток движка + ворота               (наш модуль)
src/xrEngine/SdkCamera.*  камера, свет, погода, время для хоста  (наш модуль)
src/xrGame/xrGame.cpp     3140 строк постановки                  (наш код в чужом файле)
src/xrPreview/       быстрый разбор OGF/OMF для превью           (наш модуль)
всё остальное        точечные правки движка                      (совместимость / починки)
```

Правило, которое из этой карты следует: **новый код SDK — только в наши модули
и в `xrGame.cpp`, чужие файлы движка трогаются минимально и с комментарием,
почему**. Так и было; карта ниже показывает, где это правило нарушено
объёмом, а не местом.

## Наши модули (новые файлы)

| Файл | Строк | Что | Статус |
|---|---|---|---|
| `src/xrSdk/xrSdk.cpp/.h` | 1280 | C ABI для ctypes; поток движка; ворота `SdkGate`; SEH-фильтры; статистика кадра | ядро; см. «Движок в своём потоке» |
| `src/xrEngine/SdkCamera.cpp/.h` | 585 | `cefSdk`-камера, свет SDK, погода/время/уровень, `SdkViewGet` | ядро |
| `src/xrPreview/*` | ~1500 | разбор OGF/OMF в DLL для превью; 907 моделей проверено | ядро; тесты в `_xrp_check/` |
| `src/xrGame/xrGame.cpp/.h` | 3140/183 | постановка: выбор, зажим, правка на ходу, НПС (подход, руки, реплики, рот), панель ImGui, диагностика | ядро, **перерос файл** |
| `src/xrGame/level_script.cpp` (+134) | — | часть C ABI, которой нужны типы Lua-биндингов | ядро |

### `xrGame.cpp`: разделы (по маркерам в файле)

```
 254  helpers: поиск объекта, каст к сталкеру/скриптовой сущности
 369  staging: скриптовое управление, очередь действий, анимации, подход
 888  selection: выбор, подсветка, инспект
1105  постановка: здоровье, инвентарь, руки, реплики
1414  рот (jaw по амплитуде звука)
1513  замирание
1607  редактор трансформа (SdkEdit, SdkApplyTransform, масштаб, сервер)
2039  правка на ходу: зажим Alt, колесо, режимы, hold-кадр, диагностика
2995  панель редактора (ImGui, свет)
```

Рекомендация (следующий шаг, не сейчас): разнести по `src/xrGame/sdk/`
— `sdk_staging.cpp`, `sdk_edit.cpp`, `sdk_grab.cpp`, `sdk_npc.cpp`,
`sdk_panel.cpp` — с общим `sdk_internal.h` для `SdkFindObject`,
`SdkAsStalker`, `SdkEdit`. Механическая операция, но делать её надо на
зелёной сборке и одним коммитом, после того как подход/руки/правка
проверены: сейчас в этих разделах живая отладка.

## Правки чужих файлов движка

Группы по назначению. «Риск» — что сломается, если правку откатить или
слить с апстримом невнимательно.

### Встраивание в хост (без этого движок не живёт в окне Qt)

| Файл | Правка | Риск |
|---|---|---|
| `xrEngine/x_ray.cpp/.h` | `CApplication::Frame()` как отдельный кадр; `-sdk`; embedded без сплэша; `ExitRequested` | высокий: точка входа хоста |
| `xrEngine/device.cpp/.h` | `SetHostWindowHandle`/`IsEmbedded`; всегда активен; `UpdateViewports` с `Render()` в кадре без рендера; `PreCacheAbort`; счётчики `dwRenderedFrames/dwSkippedFrames`; `psSdkTrace` | высокий |
| `xrEngine/Device_Initialize.cpp`, `Device_mode.cpp`, `Device_destroy.cpp` | окно хоста: не трогать геометрию HWND Qt, не ставить fullscreen | средний |
| `xrEngine/defines.h`, `editor_base.*`, `CameraDefs.h` | `SdkMode`, состояние IDE, `cefSdk` | низкий |
| `xrEngine/IGame_Level.cpp` | `PreCacheAbort` перед `SpatialSpace.initialize` | низкий, но обязателен при смене уровня из хоста |
| `xrCore/xrDebug.*`, `Debug/StackTrace.cpp` | командная строка движка вместо процесса; загрузка dbghelp в хосте | средний: без этого падения без стека |
| `xrGame/Level.cpp` | `xrGameSdkFrame()` после обновления объектов; подсветка выбора | средний |
| `xrGame/ActorInput.cpp` | перехват колеса/мыши/команд для зажима | средний |
| `xrGame/HUDManager.cpp`, `HUDTarget.cpp` | подпись над целью в SDK при выключенном HUD | низкий |
| `Layers/xrRender_R2/r2.cpp`, `xrRender/DetailManager.cpp` | не раздавать задачи HOM/травы в кадре без рендера; `Wait` только по живой задаче | средний: гонка на рабочем потоке |
| `Include/xrRender/DrawUtils.h`, `xrRender/D3DUtils.*` | отладочные линии из SDK после рендера | низкий |

### Совместимость трёх игр в одном движке

| Файл | Правка |
|---|---|
| `xrGame/ui/UIHudStatesWnd.cpp`, `UIMainIngameWnd.cpp`, `UIZoneMap.cpp`, `ScriptXMLInit.cpp` | ТЧ: узлы XML, которых нет (`hud_states`, счётчик миникарты, `id` вкладок) |
| `xrGame/WeaponKnife.cpp` | ЗП: нож с шестью анимациями из десяти |
| `xrGame/ai/monsters/dog/dog.cpp` | ТЧ: у собаки нет части idle-циклов |
| `Layers/xrRenderPC_R4/r4_shaders.cpp`, `xrRender/ShaderResourceTraits.h` | ТЧ: макрос совместимости шейдеров; внятная ошибка компиляции |
| `Layers/xrRenderDX11/dx11ConstantBuffer.*`, `dx11ResourceManager_Resources.cpp`, `dx11StateUtils.cpp` | ложные ошибки на инициализации; состояние растеризатора |
| `xrServerEntities/object_factory_*`, `object_item_script.cpp`, `xrGame/alife_simulator_*.cpp` | проверки вместо тихого чтения через ноль при незарегистрированном clsid / секции |
| `xrCore/XML/XMLDocument.cpp` | висячие указатели корня после освобождения документа |
| `xrScriptEngine/script_profiler.cpp` | разделитель в отчёте профайлера |

Эти правки — кандидаты на отдельные PR в апстрим: они не про SDK, а про
корректность, и им место в OpenXRay.

### Вайрфрейм и отладочный рендер

`xrRender_R2/r2_R_render.cpp`, `xrRender/R_Backend.h`, `xrRender_console.*`,
`xrRenderDX11/StateManager/dx11StateManager.*`, `dx11R_Backend_Runtime.h`,
`xrRenderGL/glR_Backend_Runtime.h` — режим заливки на бэкенде для DX.
Самодостаточная группа, тоже годится в апстрим.

### Fun Mod (игровые вольности)

`xrGame/Actor.cpp/.h`, `Actor_Movement.cpp` (+345), `ActorCondition.cpp`,
`ActorCameras.cpp`, `CustomMonster.cpp` — разгон в воздухе, выносливость,
выглядывание, и т. д. Включается флагом `xrsdk_fun_mode`. Это отдельная
функциональность, и в `Actor_Movement.cpp` она большая; при разнесении
`xrGame.cpp` её стоит вынести в `sdk_fun.cpp` и оставить в родных файлах
только точки вызова.

### НПС под управлением

| Файл | Правка |
|---|---|
| `xrGame/ai/stalker/ai_stalker.cpp`, `CustomMonster.cpp` | `shedule_Update`: держимый молчит, **кроме** скриптового управления |
| `xrGame/script_binder.*`, `GameObject.h` | приостановка Lua-биндера (обратимая) вместо `clear_script_binder` |
| `xrGame/script_game_object_use.cpp`, `script_game_object_inventory_owner.cpp` | null-проверки `Kill`/`MakeItemActive` |

## Диагностика

Все строки `~ sdk ...` в логе движка (33 в `xrGame.cpp`, 3 в
`Actor_Movement.cpp`, 1 в `device.cpp`) идут через `SdkTrace(...)` и
включаются одной консольной переменной **`sdk_trace`** (0/1). Сейчас она
**1**: подход НПС, руки и правка неживых ещё в отладке. Когда они стабильны —
`sdk_trace 0` по умолчанию в `psSdkTrace` (`xrEngine/device.cpp`), сами
строки остаются: они уже дважды экономили день.

Хост: сторож фризов (`sdk/stallwatch.py`) — `Окна → Сторож фризов`, пишет
`stalls.log`.

## Мёртвое и убранное этой ревизией

- `.bak`-копии (18 файлов: `engine.sln.bak*`, `xrGame.cpp.bak`,
  `xrSdk.cpp.bak-threads`, `main.py.bak`, `staging_panel.py.bak*`, …) —
  перенесены в `sdk-python/_to_delete/bak/` с сохранением путей. После
  первого коммита их можно удалить: история будет в git.
- `staging_panel.py`: кнопки «Взять под управление», «Отпустить», «Забыть»
  и их методы — удалены, это делает выбор (ЛКМ/ПКМ). «Заморозить» скрыта, но
  оставлена: её состояние читается у движка.
- `timeline.py` в корне `sdk-python/` — старый кадровый рендер, живёт ради
  примера; настоящий таймлайн — `sdk/timeline.py`.

## Что не трогать без причины

- `device.h`: новые поля `CRenderDevice` — только в конец класса, и после
  любой правки этого файла — полная пересборка (Build Solution), не отдельные
  проекты. `Device` живёт в xrEngine.dll, читают её все модули по смещениям.

- Порядок в `xrsdk_start`/`xrsdk_stop` и ворота: любой `xrsdk_*`, кроме
  `push_*`, `ui_cursor_visible`, `frame_stats`, `alive`, `exit_requested`,
  обязан быть под `SdkGate`. Новую функцию без ворот — только если она читает
  атомарный снимок.
- `CAI_Stalker::bfAssignMovement` затирает тип пути; подход сталкера
  переключает его через `update(0)` в `xrGameNpcAction`. Не «чинить»
  движок ради этого: скрипты игры полагаются на текущее поведение.
- `Engine.stop()` снимает `_started` до вызова DLL — все обёртки это
  проверяют.
- Кадры движка идут в его потоке; в такте хоста (`_tick`, 8 мс) — только
  своё.

## Порядок действий

1. Закоммитить текущее дерево одним коммитом «SDK baseline» на ветке `funny`
   (git на этой машине медленный из-за размера дерева; `git add` по путям из
   `AUDIT.md`, не `git add -A`). Удалить `_to_delete/bak/`.
2. Стабилизировать подход/руки/правку неживых по логам (`sdk_trace 1`).
3. Разнести `xrGame.cpp` по `src/xrGame/sdk/*.cpp`; Fun Mod — в свой файл.
4. Правки совместимости и вайрфрейм — отдельными PR в апстрим, чтобы при
   следующем слиянии с OpenXRay они не конфликтовали.
5. `sdk_trace 0` по умолчанию.
