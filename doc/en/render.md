# Render

> **Status:** active. DG is the production renderer (D3D12 default, Vulkan runs the game but is not at parity); NG is a working prototype on top of DG (clustered lights + shadow cache accepted); GI, photo mode, RT and mirrors are planned or unverified · **Updated:** 2026-12-10 · **Last step:** net1401 (2026-11-17, last render feature); net1435 (Nov 2026, last render tests)
> Languages: **English** · [Русский](../ru/render.md) · [Українська](../ua/render.md)

## Summary

There is one render module, **DG**, built on Diligent Engine 2.5.6 (D3D12 by default, Vulkan since net1123, D3D11 being retired). It has two frame pipelines: "classic" (`-r4`, the original R4 look, kept as a fallback) and "new" (`-rdg`, G-buffer + TAA/DLSS, GTAO, SSR/SSGI, probes, atmosphere, volumetric clouds and fog, GPU grass, GPU-driven statics and trees, baked virtual geometry). Shaders are HLSL compiled with DXC (SM 6.0 on Vulkan, 6.6/6.8 on D3D12). The old per-API renderers are gone from the tree: since net1170/net1171 the render folders are `xrRender` (DG) and `xrRenderNull` (server), and GL/non-DG conditional compilation was removed. Renderers can be hot-switched at runtime with a loaded level (`renderer_switch`).

**NG** (`-rng`, `renderer_ng`, id 9) is a copy of DG as a separate module (`xrRenderNG`, same sources plus NG files) that is the playground for a next-generation pipeline modelled on the Godot "Mariner" fork (technology reference) and Spartan Engine (code structure; MIT, license in `licenses/spartan-engine.txt`). NG so far has: a frame-graph description with extensible nodes, a clustered-light grid, clustered shading of unshadowed point and spot lights, and a static-layer shadow cache for shadowed lights (default on). The decision net1181 (Clustered Deferred, not Forward+) applies to DG; NG compares both, but `ng_plan.md` makes Forward+ the main candidate and Clustered Deferred the control branch. The Forward+ branch (NG3b) is not yet built.

GPU-driven rendering (GD0-GD5), baked virtual geometry (VG0-VG5, `level.vg`), the far plan (FP1-FP6), Brixelizer-like GI (G1-G6, written, not verified in game) and optimization steps O1-O2 are done in DG. Remaining large work: Vulkan V4-V6, VG6-VG8 (visibility buffer, mesh shaders, retire tessellation), GI G7-G9, O3-O6, NG1-NG7, RT/photo mode, mirrors/portals.

## Code map

