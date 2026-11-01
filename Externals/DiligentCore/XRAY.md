# Diligent Engine (DiligentCore) в OpenXRay

Версия 2.5.6 (https://github.com/DiligentGraphics/DiligentCore, тег `v2.5.6`, коммит
`b036337d68be2353c9950a85929acf796b9a6d50`), лицензия Apache-2.0 (`License.txt`). Взяты (с одной правкой, ниже) только
модули для бэкенда D3D11 на Windows: `Primitives`, `Platforms/{interface,Basic,Win32}`, `Common`,
`Graphics/{GraphicsAccessories,GraphicsEngine,GraphicsEngineD3DBase,GraphicsEngineD3D11,ShaderTools}`, с net852 — и
`Graphics/{GraphicsEngineD3D12,GraphicsEngineNextGenBase}` (бэкенд D3D12, `-r_api d3d12`; шейдеры GenerateMips собирает fxc -
`FxCompile` в diligent.vcxproj, `add_custom_command` в CMake; `USE_D3D12_LOADER=1`, `D3D12_H_HAS_MESH_SHADER=1`),
`ThirdParty/{DirectXShaderCompiler,GPUOpenShaderUtils}` (заголовки DXC и контрольная сумма DXBC); из
`Graphics/GraphicsTools` и `Graphics/Archiver` — только `interface` (их заголовки включают `HashUtils.hpp` и
`GraphicsAccessories.hpp`). Подмодули
DiligentCore (glslang, SPIRV-*, Vulkan-Headers, volk, xxHash, googletest) не нужны и не взяты.

Сборка: `Externals/diligent-proj` (`diligent.vcxproj` для engine.sln, `CMakeLists.txt`, цель `xrDiligent`).
Определения как у сборки DiligentCore с `D3D11_SUPPORTED`: `PLATFORM_WIN32=1`, `D3D11_SUPPORTED=1`, остальные
`*_SUPPORTED=0` (с net852 и `D3D12_SUPPORTED=1`) - те же должны стоять у кода, включающего заголовки Diligent (xrRender_DG). `ShaderTools`
без HLSL2GLSL и SPIR-V; `HLSLDefinitions_inc.fxh` сгенерирован заранее (`BuildTools/File2Include/script.py`) и
лежит в `diligent-proj/generated`. Каталоги `include` у `Common` и `GraphicsEngineD3D11` (в каждом свой
`pch.h`) — только исходникам своего модуля, как PRIVATE в CMake DiligentCore.

Используется: модуль нового рендера DG (`src/Layers/xrRenderPC_DG`, B4 фаза 2, doc/render_plan.md).

Обновление: заменить перечисленные каталоги из нового тега, сверить список исходников с CMakeLists модулей
(diligent.vcxproj, CMakeLists.txt), перегенерировать `HLSLDefinitions_inc.fxh`.

Правки (искать `XRAY (`; при обновлении проверить, не исправлено ли у Diligent, и перенести или убрать):

* **net424 — обёртка неизменяемой текстуры D3D11.** `TextureBaseD3D11` требовал начальные данные у
  `USAGE_IMMUTABLE` и при обёртке готовой текстуры (`CreateTexture1D/2D/3DFromD3DResource`), где данных нет и не
  нужно, — обёртка любой текстуры из файла (DirectXTex создаёт их `IMMUTABLE`) падала. У конструктора
  `TextureBaseD3D11` — параметр `IsNativeWrap` (по умолчанию `false`), конструкторы обёртки
  `Texture1D/2D/3D_D3D11` передают `true`, проверка при нём пропускается. Файлы: `GraphicsEngineD3D11/include/
  TextureBaseD3D11.hpp`, `GraphicsEngineD3D11/src/{TextureBaseD3D11,Texture1D_D3D11,Texture2D_D3D11,
  Texture3D_D3D11}.cpp`.
