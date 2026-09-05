# Dependency map (src/)

Files scanned: 4604. Layers (top→bottom): tools → entry → game → services → core → subsystems → platform → externals

**Upward dependencies: 17 project pairs, 87 include lines, 67 distinct file→project pairs.**

## Projects

| project | layer | files | depends on (down) | same layer | UPWARD (violations) |
|---|---|---:|---|---|---|
| editors | tools | 208 | Common(32), Include/editor(36), Include/xrRender(1), xrCore(5), xrEngine(23), xrSound(2) |  |  |
| utils | tools | 489 | Common(7), xrCommon(1), xrCore(24) |  |  |
| xrSdk | tools | 4 | Common(1), Include/xrRender(1), xrEngine(3), xrGame(1) |  |  |
| xrPreview | entry | 6 |  |  |  |
| xr_3da | entry | 4 | Common(1), Include/xrRender(1), xrCore(1), xrEngine(2), xrGame(1) |  |  |
| xrGame | game | 2356 | Common(167), Include/xrRender(224), xrAICore(297), xrCDB(18), xrCommon(31), xrCore(186), xrEngine(444), xrMaterialSystem(19), xrNetServer(68), xrPhysics(228), xrScriptEngine(132), xrSound(2), xrUICore(519) | xrGameSpy(36), xrServerEntities(762) |  |
| xrGameSpy | game | 26 | Common(3), xrCommon(1), xrCore(4) | xrServerEntities(1) |  |
| xrServerEntities | game | 112 | Common(13), Include/xrRender(2), xrAICore(3), xrCDB(2), xrCommon(10), xrCore(34), xrEngine(6), xrScriptEngine(13), xrSound(2), xrUICore(3) | xrGame(213) |  |
| xrAICore | services | 96 | Common(12), xrCommon(3), xrCore(20), xrEngine(2), xrScriptEngine(8) |  |  |
| xrNetServer | services | 24 | Common(5), xrCommon(5), xrCore(22) |  | **xrGameSpy(4)** |
| Include/editor | core | 4 |  |  |  |
| xrEngine | core | 155 | Common(11), Externals(1), Include/xrEngine(21), Include/xrRender(31), xrCDB(19), xrCommon(16), xrCore(64), xrMaterialSystem(1), xrScriptEngine(10), xrSound(5) |  | **xrGame(1)**, **xrNetServer(1)**, **xrServerEntities(4)**, **xr_3da(1)** |
| Include/xrAPI | subsystems | 1 |  |  |  |
| Include/xrEngine | subsystems | 21 | xrCommon(8), xrCore(10) | Include/xrRender(5), xrCDB(1) |  |
| Include/xrRender | subsystems | 31 | xrCommon(1), xrCore(10) | Include/xrAPI(2), Include/xrEngine(7), Layers/xrRender(3), xrCDB(3) |  |
| Layers/xrAPI | subsystems | 3 | Common(1) | Include/xrAPI(1) |  |
| Layers/xrRender | subsystems | 302 | Common(4), Externals(5), xrCommon(2), xrCore(47) | Include/xrAPI(3), Include/xrEngine(20), Include/xrRender(29), Layers/xrRenderDX11(11), Layers/xrRenderGL(6), Layers/xrRenderPC_R4(1), xrCDB(9), xrMaterialSystem(2), xrParticles(1), xrScriptEngine(3) | **utils(1)**, **xrServerEntities(3)** |
| Layers/xrRenderDX11 | subsystems | 51 | xrCore(5) | Include/xrEngine(3), Layers/xrRender(34), xrScriptEngine(2) |  |
| Layers/xrRenderGL | subsystems | 22 | Common(1), xrCore(3) | Layers/xrRender(26), xrScriptEngine(2) |  |
| Layers/xrRenderPC_GL | subsystems | 12 | Common(2), xrCore(7) | Include/xrEngine(7), Include/xrRender(3), Layers/xrRender(16), Layers/xrRenderGL(2), Layers/xrRender_R2(3), xrCDB(3), xrParticles(1) |  |
| Layers/xrRenderPC_R4 | subsystems | 13 | Common(2), xrCore(6) | Include/xrEngine(6), Include/xrRender(3), Layers/xrRender(14), Layers/xrRenderDX11(2), Layers/xrRender_R2(2), xrCDB(3), xrParticles(1) |  |
| Layers/xrRender_R2 | subsystems | 35 | Common(1), xrCore(10) | Include/xrEngine(4), Layers/xrRender(57), Layers/xrRenderDX11(2), xrCDB(1) |  |
| xrCDB | subsystems | 24 | Common(5), Externals(6), xrCommon(2), xrCore(33) | Include/xrEngine(2), Include/xrRender(2) | **xrEngine(8)** |
| xrMaterialSystem | subsystems | 5 | Common(2), xrCommon(1), xrCore(3) | Include/xrRender(2), xrSound(1) |  |
| xrParticles | subsystems | 16 | Common(1), Externals(4), xrCommon(1), xrCore(5) |  | **xrEngine(2)** |
| xrPhysics | subsystems | 157 | Common(3), Externals(13), xrCommon(2), xrCore(37) | Include/xrEngine(4), Include/xrRender(14), xrCDB(13), xrMaterialSystem(1), xrScriptEngine(8), xrSound(1) | **xrEngine(20)**, **xrServerEntities(9)** |
| xrScriptEngine | subsystems | 36 | Common(3), Externals(1), xrCommon(3), xrCore(5) | Include/xrAPI(1) |  |
| xrSound | subsystems | 38 | Common(3), xrCommon(2), xrCore(11) | Include/xrAPI(1), xrCDB(3) | **xrEngine(4)**, **xrServerEntities(1)** |
| xrUICore | subsystems | 119 | Common(4), xrCommon(7), xrCore(21) | Include/xrEngine(1), Include/xrRender(8), xrCDB(1), xrScriptEngine(3), xrSound(1) | **xrEngine(25)**, **xrServerEntities(1)** |
| Common | platform | 31 | Externals(1) | xrCommon(3), xrCore(10) | **Include/xrAPI(1)** |
| xrCommon | platform | 15 |  | xrCore(5) |  |
| xrCore | platform | 188 | Externals(2) | Common(8), xrCommon(46) | **Include/xrRender(1)** |
| Externals | externals | 0 |  |  |  |

