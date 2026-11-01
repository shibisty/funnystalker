# Vulkan на уровне D3D12 (A3.5.4.5) — план (net1122)

Решение 31.10 (net1111): бэкенды D3D12 (основной), Vulkan, OpenGL (позже WebGL2); D3D11 снимается после этого шага. Vulkan - предпосылка снятия D3D11 (откат при отказе D3D12 идёт на Vulkan) и сборок Linux/WASM (`architecture_plan.md` G.2 п.2-3).

## 1. Что есть сейчас

- `Externals/DiligentCore` v2.5.6 урезан до `GraphicsEngine`, `GraphicsEngineD3DBase`, `D3D11`, `D3D12`; `ThirdParty` - только `DirectXShaderCompiler`, `GPUOpenShaderUtils`. **Нет** `GraphicsEngineVulkan`, `GraphicsEngineNextGenBase` в части Vk, Vulkan-Headers, volk, SPIRV-Headers/Tools, glslang (`XRAY.md`).
- `Externals/diligent-proj`: список исходников ведётся вручную (`diligent.vcxproj`, `CMakeLists.txt`), определения `*_SUPPORTED=0` кроме D3D11/D3D12.
- `-r_api vulkan` в `dg_diligent.cpp` (~259) - сообщение и `d3d12`.
- Шейдеры DG уже идут через DXC (`SHADER_COMPILER_DXC`, `sci.HLSLVersion` = SM 6.0/6.6/6.8). Diligent для Vulkan сам вызывает DXC с `-spirv` - HLSL менять не нужно, кроме мест ниже.
- Заранее общий с D3D12 код: очереди и контексты (`COMMAND_QUEUE_TYPE_*`, `-dg_async`), заборы `IFence`, отложенные контексты (`own_states`), `DrawIndexedIndirect`, bindless-массивы в сигнатуре.

## 2. Места, привязанные к D3D12 (нужны Vulkan-ветки или обход)

| Место | Что | Решение |
|---|---|---|
| `dg_diligent.cpp` ~520-680 | `GetEngineFactoryD3D12`, `EngineD3D12CreateInfo`, `d3d12_shader_model()`, `g_sm_max` | ветка `GetEngineFactoryVk`, `EngineVkCreateInfo`; `g_sm_max` из `IRenderDevice` Vk (вернуть 6.6 при DXC SPIR-V, 6.8 нельзя - см. ниже) |
| `dg_diligent.cpp` ~950 | `CreateSwapChainD3D12` | `CreateSwapChainVk`; окно SDL/Win32 через `NativeWindow` |
| `dg_pso.cpp` ~198-330 | `native_barrier`, `d3d12_state`, `ID3D12Resource` для собственного учёта переходов отложенных списков (net866) | на Vulkan - `IDeviceContextVk::TransitionImageLayout`/`BufferMemoryBarrier` либо отключить `own_states` (режим Diligent) и замерить; первый вариант проще |
| `dg_passes.cpp` ~1282, 1306, 1410 | `ITextureD3D12`, `IRenderDeviceD3D12` для DLSS | DLSS на Vulkan - NGX Vulkan (`NVSDK_NGX_VULKAN_*`), отдельный шаг V5; пока DLSS off |
| `dg_dlss.cpp` | NGX D3D12 | см. выше |
| `DG_GD_BINDLESS`/`DG_GD_TREE` (SM 6.8, `SV_StartInstanceLocation`) | DXC SPIR-V отдаёт `DrawIndex`/`BaseInstance` иначе | вариант через `SV_StartInstanceLocation` проверить; запасной - `gl_BaseInstance` через структуру инстанса (путь без bindless-индекса в старте инстанса) |
| `ExecuteIndirect`-имена в `dg_diligent.cpp` ~748 | только разбор DRED | пропуск на Vk |
| `dred_check`, слой отладки | D3D12-специфика | Vk: `VK_LAYER_KHRONOS_validation` (`-d3d_debug` -> валидация), `VK_EXT_device_fault` по возможности |
| `SHADER_COMPILE_FLAG_PACK_MATRIX_ROW_MAJOR` | матрицы | работает и на SPIR-V; проверить |

## 3. Шаги

