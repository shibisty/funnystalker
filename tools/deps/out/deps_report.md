# Dependency map (src/)

Files scanned: 4577. Layers (top→bottom): tools → entry → game → services → core → subsystems → platform → externals

**Upward dependencies: 24 project pairs, 204 include lines, 129 distinct file→project pairs.**

## Projects

| project | layer | files | depends on (down) | same layer | UPWARD (violations) |
|---|---|---:|---|---|---|
| editors | tools | 208 | Common(32), Include/editor(32), Include/xrRender(1), xrCore(5), xrEngine(23), xrSound(2) |  |  |
| utils | tools | 489 | Common(7), xrCommon(1), xrCore(23) |  |  |
| xrSdk | tools | 4 | Common(1), Include/xrRender(1), xrEngine(3), xrGame(1) |  |  |
| xrPreview | entry | 6 |  |  |  |
| xr_3da | entry | 4 | Common(1), Include/xrRender(1), xrCore(1), xrEngine(2), xrGame(1) |  |  |
| xrGame | game | 2356 | Common(167), Include/xrRender(224), xrAICore(297), xrCDB(18), xrCommon(31), xrCore(186), xrEngine(444), xrMaterialSystem(19), xrNetServer(68), xrPhysics(228), xrScriptEngine(132), xrSound(2), xrUICore(518) | xrGameSpy(36), xrServerEntities(760) |  |
| xrGameSpy | game | 26 | Common(3), xrCommon(1), xrCore(4) | xrServerEntities(1) |  |
| xrServerEntities | game | 112 | Common(13), Include/xrRender(1), xrAICore(3), xrCDB(2), xrCommon(10), xrCore(34), xrEngine(6), xrScriptEngine(13), xrSound(2), xrUICore(3) | xrGame(207) |  |
| xrAICore | services | 96 | Common(12), xrCommon(3), xrCore(20), xrEngine(2), xrScriptEngine(8) |  |  |
| xrNetServer | services | 24 | Common(5), xrCommon(5), xrCore(22) |  | **xrGameSpy(4)** |
| Include/editor | core | 4 |  |  |  |
| xrEngine | core | 161 | Common(11), Externals(1), Include/xrRender(27), xrCDB(21), xrCommon(18), xrCore(75), xrMaterialSystem(1), xrScriptEngine(10), xrSound(5) |  | **xrGame(1)**, **xrNetServer(1)**, **xrServerEntities(4)**, **xr_3da(1)** |
| Include/xrAPI | subsystems | 1 |  |  |  |
| Include/xrRender | subsystems | 27 | xrCore(6) | Layers/xrRender(3) | **xrEngine(1)** |
| Layers/xrAPI | subsystems | 3 | Common(1) | Include/xrAPI(1) |  |
| Layers/xrRender | subsystems | 294 | Common(4), Externals(5), xrCommon(2), xrCore(46) | Include/xrAPI(3), Include/xrRender(24), Layers/xrRenderDX11(11), Layers/xrRenderGL(6), xrCDB(9), xrMaterialSystem(2), xrParticles(1), xrScriptEngine(3) | **utils(1)**, **xrEngine(63)**, **xrServerEntities(3)** |
| Layers/xrRenderDX11 | subsystems | 51 | xrCore(5) | Layers/xrRender(27), xrScriptEngine(2) | **xrEngine(9)** |
| Layers/xrRenderGL | subsystems | 22 | Common(1), xrCore(3) | Layers/xrRender(23), xrScriptEngine(2) | **xrEngine(6)** |
| Layers/xrRenderPC_GL | subsystems | 12 | Common(1), xrCore(2) | Include/xrRender(1), Layers/xrRender(16), Layers/xrRenderGL(2), Layers/xrRender_R2(3), xrParticles(1) | **xrEngine(10)** |
| Layers/xrRenderPC_R4 | subsystems | 13 | Common(2), xrCore(1) | Include/xrRender(1), Layers/xrRender(14), Layers/xrRenderDX11(2), Layers/xrRender_R2(2), xrParticles(1) | **xrEngine(8)** |
| Layers/xrRender_R2 | subsystems | 35 | Common(1), xrCore(10) | Layers/xrRender(57), Layers/xrRenderDX11(2), xrCDB(1) | **xrEngine(13)** |
| xrCDB | subsystems | 24 | Common(5), Externals(6), xrCommon(2), xrCore(33) | Include/xrRender(2) | **xrEngine(10)** |
| xrMaterialSystem | subsystems | 5 | Common(2), xrCommon(1), xrCore(3) | Include/xrRender(2), xrSound(1) |  |
| xrParticles | subsystems | 16 | Common(1), Externals(4), xrCommon(1), xrCore(5) |  | **xrEngine(2)** |
| xrPhysics | subsystems | 157 | Common(3), Externals(13), xrCommon(2), xrCore(37) | Include/xrRender(14), xrCDB(13), xrMaterialSystem(1), xrScriptEngine(8), xrSound(1) | **xrEngine(24)**, **xrServerEntities(9)** |
| xrScriptEngine | subsystems | 36 | Common(3), Externals(1), xrCommon(3), xrCore(5) | Include/xrAPI(1) |  |
| xrSound | subsystems | 38 | Common(3), xrCommon(2), xrCore(11) | Include/xrAPI(1), xrCDB(3) | **xrEngine(4)**, **xrServerEntities(1)** |
| xrUICore | subsystems | 119 | Common(4), xrCommon(7), xrCore(21) | Include/xrRender(8), xrCDB(1), xrScriptEngine(3), xrSound(1) | **xrEngine(26)**, **xrServerEntities(1)** |
| Common | platform | 31 | Externals(1) | xrCommon(3), xrCore(10) | **Include/xrAPI(1)** |
| xrCommon | platform | 15 |  | xrCore(5) |  |
| xrCore | platform | 188 | Externals(2) | Common(8), xrCommon(46) | **Include/xrRender(1)** |
| Externals | externals | 0 |  |  |  |

