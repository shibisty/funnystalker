# Оптимизация рендера: библиотеки и быстрые пути (O-этап)

Статус: план (net1108), код не менялся. Связан с `architecture_plan.md` (A3, H), `gpu_driven_plan.md` (GD0-GD5), `virtual_geometry`/VG0-VG8, `dg_plan.md` §3.18 (mesh shaders M0-M4) и §3.19 (VRS, async compute, wave/FP16), `threads_plan.md` (T3-T6), `libs_plan.md`. Правило: ничего не делаем отдельно от этих шагов, каждый пункт O либо входит в уже запланированный шаг, либо стоит прямо после него.

## 1. Что подтверждено в коде и Diligent

- Diligent 2.5.6 (Externals): есть `COMMAND_QUEUE_TYPE_COMPUTE/TRANSFER/GRAPHICS`, несколько immediate-контекстов на D3D12 (async compute возможен), признак `MeshShaders` в `DeviceFeatures`. В `src` mesh shaders не используются, async compute тоже (всё идёт в одном графическом контексте).
- Сортировки в рендере (std::sort/stable_sort): `r__dsgraph_build.cpp:950` (lstRenderables), `HOM.cpp:200`, `LightTrack.cpp:561`, `Light_Package.cpp:35-37`, `light_gi.cpp:63`, `DetailManager_CACHE.cpp:244`.
- Аллокатор: mimalloc уже подключён (xrMemory: по умолчанию mimalloc, `-sysalloc`, `-mem_check`). Tracy есть (CPU-зоны), GPU-зон нет. SIMD: в Externals есть только sse2neon; Highway нет. ozz уже используется (анимация).
- Замеры (Затон, RTX 2070 Max-Q): CPU `rp_gbuffer` ~1 мс после GD; GPU: cb_ao (GTAO) ~3.3, облака 3.0, туман 1.7, TAA/DLSS ~1.8, bloom 1.0, rp_sun 3.9, rp_lights 2.4 мс. Физика и анимация ~2% кадра. Всплески Lua/AI до ~10.8 мс в `move` - это не рендер.

Вывод: CPU рендера уже узкое место не главное (после GD). Основной выигрыш сейчас на GPU (полноэкранные проходы, перекрытие по очередям) и в сборке кадра при тяжёлых сценах (сортировки, аллокации, светотени).

## 2. Карта: модуль -> техника/библиотека -> выигрыш -> шаг архитектуры

| Модуль | Техника / библиотека | Ожидаемый выигрыш | Привязка |
|---|---|---|---|
| GI (`dg_gi`: capture/light/probes/spec) | Async compute: G4 (`cs_gi_light`, `cs_gi_aclear`, зонды G5) на compute-очереди, параллельно с shadow/G-buffer | перекрытие 1-2 мс GI с графикой, GI почти бесплатен по времени кадра | H + §3.19; делать вместе с G7 |
| GTAO (cb_ao, ~3.3 мс) | Async compute + wave-операции в блюре, FP16 (min16float), полуразрешение + апсэмпл | -1..-2 мс | §3.19, уже в плане wave/FP16 |
| Облака 3.0, туман 1.7 | Async compute (независимы от G-buffer после shadow), временное накопление на 1/4-1/16 пикселей | -1..-2 мс | §3.19 |
| Bloom 1.0 | FidelityFX SPD (один проход пирамиды вместо цепочки), FP16 | -0.3..-0.5 мс | libs_plan (FFX SPD) |
| rp_sun 3.9, rp_lights 2.4 | GD5 (GPU-тени), VRS по контуру/дальним, отсечение по Hi-Z, кэш статических теней | -1..-2 мс | GD5 + §3.19 VRS |
| Геометрия (G-buffer, тени) | VG7 mesh backend `dg_vg_mesh`: task+mesh shaders, кластерное отсечение; M0-M4 | -геометрия на тяжёлых сценах; зависит от VG | VG6-VG7, §3.18 |
| Отсечение/Hi-Z | Уже GD3/GD4; добавить двухпроходный Hi-Z (прошлый кадр + дополнение) | меньше overdraw | GD4 |
| dsgraph (`r__dsgraph_build`, сортировки) | Параллельный radix-sort по ключу (FidelityFX Parallel Sort на GPU или ska_sort/radix на CPU); `ankerl::unordered_dense` вместо std::map/unordered_map в горячих местах; mimalloc | -0.1..-0.4 мс CPU, меньше фрагментации | T4 (снимок рендера), после GD сортировка частично уходит на GPU |
| HOM, LightTrack, Light_Package | Highway/SIMD для растеризации HOM и батч-проверок; параллельный `ParallelFor` | малый | T3-T6 |
| Детали/трава (`DetailManager_CACHE`) | GD: GPU-деревья/трава (уже), убрать CPU-сортировку | CPU | GD5 |
| Скиннинг/пулы поз | ozz batch (T3), compute-скиннинг | -CPU при толпах | T3 |
| Ресурсы/шейдеры | zstd для кэша шейдеров и текстур, xxHash для ключей, DirectStorage (после замера) | меньше загрузка и фризы подгрузки | libs_plan, §3.19 |
| Память | mimalloc уже глобально; осталось: arena-аллокаторы кадра для dsgraph | меньше стоимость malloc в кадре | A3.5, libs_plan |
| Профилирование | Tracy GPU-зоны на очередях, FFX Breadcrumbs | видно перекрытие и зависания | до всех пунктов |
| Апскейл | FSR 3.1 как запасной путь рядом с DLSS | не оптимизация, а запас для не-RTX | libs_plan |
| RT (G9) | SER/OMM только при RT | позже | §3.19 |
| Work Graphs | слишком рано | не делаем | §3.19 |