**V0. Источники - сделано (net1123: клон v2.5.6 на ПК пользователя; DXC со SPIR-V - `VulkanSDK` в домашней папке, переименовать `dxcompiler.dll` в `spv_dxcompiler.dll` - имя, которое ищет Diligent для Vulkan).** Положить в `Externals/DiligentCore` из тега `v2.5.6` (коммит `b036337d`) без правок: `Graphics/GraphicsEngineVulkan` и `ThirdParty/{Vulkan-Headers,volk,SPIRV-Headers}` (при необходимости `SPIRV-Tools` - проверить по CMake `GraphicsEngineVulkan`/`ShaderTools`). Отдельно: рантайм DXC со SPIR-V (`ENABLE_SPIRV_CODEGEN`) - `dxcompiler.dll` из Windows SDK `-spirv` не умеет; берётся из Vulkan SDK (`Bin`) и кладётся рядом с `xrRender_DG.dll`. Обновить `XRAY.md`.
  Получение: пользователь кладёт каталоги из клона DiligentCore v2.5.6 с подмодулями; либо загрузка из GitHub, если сеть окружения разрешает.

**V1. Сборка - сделано (net1123), ждёт проверки сборки.** `diligent.vcxproj` и `CMakeLists.txt`: добавить исходники Vk (`GraphicsEngineVk/src/*.cpp`, `VULKAN_SUPPORTED=1`, `DILIGENT_USE_VOLK`, `VK_USE_PLATFORM_WIN32_KHR`), include volk/Vulkan-Headers/SPIRV-Headers. Цель - собирается и линкуется; в игре ничего не меняется. Проверка: сборка проекта `diligent`, `xrRender_DG`.

**V2. Устройство и swapchain - код написан (net1125), ждёт проверки.** `-r_api vulkan`: `GetEngineFactoryVk`, `EngineVkCreateInfo` (`EnableValidation` по `-d3d_debug`, `DynamicHeapSize`, `NumImmediateContexts` + `pImmediateContextInfo` для `-dg_async`: очереди Vk compute/graphics - те же `COMMAND_QUEUE_TYPE_*`), выбор адаптера по `-gpu`. Лог `* dg: Vulkan device ...`. Простейшая сцена (меню, фон) на экране. DLSS off, `g_sm_max` = 6.6.

**V3. Шейдеры - начато (net1127).** Прогон всех PSO из списка прогрева (net804) на Vk: ошибки DXC -spirv по группам (`register(..., spaceN)` -> наборы дескрипторов, `[[vk::binding]]`, `RWByteAddressBuffer`/`ResourceDescriptorHeap` не поддерживается - в DG используются массивы в сигнатуре, как проверено в net889/899, сделать то же для SPIR-V; `SV_StartInstanceLocation`; `globallycoherent`, `SV_ViewID`, `WaveActiveSum` - допустимы с `VK_KHR_shader_subgroup`, 1.3 есть). Счёт: сколько PSO собралось/не собралось, список с причинами в лог `-pso_report`.

**V4. Состояния и очереди.** Отложенные контексты на Vk без `own_states` (переходы Diligent); далее замер; `-dg_async`: проверить, что тест `-dg_async_test` и облака на очереди compute работают (в Vk пересечение очередей - `VK_SHARING_MODE_CONCURRENT` у Diligent включается флагом `ImmediateContextCreateInfo`/`QueueFamilyIndices`; проверить документацию 2.5.6). Динамические буферы второго контекста - как на D3D12.

**V5. DLSS/Streamline на Vulkan.** NGX Vulkan (`NVSDK_NGX_VULKAN_Init`, `VkImage` через `ITextureVk::GetVkImage`), требует расширений устройства из `NVSDK_NGX_VULKAN_RequiredExtensions`. После V4, отдельным шагом.

**V6. Паритет и снятие D3D11.** Прогон Затона с `-r_api vulkan`: картинка (RenderDoc с маркерами `rp_*`), `gpu: frame`, GI (`dg_gi`), облака, FP4, деревья GD, вода; потом - решение по R4 и удаление D3D11 (`architecture_plan.md` H).

## 4. Риски