## Upward dependencies (lower layer → higher layer)

Each is a debt item for the layering work. Examples are `file:line: include`.

### Layers/xrRender → xrEngine  (63 includes, subsystems → core)

- `xrEngine/IGame_Persistent.h` ×12 — Layers/xrRender/Blender_Recorder_StandartBinding.cpp:8; Layers/xrRender/DetailManager.cpp:18; Layers/xrRender/dxLensFlareRender.cpp:4; Layers/xrRender/dxRainRender.cpp:4; Layers/xrRender/FTreeVisual.cpp:3; Layers/xrRender/HOM.h:6 … +6
- `xrEngine/Environment.h` ×8 — Layers/xrRender/Blender_Recorder_StandartBinding.cpp:9; Layers/xrRender/DetailManager.cpp:19; Layers/xrRender/dxEnvironmentRender.cpp:8; Layers/xrRender/FTreeVisual.cpp:5; Layers/xrRender/LightTrack.cpp:15; Layers/xrRender/Light_DB.cpp:5 … +2
- `xrEngine/GameFont.h` ×6 — Layers/xrRender/D3DUtils.cpp:4; Layers/xrRender/D3DXRenderBase.cpp:6; Layers/xrRender/dxFontRender.cpp:5; Layers/xrRender/dxFontRender.h:5; Layers/xrRender/HOM.cpp:11; Layers/xrRender/WallmarksEngine.cpp:8
- `IGame_Persistent.h` ×4 — Layers/xrRender/DetailManager.cpp:15; Layers/xrRender/LightTrack.cpp:11; Layers/xrRender/ModelPool.cpp:28; Layers/xrRender/r__dsgraph_render_lods.cpp:6
- `xrEngine/xr_object.h` ×4 — Layers/xrRender/LightTrack.cpp:8; Layers/xrRender/r__dsgraph_build.cpp:8; Layers/xrRender/r__sector.cpp:8; Layers/xrRender/WallmarksEngine.cpp:7
- `xrEngine/Render.h` ×3 — Layers/xrRender/D3DXRenderBase.h:3; Layers/xrRender/HOM.h:7; Layers/xrRender/WallmarksEngine.h:6
- `Environment.h` ×3 — Layers/xrRender/DetailManager.cpp:16; Layers/xrRender/LightTrack.cpp:12; Layers/xrRender/r__dsgraph_render_lods.cpp:7
- `xrEngine/IRenderable.h` ×3 — Layers/xrRender/R_Backend_Runtime.cpp:5; Layers/xrRender/r__dsgraph_build.cpp:7; Layers/xrRender/r__dsgraph_render.cpp:3
- `xrEngine/PerformanceAlert.hpp` ×2 — Layers/xrRender/D3DXRenderBase.cpp:7; Layers/xrRender/HOM.cpp:12
- `xrEngine/xr_efflensflare.h` ×2 — Layers/xrRender/dxEnvironmentRender.cpp:9; Layers/xrRender/dxLensFlareRender.cpp:3
- `xrEngine/CustomHUD.h` ×2 — Layers/xrRender/r__dsgraph_build.cpp:6; Layers/xrRender/r__dsgraph_render.cpp:4
- `xrEngine/WaveForm.h` ×2 — Layers/xrRender/SH_Constant.h:3; Layers/xrRender/SH_Matrix.h:3
- `xrEngine/Properties.h` ×1 — Layers/xrRender/Blender.h:7
- `xrEngine/xr_collide_form.h` ×1 — Layers/xrRender/dxObjectSpaceRender.h:5
- `xrEngine/Rain.h` ×1 — Layers/xrRender/dxRainRender.cpp:5
- `xrEngine/StatGraph.h` ×1 — Layers/xrRender/dxStatGraphRender.h:4
- `xrEngine/thunderbolt.h` ×1 — Layers/xrRender/dxThunderboltRender.cpp:4
- `xrEngine/vis_common.h` ×1 — Layers/xrRender/FBasicVisual.h:3
- `xrEngine/EnnumerateVertices.h` ×1 — Layers/xrRender/FSkinned.cpp:8
- `xrEngine/IGame_Level.h` ×1 — Layers/xrRender/FTreeVisual.cpp:4
- `xrEngine/tntQAVI.h` ×1 — Layers/xrRender/SH_Texture.cpp:6
- `xrEngine/xrTheora_Surface.h` ×1 — Layers/xrRender/SH_Texture.cpp:7
- `xrEngine/XR_IOConsole.h` ×1 — Layers/xrRender/xrRender_console.cpp:8
- `xrEngine/xr_ioc_cmd.h` ×1 — Layers/xrRender/xrRender_console.cpp:9