| Path | What |
|---|---|
| `src/Engine/Render/xrRender/` | The DG render module: level, sectors/HOM, dsgraph, shaders/blenders, `D3DXRenderBase`, `R_Backend*`, `RendererRebuildable` (hot switch), `RenderHolderCounters.h`, `RenderPhaseCensus.h` |
| `src/Engine/Render/xrRender/dg/` | Diligent layer and DG passes: `dg_diligent` (device, factory, swap chain, D3D12/Vulkan choice), `dg_pso` (PSO/SRB, signatures, indirect draws), `dg_passes.cpp` (compute passes: GD, VG, GI, fog, clouds, GTAO ...), `dg_bindless`, `dg_buffers`, `dg_textures`, `dg_gi` (SDF cascades), `dg_dlss`, `dg_imgui`, `dg_rml`, `dg_native`, `dg_hw` |
| `src/Engine/Render/xrRender/pipeline/` | R2/R4-level pipeline code shared by "classic" and "new" (`r2.h`, `r2_loader.cpp`, light/target code) |
| `src/Engine/Render/xrRender/rhi/` | `rhi::*` types over Diligent objects (after the A3.5 step), 3DFluid |
| `src/Engine/Render/xrRender/logic/` | Device-free render decisions (sun far-cache, scene split, SMAP allocator) for unit tests |
| `src/Engine/Render/xrRender/xrRender_console.cpp` | Render console variables (`dg_*`, `ng_*`, `r__*`, `r_*`) |
| `src/Engine/Render/xrRenderNG/` | NG module: `xrRender_NG.cpp` (mode `renderer_ng`), `ng_frame_graph.*`, `ng_lights.*`, `ng_cluster_gpu.*`, `ng_cluster_math.h`, `ng_shadow_cache_math.h`, `xrRenderNG.vcxproj` |
| `src/Engine/Render/xrRenderNull/` | Null renderer for the headless server |
| `src/Engine/Render/xrRenderPC_R4/` | Empty leftover directory (R4 is the "classic" pipeline of the DG module) |
| `src/Engine/xrEngine/RenderDocCapture.*`, `Externals/renderdoc/` | RenderDoc in-engine capture, shared by all renderers |
| `src/Engine/xrCompute/` | `xrCompute` (CPU/GPU compute job layer); CUDA only ever behind it (hypothesis, see Ideas) |
| `src/Core/xrCore/common/VgFormat.hpp` | `level.vg` format (v2, pages and clusters) |
| `src/Tools/xrAssetsBuild/` | Offline builder: `level.b3` clusters/LOD, `level.vg` baked statics, ground maps, impostors (`-vg_edge`, `-vg0`, `-vg_bake`, `-gamedata`, `-only`) |
| `Externals/DiligentCore`, `Externals/diligent-proj` | Diligent 2.5.6 (D3D11, D3D12, Vulkan; hand-maintained source list in `diligent.vcxproj` and `CMakeLists.txt`), `Externals/DLSS`, `Externals/meshoptimizer` |
| `res/gamedata/shaders/dg/` | DG HLSL shaders (443 files). NG uses the same folder until the first divergence (no `shaders/ng` exists yet) |
| `tools/renderdoc/rdc_markers.py` | Frame markers from a `.rdc` without RenderDoc |
| `tools/bench/`, `stand.bat`, `Apps/xrFrame` | Bench scripts (`*.bench`) and the one-command stand; `bench_report.py`, `pair_check.py` |
| `src/Tests/xrTests/test_render_*.cpp` | Render tests (`render_logic`, `render_device`, `render_smap`, `render_ng_cluster`, `render_ng_shadow_cache`) |

## Done

### Foundation and frame contract
- **RenderDoc inside the engine** — `-renderdoc`, `rdoc_capture`, `rdoc_ui`, `rdoc_status`, `rdoc_capture_on_switch`; one module for all renderers (B1, net332).
- **Frame phase contract** — `IRender::MarkerBegin/End`, `rp_*` phases with per-phase CPU time census and GPU timestamps (B2.1-B2.4, net333-335); null renderer as the first foreign implementation (B2.5, net359).
- **DG renderer born next to R4** — copy-then-rework (B4, net418), Diligent attached to the D3D11 device (net419-421), buffers/textures/shaders/states/targets wrapped one by one (net422-425), picture comparison with `r__step_pair` (net428). D3D11-only code inventory in `rhi_inventory.md` (A3.5.0).
- **One module, two pipelines** — "classic" (`-r4`) and "new" (`-rdg`) in one DLL (A3.2-A3.3, net774-782); the R4/DG divergence inventory is `render_pipelines.md`.
- **Everything through Diligent, D3D12 default** — own device on D3D12 (net864), DXC, Agility SDK, DLSS on D3D12, D3D12 debug layer/GBV/DRED (`-d3d_debug`, `-d3d_gbv`, `-d3d_break`, net854, net1048).
- **Render tests RT1/RT2** — logic tests without a device and WARP D3D11 device tests (net420-425); NG cluster and shadow-cache tests, SMAP allocator test (net1435 packs 17-19).
- **Tree reorganization** — GL and non-DG conditional compilation removed, two render folders `xrRender` (DG) and `xrRenderNull` (F4a/F4b, net1170-1171).