- DXC `-spirv` из Vulkan SDK другой версии, чем собранный с Diligent (`DirectXShaderCompiler` в ThirdParty - только заголовки): поддерживаемые SM/атрибуты зависят от неё. Фиксировать версию в `XRAY.md`.
- SM 6.8 (`SV_StartInstanceLocation`) на SPIR-V: нужен запасной путь GD bindless.
- Драйверы Vulkan на Windows (NVIDIA/AMD/Intel) - разный набор расширений (mesh shader `VK_EXT_mesh_shader`, `VK_KHR_fragment_shading_rate`); использовать только по проверке.
- Объём: шаги V1-V3 - основная работа; V3 - число PSO (сотни).

## 5. Проверки (пользователь)

1. V1: сборка проектов `diligent`, `xrRender_DG` без ошибок.
2. V2: `-r_api vulkan -rdg` - окно создаётся, в логе имя GPU, версия Vulkan, число очередей.
3. V3: лог ошибок шейдеров (список), затем пустой.
4. V4/V6: `-dg_async -dg_async_test`, кадр на Затоне, сравнение с D3D12.

## 6. Открытое

- Откуда брать каталоги Vk и `dxcompiler.dll` с SPIR-V (V0) - решение пользователя.
- WebGPU не назван в решении 31.10.
- Судьба R4 (классический конвейер на D3D11).

## 7. Состояние

- net1159/1160 (01.11): замер без валидации - Vulkan 13–13,5 fps, D3D12 12–14 fps на той же сцене (оба в GPU, `pass_gi_light` 18–27 мс при включённом `dg_gi`); по проходам Vulkan не уступает (таблица в roadmap net1160). V3 по скорости - паритет; дальше V4 (`-dg_async`, метки `-frame_diag`, сбросы на стыках) и V5 (DLSS: на D3D12 6–9 мс).

- **net1155 (01.11): V3 - Затон рисуется на Vulkan.** Корни темноты: `InvalidateState` на Vulkan сбрасывает буфер команд (теперь на Vulkan не вызывается, net1147); трава по жёстким слотам t8/t9 роняла устройство (`VK_ERROR_DEVICE_LOST`, net1154); забор точки синхронизации - timeline (net1152); ошибки `vkQueueSubmit` теперь в логе (net1153, правка Diligent). Дальше: замер без `-d3d_debug`, остаток валидации (форматы GI/тумана, смещения копий), V4 (убрать сбросы на стыках, вернуть метки `-frame_diag` и `-dg_async`, `own_states`), 3DFluid/тесселяция через `[[vk::location]]`, классика `r3` под DXC.

- net1128–1139 (31.10–01.11): V3 - игра загружает Затон и рисует кадр на Vulkan (HUD, ImGui, RmlUi, проходы), сцена чёрная (слои заднего буфера, net1139). Сняты по дороге: `spv_dxcompiler.dll` по полному пути; 3DFluid (GS) и тесселяция (HS/DS) выключены на Vulkan (нужны `[[vk::location]]`); размер cbuffer кратен 16; таблица семантик D3D → location (Diligent `SPIRVShaderResources.cpp` + `dg_pso.cpp`); сэмплеры DYNAMIC; `DynamicHeapSize` 256 МБ; пулы запросов; метки времени и `GpuScope` выключены до V4; ImGui/RmlUi через DXC. Дальше: прогон без `-dg_async`, `s_smap` 2D_ARRAY, `smp_rtlinear`, форматы GI/тумана, `Flush` в конце кадра.

- net1127: V3 начат: DXC -> SPIR-V для шейдеров движка, ступень Vulkan SM 6.0, условные точки привязки (без регистров HLSL), кэш `_spv60`.

- net1125: V2 - `create_vulkan`, `CreateSwapChainVk`, копирование `spv_dxcompiler.dll`. Дальше V3 (шейдеры).

- net1123: V0, V1 написаны (51 исходник, `NO_GLSLANG=1`, `NO_HLSL=1` у Vk-файлов - без SPIRV-Tools-opt). Дальше V2 после зелёной сборки.

## 8. Потом: Metal (net1124)

После Vulkan и Linux. Что из этого плана переиспользуется: DXC → SPIR-V (V3), SPIRV-Cross (уже в `Externals`) для SPIR-V → MSL, заборы и очереди через интерфейс Diligent. Пути: `GraphicsEngineMetal` Diligent (в теге v2.5.6 есть, не взят) или MoltenVK как запасной. Оценить отдельно: argument buffers, mesh-шейдеры Metal 3, Metal RT, нет геометрических шейдеров. Подробно - `architecture_plan.md` H.3 п.11.
