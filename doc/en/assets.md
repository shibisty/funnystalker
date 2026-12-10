# Assets, import and modding

> **Status:** B3 pipeline (proxies, materials, `level.b3`/`meshes.b3`/`textures.b3`, `level.vg`) done and in use; import plan IM (PNG/JPG/GIF/WebP, glTF) not started; mod formats MF (Arma 3, BeamNG, GTA V) only the MF-A animation branch (Far Cry 2 / Metro 2033 via `ext-mv`) is in work · **Updated:** 2026-12-10 · **Last step:** net1206 (2026-11-04, MF-A face/animation hookup); B3/VG last: net1095 (VG5 streaming)
> Languages: **English** · [Русский](../ru/assets.md) · [Українська](../ua/assets.md)

## Summary
The project keeps the original game formats (`.dds`, `.ogf`, `.omf`, `level*`) as the base and adds **derived data next to
the sources**, computed once instead of per frame. Source formats are never modified (there is no xrLC in the tree and mods
must keep working). If a derived file is missing or stale (source hash mismatch) the engine falls back to the old behaviour
and logs what to run. The build tool is the library `xrAssets` plus the console tool `xrAssetsBuild` (standard library only,
meshoptimizer from `Externals`, own BC1–BC5 DDS decoder); the SDK (`sdk-python`) calls the same exe.

Outputs: `level.b3` (per-visual simplified proxy geometry for shadows, tree-trunk proxies, material per level shader),
`textures.b3` (average albedo, opacity, gloss, roughness, metalness per diffuse texture), `meshes.b3` (proxies of model parts),
and `level.vg` (baked virtual-geometry mesh: dense clusters, DAG, streamed pages — consumed by the GPU-driven renderer). Tree
imposters (octahedral, FP4) and horizon forest come from the far-plan track. The import plan IM (modern texture/model
formats) and mod-format plan MF (Arma 3, BeamNG, GTA V adapters) are designs; code for them is not in the tree except the
Far Cry 2 / Metro 2033 animation transfer, which lives in the sibling tool `C:\OSPanel6\home\ext-mv`.

## Code map
| Path | What |
|---|---|
| `src/Tools/xrAssets/` | library: `LevelSource`, `OgfSource`, `TextureSource`, `Proxy` (meshoptimizer simplification), `ShadowMask` (error by shadow mask), `LevelB3`, `MeshesB3`, `LevelMaterials`, `MaterialOverrides`, `Bake`/`Cluster`/`Displace` (VG baking, DAG), `ImageOut` |
| `src/Tools/xrAssetsBuild/` | console tool `xrAssetsBuild` (`main.cpp`; CMake + vcxproj) |
| `src/Core/xrCore/common/B3Format.hpp` | `.b3` file format (chunks, version, hash of `level` + `level.geom` + `level.geomx`) |
| `src/Core/xrCore/common/VgFormat.hpp` | `level.vg` format (header, records, vertices, dense clusters, DAG, pages v2) |
| `src/Engine/Render/xrRender/r2_loader.cpp` | `CRender::LoadVg` (net1085), `level.b3` loading and `[B3]` log messages |
| `src/Engine/Render/xrRender/dg/` | DG: bindless tables, GD3/GD5 culling, shadows from proxies, imposter baking (`fp4_bake`) |
| `src/Engine/xrMaterialSystem` (inside `xrEngine`) | `GameMtlLib` / `gamemtl.xr`: game material (friction, sounds, decals, penetration) — not the render material; stays |
| `tools/assets/` | Python measurement tools: `b3_inventory.py`, `b3_textures.py`, `b3_proxy_measure.py`, `gd0_inventory.py` |
| `res/gamedata/configs/` | `b3_materials.ltx` (human overrides, in the game folder `gamedata\configs`), `dg_surfaces.ltx`, `animation_packs.ltx` |
| `src/Tests/xrTests/test_assets.cpp` | assets library tests |
| `C:\OSPanel6\home\ext-mv` (outside repo) | Game Model Viewer v12 (TypeScript, `packages/gmv`): format readers and the MF-A retargeting scripts (`tools/retarget-fc2.ts`, `retarget-metro.ts`, `mf-a-census.ts`, `engines/xray/write-omf.ts`) |