### Renderer hot switch
- **Render swap with a loaded level** — `renderer_switch` works from the main menu and in a loaded level; inventory of render holders (`RenderHolderCounters.h`, `r__reset_refs_watch`), `IRenderResettable`/`RendererRebuildable`, game-persistent layer survives the swap, game time frozen during the swap (step 13a, `renderer-hot-switch.md`).
- **Swap as an ordinary setting** (13b); render swap between modules is main-menu only (DG to NG, net427).

### DG pipeline ("new")
- **New G-buffer, motion vectors, TAA/DLSS-SR/DLAA, exposure, GTAO, atmosphere by time of day and weather, volumetric clouds and fog, SSR/SSGI, probes and cubemaps, rain/wetness, GPU particles/motes** — (net399-735, `dg_plan.md`, `status-2026-11-01.md`).
- **PBR-lite P1-P4, parallax (POM, relief, silhouette variants, distance steps, SDK tab), depth displacement for lights and shadows, wet brick/asphalt, puddles, ground layers by height maps** (net476, net997-1059, `dg_plan.md` 3.20).
- **Tessellation T1-T7 with displacement** (statics, models, ground, Phong, characters, bark; patch budget `r_pom_tess_budget`) — done but to be replaced by baked VG (decision net1077).
- **Shadows** — sun cascades with far-cache, PCSS, contact shadows, sun shadows without "pop-in" (B4 requirements 30.09), shadows of light sources.
- **Interior mapping for windows** (`dg_interior`, net706-712) and glass blocks GB1-GB2 (net1060-1070; root cause of "red windows" was stale shaders in the game copy).
- **Grass and far field** — GPU grass layout (G4, net503-512), far grass colour in ground (G2, net459); far shrubs, far ground detail, tree impostors (octahedral atlases, 57 species), static LOD windows 5/15/40 cm by screen error, far terrain ring/forest/ocean, DoF/binocular (FP1-FP6, net909, 937-962).
- **TAA ghosting fixes behind NPCs on grass** (net1219-1223); dark/over-shadowed grass diagnostics `dg_foliage 3..7`, `dg_foliage_ao` (net1157-1158).

### GPU-driven and virtual geometry
- **GD0-GD2** — data census, geometry pages, multi-draw, bindless material table (net880-890).
- **GD3/GD4** — static culling with pyramid + two-pass Hi-Z, sun-cascade culling on GPU; terrain and `DG_SURF_*` classes as per-pass buckets (net896-908, 943). Consoles `dg_gd`, `dg_gd_sun`, `dg_gd_hiz`, `dg_gd_lights`.
- **GD5** — trees culled and LOD'd on GPU (`dg_gd_trees`, net899-908).
- **VG0-VG1** — census of tessellated materials (net1078-1079), `xrAssetsBuild` baking of displacement + cluster DAG with meshoptimizer (net1081, `-vg_bake`).
- **VG2/VG3** — GPU DAG cull with Hi-Z, screen-error LOD, vertex-pulling draw into the G-buffer (`dg_vg`, `dg_vg_px`, net1085-1087).
- **VG4/VG5** — shadow cascades from VG, streaming pages (`level.vg` v2, `dg_vg_mem`, `dg_vg_pages`, `dg_vg_log`, net1095-1097). Decision: no "tessellation bridge into GD3" (net1077).

### GI (Brixelizer-like), G1-G6
- **G1-G3** — SDF cascades from `level.vg` clusters, voxelization, brick atlas, tracing (`dg_gi`, `dg_gi_cascades`, `dg_gi_voxel`, `dg_gi_debug`, `dg_gi_view`, net1098-1103).
- **G4-G6** — radiance-cache lighting (`dg_gi_albedo`), screen probes + diffuse GI (`dg_gi_diffuse`), SDF reflections (`dg_gi_spec`), cache light in slices (`dg_gi_light_split`, net1105-1107, net1121). Code written; in-game verification still pending (see In progress).