## Upward dependencies (lower layer → higher layer)

Each is a debt item for the layering work. Examples are `file:line: include`.

### xrUICore → xrEngine  (25 includes, subsystems → core)

- `xrEngine/xr_input.h` ×6 — xrUICore/Buttons/UIButton.cpp:5; xrUICore/Buttons/UICheckButton.cpp:8; xrUICore/Cursor/UICursor.cpp:7; xrUICore/EditBox/UICustomEdit.cpp:5; xrUICore/ScrollView/UIScrollView.cpp:7; xrUICore/TrackBar/UITrackBar.cpp:6
- `xrEngine/GameFont.h` ×4 — xrUICore/uiabstract.h:7; xrUICore/FontManager/FontManager.cpp:3; xrUICore/Lines/UILine.cpp:12; xrUICore/Lines/UISubLine.cpp:12
- `xrEngine/editor_helper.h` ×4 — xrUICore/ui_debug.cpp:6; xrUICore/ui_focus.cpp:24; xrUICore/Windows/UIFrameLineWnd.cpp:8; xrUICore/Windows/UIWindow.cpp:6
- `xrEngine/LightAnimLibrary.h` ×3 — xrUICore/Static/UILanimController.cpp:3; xrUICore/Static/UILanimController.h:4; xrUICore/Static/UIStatic.cpp:6
- `xrEngine/XR_IOConsole.h` ×2 — xrUICore/Options/UIOptionsItem.cpp:4; xrUICore/Options/UIOptionsManager.cpp:4
- `xrEngine/stdafx.h` ×1 — xrUICore/pch.hpp:5
- `xrEngine/xr_level_controller.h` ×1 — xrUICore/pch.hpp:6
- `xrEngine/StringTable/StringTable.h` ×1 — xrUICore/pch.hpp:7
- `xrEngine/device.h` ×1 — xrUICore/ui_base.h:9
- `xrEngine/IGame_Persistent.h` ×1 — xrUICore/ui_styles.cpp:5
- `xrEngine/line_edit_control.h` ×1 — xrUICore/EditBox/UICustomEdit.cpp:4

### xrPhysics → xrEngine  (20 includes, subsystems → core)

- `xrEngine/xr_object.h` ×6 — xrPhysics/ActorCameraCollision.cpp:10; xrPhysics/PHScriptCall.cpp:6; xrPhysics/PHScriptCall.h:6; xrPhysics/PHSimpleCharacter.cpp:26; xrPhysics/PHStaticGeomShell.cpp:11; xrPhysics/PhysicsShell.cpp:17
- `xrEngine/device.h` ×6 — xrPhysics/ElevatorState.cpp:7; xrPhysics/PHAICharacter.cpp:10; xrPhysics/PHCapture.cpp:12; xrPhysics/PHCaptureInit.cpp:12; xrPhysics/PHSimpleCalls.cpp:7; xrPhysics/PHWorld.cpp:27
- `xrEngine/CameraBase.h` ×1 — xrPhysics/ActorCameraCollision.cpp:5
- `xrEngine/StatGraph.h` ×1 — xrPhysics/ElevatorState.cpp:9
- `xrEngine/IGame_Persistent.h` ×1 — xrPhysics/PHObject.cpp:3
- `xrEngine/xr_object_list.h` ×1 — xrPhysics/PHSimpleCharacter.cpp:6
- `xrEngine/defines.h` ×1 — xrPhysics/PHWorld.cpp:26
- `xrEngine/GameFont.h` ×1 — xrPhysics/PHWorld.cpp:28
- `xrEngine/PerformanceAlert.hpp` ×1 — xrPhysics/PHWorld.cpp:29
- `xrEngine/Engine.h` ×1 — xrPhysics/StdAfx.h:9

