# tools/bench - стенды xrFrame (net1382)

Один запуск `xrFrame` проходит скрипт: уровень, места камеры, смена консольных команд, прогрев, замер, сверка картинки.
Скрипт - текст, строка = команда, `#` - комментарий:

| Команда | Что делает |
|---|---|
| `cam actor` | камера у актёра (старт уровня) |
| `cam x,y,z hpb h,p,b [fov F]` / `cam x,y,z look x,y,z` | камера в точке (углы в градусах), актёр уходит за камеру (онлайн-пузырь A-Life) |
| `cmd <команда>[; <команда>]` | консольные команды движка (`ng_pipeline 1`, `r__gpu_passes 1`, ...) |
| `warm N` / `wait S` | ждать N кадров / S секунд |
| `file S путь` | ждать, пока появится файл (его пишет движок, например `lw_shot`), но не дольше S секунд |
| `measure S метка` | S секунд замера; пишет `* bench: begin/end метка` и кадр по часам xrFrame (mean/p50/p95/max, мс) |
| `mark текст` | метка в лог (строки `r__step_compare` после неё попадут в отчёт) |
| `pair [кадров]` | `r__step_pair all` и ждёт (по умолчанию 150 кадров); сравнение само пишет в лог |
| `shot файл.png` | снимок |
| `quit` | выход (код 0); без него скрипт кончается тем же |

Запуск: `xrFrame.exe -cop -rng -frame_diag --level zaton --bench tools\bench\ng3b.bench` (Mixed: нужны `-frame_diag`
и замеры GPU), затем `python tools\bench\bench_report.py <лог>` - таблица `frame.census gpu/rphase` по меткам и
итог «rp_lights DG против rp_lights + ng_clustered_light + ng_cluster_build».
Рендер: `-rng` (NG, D3D12), без него - DG. Остальные ключи уходят движку как есть.

**Одной командой (net1383):** `stand.bat <шаг>` из корня репозитория - `stand.bat ng3b` запускает `tools\bench\ng3b.bench`, пишет отчёт в `tools\bench\last_<шаг>.txt` и выводит его; `stand.bat` без аргументов - список шагов. Переменные: `STAND_GAME`, `STAND_CFG` (Mixed), `STAND_LEVEL` (zaton), `STAND_RENDER` (-rng), `STAND_MODE` (-cop). Остальные аргументы после шага уходят движку.

- `ng_combine.bench` (net1389): накопительное выключение motes/ssgi/ssr/probe/epi/fog/clouds, разность соседних замеров = вклад прохода. `stand.bat ng_combine`.
- `ng_spot.bench` (net1389): прожекторы без тени (`ng_light_stress_spot 1`) - сверка картинки DG/NG на 24 лампах (3 пары) и цена на 24/96. `stand.bat ng_spot`.
- `dg_spot.bench` (net1389): чистый DG, 3 пары на 24 прожекторах и 3 на 24 точечных - у кого пропадает свет в кадре А. `stand.bat dg_spot`.
- `dg_spot2.bench` (net1389): замер `rp_lights` GPU до и после каждой пары - гаснет ли свет DG после пары в обычных кадрах. `stand.bat dg_spot2`.
- `ng_shadow.bench` (net1394): цена затенённых прожекторов DG (8/24/64 с тенью против 8 без). `stand.bat ng_shadow`.


- `hang_base` (net1396): отладка зависания GPU на Припяти. `stand_hang.bat` - 5 прогонов подряд (контроль / `-dg_no_capture` / `-dg_no_probe` / `-dg_no_fp4` / всё выключено) с итогом в `last_hang.txt` и логами `hang_<вариант>.log`; один прогон: `stand_diag.bat hang_base [ключи]`. Ключи запуска (net1396): `-dg_no_capture`, `-dg_no_fp4`, `-dg_no_probe`.
- `ng_shadow_cache2` (net1397): кэш карт теней ламп (`ng_shadow_cache 2`), ABA выкл/вкл/выкл на Припяти (`set STAND_LEVEL=pripyat`); строка `ng shadow cache (active)` в логе.
- `ng_shadow_cache_pair` (net1398): сверка картинки кэша статического слоя теней ламп - пары кадров на Припяти, кадр Б берёт слой из кэша (`ng_shadow_cache 3`). `stand.bat ng_shadow_cache_pair`.
- `stand_tests.bat` (net1405, в корне): все тесты одной командой - `xrTests.exe` (ищется в `bin\x64\Mixed`, `Release`, `Debug` или `STAND_CFG`), ворота `gates.py` и `sdk_abi_gate.py` (+ luacheck, если есть), `sdk-python\selfcheck.py` и `unittest` из `sdk-python\tests` (Python из `sdk-python\venv`, иначе `py -3`). Части: `stand_tests.bat cpp [ключи doctest]`, `py`, `checks`. Сводка - `tools\bench\last_tests.txt`, код возврата - число упавших шагов.

- `ui_screens` (net1439): стенд интерфейса. `stand_ui.bat` из корня - копирует `res\gamedata\ui` в игру, запускает `xrFrame --hud` по `ui_screens.bench` (каждый экран из `screens.ltx`: открыть командой `ui_screen <имя>`, 30 кадров, перечень `ui_screens`, снимок `ui_<имя>.png`, закрыть; главное меню - настоящим путём `main_menu on`; в конце `ui_reload`), затем `ui_check.py` читает лог: описания приняты, экран показан открытым, ошибок `! [ui]` и `! [js]` на его отрезке нет, после `ui_reload` открыты только экраны без ввода, все экраны из описаний проверены. Отчёт - `tools\bench\last_ui_screens.txt`, код возврата 0/1/2. Новый экран в `screens.ltx` без строки в `ui_screens.bench` - провал «не проверены».