### Optimization (O-stage)
- **O1** — sort keys computed once (net1109); **O2** — second compute queue with fences and self-test (`-dg_async`, `-dg_async_test`, net1110-1112), clouds on the compute queue (`dg_async_clouds`, net1116; GPU hang fixed by a 600-call warm-up). Measurements in `opt_plan.md` and net1389 (`ng_combine` stand).

### Vulkan (V0-V3)
- **V0-V2** — Diligent `GraphicsEngineVulkan` built (volk, SPIRV-Cross, `spv_dxcompiler.dll`), `-r_api vulkan` creates device and swap chain (net1111, 1122-1125).
- **V3** — HLSL via DXC to SPIR-V (SM 6.0 tier, `_spv60` cache), many fixes (net1127-1157); Zaton renders on Vulkan (milestone net1155). Paired measure net1159-1160: Vulkan 13-13.5 fps vs D3D12 12-14 fps on the same scene, per-pass parity (no DLSS on Vulkan).

### NG (next-generation module)
- **NG0** — module `xrRenderNG`, `-rng`, `renderer_ng` id 9 (net1372). **NG1a/b** — frame graph description (`ng_graph 1/2`) and extensible nodes with resource lifetimes (net1373-1374; `ng_test_node`).
- **NG2** — light cluster grid: reference layout, GPU assignment pass, cost 0.03-0.06 ms at ~20 lights (net1375-1377; `ng_cluster_debug`).
- **NG3a** — clustered shading of point lights without shadow (`ng_pipeline 1/2`, net1378), picture parity with DG accepted (net1379-1381); spot lights without shadow with projective cones (NG3a-4, net1389-1392, accepted). Stress: at 128 lights `rp_lights` 3.32 to 1.58 ms, at 400 lights 10.55 to 4.18 ms (net1385); at 8 lights NG is +0.18 ms vs DG (net1383).
- **NG4a** — shadow cache for lights: dry-run (net1395), whole-group cache (net1397, zero hits), then split static layer (net1398). `ng_shadow_cache 2` default (net1401): Jupiter `rp_lights` CPU ~10.0 to ~2.4 ms, GPU ~3.2 to ~2.4 ms, up to 85% group hits, 8 cache slots; picture accepted (net1398b, net1400).
- **Bench stand** — `xrFrame --bench`, `stand.bat <step>`, `bench_report.py`, `pair_check.py`, steps `ng3b`, `ng_stress`, `ng_pair`, `ng_combine`, `ng_spot`, `ng_shadow`, `ng_shadow_cache*`, `dg_pair`, `dg_spot*` (net1382-1400).
- **Frame stage switches** — `r_stage_*` (13 + 18 stages) and `r_view 0..6` G-buffer inspection (net1407-1410, mostly for the SDK; engine build not verified in the log).

## In progress

- [ ] Vulkan V3 to V4 — scene renders; open items: back-buffer layout/synchronization with `-dg_async`, `own_states` replaced by Diligent transitions, queries and timestamps, geometry/tessellation shaders back (`[[vk::location]]`), bindless SM 6.8 on SPIR-V (`vulkan_plan.md`, net1160 is the last Vulkan log entry; current state after that is unverified).
- [ ] GI verification — G4-G6 wait for in-game runs of `dg_gi_view`, `dg_gi_diffuse`, `dg_gi_spec`; measured `pass_gi_light` 18-27 ms with `dg_gi 1` on RTX 2070 Max-Q, so light update must be amortized (`gi_plan.md`, net1160).
- [ ] NG light pipeline — NG3a/NG4a accepted; NG3b (Forward+ branch, decision criteria in `render_plan.md` B6) not started; NG3c (shadows from the cluster pass) deferred after net1401 because remaining `rp_lights` GPU is dynamic redraw + accumulation, not maps (`ng_plan.md`, net1402).
- [ ] Shadow-cache misses on Jupiter — 17-32 captures per window not explained; pair 3 of `ng_shadow_cache_pair` not rechecked (`ng_plan.md` 6l, net1402).
- [ ] VG streaming build/run check — VG5 was written (net1095) and the VG2-VG3 path verified on Zaton; later runs not logged in the files read (`gpu_driven_plan.md` 3d).