### xrPhysics → xrServerEntities  (9 includes, subsystems → game)

- `xrServerEntities/PHSynchronize.h` ×4 — xrPhysics/PHActivationShape.cpp:20; xrPhysics/PHCharacter.h:5; xrPhysics/PHElement.h:15; xrPhysics/PHWorld.cpp:16
- `xrServerEntities/PHNetState.h` ×2 — xrPhysics/PHActivationShape.cpp:21; xrPhysics/PHWorld.cpp:17
- `xrServerEntities/alife_space.h` ×2 — xrPhysics/PHCharacter.h:6; xrPhysics/PhysicsShell.h:9
- `xrServerEntities/smart_cast.h` ×1 — xrPhysics/StdAfx.h:11

### xrCDB → xrEngine  (8 includes, subsystems → core)

- `xrEngine/xr_object.h` ×3 — xrCDB/ISpatial.cpp:12; xrCDB/xr_area.cpp:4; xrCDB/xr_area_raypick.cpp:5
- `xrEngine/Engine.h` ×2 — xrCDB/ISpatial.cpp:9; xrCDB/stdafx.h:9
- `xrEngine/xr_collide_form.h` ×2 — xrCDB/xr_area.cpp:6; xrCDB/xr_area_raypick.cpp:4
- `xrEngine/PS_instance.h` ×1 — xrCDB/ISpatial.cpp:13

### xrEngine → xrServerEntities  (4 includes, core → game)

- `xrServerEntities/smart_cast.h` ×1 — xrEngine/IGame_ObjectPool.cpp:6
- `xrServerEntities/gametype_chooser.h` ×1 — xrEngine/IGame_Persistent.h:5
- `xrServerEntities/alife_space.h` ×1 — xrEngine/xr_object.h:15
- `xrServerEntities/xrServer_Space.h` ×1 — xrEngine/xr_object.h:16

### xrNetServer → xrGameSpy  (4 includes, services → game)

- `xrGameSpy/xrGameSpy_MainDefs.h` ×4 — xrNetServer/NET_Client.cpp:9; xrNetServer/NET_Server.cpp:10; xrNetServer/empty/NET_Client.cpp:9; xrNetServer/empty/NET_Server.cpp:7

### xrSound → xrEngine  (4 includes, subsystems → core)

- `GameFont.h` ×1 — xrSound/MusicStream.cpp:9
- `xrEngine/Engine.h` ×1 — xrSound/SoundRender_Core_Processor.cpp:3
- `xrEngine/GameFont.h` ×1 — xrSound/SoundRender_Core_Processor.cpp:4
- `xrEngine/PerformanceAlert.hpp` ×1 — xrSound/SoundRender_Core_Processor.cpp:5

### Layers/xrRender → xrServerEntities  (3 includes, subsystems → game)

- `xrServerEntities/smart_cast.h` ×2 — Layers/xrRender/ParticleGroup.cpp:6; Layers/xrRender/SkeletonCustom.cpp:11
- `xrServerEntities/PropertiesListHelper.h` ×1 — Layers/xrRender/ETextureParams.cpp:8

### xrParticles → xrEngine  (2 includes, subsystems → core)

- `xrEngine/Engine.h` ×1 — xrParticles/stdafx.h:8
- `xrEngine/defines.h` ×1 — xrParticles/stdafx.h:9

### Common → Include/xrAPI  (1 includes, platform → subsystems)

- `Include/xrAPI/xrAPI.h` ×1 — Common/Common.hpp:6

### Layers/xrRender → utils  (1 includes, subsystems → tools)

- `utils/xrLC_Light/R_light.h` ×1 — Layers/xrRender/Light_DB.cpp:4

### xrCore → Include/xrRender  (1 includes, platform → subsystems)

- `Include/xrRender/Kinematics.h` ×1 — xrCore/Animation/SkeletonMotions.cpp:9

### xrEngine → xr_3da  (1 includes, core → entry)

- `xr_3da/resource.h` ×1 — xrEngine/embedded_resources_management.h:3

### xrEngine → xrGame  (1 includes, core → game)

- `xrGame/game_object_space.h` ×1 — xrEngine/xr_object.h:14

### xrEngine → xrNetServer  (1 includes, core → services)

- `xrNetServer/NET_AuthCheck.h` ×1 — xrEngine/x_ray.cpp:15

### xrSound → xrServerEntities  (1 includes, subsystems → game)

- `xrServerEntities/ai_sounds.h` ×1 — xrSound/SoundRender_Emitter_FSM.cpp:302

### xrUICore → xrServerEntities  (1 includes, subsystems → game)

- `xrServerEntities/smart_cast.h` ×1 — xrUICore/pch.hpp:9

## Ambiguous bare includes (not counted): 254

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
- … +214