* **net807 — имена ресурсов не-идентификаторы (`$Globals`).** Загрузчик отражения шейдера
  (`D3DShaderResourceLoader.hpp`) отрезал от имени индекс массива через `Parsing::GetArrayIndex`, которая принимает
  только идентификатор HLSL; у неявного буфера констант `$Globals` (`$` - не символ идентификатора) имя выходило
  пустым, неявная сигнатура PSO отвергалась («Desc.Resources[N].Name must not be empty») - у шейдеров X-Ray почти
  все PSO. Пустое имя при непустом исходном - имя как есть, не массив. Файл: `GraphicsEngineD3DBase/include/
  D3DShaderResourceLoader.hpp`.
* **net811 — `IDeviceContextD3D11::ForgetCachedState(BlendFactors, StencilRef)`.** Движок (CBackend) ставит
  состояние в тот же контекст D3D11 напрямую; кэши контекста Diligent (`m_pPipelineState` с ранним выходом,
  `m_CommittedD3DShaders`, входной формат, топология, буферы) после этого врут, и `SetPipelineState` пропускает
  нужные вызовы. Метод сбрасывает только то, на что смотрит `SetPipelineState` (PSO, шейдеры, входной формат, топология; net812 - не
  `ClearStateCache()`: тот кончается `ResetRenderTargets()` с `OMSetRenderTargets(0, ...)`), без вызовов D3D11, и принимает коэффициенты смешивания/опорное значение трафарета, уже поставленные движком. Файлы:
  `GraphicsEngineD3D11/interface/DeviceContextD3D11.h`, `include/DeviceContextD3D11Impl.hpp`,
  `src/DeviceContextD3D11Impl.cpp`.
* **net814 - `ForgetCachedState` сбрасывает и кэш буферов вершин/индексов** (`m_CommittedD3D11VertexBuffers`,
  `m_bCommittedD3D11VBsUpToDate`, `m_CommittedD3D11IndexBuffer`, `m_bCommittedD3D11IBUpToDate`): движок ставит их
  тоже напрямую, следующий вызов рисования через Diligent должен поставить их заново.
* **net815 - вызов рисования без SRB.** Движок рисует через контекст Diligent (`r_pso_draw 4`), а ресурсы (SRV,
  константы, сэмплеры) ставит сам напрямую - SRB не привязан, `m_BindInfo.ResourceCaches[sign]` пуст, а
  `SetPipelineState` помечает сигнатуру устаревшей; `BindShaderResources` разыменовывал пустой кэш (нарушение
  доступа в `BindCacheResources`). Пустой кэш - сигнатура пропускается. Файл: `GraphicsEngineD3D11/src/
  DeviceContextD3D11Impl.cpp`.
* **net816 - `ForgetCachedState` забывает и ресурсы**: `m_BindInfo = {}` (SRB прошлого вызова не привязывается к вызову
  без `CommitShaderResources`) и `m_CommittedRes.Clear()` (движок ставит SRV/CB/сэмплеры напрямую - кэш Diligent о
  них врёт). Без вызовов D3D11.
* **net819 - обёртка родного куба - куб.** `Texture2D_D3D11` при обёртке готовой текстуры D3D11 ставил тип
  `TEX_2D_ARRAY` и при `D3D11_RESOURCE_MISC_TEXTURECUBE` - вид-куб на такую обёртку отвергался («Incorrect texture
  type for Texture 2D Array view»). С флагом куба - `TEX_CUBE` / `TEX_CUBE_ARRAY`. Файл: `GraphicsEngineD3D11/src/
  Texture2D_D3D11.cpp`.
* **net824 - `ForgetRenderTargets()` и `SetRenderTargetsKeepViewport(n, RTV[], DSV)`** у `IDeviceContextD3D11`.
  Движок ставит цели и через контекст Diligent (`CBackend::ApplyRTandZB` при `r_pso_draw 7`), и напрямую (цепочка
  обмена, проходы мимо реестра). `ForgetRenderTargets` - только кэш (`TDeviceContextBase::ResetRenderTargets()`, без
  `OMSetRenderTargets(0, ...)` переопределения D3D11). `SetRenderTargetsKeepViewport` - кэш забыть, цели как у
  `SetRenderTargets` (без переходов состояний) и `CommitRenderTargets()`, но без `SetViewports(1, nullptr, ...)`:
  обычный `SetRenderTargetsExt` сбрасывает область вывода на всю цель, а у движка она своя. Файлы:
  `GraphicsEngineD3D11/interface/DeviceContextD3D11.h`, `include/DeviceContextD3D11Impl.hpp`,
  `src/DeviceContextD3D11Impl.cpp`.