## Planned

### Next
- [ ] Vulkan V4 (`vulkan_plan.md`) — states and queues, `-dg_async` on Vulkan, timestamps.
- [ ] Vulkan V5 — DLSS through NGX Vulkan (`NVSDK_NGX_VULKAN_*`), after V4.
- [ ] Vulkan V6 — picture parity with D3D12 (RenderDoc `rp_*` markers, `gpu: frame`, GI, clouds, FP4, GD trees, water), then remove D3D11 and decide fate of R4.
- [ ] GI G7 (dynamic objects every frame, area invalidation), G8 (lightmaps as fallback, probe relation), G9 (hardware RT variant) (`gi_plan.md`).
- [ ] VG6 (visibility buffer `R64_UINT`, material resolve by class), VG7 (mesh/task shaders, `dg_vg_mesh`, vertex pulling as fallback), VG8 (remove HS/DS tessellation path for statics) (`gpu_driven_plan.md` 3d).
- [ ] O3-O6 (`opt_plan.md`) — FP16/wave on existing compute passes, FFX SPD bloom, VRS for `rp_sun`/`rp_lights`; O4 mesh shaders only together with VG7; O5 T3-T6 threads; O6 DirectStorage and SER/OMM after measurements and G9.
- [ ] NG1 follow-up: bindless resources in NG (frame graph barriers stay with Diligent); NG3b Forward+ comparison; NG4b-c culling and meshlets, NG5 GI and ReSTIR DI/RT shadows, NG6 post and upscalers (GTAO bent normals, DOF, motion blur, DLSS/FSR3 frame generation, dynamic resolution), NG7 materials (`ng_plan.md` 3).
- [ ] Fresh measurement after VG/GI — last full measure is 16.10 (Zaton, "new", D3D12, 35-39 fps, GPU 21-30 ms); the NG stand numbers (73-100 ms GPU at 2456x1382, all passes on) are not comparable (net1388).

### Later
- [ ] RT foundation RX0-RX6 (device features log, BLAS/TLAS on geometry pages, hit-point material, RT sun shadows, RT reflections, RTAO, DDGI) (`photo_plan.md`).
- [ ] Photo mode: PH0-PH4 (view 1 raster with accumulation, view 2 path tracer on DG, view 3 unbudgeted + OIDN, USD export to Cycles); FG1-FG4 (Streamline DLSS, DLSS-G + Reflex, mandatory FSR 3.1 frame generation, optional HDR). No code exists yet (`photo_plan.md`, net992).
- [ ] Raster GI steps GI1-GI6 of the photo plan (probe albedo, Chebyshev visibility, multi-bounce, SH9 sky, emissive surfaces, far GI beyond 72 m).
- [ ] Mirrors and portals M0-M7 (cost measurements, planar mirror A, culling, moving/car mirrors, baked cube impostor B, portals with recursion, world cache C, SDK editor) (`mirror_plan.md`, plan only since net1071).
- [ ] Window rooms as volumes (Radiant Foam/3DGS, I4, net993) after PH3/PH4.
- [ ] Transparent objects by clusters (C4) and clustered fog; big-world cell streaming render (GD6, RS5) after FP4-FP5.
- [ ] Opacity/shading steps from `dg_plan.md` 3.x not yet taken (water depth/underwater/ocean 3.15, drying after rain 3.16, voxel world 3.17, local light effects 3.22, light sources halo/rays).

