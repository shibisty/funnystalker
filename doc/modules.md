# Модули и зависимости проектов

Сгенерировано `tools/deps/vcxproj_graph.py` (net773, A0 из `architecture_plan.md`) по `src/engine.sln` и
`.vcxproj`: тип, бинарник, ссылки `ProjectReference`. Не править руками — перезапустить скрипт.
Слои по include'ам — `tools/deps/scan_includes.py` (`tools/deps/out/deps_report.md`).

## Модули по папкам решения

| Папка | Проект | Тип | Бинарник | .cpp | .h | Зависит от | Им пользуются |
|---|---|---|---|---:|---:|---|---|
| Apps | XR_3DA | exe | xrEngine | 2 | 2 | xrCore, xrEngine, xrGame, xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4 | — |
| Apps | xrPreview | DLL | xrPreview | 2 | 4 | — | — |
| Apps | xrSdk | DLL | xrSdk | 2 | 2 | xrCore, xrEngine, xrGame, xrRender_DG, xrRender_GL, xrRender_R4 | — |
| Core | Common | utility | Common | 1 | 45 | — | — |
| Core | xrCDB | DLL | xrCDB | 16 | 10 | OPCODE, xrCore, xrMiscMath | xrEngine, xrGame, xrPhysics, xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4, xrSound |
| Core | xrCore | DLL | xrCore | 78 | 136 | sentry, xrMiscMath | OPCODE, XR_3DA, xrAICore, xrAnimation, xrCDB, xrCompress, xrEngine, xrGame, xrLuaFix, xrMaterialSystem, xrNetServer, xrParticles, xrPhysics, xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4, xrResources, xrScriptEngine, xrSdk, xrSound, xrTests, xrUICore |
| Core | xrMiscMath | lib | xrMiscMath | 6 | 1 | — | xrAICore, xrAnimation, xrCDB, xrCore, xrEngine, xrGame, xrParticles, xrPhysics, xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4, xrSound, xrTests, xrUICore |
| Engine | xrAnimation | DLL | xrAnimation | 5 | 9 | ozz, xrCore, xrMiscMath | xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4, xrTests |
| Engine | xrEngine | DLL | xrEngine | 81 | 83 | DiscordGameSDK, imgui, luabind, LuaJIT, xrCDB, xrCore, xrMaterialSystem, xrMiscMath, xrNetServer, xrParticles, xrResources, xrScriptEngine, xrSound | XR_3DA, xrAICore, xrGame, xrPhysics, xrSdk, xrUICore |
| Engine | xrMaterialSystem | DLL | xrMaterialSystem | 3 | 2 | xrCore | xrEngine, xrGame, xrPhysics, xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4, xrSound |
| Engine | xrNetServer | DLL | xrNetServer | 9 | 13 | GameNetworkingSockets, libprotobuf, xrCore | xrEngine, xrGame |
| Engine | xrParticles | DLL | xrParticles | 8 | 8 | xrCore, xrMiscMath | xrEngine, xrRender_DG, xrRender_GL, xrRender_R4 |
| Engine | xrResources | DLL | xrResources | 2 | 2 | xrCore | xrEngine, xrGame, xrRender_DG, xrRender_GL, xrRender_R4, xrSound |
| Engine | xrScriptEngine | DLL | xrScriptEngine | 14 | 22 | luabind, LuaJIT, xrCore, xrLuaFix | xrAICore, xrEngine, xrGame, xrPhysics, xrRender_DG, xrRender_GL, xrRender_R4, xrUICore |
| Engine/Physics | xrPhysics | DLL | xrPhysics | 39 | 61 | jolt, luabind, LuaJIT, xrCDB, xrCore, xrEngine, xrMaterialSystem, xrMiscMath, xrPhysicsJolt, xrScriptEngine, xrSound | xrGame |
| Engine/Physics | xrPhysicsJolt | lib | xrPhysicsJolt | 2 | 3 | jolt | xrPhysics, xrTests |
| Engine/Render | xrRender_DG | DLL | xrRender_DG | 212 | 191 | diligent, imgui, luabind, LuaJIT, xrAnimation, xrCDB, xrCore, xrMaterialSystem, xrMiscMath, xrParticles, xrResources, xrScriptEngine | XR_3DA, xrSdk |
| Engine/Render | xrRender_GL | DLL | xrRender_GL | 181 | 160 | imgui, luabind, LuaJIT, xrAnimation, xrCDB, xrCore, xrMaterialSystem, xrMiscMath, xrParticles, xrResources, xrScriptEngine | XR_3DA, xrSdk |
| Engine/Render | xrRender_Null | DLL | xrRender_Null | 3 | 2 | imgui, xrAnimation, xrCDB, xrCore, xrMaterialSystem, xrMiscMath | XR_3DA |
| Engine/Render | xrRender_R4 | DLL | xrRender_R4 | 202 | 185 | imgui, luabind, LuaJIT, xrAnimation, xrCDB, xrCore, xrMaterialSystem, xrMiscMath, xrParticles, xrResources, xrScriptEngine | XR_3DA, xrSdk |
| Engine/Sound | xrSound | DLL | xrSound | 21 | 26 | xrCDB, xrCore, xrMaterialSystem, xrMiscMath, xrResources | xrEngine, xrGame, xrPhysics, xrUICore |
| Engine/UI | xrUICore | DLL | xrUICore | 60 | 64 | freetype, imgui, luabind, LuaJIT, quickjs, rmlui, xrCore, xrEngine, xrMiscMath, xrScriptEngine, xrSound | xrGame |
| Externals | diligent | lib | diligent | 132 | 0 | — | xrRender_DG, xrTests |
| Externals | DiscordGameSDK | lib | DiscordGameSDK | 6 | 10 | — | xrEngine |
| Externals | freetype | lib | freetype | 42 | 0 | — | xrTests, xrUICore |
| Externals | GameNetworkingSockets | lib | GameNetworkingSockets | 39 | 0 | — | xrNetServer |
| Externals | imgui | lib | imgui | 8 | 9 | — | xrEngine, xrGame, xrRender_DG, xrRender_GL, xrRender_Null, xrRender_R4, xrUICore |
| Externals | jolt | lib | jolt | 130 | 0 | — | xrPhysics, xrPhysicsJolt, xrTests |
| Externals | libprotobuf | lib | libprotobuf | 84 | 0 | — | xrNetServer |
| Externals | luabind | DLL | luabind | 22 | 99 | LuaJIT | xrAICore, xrEngine, xrGame, xrPhysics, xrRender_DG, xrRender_GL, xrRender_R4, xrScriptEngine, xrUICore |
| Externals | OPCODE | DLL | OPCODE | 24 | 40 | xrCore | xrCDB |
| Externals | ozz | lib | ozz | 39 | 78 | — | xrAnimation |
| Externals | quickjs | lib | quickjs | 4 | 0 | — | xrTests, xrUICore |
| Externals | rmlui | lib | rmlui | 200 | 0 | — | xrTests, xrUICore |
| Externals | sentry | make | sentry | 0 | 0 | — | xrCore |
| Externals | xrLuaFix | lib | xrLuaFix | 9 | 7 | LuaJIT, xrCore | xrScriptEngine |
| Externals/LuaJIT | BuildVm | exe | BuildVm | 5 | 1 | — | — |
| Externals/LuaJIT | LuaJIT | DLL | LuaJIT | 1 | 0 | — | luabind, xrAICore, xrEngine, xrGame, xrLuaFix, xrPhysics, xrRender_DG, xrRender_GL, xrRender_R4, xrScriptEngine, xrUICore |
| Externals/LuaJIT | minilua | exe | minilua | 1 | 0 | — | — |
| Game | xrAICore | DLL | xrAICore | 12 | 84 | luabind, LuaJIT, xrCore, xrEngine, xrMiscMath, xrScriptEngine | xrGame |
| Game | xrGame | DLL | xrGame | 974 | 1308 | imgui, luabind, LuaJIT, xrAICore, xrCDB, xrCore, xrEngine, xrMaterialSystem, xrMiscMath, xrNetServer, xrPhysics, xrResources, xrScriptEngine, xrSound, xrUICore | XR_3DA, xrSdk |
| Tests | xrTests | exe | xrTests | 35 | 24 | diligent, freetype, jolt, quickjs, rmlui, xrAnimation, xrAssets, xrCore, xrMiscMath, xrPhysicsJolt | — |
| Tools | xrAssets | lib | xrAssets | 33 | 14 | — | xrAssetsBuild, xrTests |
| Tools | xrAssetsBuild | exe | xrAssetsBuild | 1 | 0 | xrAssets | — |
| Tools | xrCompress | exe | xrCompress | 3 | 2 | xrCore | — |

