# Dependency map (src/)

Files scanned: 4634. Layers (top→bottom): tools → entry → game → services → framework → core → subsystems → platform → externals

**Upward dependencies: 0 project pairs, 0 include lines, 0 distinct file→project pairs.**

## Projects

| project | layer | files | depends on (down) | same layer | UPWARD (violations) |
|---|---|---:|---|---|---|
| editors | tools | 208 | Common(32), Include/editor(36), Include/xrRender(1), xrCore(5), xrEngine(23), xrSound(2) |  |  |
| utils | tools | 489 | Common(8), xrCommon(1), xrCore(24) |  |  |
| xrSdk | tools | 4 | Common(1), Include/xrRender(1), xrCore(1), xrEngine(5), xrGame(1) |  |  |
| xrPreview | entry | 6 |  |  |  |
| xr_3da | entry | 4 | Common(1), Include/xrRender(1), xrCore(1), xrEngine(2), xrGame(1) |  |  |
| xrGame | game | 2362 | Common(167), Include/xrEngine(1), Include/xrRender(230), xrAICore(297), xrCDB(18), xrCommon(33), xrCore(193), xrEngine(456), xrGameSpy(36), xrMaterialSystem(19), xrNet2(1), xrNetServer(70), xrPhysics(229), xrScriptEngine(132), xrSound(2), xrUICore(518) | xrServerEntities(687) |  |
| xrServerEntities | game | 111 | Common(13), Include/xrEngine(4), Include/xrRender(2), xrAICore(3), xrCDB(2), xrCommon(7), xrCore(33), xrEngine(6), xrPhysics(2), xrScriptEngine(14), xrSound(2), xrUICore(1) | xrGame(208) |  |
| xrAICore | services | 96 | Common(12), xrCommon(3), xrCore(20), xrEngine(3), xrScriptEngine(8) |  |  |
| xrPhysics | framework | 160 | Common(3), Externals(13), Include/xrEngine(6), Include/xrRender(14), xrCDB(13), xrCommon(3), xrCore(40), xrEngine(21), xrMaterialSystem(1), xrScriptEngine(8), xrSound(1) |  |  |
| xrUICore | framework | 119 | Common(4), Include/xrEngine(1), Include/xrRender(8), xrCDB(1), xrCommon(7), xrCore(22), xrEngine(25), xrScriptEngine(3), xrSound(1) |  |  |
| Include/editor | core | 4 |  |  |  |
| xrEngine | core | 158 | Common(11), Externals(1), Include/xrEngine(26), Include/xrRender(32), xrCDB(21), xrCommon(16), xrCore(68), xrMaterialSystem(1), xrNetServer(1), xrParticles(1), xrScriptEngine(10), xrSound(5) |  |  |
| Include/xrEngine | subsystems | 26 | xrCommon(10), xrCore(12) | Include/xrRender(6), xrCDB(1) |  |
| Include/xrRender | subsystems | 32 | Include/xrAPI(2), xrCommon(1), xrCore(10) | Include/xrEngine(7), Layers/xrRender(3), xrCDB(3) |  |
| Layers/xrRender | subsystems | 306 | Common(5), Externals(5), Include/xrAPI(3), xrCommon(2), xrCore(49) | Include/xrEngine(20), Include/xrRender(29), Layers/xrRenderDX11(11), Layers/xrRenderGL(6), Layers/xrRenderPC_R4(1), xrCDB(9), xrMaterialSystem(2), xrParticles(1), xrScriptEngine(3) |  |
| Layers/xrRenderDX11 | subsystems | 51 | xrCore(5) | Include/xrEngine(3), Layers/xrRender(38), xrScriptEngine(2) |  |
| Layers/xrRenderGL | subsystems | 22 | Common(1), xrCore(3) | Layers/xrRender(26), xrScriptEngine(2) |  |
| Layers/xrRenderPC_GL | subsystems | 12 | Common(2), xrCommon(1), xrCore(8) | Include/xrEngine(7), Include/xrRender(3), Layers/xrRender(16), Layers/xrRenderGL(2), Layers/xrRender_R2(3), xrCDB(5), xrParticles(1) |  |
| Layers/xrRenderPC_R4 | subsystems | 13 | Common(2), xrCommon(1), xrCore(7) | Include/xrEngine(6), Include/xrRender(3), Layers/xrRender(14), Layers/xrRenderDX11(2), Layers/xrRender_R2(2), xrCDB(5), xrParticles(1) |  |
| Layers/xrRender_R2 | subsystems | 35 | Common(1), xrCore(10) | Include/xrEngine(4), Layers/xrRender(59), Layers/xrRenderDX11(2), xrCDB(1) |  |
| xrCDB | subsystems | 26 | Common(5), Externals(6), Include/xrAPI(1), xrCommon(2), xrCore(35) | Include/xrEngine(2), Include/xrRender(2) |  |
| xrGameSpy | subsystems | 26 | Common(3), xrCommon(1), xrCore(4) | Include/xrEngine(1) |  |
| xrMaterialSystem | subsystems | 5 | Common(2), xrCommon(1), xrCore(3) | Include/xrRender(2), xrSound(1) |  |
| xrNet2 | subsystems | 3 |  |  |  |
| xrNetServer | subsystems | 24 | Common(5), xrCommon(5), xrCore(23) | xrGameSpy(4), xrNet2(4) |  |
| xrParticles | subsystems | 16 | Common(1), Externals(4), xrCommon(1), xrCore(5) |  |  |
| xrScriptEngine | subsystems | 36 | Common(3), Externals(1), Include/xrAPI(1), xrCommon(3), xrCore(5) |  |  |
| xrSound | subsystems | 38 | Common(3), Include/xrAPI(1), xrCommon(2), xrCore(11) | Include/xrEngine(3), xrCDB(3) |  |
| Common | platform | 32 | Externals(1) | Include/xrAPI(1), xrCommon(3), xrCore(10) |  |
| Include/xrAPI | platform | 1 |  |  |  |
| Layers/xrAPI | platform | 3 |  | Common(1), Include/xrAPI(1) |  |
| xrCommon | platform | 15 |  | xrCore(5) |  |
| xrCore | platform | 191 | Externals(2) | Common(8), xrCommon(47) |  |
| Externals | externals | 0 |  |  |  |