### Ideas / not taken into work
- [ ] WebGPU backend (`-r_api webgpu`, Diligent `GraphicsEngineWebGPU`, Dawn on desktop, Emscripten in browser) and WebGL2 fallback — `architecture_plan.md` section G; WebGPU is not named in the 31.10 backend decision, no compute passes means no DG compute path (`vulkan_plan.md` 6).
- [ ] Metal (A3.7) after Vulkan and Linux: reuse DXC to SPIR-V and SPIRV-Cross to MSL, Diligent `GraphicsEngineMetal` or MoltenVK as fallback (`vulkan_plan.md` 8, net1124).
- [ ] CUDA consumers behind `xrCompute` only if a measurement shows D3D12/Vulkan compute losing or the job is offline (offline GI/lightmap bakes, SDF, DAG simplification, hydrology). NRD denoiser would run without CUDA (`ng_plan.md` 4).
- [ ] Compute shaders for GL/WebGL2 — not planned.

## Known issues and debts

- Vulkan: geometry shader 3DFluid and tessellation (HS/DS) are disabled; `DILIGENT_NO_HLSL=1` (no SPIRV-Tools legalization) — some shaders may need it; `-dg_async`, timestamps and `dg_gpu` census were disabled until V4 (net1141, `status-2026-11-01.md`).
- `res/gamedata/shaders/dg` versus the game-folder copy diverged twice and cost days (net998, net1069); always sync both.
- Two static paths live in parallel (`level.vg` VG and the old `normal` path); tessellation T1-T7 stays until VG6-VG8; coverage of the GPU path was ~11% while tessellated statics (93% of triangles) stayed on the old path (net1077).
- GD path gaps: dynamic objects/NPC, `wmark`, emissive, distortion (`L_special`), transparency; no triangle-count comparison GPU vs old path (`gpu_driven_plan.md` 3c).
- `-r4` classic pipeline and DG parity: the `xrRender_R4` project stays "Obsolete" until classic parity is confirmed; fate of R4 and GL decided after V6.
- DG light frames in pair mode: about 1 in 5 `r__step_pair` pairs have no light in both frames even with plain DG (occlusion query results) — a DG property, not NG (net1387-1388).
- Hot switch open debts (13a): `-d3d_debug` in `sdk.ini`, wrong `done in NN ms`, +1.1 GB per level feature-level change, the swap is not instant, instrumentation always on, GL cannot participate (`renderer-hot-switch.md` 9).
- NG: `FATAL: Too many lmap-textures` when loading Jupiter; empty `last_*.txt` reports; tree sway in static captures; MSAA and D3D11 unsupported for NG clustered light (net1378, net1402).
- GPU hang on Pripyat (`DEVICE_HUNG`) found and fixed in net1396; stand disk space is tight (`captures\step_*` cleaned by `stand.bat`, net1388).
- The "Zaton" stand cost numbers include a drifting load (3-6 ms between repeats); compare inside one run (net1383).
- Shader group in `cb_motes` showed 18 ms in census but costs ~0 when disabled — the census zone includes waits (net1389). Real costs: `dg_fog` 14.8 ms, `dg_ssgi` 10.9, `dg_probe` 7.6, `dg_clouds` 4.2, `dg_ssr` 2.3-3.8 (stand 2456x1382).
- Wall behind a portal near the barge hatch stairs, level-start asset integrity, AI/Lua spikes (carried from earlier status snapshots).

## How to run and verify