### xrUICore → xrEngine  (26 includes, subsystems → core)

- `xrEngine/xr_input.h` ×6 — xrUICore/Buttons/UIButton.cpp:5; xrUICore/Buttons/UICheckButton.cpp:8; xrUICore/Cursor/UICursor.cpp:7; xrUICore/EditBox/UICustomEdit.cpp:5; xrUICore/ScrollView/UIScrollView.cpp:7; xrUICore/TrackBar/UITrackBar.cpp:6
- `xrEngine/GameFont.h` ×4 — xrUICore/uiabstract.h:7; xrUICore/FontManager/FontManager.cpp:3; xrUICore/Lines/UILine.cpp:12; xrUICore/Lines/UISubLine.cpp:12
- `xrEngine/editor_helper.h` ×4 — xrUICore/ui_debug.cpp:6; xrUICore/ui_focus.cpp:24; xrUICore/Windows/UIFrameLineWnd.cpp:8; xrUICore/Windows/UIWindow.cpp:6
- `xrEngine/LightAnimLibrary.h` ×3 — xrUICore/Static/UILanimController.cpp:3; xrUICore/Static/UILanimController.h:4; xrUICore/Static/UIStatic.cpp:6
- `xrEngine/XR_IOConsole.h` ×2 — xrUICore/Options/UIOptionsItem.cpp:4; xrUICore/Options/UIOptionsManager.cpp:4
- `xrEngine/stdafx.h` ×1 — xrUICore/pch.hpp:5
- `xrEngine/xr_level_controller.h` ×1 — xrUICore/pch.hpp:6
- `xrEngine/StringTable/StringTable.h` ×1 — xrUICore/pch.hpp:7
- `xrEngine/pure.h` ×1 — xrUICore/ui_base.h:8
- `xrEngine/device.h` ×1 — xrUICore/ui_base.h:9
- `xrEngine/IGame_Persistent.h` ×1 — xrUICore/ui_styles.cpp:5
- `xrEngine/line_edit_control.h` ×1 — xrUICore/EditBox/UICustomEdit.cpp:4

### xrPhysics → xrEngine  (24 includes, subsystems → core)

