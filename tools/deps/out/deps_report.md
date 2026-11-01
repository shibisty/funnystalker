# Dependency map (src/)

Files scanned: 3886. Layers (top→bottom): tools → entry → game → services → framework → core → subsystems → resources → platform → externals

**Upward dependencies: 0 project pairs, 0 include lines, 0 distinct file→project pairs.**

## Projects

| project | layer | files | depends on (down) | same layer | UPWARD (violations) |
|---|---|---:|---|---|---|
| utils | tools | 48 | Common(11), Externals(4), xrCommon(1), xrCore(13) |  |  |
| xrSdk | tools | 4 | Common(1), Include/xrRender(1), xrCore(2), xrEngine(5), xrGame(1) |  |  |
| xrTests | tools | 30 | Common(1), Externals(1), Include/xrEngine(1), Layers/xrRender(3), Layers/xrRenderNull(1), Layers/xrRenderPC_DG(2), xrAnimation(3), xrCDB(1), xrCore(13), xrEngine(3), xrGame(10), xrNetServer(1), xrPhysics(4), xrSound(10) | utils(7) |  |
| xrPreview | entry | 6 |  |  |  |
| xr_3da | entry | 4 | Common(1), Include/xrRender(1), xrCore(2), xrEngine(2), xrGame(1) |  |  |
| xrGame | game | 2215 | Common(143), Include/xrEngine(1), Include/xrRender(235), xrAICore(297), xrCDB(18), xrCommon(31), xrCore(177), xrEngine(427), xrMaterialSystem(22), xrNetServer(60), xrPhysics(243), xrResources(3), xrScriptEngine(139), xrSound(2), xrUICore(387) | xrServerEntities(649) |  |
| xrServerEntities | game | 111 | Common(13), Include/xrEngine(4), Include/xrRender(2), xrAICore(3), xrCDB(2), xrCommon(7), xrCore(33), xrEngine(6), xrPhysics(2), xrScriptEngine(14), xrSound(2), xrUICore(1) | xrGame(193) |  |
| xrAICore | services | 96 | Common(12), xrCommon(3), xrCore(20), xrEngine(3), xrScriptEngine(8) |  |  |
| xrPhysics | framework | 108 | Common(4), Include/xrEngine(5), Include/xrRender(6), xrCDB(13), xrCommon(4), xrCore(48), xrEngine(24), xrMaterialSystem(5), xrScriptEngine(8), xrSound(1) |  |  |
| xrUICore | framework | 124 | Common(6), Include/xrEngine(1), Include/xrRender(11), xrCDB(1), xrCommon(7), xrCore(27), xrEngine(32), xrScriptEngine(3), xrSound(1) |  |  |
| Include/editor | core | 4 |  |  |  |
| xrEngine | core | 167 | Common(11), Externals(2), Include/xrEngine(27), Include/xrRender(32), xrCDB(22), xrCommon(17), xrCore(78), xrMaterialSystem(2), xrNetServer(1), xrParticles(1), xrResources(3), xrScriptEngine(10), xrSound(7) |  |  |
| Include/xrEngine | subsystems | 26 | xrCommon(10), xrCore(12) | Include/xrRender(6), xrCDB(1) |  |
| Include/xrRender | subsystems | 33 | Include/xrAPI(2), xrCommon(1), xrCore(10) | Include/xrEngine(7), xrAnimation(3), xrCDB(3) |  |
| Layers/xrRender | subsystems | 310 | Common(5), Externals(2), Include/xrAPI(3), xrCommon(2), xrCore(53), xrResources(1) | Include/xrEngine(20), Include/xrRender(31), Layers/xrRenderDX11(14), Layers/xrRenderGL(6), Layers/xrRenderPC_DG(10), Layers/xrRenderPC_R4(1), xrAnimation(5), xrCDB(9), xrMaterialSystem(3), xrParticles(1), xrScriptEngine(3) |  |
| Layers/xrRenderDX11 | subsystems | 57 | Externals(4), xrCore(7), xrResources(3) | Include/xrEngine(3), Layers/xrRender(43), Layers/xrRenderPC_DG(14), xrScriptEngine(2) |  |
| Layers/xrRenderGL | subsystems | 22 | Common(1), xrCore(3) | Layers/xrRender(26), xrScriptEngine(2) |  |
| Layers/xrRenderNull | subsystems | 5 | Common(2), Include/xrAPI(1), xrCore(5) | Include/xrEngine(2), Include/xrRender(23), xrAnimation(1), xrCDB(1), xrMaterialSystem(1) |  |
| Layers/xrRenderPC_DG | subsystems | 22 | Common(9), Externals(1), xrCore(14) | Include/xrRender(1), Layers/xrRender(11), Layers/xrRenderDX11(6), Layers/xrRenderPC_R4(1) |  |
| Layers/xrRenderPC_GL | subsystems | 12 | Common(2), xrCommon(1), xrCore(8) | Include/xrEngine(7), Include/xrRender(3), Layers/xrRender(16), Layers/xrRenderGL(2), Layers/xrRender_R2(3), xrCDB(5), xrParticles(1) |  |
| Layers/xrRenderPC_R4 | subsystems | 13 | Common(2), xrCommon(1), xrCore(9), xrResources(1) | Include/xrEngine(6), Include/xrRender(3), Layers/xrRender(15), Layers/xrRenderDX11(5), Layers/xrRenderPC_DG(2), Layers/xrRender_R2(2), xrCDB(5), xrMaterialSystem(1), xrParticles(1) |  |
| Layers/xrRender_R2 | subsystems | 35 | Common(4), xrCommon(1), xrCore(14) | Include/xrEngine(4), Layers/xrRender(71), Layers/xrRenderDX11(4), Layers/xrRenderPC_DG(8), xrCDB(1), xrMaterialSystem(1) |  |
| xrAnimation | subsystems | 14 | Common(1), xrCore(19) | Include/xrRender(3) |  |
| xrCDB | subsystems | 26 | Common(5), Externals(4), Include/xrAPI(1), xrCommon(2), xrCore(37) | Include/xrEngine(2), Include/xrRender(2) |  |
| xrMaterialSystem | subsystems | 5 | Common(2), xrCommon(1), xrCore(3) | Include/xrRender(2), xrSound(1) |  |
| xrNetServer | subsystems | 23 | Common(4), xrCommon(3), xrCore(20) |  |  |
| xrParticles | subsystems | 16 | Common(1), Externals(2), xrCommon(1), xrCore(5) |  |  |
| xrScriptEngine | subsystems | 36 | Common(3), Externals(1), Include/xrAPI(1), xrCommon(3), xrCore(5) |  |  |
| xrSound | subsystems | 55 | Common(3), Externals(1), Include/xrAPI(1), xrCommon(2), xrCore(13), xrResources(2) | Include/xrEngine(6), xrCDB(3) |  |
| xrResources | resources | 4 | Common(1), xrCore(6) |  |  |
| Common | platform | 33 | Externals(1) | Include/xrAPI(1), xrCommon(3), xrCore(10) |  |
| Include/xrAPI | platform | 1 |  |  |  |
| xrCommon | platform | 15 |  | xrCore(5) |  |
| xrCore | platform | 206 | Externals(1) | Common(8), Include/xrAPI(1), xrCommon(47) |  |
| Externals | externals | 0 |  |  |  |

## Upward dependencies (lower layer → higher layer)

Each is a debt item for the layering work. Examples are `file:line: include`.

## Ambiguous bare includes (not counted): 336

- Common/NvMender2003/NVMeshMender.cpp:30: `stdafx.h`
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
- Layers/xrRender/FProgressive.cpp:5: `stdafx.h`
- … +296