- Pick the renderer at start: `-rdg` (DG "new"), `-r4` (DG "classic"), `-rng` (NG, D3D12/Vulkan only), `-r_api d3d12|d3d11|vulkan` (default d3d12); `renderer` / `renderer_switch <mode>` in the console (hot switch; NG swap from the main menu only).
- Debug: `-d3d_debug` (D3D12 layer, Vulkan validation), `-d3d_gbv`, `-d3d_break`, `-dg_dxc_check`, `-dg_async`, `-dg_async_test`, `-dg_gpu_serial`, `-frame_diag` (per-pass census) with `r__gpu_passes 1`, `-dg_software` (xrFrame without GPU).
- Capture: `-renderdoc`, `rdoc_capture`, `rdoc_ui`, `rdoc_status`; frame markers `rp_*`, `cb_*`; `python tools/renderdoc/rdc_markers.py <file.rdc>`.
- Compare pictures: `r__step_pair all`, `r__step_compare`, `r__step_tolerance`, `r__step_near_px`, `frame_hold`, `cam_lock` (open to the client since net1378).
- NG consoles: `ng_graph 0..2`, `ng_cluster_debug 0..3`, `ng_pipeline 0..2` (1 = clustered point and spot lights, 2 = clusters only in frame B of a pair), `ng_shadow_cache 0..3` (default 2), `ng_light_stress N`, `ng_light_stress_spot`, `ng_light_stress_shadow`, `ng_test_node`.
- VG/GI consoles: `dg_vg`, `dg_vg_px`, `dg_vg_mem`, `dg_vg_pages`, `dg_vg_log`, `dg_gi` (+ `_cascades`, `_voxel`, `_view`, `_diffuse`, `_spec`, `_debug`, `_light_split`); bake with `xrAssetsBuild -vg_edge <cm>` / `-vg_bake <cm>`; full list in `console_commands.md`.
- Stand (repo root): `stand.bat <step>` runs `xrFrame -cop -rng -frame_diag --level zaton --bench tools\bench\<step>.bench` and writes `tools\bench\last_<step>.txt`. Steps: `ng3b`, `ng_stress`, `ng_pair`, `ng_combine`, `ng_spot`, `ng_shadow`, `ng_shadow_cache`, `ng_shadow_cache2`, `ng_shadow_cache_pair`, `dg_pair`, `dg_spot`, `dg_spot2`. Variables `STAND_GAME`, `STAND_CFG` (Mixed), `STAND_LEVEL` (zaton, jupiter, pripyat), `STAND_RENDER` (-rng or -rdg), `STAND_MODE`. `stand_tests.bat` runs all tests.
- xrTests: `-ts=render_ng_cluster`, `-ts=render_ng_shadow_cache`, `-ts=render_smap`; older suites `render_logic`, `render_device` (WARP, Windows only).
- Hot-switch check: switch back and forth many times; log must end with `live objects: 1 line(s)`.
- Acceptance bar per step: measure first, written acceptance criterion before the change, comparison scenes Zaton (night/dusk), Jupiter (plant), Pripyat (interiors, day), RTX 2070 Max-Q reference hardware.

## Detailed documents (Russian)

