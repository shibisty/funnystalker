# Опись прямого D3D11 в рендере (A3.5.0)

Генерируется `tools/deps/rhi_inventory.py` (net790). Считаются вхождения без комментариев; GL и Null не входят.
Колонки: `device` — создание через `HW.pDevice`, `context` — вызовы контекста D3D11 (рисование, копии, привязки),
`types` — типы `ID3D…`, `consts` — `D3D11_*`/`D3D_*`, `dxgi` — DXGI, `dg` — уже через Diligent (обёртки `dg::`).

Цель A3.5 — своё устройство Diligent (D3D12/Vulkan): `device` и `context` уходят за слой ресурсов и `CBackend`
(кэш PSO по набору состояний), `types`/`consts` — за типы слоя.

## Итого

| файлов | device | context | types | consts | dxgi | dg |
|---|---|---|---|---|---|---|
| 91 | 58 | 240 | 259 | 1170 | 281 | 1297 |

## По каталогам

| каталог | файлов | device | context | types | consts | dxgi | dg |
|---|---|---|---|---|---|---|---|
| `Layers/xrRenderDX11` | 25 | 21 | 117 | 89 | 861 | 139 | 146 |
| `Layers/xrRender` | 25 | 27 | 55 | 25 | 75 | 28 | 34 |
| `Layers/xrRenderDX11/StateManager` | 8 | 3 | 29 | 3 | 59 | 0 | 0 |
| `Layers/xrRenderPC_DG` | 13 | 0 | 28 | 91 | 94 | 92 | 1073 |
| `Layers/xrRender_R2` | 7 | 7 | 7 | 0 | 20 | 4 | 7 |
| `Layers/xrRenderPC_R4` | 8 | 0 | 3 | 51 | 32 | 4 | 37 |
| `Layers/xrRenderDX11/3DFluid` | 5 | 0 | 1 | 0 | 29 | 14 | 0 |

## Файлы с прямыми вызовами устройства и контекста (по убыванию)

| файл | device | context | types | consts |
|---|---|---|---|---|
| `Layers/xrRenderDX11/dx11R_Backend_Runtime.h` | 4 | 74 | 2 | 26 |
| `Layers/xrRender/FSkinned.cpp` | 0 | 25 | 0 | 0 |
| `Layers/xrRenderPC_DG/dg_passes.cpp` | 0 | 17 | 2 | 6 |
| `Layers/xrRenderDX11/StateManager/dx11ShaderResourceStateCache.cpp` | 0 | 15 | 0 | 0 |
| `Layers/xrRenderDX11/dx11ResourceCreate.h` | 14 | 0 | 1 | 48 |
| `Layers/xrRenderDX11/dx11BufferUtils.cpp` | 1 | 12 | 0 | 20 |
| `Layers/xrRender/D3DXRenderBase.cpp` | 8 | 4 | 0 | 8 |
| `Layers/xrRenderDX11/StateManager/dx11SamplerStateCache.cpp` | 0 | 12 | 0 | 21 |
| `Layers/xrRender/SH_Texture.cpp` | 10 | 0 | 0 | 0 |
| `Layers/xrRenderDX11/dx11BindTable.h` | 0 | 9 | 0 | 11 |
| `Layers/xrRenderPC_DG/dg_pso.cpp` | 0 | 9 | 15 | 36 |
| `Layers/xrRender/dxImGuiRender.cpp` | 0 | 8 | 0 | 1 |
| `Layers/xrRenderDX11/dx11ConstantBuffer.cpp` | 0 | 8 | 3 | 5 |
| `Layers/xrRender/tss_def.cpp` | 5 | 0 | 3 | 26 |
| `Layers/xrRenderDX11/dx11r_screenshot.cpp` | 0 | 5 | 0 | 11 |
| `Layers/xrRender/FTreeVisual.cpp` | 0 | 4 | 0 | 0 |
| `Layers/xrRender/FVisual.cpp` | 0 | 4 | 0 | 0 |
| `Layers/xrRender/QueryHelper.h` | 1 | 3 | 0 | 6 |
| `Layers/xrRender/R_Backend.h` | 0 | 4 | 4 | 3 |
| `Layers/xrRenderDX11/dx11r_constants_cache.cpp` | 0 | 4 | 0 | 0 |
| `Layers/xrRenderDX11/dx11SH_Texture.cpp` | 0 | 4 | 0 | 21 |
| `Layers/xrRender_R2/r2_rendertarget_enable_scissor.cpp` | 4 | 0 | 0 | 0 |
| `Layers/xrRender/dxEnvironmentRender.cpp` | 3 | 0 | 0 | 0 |
| `Layers/xrRender/R_Backend_Runtime.cpp` | 0 | 3 | 1 | 1 |
| `Layers/xrRenderDX11/StateManager/dx11StateCache.cpp` | 3 | 0 | 3 | 17 |
| `Layers/xrRenderPC_R4/r4_rendertarget_phase_hdao.cpp` | 0 | 3 | 0 | 0 |
| `Layers/xrRender_R2/r2_rendertarget_phase_accumulator.cpp` | 0 | 3 | 0 | 0 |
| `Layers/xrRender_R2/r3_rendertarget_accum_spot.cpp` | 3 | 0 | 0 | 0 |
| `Layers/xrRenderDX11/dx11SH_RT.cpp` | 1 | 1 | 0 | 26 |
| `Layers/xrRenderDX11/StateManager/dx11StateManager.cpp` | 0 | 2 | 0 | 7 |
| `Layers/xrRender_R2/r2_rendertarget_phase_smap_S.cpp` | 0 | 2 | 0 | 1 |
| `Layers/xrRender_R2/r2_R_render.cpp` | 0 | 2 | 0 | 9 |
| `Layers/xrRenderDX11/dx11HW.cpp` | 1 | 0 | 11 | 38 |
| `Layers/xrRenderDX11/3DFluid/dx113DFluidManager.cpp` | 0 | 1 | 0 | 10 |
| `Layers/xrRenderPC_DG/dg_diligent.cpp` | 0 | 1 | 14 | 16 |
| `Layers/xrRenderPC_DG/dg_imgui.cpp` | 0 | 1 | 0 | 1 |