Примечание (net1111): D3D11 снимается (`architecture_plan.md` H), все пункты O делаются под D3D12 и Vulkan; пути для D3D11 и проверки паритета с ним не нужны. Async compute (O2) переносим и на Vulkan (вторая очередь compute) тем же интерфейсом Diligent.

## 3. Порядок (чтобы не делать дважды)

0. O0 - замер: `-frame_diag` на сценах уже снят пользователем; Tracy GPU-зоны на очередях добавляются вместе с O2 (нужны для видимости перекрытия).
1. O1 - дёшево и независимо от архитектуры (mimalloc уже есть; net1109 - ключи сортировки lstRenderables считаются один раз): xxHash/unordered_dense в горячих таблицах, замена сортировок dsgraph на radix, zstd для кэша шейдеров. Не зависит от VG/GD.
2. O2 - async compute (net1110: контекст очереди compute за `-dg_async` есть и проверен в игре; net1112: fence и самопроверка `-dg_async_test`; net1116: облака на очереди compute за `dg_async_clouds`; дальше туман, GTAO, GI со сдвигом на кадр; туман (`dg_fog_dispatch`) читает ближний каскад теней до rp_lights - окна перекрытия с графикой у него нет): сначала инфраструктура (второй контекст `COMMAND_QUEUE_TYPE_COMPUTE`, fence/барьеры между очередями, обёртка `GpuScope` на очередь), затем перенос GI, облаков, тумана, GTAO по одному с замером. Входит в H и §3.19, делается до G7, чтобы динамика GI сразу писалась под две очереди.
3. O3 - FP16/wave на существующих compute-проходах (GTAO, bloom через FFX SPD, свёртки GI), VRS для rp_sun/rp_lights.
4. O4 - mesh shaders: только вместе с VG7 (`dg_vg_mesh`) и шагами M0-M4. Отдельная ветка mesh shaders для обычной геометрии не делается: это вторая работа над тем же.
5. O5 - T3-T6 (позы, снимок рендера, параллельная сборка команд): остаются в threads_plan; O-этап только подставляет туда radix/SIMD/arena.
6. O6 - DirectStorage и SER/OMM: после замеров и после G9.

## 4. Риски и проверки

- Async compute на RTX 2070 Max-Q даёт выигрыш не всегда (общие SM): включать по cvar, мерить по каждому проходу, оставлять синхронный путь.
- Несколько контекстов в Diligent требуют явной синхронизации ресурсов и состояний; смешение с `NativeRasterGuard` и `InvalidateState()` в DG проверить на первом проходе.
- Mesh shaders: на устройстве проверить `MeshShaders` в caps (RTX 2070 - Turing, поддерживает), но ветка M идёт только после VG6.
- Всё включается cvar'ами, старый путь не удаляется до подтверждения замером.

## 5. Открытое

- Нужны свежие замеры O0 (три сцены) до решения по порядку O2/O3.
- Решить, ставить ли mimalloc через xrMemory или через замену CRT-аллокатора.
