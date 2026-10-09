# Diligent Engine (DiligentCore) в OpenXRay

Версия 2.5.6 (https://github.com/DiligentGraphics/DiligentCore, тег `v2.5.6`, коммит
`b036337d68be2353c9950a85929acf796b9a6d50`), лицензия Apache-2.0 (`License.txt`). Взяты (с одной правкой, ниже) только
модули для бэкенда D3D11 на Windows: `Primitives`, `Platforms/{interface,Basic,Win32}`, `Common`,
`Graphics/{GraphicsAccessories,GraphicsEngine,GraphicsEngineD3DBase,GraphicsEngineD3D11,ShaderTools}`,
`ThirdParty/{DirectXShaderCompiler,GPUOpenShaderUtils}` (заголовки DXC и контрольная сумма DXBC); из
`Graphics/GraphicsTools` и `Graphics/Archiver` — только `interface` (их заголовки включают `HashUtils.hpp` и
`GraphicsAccessories.hpp`). Подмодули
DiligentCore (glslang, SPIRV-*, Vulkan-Headers, volk, xxHash, googletest) не нужны и не взяты.

Сборка: `Externals/diligent-proj` (`diligent.vcxproj` для engine.sln, `CMakeLists.txt`, цель `xrDiligent`).
Определения как у сборки DiligentCore с `D3D11_SUPPORTED`: `PLATFORM_WIN32=1`, `D3D11_SUPPORTED=1`, остальные
`*_SUPPORTED=0` - те же должны стоять у кода, включающего заголовки Diligent (xrRender_DG). `ShaderTools`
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