| Document | Contents | State |
|---|---|---|
| [`render_plan.md`](../render_plan.md) | Lane B: RenderDoc B1, frame contract B2, DG birth B4, render tests RT, sun shadow requirements, grass B5, NG decision B6 | active (B1-B5 done, B6 started) |
| [`dg_plan.md`](../dg_plan.md) | DG review 02.10: light, PBR, shadows, sky/clouds, RT, DLSS, surfaces, interiors, mesh shaders, parallax/tessellation; order of stages | active reference (171 KB; many sections done, 3.1 C-steps partly moved to NG) |
| [`ng_plan.md`](../ng_plan.md) | NG: Mariner/Spartan references, transfer matrix, NG0-NG4a steps and results | active |
| [`gpu_driven_plan.md`](../gpu_driven_plan.md) | GD0-GD5 and VG0-VG8 (decision 30.10), VG5 streaming | active (GD done, VG6-VG8 open) |
| [`vulkan_plan.md`](../vulkan_plan.md) | Vulkan V0-V6, D3D12-specific places, Metal note | active (V3 done, V4+ open) |
| [`gi_plan.md`](../gi_plan.md) | Brixelizer-like GI G0-G9 | active (G1-G6 written, G7-G9 open) |
| [`opt_plan.md`](../opt_plan.md) | O0-O6 optimization stages, libraries, measurements | active (O1-O2 done) |
| [`far_plan.md`](../far_plan.md) | FP1-FP6 far plan (grass, ground, impostors, static LOD, horizon) | reference (FP1-FP6 done; FP3 by measurement) |
| [`photo_plan.md`](../photo_plan.md) | PH/RX/GI/FG: photo mode, RT, raster GI, upscaling and frame generation | planned (no code) |
| [`mirror_plan.md`](../mirror_plan.md) | Mirrors and portals M0-M7 | planned (no code) |
| [`renderer-hot-switch.md`](../renderer-hot-switch.md) | Invariants that make renderer swap possible, 13a/13b | reference (done) |
| [`render_pipelines.md`](../render_pipelines.md) | R4/DG divergence inventory for the merge (generated by `tools/deps/dg_blocks.py`, net775) | obsolete (merge done; conditionals removed in net1171) |
| [`rhi_inventory.md`](../rhi_inventory.md) | Direct D3D11 calls in render (A3.5.0, generated, net790) | obsolete (all through Diligent; regenerate if needed) |
| [`diligent_components.md`](../diligent_components.md) | Review of Diligent components to use (05.10) | superseded (written for DiligentCore D3D11-only; Vulkan and D3D12 now built) |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | Project snapshot at 1 November | reference (render section up to net1139, outdated for Vulkan/NG) |
| [`roadmap.md`](../roadmap.md) section 13 and net1372-net1401 | Work log: RHI, hot switch, NG steps and stand results | active log |
| [`console_commands.md`](../console_commands.md) | All render console variables | reference |
| [`launch_params.md`](../launch_params.md) | `-r*`, `-r_api`, `-d3d_*`, `-dg_*` launch keys | reference |
| [`libs_plan.md`](../libs_plan.md), [`threads_plan.md`](../threads_plan.md), [`vegetation_plan.md`](../vegetation_plan.md), [`architecture_plan.md`](../architecture_plan.md) | Libraries (FidelityFX), threads T3-T6, vegetation impostors, architecture steps A3/G (WebGPU) | related (other areas own them) |

## Checkpoint notes for AI agents

- **Net numbers are global**; every step is logged in `doc/roadmap.md` as `### netNNNN - title` (latest entries at the end of the file). After a step update this document's Done / In progress and `doc/en/TODO.md`.
- **Shaders live in `res/gamedata/shaders/dg`; the game folder has its own copy that may be newer and differs.** Sync both; stale game-copy shaders caused the "red windows" bug (net1069) and others (net998). NG has no `shaders/ng` yet; the first diverging shader must create `ng/` (binding points: `r2.h::getShaderPath`, `dg_passes.cpp`, `r4_shaders.cpp` cache name).
- NG sources are the same files as DG (`xrRenderNG.vcxproj` compiles `..\xrRender\...` with `RENDER_NAMESPACE=render_ng`, `XR_RENDER_NG`); a file is copied to `xrRenderNG\` only at the first divergence. Gate NG-only code with `XR_RENDER_NG`; DG is the reference picture and must not change for NG work. `XR_RENDERERS` default is `DG;NG;Null` (Master Gold uses `DG;Null`).
- Bind resources by name through Diligent signatures; HLSL registers are not fixed (D3D12 and Vulkan both). Shader tiers: `g_tier`, macros `DG_SM`, `DG_WAVE`, `DG_BINDLESS`, `DG_VULKAN`.
- Mixed frames: after direct D3D11 calls call `InvalidateState`, but never on Vulkan (it resets the command buffer, net1146-1147).
- Workflow: measure, write the acceptance criterion first, compare with `r__step_pair`, run on Zaton/Jupiter/Pripyat, keep backups `.bak_netNNNN` as the repository does, and put long runs in `stand.bat` bench scripts rather than manual console sessions.
- Keep timings comparable: on the stand compare within one session; GPU timings drift by 3-6 ms and `frame_diag` zones can include waits.
- Decision log to respect: net1077 (VG instead of tessellation bridge), net1111 (D3D12 + Vulkan + OpenGL, D3D11 retired, Metal later), net1181 (Clustered Deferred for DG), 15.11 (NG follows Mariner/Spartan references; Forward+ main candidate in NG).