## Done
- **B3.0 survey** (net377) — measurement tools in `tools/assets/`; plan accepted.
- **B3.1 static proxies** (net378, accepted 30.09) — `xrAssets` reads levels, builds `normal`/`progressive` proxies at 5 cm error, `level.b3` with hash; 22 levels: 27–48 % of triangles, 0.01–0.1 s per level; tests green.
- **B3.2 first consumer: sun shadows** (net379–381) — cascades use proxies (`r2_sun_proxy 0/1/2`); far cascade saves a median 15 % of triangles. GPU shadow cost is only ~1 ms of ~15 ms frame, so the frame was found to be bound by grass, not shadows.
- **B3.3 trees** (net389–391, closed 01.10) — proxies per unique mesh: trunks/branches simplified by shadow mask, crowns kept as cards.
- **B3.4 textures and materials** (net385–387) — `textures.b3` (BC1–BC5 small mip: average albedo, opacity, gloss, roughness, metalness), per-shader material rows in `level.b3` (chunk 5), human overrides in `b3_materials.ltx` with HTML report and in-browser marking; 1424 of 5957 shader rows got metalness 1 (Zaton 215 of 649).
- **B3.5 models** (net392) — `meshes.b3`: 914 OGF, 1552 parts, 2.02 M -> 0.68 M triangles (33.6 %); proxies chosen by shadow mask; DG shadows of dynamics use them.
- **B3.6 whole build and SDK** (net393) — `-all`, `-check` (exit code 1 if stale), SDK menu "Resources -> Build render data (B3)" / "Check", `doc/modding_assets.md`.
- **GD (GPU-driven) foundation** (net880–892) — clusters of static in `level.b3` (GD1), multi-draw indirect per geometry (GD2), bindless tables (GD2.3), GPU culling by visibility pyramid (GD3, `dg_gd 3` default).
- **VG baking** (net1081–1082) — `xrAssetsBuild -vg_bake`, `-vg_edge <cm>` (bake and write), `-vg_min`, `-vg_out`, `-vg_obj`, `-vg_check`; format in `VgFormat.hpp`; separate file `level.vg` or `level.vg_<variant>`, `level.b3` untouched.
- **VG1a DAG** (net1083ff) — cluster groups via `meshopt_partitionClusters`, DAG built together with `-vg_edge` (`-vg_no_dag` to skip).
- **VG2a engine loads `level.vg`** (net1085) — cvar `dg_vg` (0 off, 1 `level.vg`, N>1 `level.vg_e<N>`); static drawn without tessellation.
- **VG5 streaming** (net1095) — format v2: pages of whole DAG groups, page pools, GPU feedback requests, `dg_vg_mem`. Status: written; first runs reported after net1096 fix; all levels must be re-baked (`xrAssetsBuild -vg_edge 20 -vg_min 1 -vg_out e20 ...`).
- **Tree imposters FP4 and horizon forest** (net946–958) — octahedral imposters baked at load (`fp4_bake`), dithered mesh-to-imposter transition (`dg_fp4_noise`, `dg_fp4_band`), far forest ring FP6.3; TDR fix when baking with tessellated bark (net1046). Plan: `far_plan.md`, `vegetation_plan.md`.
- **Level-source analysis** (net880) — raw resources of CoP exist on the user's machine (`rawdata`: levels, textures with `.thm`, `build.lights`, lightmaps); no SDK `.level`/`.object` scenes. In-game static editing would mean editing the built level plus re-baking lightmaps.
- **MF plan written** (net964, 22.10) — Arma 3 / BeamNG / GTA V adapters designed, legal frame: only the mod file format is read, the player places mods; decision of `import_plan.md` §4.1 revised.
- **MF-A: Far Cry 2 animation to stalker** (net1188–1206, 03–04.11) — A0 census (4266 `.mab`, ~4200 human; biped of 119 bones with 36 face bones), A1 `write-omf.ts`, A2 retarget to `bip01_*` in world coordinates, A3 in game via `animation_packs.ltx` (`fc2_animation.omf` attached to `actors\stalker_animation` without editing the OGF), `--slots` named pools (`norm_N_critical_hit_*`, `fc2_fall/lying/getup/die/flinch_*`), root-mover handling, variant pools `<name>_vN`, wounded stalker in Lua, limp, deaths, kneeling wounded.
- **MF-A: Metro 2033 animation and face** (net1201–1206) — 369 clips on stalker, `delta_hit_*` reactions as pool variants, wounded variants in Lua (`id % 6`), face idles (`head_idle_v*`) moved onto the 4 face bones of the stalker (jaw, eyes, eyelid).
- **xrFrame model/animation frames** (net1173–1177) — `--visual`, `--anim`, `--at`, `--slots`, `--parts`, `--serve` for checking converted models and clips without the full game.