## Upward dependencies (lower layer → higher layer)

Each is a debt item for the layering work. Examples are `file:line: include`.

## Ambiguous bare includes (not counted): 338

- Common/NvMender2003/NVMeshMender.cpp:30: `stdafx.h`
- Layers/xrRender/Animation.cpp:1: `stdafx.h`
- Layers/xrRender/Blender.cpp:5: `stdafx.h`
- Layers/xrRender/Blender_Recorder.cpp:5: `stdafx.h`
- Layers/xrRender/Blender_Recorder_R2.cpp:1: `stdafx.h`
- Layers/xrRender/Blender_Recorder_StandartBinding.cpp:1: `stdafx.h`
- Layers/xrRender/ColorMapManager.cpp:1: `stdafx.h`
- Layers/xrRender/D3DUtils.cpp:1: `stdafx.h`
- Layers/xrRender/D3DXRenderBase.cpp:1: `stdafx.h`
- Layers/xrRender/DetailManager.cpp:5: `stdafx.h`
- Layers/xrRender/DetailManager_CACHE.cpp:1: `stdafx.h`
- Layers/xrRender/DetailManager_Decompress.cpp:1: `stdafx.h`
- Layers/xrRender/DetailManager_soft.cpp:1: `stdafx.h`
- Layers/xrRender/DetailManager_VS.cpp:1: `stdafx.h`
- Layers/xrRender/DetailModel.cpp:1: `stdafx.h`
- Layers/xrRender/du_box.cpp:2: `stdafx.h`
- Layers/xrRender/du_cone.cpp:2: `stdafx.h`
- Layers/xrRender/du_cylinder.cpp:2: `stdafx.h`
- Layers/xrRender/du_sphere.cpp:2: `stdafx.h`
- Layers/xrRender/du_sphere_part.cpp:2: `stdafx.h`
- Layers/xrRender/dxDebugRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxEnvironmentRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxFontRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxImGuiRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxLensFlareRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxObjectSpaceRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxParticleCustom.cpp:1: `stdafx.h`
- Layers/xrRender/dxRainRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxRenderFactory.cpp:1: `stdafx.h`
- Layers/xrRender/dxStatGraphRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxThunderboltDescRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxThunderboltRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxUIRender.cpp:1: `stdafx.h`
- Layers/xrRender/dxUISequenceVideoItem.cpp:1: `stdafx.h`
- Layers/xrRender/dxUIShader.cpp:1: `stdafx.h`
- Layers/xrRender/dxWallMarkArray.cpp:1: `stdafx.h`
- Layers/xrRender/ETextureParams.cpp:1: `stdafx.h`
- Layers/xrRender/FBasicVisual.cpp:5: `stdafx.h`
- Layers/xrRender/FHierrarhyVisual.cpp:5: `stdafx.h`
- Layers/xrRender/FLOD.cpp:1: `stdafx.h`
- … +298