## Граф (свои проекты; Externals — без внутренних связей)

```mermaid
graph LR
    Common_EDB0["Common"]
    XR_3DA_F475["XR_3DA"]
    XR_3DA_F475 --> xrCore_A0F7
    XR_3DA_F475 --> xrEngine_2578
    XR_3DA_F475 --> xrGame_2006
    XR_3DA_F475 --> xrRender_DG_D6A1
    XR_3DA_F475 --> xrRender_GL_2C5A
    XR_3DA_F475 --> xrRender_Null_76CF
    XR_3DA_F475 --> xrRender_R4_AC9B
    xrAICore_5CB0["xrAICore"]
    xrAICore_5CB0 -.-> luabind_CCD4["luabind"]
    xrAICore_5CB0 -.-> LuaJIT_632A["LuaJIT"]
    xrAICore_5CB0 --> xrCore_A0F7
    xrAICore_5CB0 --> xrEngine_2578
    xrAICore_5CB0 --> xrMiscMath_7885
    xrAICore_5CB0 --> xrScriptEngine_132C
    xrAnimation_0CAD["xrAnimation"]
    xrAnimation_0CAD -.-> ozz_6446["ozz"]
    xrAnimation_0CAD --> xrCore_A0F7
    xrAnimation_0CAD --> xrMiscMath_7885
    xrAssets_776C["xrAssets"]
    xrAssetsBuild_7CC8["xrAssetsBuild"]
    xrAssetsBuild_7CC8 --> xrAssets_776C
    xrCDB_A19B["xrCDB"]
    xrCDB_A19B -.-> OPCODE_DAFD["OPCODE"]
    xrCDB_A19B --> xrCore_A0F7
    xrCDB_A19B --> xrMiscMath_7885
    xrCompress_EF76["xrCompress"]
    xrCompress_EF76 --> xrCore_A0F7
    xrCore_A0F7["xrCore"]
    xrCore_A0F7 -.-> sentry_7ADC["sentry"]
    xrCore_A0F7 --> xrMiscMath_7885
    xrEngine_2578["xrEngine"]
    xrEngine_2578 -.-> DiscordGameSDK_CFF9["DiscordGameSDK"]
    xrEngine_2578 -.-> imgui_C8FB["imgui"]
    xrEngine_2578 -.-> luabind_CCD4["luabind"]
    xrEngine_2578 -.-> LuaJIT_632A["LuaJIT"]
    xrEngine_2578 --> xrCDB_A19B
    xrEngine_2578 --> xrCore_A0F7
    xrEngine_2578 --> xrMaterialSystem_2C41
    xrEngine_2578 --> xrMiscMath_7885
    xrEngine_2578 --> xrNetServer_435B
    xrEngine_2578 --> xrParticles_94A1
    xrEngine_2578 --> xrResources_4B42
    xrEngine_2578 --> xrScriptEngine_132C
    xrEngine_2578 --> xrSound_CCCA
    xrGame_2006["xrGame"]
    xrGame_2006 -.-> imgui_C8FB["imgui"]
    xrGame_2006 -.-> luabind_CCD4["luabind"]
    xrGame_2006 -.-> LuaJIT_632A["LuaJIT"]
    xrGame_2006 --> xrAICore_5CB0
    xrGame_2006 --> xrCDB_A19B
    xrGame_2006 --> xrCore_A0F7
    xrGame_2006 --> xrEngine_2578
    xrGame_2006 --> xrMaterialSystem_2C41
    xrGame_2006 --> xrMiscMath_7885
    xrGame_2006 --> xrNetServer_435B
    xrGame_2006 --> xrPhysics_98D2
    xrGame_2006 --> xrResources_4B42
    xrGame_2006 --> xrScriptEngine_132C
    xrGame_2006 --> xrSound_CCCA
    xrGame_2006 --> xrUICore_37B3
    xrMaterialSystem_2C41["xrMaterialSystem"]
    xrMaterialSystem_2C41 --> xrCore_A0F7
    xrMiscMath_7885["xrMiscMath"]
    xrNetServer_435B["xrNetServer"]
    xrNetServer_435B -.-> GameNetworkingSockets_7A3E["GameNetworkingSockets"]
    xrNetServer_435B -.-> libprotobuf_7A3E["libprotobuf"]
    xrNetServer_435B --> xrCore_A0F7
    xrParticles_94A1["xrParticles"]
    xrParticles_94A1 --> xrCore_A0F7
    xrParticles_94A1 --> xrMiscMath_7885
    xrPhysics_98D2["xrPhysics"]
    xrPhysics_98D2 -.-> jolt_F740["jolt"]
    xrPhysics_98D2 -.-> luabind_CCD4["luabind"]
    xrPhysics_98D2 -.-> LuaJIT_632A["LuaJIT"]
    xrPhysics_98D2 --> xrCDB_A19B
    xrPhysics_98D2 --> xrCore_A0F7
    xrPhysics_98D2 --> xrEngine_2578
    xrPhysics_98D2 --> xrMaterialSystem_2C41
    xrPhysics_98D2 --> xrMiscMath_7885
    xrPhysics_98D2 --> xrPhysicsJolt_9721
    xrPhysics_98D2 --> xrScriptEngine_132C
    xrPhysics_98D2 --> xrSound_CCCA
    xrPhysicsJolt_9721["xrPhysicsJolt"]
    xrPhysicsJolt_9721 -.-> jolt_F740["jolt"]
    xrPreview_A4F6["xrPreview"]
    xrRender_DG_D6A1["xrRender_DG"]
    xrRender_DG_D6A1 -.-> diligent_3E9B["diligent"]
    xrRender_DG_D6A1 -.-> imgui_C8FB["imgui"]
    xrRender_DG_D6A1 -.-> luabind_CCD4["luabind"]
    xrRender_DG_D6A1 -.-> LuaJIT_632A["LuaJIT"]
    xrRender_DG_D6A1 --> xrAnimation_0CAD
    xrRender_DG_D6A1 --> xrCDB_A19B
    xrRender_DG_D6A1 --> xrCore_A0F7
    xrRender_DG_D6A1 --> xrMaterialSystem_2C41
    xrRender_DG_D6A1 --> xrMiscMath_7885
    xrRender_DG_D6A1 --> xrParticles_94A1
    xrRender_DG_D6A1 --> xrResources_4B42
    xrRender_DG_D6A1 --> xrScriptEngine_132C
    xrRender_GL_2C5A["xrRender_GL"]
    xrRender_GL_2C5A -.-> imgui_C8FB["imgui"]
    xrRender_GL_2C5A -.-> luabind_CCD4["luabind"]
    xrRender_GL_2C5A -.-> LuaJIT_632A["LuaJIT"]
    xrRender_GL_2C5A --> xrAnimation_0CAD
    xrRender_GL_2C5A --> xrCDB_A19B
    xrRender_GL_2C5A --> xrCore_A0F7
    xrRender_GL_2C5A --> xrMaterialSystem_2C41
    xrRender_GL_2C5A --> xrMiscMath_7885
    xrRender_GL_2C5A --> xrParticles_94A1
    xrRender_GL_2C5A --> xrResources_4B42
    xrRender_GL_2C5A --> xrScriptEngine_132C
    xrRender_Null_76CF["xrRender_Null"]
    xrRender_Null_76CF -.-> imgui_C8FB["imgui"]
    xrRender_Null_76CF --> xrAnimation_0CAD
    xrRender_Null_76CF --> xrCDB_A19B
    xrRender_Null_76CF --> xrCore_A0F7
    xrRender_Null_76CF --> xrMaterialSystem_2C41
    xrRender_Null_76CF --> xrMiscMath_7885
    xrRender_R4_AC9B["xrRender_R4"]
    xrRender_R4_AC9B -.-> imgui_C8FB["imgui"]
    xrRender_R4_AC9B -.-> luabind_CCD4["luabind"]
    xrRender_R4_AC9B -.-> LuaJIT_632A["LuaJIT"]
    xrRender_R4_AC9B --> xrAnimation_0CAD
    xrRender_R4_AC9B --> xrCDB_A19B
    xrRender_R4_AC9B --> xrCore_A0F7
    xrRender_R4_AC9B --> xrMaterialSystem_2C41
    xrRender_R4_AC9B --> xrMiscMath_7885
    xrRender_R4_AC9B --> xrParticles_94A1
    xrRender_R4_AC9B --> xrResources_4B42
    xrRender_R4_AC9B --> xrScriptEngine_132C
    xrResources_4B42["xrResources"]
    xrResources_4B42 --> xrCore_A0F7
    xrScriptEngine_132C["xrScriptEngine"]
    xrScriptEngine_132C -.-> luabind_CCD4["luabind"]
    xrScriptEngine_132C -.-> LuaJIT_632A["LuaJIT"]
    xrScriptEngine_132C --> xrCore_A0F7
    xrScriptEngine_132C -.-> xrLuaFix_4E07["xrLuaFix"]
    xrSdk_4922["xrSdk"]
    xrSdk_4922 --> xrCore_A0F7
    xrSdk_4922 --> xrEngine_2578
    xrSdk_4922 --> xrGame_2006
    xrSdk_4922 --> xrRender_DG_D6A1
    xrSdk_4922 --> xrRender_GL_2C5A
    xrSdk_4922 --> xrRender_R4_AC9B
    xrSound_CCCA["xrSound"]
    xrSound_CCCA --> xrCDB_A19B
    xrSound_CCCA --> xrCore_A0F7
    xrSound_CCCA --> xrMaterialSystem_2C41
    xrSound_CCCA --> xrMiscMath_7885
    xrSound_CCCA --> xrResources_4B42
    xrTests_7A3E["xrTests"]
    xrTests_7A3E -.-> diligent_3E9B["diligent"]
    xrTests_7A3E -.-> freetype_C9EA["freetype"]
    xrTests_7A3E -.-> jolt_F740["jolt"]
    xrTests_7A3E -.-> quickjs_EA45["quickjs"]
    xrTests_7A3E -.-> rmlui_F784["rmlui"]
    xrTests_7A3E --> xrAnimation_0CAD
    xrTests_7A3E --> xrAssets_776C
    xrTests_7A3E --> xrCore_A0F7
    xrTests_7A3E --> xrMiscMath_7885
    xrTests_7A3E --> xrPhysicsJolt_9721
    xrUICore_37B3["xrUICore"]
    xrUICore_37B3 -.-> freetype_C9EA["freetype"]
    xrUICore_37B3 -.-> imgui_C8FB["imgui"]
    xrUICore_37B3 -.-> luabind_CCD4["luabind"]
    xrUICore_37B3 -.-> LuaJIT_632A["LuaJIT"]
    xrUICore_37B3 -.-> quickjs_EA45["quickjs"]
    xrUICore_37B3 -.-> rmlui_F784["rmlui"]
    xrUICore_37B3 --> xrCore_A0F7
    xrUICore_37B3 --> xrEngine_2578
    xrUICore_37B3 --> xrMiscMath_7885
    xrUICore_37B3 --> xrScriptEngine_132C
    xrUICore_37B3 --> xrSound_CCCA
```

## Никто не ссылается (кандидаты в A2)

Не exe и без `ProjectReference` на них из решения. Это не значит «не нужен»: DLL могут грузиться по
имени (`LoadLibrary`), рендеры — через список модулей `xr_3da`. Проверять по коду перед удалением.

- `Common` (utility, src/Common/Common.vcxproj)
- `xrPreview` (DLL, src/xrPreview/xrPreview.vcxproj)
- `xrSdk` (DLL, src/xrSdk/xrSdk.vcxproj)