## In progress
- [ ] MF-A hooking: check in combat (hit reactions, wounded FC2/Metro), `damage_` additive (FX) reactions, footstep marks of walk cycles (MF-A A3 tails, `mod_formats_plan.md` §6).
- [ ] Cover animations from Metro: they do not map 1:1 to X-Ray smart covers (shoulder to wall vs. facing the obstacle) — need new cover types; vault/jump clips wait for AI7a (`ai_plan.md`, net1204).
- [ ] VG5 verification: baking all levels and running streaming (`gpu_driven_plan.md` VG5, net1095–1096); after that VG6 (visibility buffer), VG7 (mesh backend), VG8 (cleanup, remove tessellation bridge).

## Planned
### Next
- [ ] **IM1 decoders and file lookup** — `xrImage` with stb and libwebp, `FindTextureFile` instead of the hard-coded `.dds` lookup in four places (`dx11Texture.cpp`, `glTexture.cpp`, `Texture.cpp`, `DetailManager.cpp`); PNG/JPG/GIF/WebP as textures (`import_plan.md` §2). First in the IM order.
- [ ] **IM4 glTF static/rigid models** — cgltf, an `OgfWriter` (no OGF writer exists in the tree), `GltfToOgf`, `xrAssetsBuild -gltf`, `.glb` path in `CModelPool` (`import_plan.md` §3).
- [ ] **IM5 skinned glTF models** — skin to bones/weights, bone shapes (OBB), ragdoll joints, part splitting by shader bone count; tests on `CesiumMan`, `RiggedFigure`.
- [ ] **IM7 motion import** — `-anim`, retargeting from Mixamo/CMU, `humanoid.ltx` bone map and report; shares the OMF writer and retarget with MF-A (done in `ext-mv`, not in `xrAssetsBuild`).
### Later
- [ ] **IM2 compression cache** — BC1/BC3 on CPU, BC7 on GPU, cache in `_appdata_` by source hash; `r__tex_cache`, `r__tex_cache_bc7`.
- [ ] **IM3 tools** — `TextureSource` reads new formats; `xrAssetsBuild -dds <file/folder>` for shipping a mod; SDK preview.
- [ ] **IM6 PBR materials from glTF** — normal and metal/roughness maps into DG, `textures.b3` source "map".
- [ ] **FP5 / L2 static LOD** — 2–3 index windows (5/15/40 cm) in `level.b3`, chosen by screen error in GD3/GD4 (`far_plan.md` §2b, `assets_plan.md` §5).
- [ ] **L4 distant NPC/item proxies** — `meshes.b3` proxies used as normal LOD, not only in shadows.
- [ ] **B3.6 archives** — read levels from `.db` archives through the engine FS (the tool reads unpacked gamedata only).
- [ ] **MF0 measurement** — user places 3–5 typical mods per kind (Arma character/weapon, two BeamNG cars, GTA animation pack); census of format versions.
- [ ] **MF1 foundation** — intermediate scene + OGF writer (IM4–IM5), arbitrary skeleton per model, "humanoid" bone map, translation cache by mod file hash, `gamedata/mods/<name>/`.
- [ ] **MF2 Arma models** (PBO, PAA, rvmat -> PBR, P3D/ODOL LOD 0, Fire Geometry -> bone shapes), **MF3 Arma weapons**, **MF4 animations** (RTM, YCD with retarget), **MF5 character editor**, **MF6 BeamNG car as a static**, **MF7 BeamNG soft-body on XPBD** (shared solver with destruction D5), **MF8 network** (mod list with hashes). Order: MF0 -> MF1 -> MF2 -> MF4 -> MF5 -> MF3 -> MF6 -> MF7 -> MF8.
- [ ] **MF-A A4/A5 face** — engine mechanism (bone limit per model, head as separate skeleton part with face bones), then content (Metro heads as stalker head visuals or own heads); after ozz M2.
### Ideas / not taken into work
- [ ] Animation proposals of `import_plan.md` §4: GTA-like motion feel, IK for feet/gaze, active ragdoll and get-up, crowds/scenarios, motion matching, trained controllers (§4.4 order, §4.5 sources).
- [ ] In-game level editing (move statics, AI graph): needs lightmap re-bake from `build.lights` or RT lighting instead of lightmaps; B3 only must not block it (per-visual hashed records are designed for it).
- [ ] One "surface list" in the SDK combining render material and `gamemtl` (two tables stay separate in the engine).
- [ ] Voxels for the farthest forest/city plane (Nanite-Foliage-like), `far_plan.md` FP6 later part.

