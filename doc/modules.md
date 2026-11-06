# Модули и зависимости проектов

Сгенерировано `tools/deps/vcxproj_graph.py` (net773, A0 из `architecture_plan.md`) по `src/engine.sln` и
`.vcxproj`: тип, бинарник, ссылки `ProjectReference`. Не править руками — перезапустить скрипт.
Слои по include'ам — `tools/deps/scan_includes.py` (`tools/deps/out/deps_report.md`).

## Модули по папкам решения

| Папка | Проект | Тип | Бинарник | .cpp | .h | Зависит от | Им пользуются |
|---|---|---|---|---:|---:|---|---|
| Apps | XR_3DA | exe | xrEngine | 2 | 2 | xrCore, xrEngine, xrGame, xrRender, xrRenderNull, xrSound | — |
| Apps | xrFrame | exe | xrFrame | 2 | 1 | xrCore, xrEngine, xrGame, xrRender, xrSound | — |
| Apps | xrPreview | DLL | xrPreview | 2 | 4 | — | — |
| Apps | xrSdk | DLL | xrSdk | 2 | 2 | xrCore, xrEngine, xrGame, xrRender, xrSound | — |
| Apps | xrServer | exe | xrServer | 2 | 1 | xrCore, xrEngine, xrGame, xrRenderNull, xrSound | — |
| Core | xrCore | DLL | xrCore | 103 | 192 | GameNetworkingSockets, libprotobuf, OPCODE, sentry | XR_3DA, xrAICore, xrCompress, xrEngine, xrFrame, xrGame, xrLuaFix, xrPhysics, xrRender, xrRenderNull, xrSdk, xrServer, xrSound, xrTests, xrUI |
| Engine | xrEngine | DLL | xrEngine | 113 | 131 | DiscordGameSDK, imgui, luabind, LuaJIT, ozz, xrCore, xrLuaFix | XR_3DA, xrAICore, xrFrame, xrGame, xrPhysics, xrRender, xrRenderNull, xrSdk, xrServer, xrSound, xrTests, xrUI |
| Engine/Physics | xrPhysics | DLL | xrPhysics | 41 | 64 | jolt, luabind, LuaJIT, xrCore, xrEngine, xrSound | xrGame, xrTests |
| Engine/Render | xrRender | DLL | xrRender | 213 | 192 | diligent, imgui, luabind, LuaJIT, xrCore, xrEngine | XR_3DA, xrFrame, xrSdk |
| Engine/Render | xrRenderNull | DLL | xrRenderNull | 3 | 2 | imgui, xrCore, xrEngine | XR_3DA, xrServer |
| Engine/Sound | xrSound | DLL | xrSound | 22 | 25 | xrCore, xrEngine | XR_3DA, xrFrame, xrGame, xrPhysics, xrSdk, xrServer, xrTests, xrUI |
| Engine/UI | xrUI | DLL | xrUI | 60 | 64 | freetype, imgui, luabind, LuaJIT, quickjs, rmlui, xrCore, xrEngine, xrSound | xrGame |
| Externals | diligent | lib | diligent | 183 | 0 | — | xrRender, xrTests |
| Externals | DiscordGameSDK | lib | DiscordGameSDK | 6 | 10 | — | xrEngine |
| Externals | freetype | lib | freetype | 42 | 0 | — | xrTests, xrUI |
| Externals | GameNetworkingSockets | lib | GameNetworkingSockets | 39 | 0 | — | xrCore |
| Externals | imgui | lib | imgui | 8 | 9 | — | xrEngine, xrGame, xrRender, xrRenderNull, xrUI |
| Externals | jolt | lib | jolt | 130 | 0 | — | xrPhysics, xrTests |
| Externals | libprotobuf | lib | libprotobuf | 84 | 0 | — | xrCore |
| Externals | luabind | DLL | luabind | 22 | 99 | LuaJIT | xrAICore, xrEngine, xrGame, xrPhysics, xrRender, xrUI |
| Externals | OPCODE | lib | OPCODE | 24 | 40 | — | xrCore |
| Externals | ozz | lib | ozz | 39 | 78 | — | xrEngine |
| Externals | quickjs | lib | quickjs | 4 | 0 | — | xrTests, xrUI |
| Externals | rmlui | lib | rmlui | 200 | 0 | — | xrTests, xrUI |
| Externals | sentry | make | sentry | 0 | 0 | — | xrCore |
| Externals | xrLuaFix | lib | xrLuaFix | 9 | 7 | LuaJIT, xrCore | xrEngine |
| Externals/LuaJIT | BuildVm | exe | BuildVm | 5 | 1 | — | — |
| Externals/LuaJIT | LuaJIT | DLL | LuaJIT | 1 | 0 | — | luabind, xrAICore, xrEngine, xrGame, xrLuaFix, xrPhysics, xrRender, xrUI |
| Externals/LuaJIT | minilua | exe | minilua | 1 | 0 | — | — |
| Game | xrAICore | DLL | xrAICore | 12 | 84 | luabind, LuaJIT, xrCore, xrEngine | xrGame |
| Game | xrGame | DLL | xrGame | 974 | 1308 | imgui, luabind, LuaJIT, xrAICore, xrCore, xrEngine, xrPhysics, xrSound, xrUI | XR_3DA, xrFrame, xrSdk, xrServer |
| Tests | xrTests | exe | xrTests | 36 | 24 | diligent, freetype, jolt, quickjs, rmlui, xrAssets, xrCore, xrEngine, xrPhysics, xrSound | — |
| Tools | xrAssets | lib | xrAssets | 37 | 19 | — | xrAssetsBuild, xrTests |
| Tools | xrAssetsBuild | exe | xrAssetsBuild | 1 | 0 | xrAssets | — |
| Tools | xrCompress | exe | xrCompress | 3 | 2 | xrCore | — |