- `xrEngine/xr_object.h` ×6 — xrPhysics/ActorCameraCollision.cpp:10; xrPhysics/PHScriptCall.cpp:6; xrPhysics/PHScriptCall.h:6; xrPhysics/PHSimpleCharacter.cpp:26; xrPhysics/PHStaticGeomShell.cpp:11; xrPhysics/PhysicsShell.cpp:17
- `xrEngine/device.h` ×6 — xrPhysics/ElevatorState.cpp:7; xrPhysics/PHAICharacter.cpp:10; xrPhysics/PHCapture.cpp:12; xrPhysics/PHCaptureInit.cpp:12; xrPhysics/PHSimpleCalls.cpp:7; xrPhysics/PHWorld.cpp:27
- `xrEngine/IPhysicsShell.h` ×2 — xrPhysics/PHCharacter.h:9; xrPhysics/PhysicsShell.h:4
- `xrEngine/CameraBase.h` ×1 — xrPhysics/ActorCameraCollision.cpp:5
- `xrEngine/StatGraph.h` ×1 — xrPhysics/ElevatorState.cpp:9
- `xrEngine/IPhysicsGeometry.h` ×1 — xrPhysics/Geometry.h:6
- `xrEngine/IGame_Persistent.h` ×1 — xrPhysics/PHObject.cpp:3
- `xrEngine/xr_object_list.h` ×1 — xrPhysics/PHSimpleCharacter.cpp:6
- `xrEngine/defines.h` ×1 — xrPhysics/PHWorld.cpp:26
- `xrEngine/GameFont.h` ×1 — xrPhysics/PHWorld.cpp:28
- `xrEngine/PerformanceAlert.hpp` ×1 — xrPhysics/PHWorld.cpp:29
- `xrEngine/pure.h` ×1 — xrPhysics/PHWorld.h:5
- `xrEngine/Engine.h` ×1 — xrPhysics/StdAfx.h:9

### Layers/xrRender_R2 → xrEngine  (13 includes, subsystems → core)

- `xrEngine/IGame_Persistent.h` ×5 — Layers/xrRender_R2/r2.cpp:6; Layers/xrRender_R2/r2_loader.cpp:8; Layers/xrRender_R2/r2_rendertarget_phase_bloom.cpp:3; Layers/xrRender_R2/r2_R_render.cpp:5; Layers/xrRender_R2/r3_R_rain.cpp:5
- `xrEngine/IRenderable.h` ×2 — Layers/xrRender_R2/r2.h:22; Layers/xrRender_R2/r3_R_rain.cpp:6
- `xrEngine/CustomHUD.h` ×2 — Layers/xrRender_R2/r2_R_calculate.cpp:3; Layers/xrRender_R2/r2_R_render.cpp:6
- `xrEngine/GameFont.h` ×1 — Layers/xrRender_R2/r2.cpp:7
- `xrEngine/PerformanceAlert.hpp` ×1 — Layers/xrRender_R2/r2.cpp:8
- `xrEngine/Environment.h` ×1 — Layers/xrRender_R2/r2_rendertarget_phase_bloom.cpp:4
- `xrEngine/xr_object.h` ×1 — Layers/xrRender_R2/r2_R_render.cpp:7

### Layers/xrRenderPC_GL → xrEngine  (10 includes, subsystems → core)

- `xrEngine/IGame_Persistent.h` ×3 — Layers/xrRenderPC_GL/gl_rendertarget_accum_direct.cpp:2; Layers/xrRenderPC_GL/gl_rendertarget_phase_combine.cpp:2; Layers/xrRenderPC_GL/r2_R_sun.cpp:5
- `xrEngine/Environment.h` ×2 — Layers/xrRenderPC_GL/gl_rendertarget_accum_direct.cpp:3; Layers/xrRenderPC_GL/gl_rendertarget_phase_combine.cpp:3
- `xrEngine/IRenderable.h` ×1 — Layers/xrRenderPC_GL/r2_R_sun.cpp:6
- `xrEngine/stdafx.h` ×1 — Layers/xrRenderPC_GL/stdafx.h:4
- `xrEngine/vis_common.h` ×1 — Layers/xrRenderPC_GL/stdafx.h:11
- `xrEngine/Render.h` ×1 — Layers/xrRenderPC_GL/stdafx.h:12
- `xrEngine/IGame_Level.h` ×1 — Layers/xrRenderPC_GL/stdafx.h:13

### xrCDB → xrEngine  (10 includes, subsystems → core)

- `xrEngine/xr_object.h` ×3 — xrCDB/ISpatial.cpp:12; xrCDB/xr_area.cpp:4; xrCDB/xr_area_raypick.cpp:5
- `xrEngine/Engine.h` ×2 — xrCDB/ISpatial.cpp:9; xrCDB/stdafx.h:9
- `xrEngine/xr_collide_form.h` ×2 — xrCDB/xr_area.cpp:6; xrCDB/xr_area_raypick.cpp:4
- `xrEngine/PS_instance.h` ×1 — xrCDB/ISpatial.cpp:13
- `xrEngine/IGameFont.hpp` ×1 — xrCDB/xrXRC.cpp:7
- `xrEngine/IPerformanceAlert.hpp` ×1 — xrCDB/xrXRC.cpp:8

