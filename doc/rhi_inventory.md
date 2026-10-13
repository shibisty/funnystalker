# Опись прямого D3D11 в рендере (A3.5.0)

Генерируется `tools/deps/rhi_inventory.py` (net790). Считаются вхождения без комментариев; GL и Null не входят.
Колонки: `device` — создание через `HW.pDevice`, `context` — вызовы контекста D3D11 (рисование, копии, привязки),
`types` — типы `ID3D…`, `consts` — `D3D11_*`/`D3D_*`, `dxgi` — DXGI, `dg` — уже через Diligent (обёртки `dg::`).

Цель A3.5 — своё устройство Diligent (D3D12/Vulkan): `device` и `context` уходят за слой ресурсов и `CBackend`
(кэш PSO по набору состояний), `types`/`consts` — за типы слоя.

## Итого

| файлов | device | context | types | consts | dxgi | dg |
|---|---|---|---|---|---|---|
| 92 | 58 | 196 | 661 | 1087 | 233 | 490 |

## По каталогам

| каталог | файлов | device | context | types | consts | dxgi | dg |
|---|---|---|---|---|---|---|---|
| `Layers/xrRenderDX11` | 22 | 21 | 91 | 170 | 839 | 129 | 31 |
| `Layers/xrRender` | 30 | 27 | 52 | 158 | 73 | 28 | 7 |
| `Layers/xrRender_R2` | 7 | 7 | 13 | 13 | 20 | 4 | 6 |
| `Layers/xrRenderDX11/StateManager` | 10 | 3 | 16 | 57 | 53 | 0 | 0 |
| `Layers/xrRenderPC_DG` | 10 | 0 | 17 | 178 | 39 | 54 | 409 |
| `Layers/xrRenderPC_R4` | 8 | 0 | 6 | 69 | 34 | 4 | 37 |
| `Layers/xrRenderDX11/3DFluid` | 5 | 0 | 1 | 16 | 29 | 14 | 0 |

## Файлы с прямыми вызовами устройства и контекста (по убыванию)

| файл | device | context | types | consts |
|---|---|---|---|---|
| `Layers/xrRenderDX11/dx11R_Backend_Runtime.h` | 4 | 56 | 27 | 26 |
| `Layers/xrRender/FSkinned.cpp` | 0 | 25 | 0 | 0 |
| `Layers/xrRenderPC_DG/dg_passes.cpp` | 0 | 17 | 21 | 6 |
| `Layers/xrRenderDX11/dx11ResourceCreate.h` | 14 | 0 | 32 | 48 |
| `Layers/xrRender/D3DXRenderBase.cpp` | 8 | 4 | 4 | 7 |
| `Layers/xrRender/SH_Texture.cpp` | 10 | 0 | 12 | 0 |
| `Layers/xrRender_R2/r2_R_render.cpp` | 0 | 10 | 10 | 9 |
| `Layers/xrRenderDX11/dx11BufferUtils.cpp` | 1 | 8 | 3 | 22 |
| `Layers/xrRenderDX11/StateManager/dx11ShaderResourceStateCache.cpp` | 0 | 9 | 6 | 0 |
| `Layers/xrRender/dxImGuiRender.cpp` | 0 | 8 | 0 | 1 |
| `Layers/xrRenderDX11/dx11r_screenshot.cpp` | 0 | 8 | 3 | 2 |
| `Layers/xrRenderDX11/dx11SH_Texture.cpp` | 0 | 8 | 16 | 37 |
| `Layers/xrRenderDX11/dx11ConstantBuffer.cpp` | 0 | 6 | 3 | 5 |
| `Layers/xrRenderDX11/StateManager/dx11SamplerStateCache.cpp` | 0 | 6 | 7 | 15 |
| `Layers/xrRenderPC_R4/r4_rendertarget_phase_hdao.cpp` | 0 | 6 | 2 | 0 |
| `Layers/xrRender/tss_def.cpp` | 5 | 0 | 3 | 26 |
| `Layers/xrRender/FTreeVisual.cpp` | 0 | 4 | 0 | 0 |
| `Layers/xrRender/FVisual.cpp` | 0 | 4 | 0 | 0 |
| `Layers/xrRender/QueryHelper.h` | 1 | 3 | 10 | 5 |
| `Layers/xrRenderDX11/dx11r_constants_cache.cpp` | 0 | 4 | 0 | 0 |
| `Layers/xrRender_R2/r2_rendertarget_enable_scissor.cpp` | 4 | 0 | 0 | 0 |
| `Layers/xrRender/dxEnvironmentRender.cpp` | 3 | 0 | 0 | 0 |
| `Layers/xrRenderDX11/StateManager/dx11StateCache.cpp` | 3 | 0 | 15 | 17 |
| `Layers/xrRender_R2/r3_rendertarget_accum_spot.cpp` | 3 | 0 | 0 | 0 |
| `Layers/xrRender/R_Backend.h` | 0 | 2 | 31 | 3 |
| `Layers/xrRender/R_Backend_Runtime.cpp` | 0 | 2 | 7 | 1 |
| `Layers/xrRenderDX11/dx11SH_RT.cpp` | 1 | 1 | 1 | 26 |
| `Layers/xrRender_R2/r2_rendertarget_phase_accumulator.cpp` | 0 | 2 | 0 | 0 |
| `Layers/xrRenderDX11/dx11HW.cpp` | 1 | 0 | 6 | 36 |
| `Layers/xrRenderDX11/3DFluid/dx113DFluidManager.cpp` | 0 | 1 | 7 | 10 |
| `Layers/xrRenderDX11/StateManager/dx11StateManager.cpp` | 0 | 1 | 3 | 7 |
| `Layers/xrRender_R2/r2_rendertarget_phase_smap_S.cpp` | 0 | 1 | 0 | 1 |