## Known issues and debts
- `meshes.b3`: 340 parts without proxy (193 where the mask did not match: card clouds `topolinypuh`, lamps, doors); 30 weapon parts have none (nothing to simplify).
- Only the shadow consumer exists for proxies; the old B3.2 measurement showed small gain, so proxies matter mostly for RT/BLAS and clusters later.
- Metalness is not in the game data: it is hand-marked in `b3_materials.ltx` (candidates from `mtl\` textures and `.thm` lighting models).
- Static `level.b3` records go stale if the level changes (`! [B3] level.b3 is out of date`); mods that edit levels must re-run `xrAssetsBuild -all`.
- Two static paths coexist (`level.vg` and the old normal path) until VG8; tessellation T1–T7 stays in code until VG6–VG8.
- `level.vg` files must be re-baked after VG5 format change (v2); full 4 GB-class reads in VM were slow (`-vg_check`).
- No OGF writer, no PNG/glTF loader in the engine yet; the Python SDK has its own `ogf.py`, `dds.py` readers.
- MF-A: open items are listed under In progress; FC2 facial files (`.lfa/.lfe`, curves by hash) deferred in `ext-mv`.

## How to run and verify
- Build everything for a game folder: `xrAssetsBuild -all "<gamedata>"`; check staleness without writing: `xrAssetsBuild -check "<gamedata>"` (exit code 1 if stale, prints the rebuild command). Single parts: `-textures <gamedata>`, `-meshes <gamedata>`, `-levels <gamedata\levels>` or one level folder. Keys: `-report`, `-dry`, `-threads n`, `-error <m>` (default 0.05), `-lock_border`, `-mip <side>` (64).
- VG: `-vg_edge <cm>`, `-vg_min <cm>`, `-vg_out <name>`, `-vg_bake <cm>` (dry), `-vg_obj <file>`, `-vg_check <file>`, `-vg_no_dag`. Engine: `dg_vg 0/1/N`, `dg_vg_mem`, `dg_gd`.
- SDK menu: Resources -> Build render data (B3) / Check render data (B3); output lines start with `[b3]`.
- Log messages: `* [B3] level.b3: proxy for N visuals, shadow tris X -> Y`; `~ [B3] no level.b3 ...`; `! [B3] level.b3 is out of date for N visuals`; `! [B3] level.b3 version V, expected W`; `[FP6.3] far forest: ...`.
- Console: `r2_sun_proxy 0/1/2` (A/B for shadow proxies), `dg_gd`, `dg_fp4_band`, `dg_fp4_noise`.
- Reports: `textures_b3_report.html` (metal candidates, saves `b3_materials.ltx`), `level_b3_trees.html` (shadow masks of trees), `meshes_b3_report.html`.
- Metal marking: `xrAssetsBuild -report -textures <gamedata>`, mark in the HTML report, save to `gamedata\configs`, then `-all`. Format sections `[metal]`, `[dielectric]`, `[material]` (albedo, roughness, metalness, opacity); masks `*` and `?`.
- Tests: `stand_tests.bat cpp -tc="assets*"` (doctest filter; names in `test_assets.cpp`). Python measurement: `tools/assets/b3_inventory.py`, `b3_textures.py`, `b3_proxy_measure.py` (needs numpy and built meshoptimizer).
- Converted-animation check: `xrFrame --visual actors\... --anim <clip>`, `--slots`, `--parts`, `--at` (net1174–1176, net1196).

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`assets_plan.md`](../assets_plan.md) | B3: survey, `level.b3`/`textures.b3` design, steps B3.0–B3.6, measurements, LOD order L1–L5 (§5) | active (steps done; §5 LOD list partly moved to `far_plan.md`) |
| [`modding_assets.md`](../modding_assets.md) | modder reference for B3 files: when to rebuild, `xrAssetsBuild` keys, `b3_materials.ltx`, reports, log messages | active (reference); lacks `-vg_*` keys |
| [`import_plan.md`](../import_plan.md) | IM1–IM7: PNG/JPG/GIF/WebP, glTF to OGF, animation proposals and sources | active plan, not started (§4.1 "no GTA readers" revised by MF) |
| [`mod_formats_plan.md`](../mod_formats_plan.md) | MF0–MF8 (Arma 3, BeamNG, GTA V) and §6 MF-A (FC2/Metro animations, face via `ext-mv`) | active; §6 in progress |
| [`gpu_driven_plan.md`](../gpu_driven_plan.md) | GD and VG steps (`level.vg`, DAG, streaming, visibility buffer) | active (shared with renderer) |
| [`far_plan.md`](../far_plan.md) | FP1–FP6: far grass, imposters, static LOD, horizon | active (shared) |
| [`vegetation_plan.md`](../vegetation_plan.md) | trees, imposters V2, wind, forest tool | active (shared) |
| [`status-2026-11-01.md`](../status-2026-11-01.md) | latest snapshot incl. VG/GD state | reference |

## Checkpoint notes for AI agents
- Derived data must never replace source files; missing/stale `.b3`/`.vg` must degrade to the old path with a log line telling how to rebuild.
- Format changes in `B3Format.hpp` / `VgFormat.hpp` require a version bump and a rebuild notice; the engine already logs `version V, expected W`.
- `GameMtlLib` (`gamemtl.xr`) is the game material (physics, sounds, decals, AI visibility) and is needed by a null-render server; render material is a separate layer by texture. Do not merge them.
- Converters of foreign formats go through the same intermediate path as glTF (OGF in memory + cache `_appdata_/model_cache`, textures to BC cache, motions to `.omf`/ozz). MF animation adapters live in `ext-mv` (decision §5.1 of the MF plan); the engine only gets a new mechanism where needed (`animation_packs.ltx`, pools, root mover).
- Legal frame for MF: read only mod files placed by the player; no foreign game assets in the project.
- `netNNN` numbers are global; log every step in `doc/roadmap.md`; update Done/In progress here and `doc/en/TODO.md`.
- The src tree was reorganised in net1161–1170: old docs say `src/utils/xrAssets` and `src/Common/B3Format.hpp`; the real paths are in the code map above.

## Open questions / unverified
- Whether VG5 streaming is fully accepted after the net1096 fix is not confirmed in the sources read; `status-2026-11-01.md` lists VG6–VG8 as next.
- Where MF adapter code finally lives (engine on-the-fly vs. `ext-mv` cache) — `mod_formats_plan.md` §5.1 is formally resolved in favour of the tool only for animations.
- Whether `b3_materials.ltx` is shipped in `res/gamedata/configs` (not found by `git ls-files`; it is generated into the game folder).
- Step IDs VG1a/VG2a dates and the exact net range of VG1a (net1083 assumed from sequence) were not read directly.