## Граф (свои проекты; Externals — без внутренних связей)

```mermaid
graph LR
    XR_3DA_F475["XR_3DA"]
    XR_3DA_F475 --> xrCore_A0F7
    XR_3DA_F475 --> xrEngine_2578
    XR_3DA_F475 --> xrGame_2006
    XR_3DA_F475 --> xrRender_D6A1
    XR_3DA_F475 --> xrRenderNull_76CF
    XR_3DA_F475 --> xrSound_CCCA
    xrAICore_5CB0["xrAICore"]
    xrAICore_5CB0 -.-> luabind_CCD4["luabind"]
    xrAICore_5CB0 -.-> LuaJIT_632A["LuaJIT"]
    xrAICore_5CB0 --> xrCore_A0F7
    xrAICore_5CB0 --> xrEngine_2578
    xrAssets_776C["xrAssets"]
    xrAssetsBuild_7CC8["xrAssetsBuild"]
    xrAssetsBuild_7CC8 --> xrAssets_776C
    xrCompress_EF76["xrCompress"]
    xrCompress_EF76 --> xrCore_A0F7
    xrCore_A0F7["xrCore"]
    xrCore_A0F7 -.-> GameNetworkingSockets_7A3E["GameNetworkingSockets"]
    xrCore_A0F7 -.-> libprotobuf_7A3E["libprotobuf"]
    xrCore_A0F7 -.-> OPCODE_DAFD["OPCODE"]
    xrCore_A0F7 -.-> sentry_7ADC["sentry"]
    xrEngine_2578["xrEngine"]
    xrEngine_2578 -.-> DiscordGameSDK_CFF9["DiscordGameSDK"]
    xrEngine_2578 -.-> imgui_C8FB["imgui"]
    xrEngine_2578 -.-> luabind_CCD4["luabind"]
    xrEngine_2578 -.-> LuaJIT_632A["LuaJIT"]
    xrEngine_2578 -.-> ozz_6446["ozz"]
    xrEngine_2578 --> xrCore_A0F7
    xrEngine_2578 -.-> xrLuaFix_4E07["xrLuaFix"]
    xrFrame_C3F1["xrFrame"]
    xrFrame_C3F1 --> xrCore_A0F7
    xrFrame_C3F1 --> xrEngine_2578
    xrFrame_C3F1 --> xrGame_2006
    xrFrame_C3F1 --> xrRender_D6A1
    xrFrame_C3F1 --> xrSound_CCCA
    xrGame_2006["xrGame"]
    xrGame_2006 -.-> imgui_C8FB["imgui"]
    xrGame_2006 -.-> luabind_CCD4["luabind"]
    xrGame_2006 -.-> LuaJIT_632A["LuaJIT"]
    xrGame_2006 --> xrAICore_5CB0
    xrGame_2006 --> xrCore_A0F7
    xrGame_2006 --> xrEngine_2578
    xrGame_2006 --> xrPhysics_98D2
    xrGame_2006 --> xrSound_CCCA
    xrGame_2006 --> xrUI_37B3
    xrPhysics_98D2["xrPhysics"]
    xrPhysics_98D2 -.-> jolt_F740["jolt"]
    xrPhysics_98D2 -.-> luabind_CCD4["luabind"]
    xrPhysics_98D2 -.-> LuaJIT_632A["LuaJIT"]
    xrPhysics_98D2 --> xrCore_A0F7
    xrPhysics_98D2 --> xrEngine_2578
    xrPhysics_98D2 --> xrSound_CCCA
    xrPreview_A4F6["xrPreview"]
    xrRender_D6A1["xrRender"]
    xrRender_D6A1 -.-> diligent_3E9B["diligent"]
    xrRender_D6A1 -.-> imgui_C8FB["imgui"]
    xrRender_D6A1 -.-> luabind_CCD4["luabind"]
    xrRender_D6A1 -.-> LuaJIT_632A["LuaJIT"]
    xrRender_D6A1 --> xrCore_A0F7
    xrRender_D6A1 --> xrEngine_2578
    xrRenderNull_76CF["xrRenderNull"]
    xrRenderNull_76CF -.-> imgui_C8FB["imgui"]
    xrRenderNull_76CF --> xrCore_A0F7
    xrRenderNull_76CF --> xrEngine_2578
    xrSdk_4922["xrSdk"]
    xrSdk_4922 --> xrCore_A0F7
    xrSdk_4922 --> xrEngine_2578
    xrSdk_4922 --> xrGame_2006
    xrSdk_4922 --> xrRender_D6A1
    xrSdk_4922 --> xrSound_CCCA
    xrServer_B7E2["xrServer"]
    xrServer_B7E2 --> xrCore_A0F7
    xrServer_B7E2 --> xrEngine_2578
    xrServer_B7E2 --> xrGame_2006
    xrServer_B7E2 --> xrRenderNull_76CF
    xrServer_B7E2 --> xrSound_CCCA
    xrSound_CCCA["xrSound"]
    xrSound_CCCA --> xrCore_A0F7
    xrSound_CCCA --> xrEngine_2578
    xrTests_7A3E["xrTests"]
    xrTests_7A3E -.-> diligent_3E9B["diligent"]
    xrTests_7A3E -.-> freetype_C9EA["freetype"]
    xrTests_7A3E -.-> jolt_F740["jolt"]
    xrTests_7A3E -.-> quickjs_EA45["quickjs"]
    xrTests_7A3E -.-> rmlui_F784["rmlui"]
    xrTests_7A3E --> xrAssets_776C
    xrTests_7A3E --> xrCore_A0F7
    xrTests_7A3E --> xrEngine_2578
    xrTests_7A3E --> xrPhysics_98D2
    xrTests_7A3E --> xrSound_CCCA
    xrUI_37B3["xrUI"]
    xrUI_37B3 -.-> freetype_C9EA["freetype"]
    xrUI_37B3 -.-> imgui_C8FB["imgui"]
    xrUI_37B3 -.-> luabind_CCD4["luabind"]
    xrUI_37B3 -.-> LuaJIT_632A["LuaJIT"]
    xrUI_37B3 -.-> quickjs_EA45["quickjs"]
    xrUI_37B3 -.-> rmlui_F784["rmlui"]
    xrUI_37B3 --> xrCore_A0F7
    xrUI_37B3 --> xrEngine_2578
    xrUI_37B3 --> xrSound_CCCA
```

## Никто не ссылается (кандидаты в A2)

Не exe и без `ProjectReference` на них из решения. Это не значит «не нужен»: DLL могут грузиться по
имени (`LoadLibrary`), рендеры — через список модулей `xr_3da`. Проверять по коду перед удалением.

- `xrPreview` (DLL, src/Apps/xrPreview/xrPreview.vcxproj)
- `xrSdk` (DLL, src/Apps/xrSdk/xrSdk.vcxproj)