### Layers/xrRenderDX11 → xrEngine  (9 includes, subsystems → core)

- `xrEngine/IGame_Persistent.h` ×1 — Layers/xrRenderDX11/dx11DetailManager_VS.cpp:3
- `xrEngine/Environment.h` ×1 — Layers/xrRenderDX11/dx11DetailManager_VS.cpp:4
- `xrEngine/xrImage_Resampler.h` ×1 — Layers/xrRenderDX11/dx11r_screenshot.cpp:6
- `xrEngine/tntQAVI.h` ×1 — Layers/xrRenderDX11/dx11SH_Texture.cpp:6
- `xrEngine/xrTheora_Surface.h` ×1 — Layers/xrRenderDX11/dx11SH_Texture.cpp:7
- `xrEngine/xr_object.h` ×1 — Layers/xrRenderDX11/3DFluid/dx113DFluidObstacles.cpp:3
- `xrEngine/IPhysicsShell.h` ×1 — Layers/xrRenderDX11/3DFluid/dx113DFluidObstacles.cpp:4
- `xrEngine/IObjectPhysicsCollision.h` ×1 — Layers/xrRenderDX11/3DFluid/dx113DFluidObstacles.cpp:5
- `xrEngine/IPhysicsGeometry.h` ×1 — Layers/xrRenderDX11/3DFluid/dx113DFluidObstacles.cpp:6

### xrPhysics → xrServerEntities  (9 includes, subsystems → game)

- `xrServerEntities/PHSynchronize.h` ×4 — xrPhysics/PHActivationShape.cpp:20; xrPhysics/PHCharacter.h:5; xrPhysics/PHElement.h:15; xrPhysics/PHWorld.cpp:16
- `xrServerEntities/PHNetState.h` ×2 — xrPhysics/PHActivationShape.cpp:21; xrPhysics/PHWorld.cpp:17
- `xrServerEntities/alife_space.h` ×2 — xrPhysics/PHCharacter.h:6; xrPhysics/PhysicsShell.h:9
- `xrServerEntities/smart_cast.h` ×1 — xrPhysics/StdAfx.h:11

### Layers/xrRenderPC_R4 → xrEngine  (8 includes, subsystems → core)

- `xrEngine/IGame_Persistent.h` ×2 — Layers/xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:2; Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:2
- `xrEngine/Environment.h` ×2 — Layers/xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:3; Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:3
- `xrEngine/stdafx.h` ×1 — Layers/xrRenderPC_R4/stdafx.h:5
- `xrEngine/vis_common.h` ×1 — Layers/xrRenderPC_R4/stdafx.h:7
- `xrEngine/Render.h` ×1 — Layers/xrRenderPC_R4/stdafx.h:8
- `xrEngine/IGame_Level.h` ×1 — Layers/xrRenderPC_R4/stdafx.h:9

### Layers/xrRenderGL → xrEngine  (6 includes, subsystems → core)

- `xrEngine/IGame_Persistent.h` ×1 — Layers/xrRenderGL/glDetailManager_VS.cpp:3
- `xrEngine/Environment.h` ×1 — Layers/xrRenderGL/glDetailManager_VS.cpp:4
- `xrEngine/XR_IOConsole.h` ×1 — Layers/xrRenderGL/glHW.cpp:8
- `xrEngine/xrImage_Resampler.h` ×1 — Layers/xrRenderGL/glr_screenshot.cpp:5
- `xrEngine/tntQAVI.h` ×1 — Layers/xrRenderGL/glSH_Texture.cpp:7
- `xrEngine/xrTheora_Surface.h` ×1 — Layers/xrRenderGL/glSH_Texture.cpp:9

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

### Include/xrRender → xrEngine  (1 includes, subsystems → core)

- `xrEngine/EngineAPI.h` ×1 — Include/xrRender/xrRender.h:3

### Layers/xrRender → utils  (1 includes, subsystems → tools)

- `utils/xrLC_Light/R_light.h` ×1 — Layers/xrRender/Light_DB.cpp:6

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

## Ambiguous bare includes (not counted): 262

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
- … +222