* **net827 - `ISwapChainD3D11::GetLastPresentResult()`.** `ISwapChain::Present()` ничего не возвращает, а движку нужен
  результат `IDXGISwapChain::Present` (`DXGI_STATUS_OCCLUDED` - не рисовать, `DXGI_ERROR_DEVICE_REMOVED`). Цепочка
  хранит HRESULT последнего показа. Файлы: `GraphicsEngineD3D11/interface/SwapChainD3D11.h`,
  `include/SwapChainD3D11Impl.hpp`, `src/SwapChainD3D11Impl.cpp`.
* **net834 - `ForgetCachedState` заставляет `SetPipelineState` поставить шейдеры всех стадий.** После сброса кэша
  `m_CommittedD3DShaders` пусты, и стадия без шейдера в PSO (GS/HS/DS = null) не ставилась (`null == null`) - в
  родном контексте оставался чужой геометрический/тесселяционный шейдер (с net833 движок шейдеры сам не ставит).
  Флаг `m_bForceCommitShaders`: после `ForgetCachedState` - `XXSetShader` всех стадий, сбрасывается после коммита.
  Файлы: `include/DeviceContextD3D11Impl.hpp`, `src/DeviceContextD3D11Impl.cpp`.
* **net856 — DXC: HLSL 2018.** `DXCompiler::Compile` добавляет `-HV 2018`: шейдеры X-Ray написаны под fxc (векторное
  условие тернарного оператора, переменная цикла после цикла, переопределение имени в соседней области); DXC по
  умолчанию берёт HLSL 2021 и отвергает их (проба `-dg_dxc_check`, net856: 42 из 200). Файл:
  `Graphics/ShaderTools/src/DXCompiler.cpp`. Убрать, когда шейдеры переведут на HLSL 2021.
* **net859 — DXIL: имя `$Globals`.** Переназначение регистров DXIL (`PatchResourceDeclaration`) разбирает текст
  дизассемблера: имя ресурса принималось только из букв/цифр/`_`, а тип буфера констант - только без кавычек. Буфер
  глобальных переменных HLSL `$Globals` (в дизассемблере `%"$Globals"*`, `!"$Globals"`) пропускался, и
  `PatchCreateHandle` падал: "Index record for resource class 2 and range ID 0 is not found" (D3D12 + `-dg_dxc`,
  91 PSO). Теперь `$` в имени и кавычки у типа допустимы. Файл: `Graphics/ShaderTools/src/DXCompiler.cpp`.
* **net867 — максимум модели шейдеров D3D12 6.8/6.9.** `RenderDeviceD3D12Impl` спрашивал `D3D12_FEATURE_SHADER_MODEL`
  начиная с 6.7 - у устройства 6.8 Diligent видел 6.7 и урезал запрошенную модель. Добавлены 0x69 и 0x68. Файл:
  `Graphics/GraphicsEngineD3D12/src/RenderDeviceD3D12Impl.cpp`.

## net1123 (A3.5.4.5, V1): Vulkan

Из тега v2.5.6 без изменений: `Graphics/GraphicsEngineVulkan`; `ThirdParty/Vulkan-Headers` (include), `ThirdParty/volk` (volk.h/volk.c/CMake), `ThirdParty/SPIRV-Headers` (include), `ThirdParty/SPIRV-Cross` (исходники и заголовки ядра, cpp для сборки: spirv_cross, spirv_parser, spirv_cross_parsed_ir, spirv_cfg). Не взяты: glslang, SPIRV-Tools (сборка с `DILIGENT_NO_GLSLANG=1`, `DILIGENT_NO_HLSL=1`). Во время работы Vulkan нужен `spv_dxcompiler.dll` (DXC со SPIR-V, из Vulkan SDK).
