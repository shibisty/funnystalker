# Dependency map (src/)

Files scanned: 3954. Layers (top→bottom): tools → entry → game → services → framework → core → subsystems → platform → externals

**Upward dependencies: 0 project pairs, 0 include lines, 0 distinct file→project pairs.**

## Projects

| project | layer | files | depends on (down) | same layer | UPWARD (violations) |
|---|---|---:|---|---|---|
| Apps/xrSdk | tools | 4 | Core/xrCore(3), Engine/xrEngine(6), Engine/xrEngine/api(2), Game/xrGame(1) |  |  |
| Tests/xrTests | tools | 60 | Apps/xrPreview(3), Core/xrCore(37), Engine/Physics/xrPhysics(4), Engine/Render/xrRender(6), Engine/Render/xrRenderNull(1), Engine/Sound/xrSound(9), Engine/UI/xrUI(1), Engine/xrEngine(34), Engine/xrEngine/api(2), Externals(3), Game/xrAICore(21), Game/xrGame(19) | Tools/xrAssets(7) |  |
| Tools | tools | 1 |  |  |  |
| Tools/xrAssets | tools | 33 | Core/xrCore(8), Externals(4) |  |  |
| Tools/xrAssetsBuild | tools | 1 |  | Tools/xrAssets(12) |  |
| Tools/xrCompress | tools | 5 | Core/xrCore(2) |  |  |
| Tools/xrLC_Light | tools | 1 | Core/xrCore(1) |  |  |
| Apps/xrFrame | entry | 3 | Core/xrCore(3), Engine/xrEngine(7), Engine/xrEngine/api(4), Game/xrGame(1) |  |  |
| Apps/xrPreview | entry | 6 |  |  |  |
| Apps/xrServer | entry | 3 | Core/xrCore(3), Engine/xrEngine(3), Engine/xrEngine/api(2), Game/xrGame(1) |  |  |
| Apps/xr_3da | entry | 4 | Core/xrCore(3), Engine/xrEngine(3), Engine/xrEngine/api(2), Game/xrGame(1) |  |  |
| Game/xrGame | game | 2377 | Core/xrCore(497), Engine/Physics/xrPhysics(254), Engine/UI/xrUI(391), Engine/xrEngine(627), Engine/xrEngine/api(338), Game/xrAICore(304) |  |  |
| Game/xrAICore | services | 97 | Core/xrCore(35), Engine/xrEngine(11) |  |  |
| Engine/Physics/xrPhysics | framework | 108 | Core/xrCore(64), Engine/xrEngine(42), Engine/xrEngine/api(12) |  |  |
| Engine/Render/xrRender | framework | 435 | Core/xrCore(144), Engine/xrEngine(19), Engine/xrEngine/api(67), Externals(2) |  |  |
| Engine/Render/xrRenderNull | framework | 5 | Core/xrCore(9), Engine/xrEngine(2), Engine/xrEngine/api(25) |  |  |
| Engine/Sound/xrSound | framework | 55 | Core/xrCore(17), Engine/xrEngine(4), Engine/xrEngine/api(12), Externals(1) |  |  |
| Engine/UI/xrUI | framework | 125 | Core/xrCore(43), Engine/xrEngine(35), Engine/xrEngine/api(13) |  |  |
| Engine/xrEngine | core | 243 | Core/xrCore(183), Engine/xrEngine/api(80), Externals(5) |  |  |
| Engine/xrEngine/api | subsystems | 67 | Core/xrCore(49) |  |  |
| Core/xrCore | platform | 306 | Externals(6) |  |  |
| Externals | externals | 0 |  |  |  |
| Engine/Render/xrRenderNG | UNASSIGNED | 9 |  |  |  |
| Engine/xrCompute | UNASSIGNED | 6 |  |  |  |

## Upward dependencies (lower layer → higher layer)

Each is a debt item for the layering work. Examples are `file:line: include`.

## Unassigned projects (add to LAYERS)

Engine/Render/xrRenderNG, Engine/xrCompute

## Ambiguous bare includes (not counted): 189

- Engine/Render/xrRender/Blender.cpp:5: `stdafx.h`
- Engine/Render/xrRender/Blender_Recorder.cpp:5: `stdafx.h`
- Engine/Render/xrRender/Blender_Recorder_R2.cpp:1: `stdafx.h`
- Engine/Render/xrRender/Blender_Recorder_StandartBinding.cpp:1: `stdafx.h`
- Engine/Render/xrRender/ColorMapManager.cpp:1: `stdafx.h`
- Engine/Render/xrRender/D3DUtils.cpp:1: `stdafx.h`
- Engine/Render/xrRender/D3DXRenderBase.cpp:1: `stdafx.h`
- Engine/Render/xrRender/DetailManager.cpp:5: `stdafx.h`
- Engine/Render/xrRender/DetailManager_CACHE.cpp:1: `stdafx.h`
- Engine/Render/xrRender/DetailManager_Decompress.cpp:1: `stdafx.h`
- Engine/Render/xrRender/DetailManager_soft.cpp:1: `stdafx.h`
- Engine/Render/xrRender/DetailManager_VS.cpp:1: `stdafx.h`
- Engine/Render/xrRender/DetailModel.cpp:1: `stdafx.h`
- Engine/Render/xrRender/du_box.cpp:2: `stdafx.h`
- Engine/Render/xrRender/du_cone.cpp:2: `stdafx.h`
- Engine/Render/xrRender/du_cylinder.cpp:2: `stdafx.h`
- Engine/Render/xrRender/du_sphere.cpp:2: `stdafx.h`
- Engine/Render/xrRender/du_sphere_part.cpp:2: `stdafx.h`
- Engine/Render/xrRender/dxDebugRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxEnvironmentRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxFontRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxImGuiRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxLensFlareRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxObjectSpaceRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxParticleCustom.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxRainRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxRenderFactory.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxStatGraphRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxThunderboltDescRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxThunderboltRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxUIRender.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxUISequenceVideoItem.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxUIShader.cpp:1: `stdafx.h`
- Engine/Render/xrRender/dxWallMarkArray.cpp:1: `stdafx.h`
- Engine/Render/xrRender/ETextureParams.cpp:1: `stdafx.h`
- Engine/Render/xrRender/FBasicVisual.cpp:5: `stdafx.h`
- Engine/Render/xrRender/FHierrarhyVisual.cpp:5: `stdafx.h`
- Engine/Render/xrRender/FLOD.cpp:1: `stdafx.h`
- Engine/Render/xrRender/FProgressive.cpp:5: `stdafx.h`
- Engine/Render/xrRender/FSkinned.cpp:1: `stdafx.h`
- … +149
