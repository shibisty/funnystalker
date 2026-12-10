# Audio

> **Status:** done and stable — miniaudio is the only real backend (plus a null backend for the server); the one open architecture item is `ISoundOutput` (A4) · **Updated:** 2026-12-10 · **Last step:** net1443 (2026-11-20; last audio-specific step: net1175, 2026-11-01)
> Languages: **English** · [Русский](../ru/audio.md) · [Українська](../ua/audio.md)

## Summary
`xrSound` is the engine's sound module (a DLL above `xrEngine`, see net1175). It plays any wav/flac/mp3/ogg file at any sample rate, in 1, 2, 4, 6 or 8 channels (5.1 and 7.1 output), without the sound parameters having to be baked into the file. Output goes through a custom mixer on a miniaudio `ma_device`. The OpenAL backend was removed on 2026-10-06 (net626); `snd_backend openal` in an old `user.ltx` is now an alias for miniaudio. The backend chain is miniaudio -> null.

The acoustics are computed from level geometry, not from per-level data: a probe of 25 rays classifies the listener's room (roof, walls, openings), a reverb node is tuned per environment preset, loud sounds outdoors get an echo from rays (up to 400 m) that find walls, sound behind walls is occluded with a low-pass filter, and distance applies air absorption and propagation delay. A loud shot in a room "deafens" the player (low-pass, gain drop, 3.7 kHz whistle) and NPCs (hearing threshold drops). On the headless server the null backend has no device but still produces the sound events the AI needs, and NPC deafness works there too.

## Code map
| Path | What |
|---|---|
| `src/Engine/Sound/xrSound/` | the module (about 50 files); `CMakeLists.txt`, `xrSound.vcxproj` |
| `src/Engine/Sound/xrSound/Sound.cpp`, `SoundManager.h` | `CSoundManager` (implements `ISoundModule`), backend choice, `xrSound_Module()` factory |
| `src/Engine/Sound/xrSound/SoundRender_Core*.cpp/.h` | core: processor, source manager, start/stop; `SoundRender_CoreM` (miniaudio), `SoundRender_CoreNull` (server) |
| `src/Engine/Sound/xrSound/SoundRender_Emitter*.cpp`, `SoundRender_Source.*`, `SoundRender_Scene.*` | emitters and their state machine (FSM), sources, scene (occlusion rays, events for AI) |
| `src/Engine/Sound/xrSound/SoundRender_Stream.*`, `SoundRender_Formats.h`, `SoundRender_Layout.h`, `SoundRender_Pan.h` | decoding (libvorbis + miniaudio decoders), channel layouts, panning |
| `src/Engine/Sound/xrSound/SoundRender_Mixer.*`, `SoundRender_Miniaudio*.h/.cpp`, `SoundRender_TargetM.*` | own mixer on `ma_device`, device list, voices |
| `src/Engine/Sound/xrSound/SoundRender_Params.h` | sound parameters: caller -> companion `.ltx` -> ogg comment -> type defaults |
| `src/Engine/Sound/xrSound/SoundRender_Environment.*`, `SoundRender_Reverb.*`, `SoundRender_Echo.*`, `SoundRender_Effects.h` | environment presets, reverb node, echo from reflection bundles |
| `src/Engine/Sound/xrSound/sound_console.cpp` | console commands `snd_*` (moved here from `xr_ioc_cmd.cpp` in net1175) |
| `src/Engine/xrEngine/api/sound/Sound.h`, `SoundProbe.h` | the public interface: `ISoundModule`, `ISoundManager`, sound probe (also used by `world/World.cpp`) |
| `src/Tests/xrTests/test_sound_formats.cpp`, `_mixer`, `_params`, `_probe`, `_reverb` | CI tests |
| `doc/modding_sound.md` | modder reference (Russian) |

## Done
- **Plan and measurement (S0)** — inventory of all three games' assets (ZP/ChN/ToC: 12 250 / 14 509 / 16 306 ogg, all 44.1 kHz, almost all with a v3 comment; `level.snd_env` only on three ToC levels, ZP has neither `snd_env` nor `som`), plan `doc/sound_plan.md` (section 16, 2026-09-25).
- **Null backend and sound on the server (S1, net197–198)** — world sound reaches clients (`GE_WORLD_SOUND`); `snd_backend`, fallback to null when the device fails; voices per device (`snd_voices`, up to 128 in auto mode). The server now produces sound events for the AI.
- **Parameters decoupled from the file (S2, net199)** — order "caller -> companion `<name>.ltx` -> ogg comment -> type default"; volume above 1; a file without a comment plays; a broken comment no longer crashes loading (it used to hit an `R_ASSERT`).
- **Decoders and channels (S3, net200)** — `SoundStream`; libvorbis behind it; wav/flac/mp3 through miniaudio; 1/2/4/6/8 channels; multichannel is 2D (only mono is positioned); search order `.wav -> .flac -> .mp3 -> .ogg` (a new-format file overrides an archived `.ogg` of the same name).
- **miniaudio backend (S4, net201)** — own mixer on `ma_device`, `snd_backend`, `snd_restart` on a loaded level, fallback chain.
- **Environment (S5, net203–209, net219)** — probe and preset choice (net203); reverb tuned against OpenAL Soft measurements (net204–206); per-environment emitter buses (net207); occlusion low-pass and outdoor echo only for loud sounds (net209); 5.1/7.1 output (net219).
- **Echo and deafness (S6, net210–222)** — echo of loud sounds outdoors, bundles of wall reflections found by rays up to 400 m (net210–212); player deafness: muffled ears and whistle, dose depends on the listener's environment (net211, net213, net218); NPC deafness from sound events, also on the server, `hearing_protection` on outfit, helmet and NPC, `level.get_snd_deafness()` (net221); openings in the probe (net222).
- **Cleanup and docs (S7, net223)** — removed `MusicStream`, `xr_streamsnd`, `xr_cda`, `xrSoundB.bpf/.bpr`, `psSoundModel`, `snd_cache_size`, `snd_acceleration`, `sq_*`; `doc/modding_sound.md`; default backend became miniaudio.
- **Air absorption (net367)** — a distant shot loses high frequencies (ISO 9613-1, 20 C, 50 %), `snd_air_absorption`; no "barrel" reverb tail under open sky (net368); far-shot echo no longer louder than the shot (net369).
- **World conditions (net370)** — `xrWorld`: sound takes air parameters from the world, not from the renderer.
- **Openings, bushes, gaps (net394)** — no longer treated as a "tight room" by the probe.
- **OpenAL removed (net626, 2026-10-06)** — `Sound.cpp` backends are miniaudio and null; `CSoundRender_CoreM` builds the device list (`snd_device`); EAX header dropped (own field limits); `OpenAL32.lib/.dll` dropped from the build.
- **Occlusion ray guard (net631)** — rays with NaN, length about 0 or above 3 km are skipped; rays slower than 20 ms are logged (a 15–40 s frame had been seen on a CDB ray).
- **Resources (RS0–RS2, net911, net919, net930, net935, net940)** — sound loading goes through `xrResources`: one-shot sounds start when ready, NPC sounds are warmed up; the warm-up task must survive teardown of the sound subsystem (see Known issues).
- **Module over the framework (F3b, net1175)** — `xrEngine` no longer links `xrSound`; `ISoundModule`/`ISoundManager` in `api/sound/Sound.h`; `CEngine::Sound` is a pointer to the module passed by the application (`xr_3da`, `xrSdk`, `xrServer`, `xrFrame`, `xrTests`); `snd_*` commands registered by the module.
- **Tests** — formats and search order, channel layouts, mixer, parameter order and defaults, probe on synthetic geometry, reverb impulse response (`test_sound_*.cpp`).
- **Modder documentation** — `doc/modding_sound.md` (formats, `.ltx` companion, `game_type`, environment, deafness, console, `-snd_diag`).

## In progress
- [ ] Nothing is actively being worked on in audio as of net1443; the whole project's focus is the UI split (see `ui.md`).

## Planned
### Next
- [ ] `ISoundOutput` (architecture plan A4) — move the output (miniaudio, Null) behind an interface under the core so the device can be switched at run time without restarting sound. The core (`SoundRender_Core`, emitters, sources, environment, reverb) must not know about the output (`architecture_plan.md`, sections A.5/A.6). Not started in code: `ISoundOutput` exists only in documents.
### Later
- [ ] Rule from net774: "backend at run time, not at compile time" for sound, same as for render and physics; A4 is the sound part.
- [ ] Decide whether to keep a legacy `snd_backend openal` alias in console commands now that OpenAL code is gone.
### Ideas / not taken into work
- [ ] Opus decoder — judged not needed (decision 7 in `sound_plan.md`, 2026-09-25).
- [ ] CryEngine `CryAudioSystem` — only as a reference for layers/buses/occlusion; no code is to be ported.

## Known issues and debts
- The sound warm-up task started from `CAI_Stalker::shedule_Update` holds only its own data, but `CSoundManager::Destroy()` zeroes `GEnv.Sound` and deletes the renderer; in the SDK this is a known hazard (the "warm-up survives teardown" note in the log, near the end of `roadmap.md`).
- `src/xrSound/_to_delete/` (OpenAL files) was to be deleted manually after net626; the current tree has no such files in `src/Engine/Sound/xrSound`, but check the old location before reusing the name.
- Occlusion ray cost: a ray through the static level could take seconds once (net631); the guard only logs and skips, the root cause did not reproduce.
- Echo and deafness exist on miniaudio only; `level.get_snd_deafness()` returns 0 on null (but NPC deafness works on null).

## How to run and verify
- Console: `snd_backend miniaudio|null`, `snd_restart`, `snd_channels 0|2|4|6|8` (6 = 5.1, 8 = 7.1; needs restart), `snd_voices`, `snd_device`, `snd_env_probe`, `snd_env_gain`, `snd_env_force <preset>|off`, `snd_echo_gain`, `snd_deafness 0..3`, `snd_propagation`, `snd_air_absorption`, `snd_volume_eff`, `snd_volume_music`.
- Launch key `-snd_diag`: every 5 s logs `snd.env` (probe result), `snd.mix` (mixer, occlusion, deafness), `snd.far` (loud sounds beyond 25 m), `snd.top` (most frequent sounds, dropped plays above 40/s per file), `net221 npc deaf`.
- Server: `-headless` should show a non-zero number of sound events for the AI while shooting near an NPC.
- Tests: xrTests files `test_sound_*.cpp` (run the whole binary with `stand_tests.bat cpp` or select a suite with `xrTests.exe -ts=<suite>`; suite names are in the test files).
- Log lines at start: `* SOUND: miniaudio: N output device(s)`, `* SOUND: backend miniaudio`.

## Detailed documents (Russian)
| Document | Contents | State |
|---|---|---|
| [`sound_plan.md`](../sound_plan.md) | plan S0–S7: two-backend design, formats, parameters, 5.1/7.1, probe, reverb, echo, deafness, tests, decisions of 2026-09-25 | done (S0–S7); wording about OpenAL as a second backend is superseded by net626 |
| [`modding_sound.md`](../modding_sound.md) | modder reference: formats, `.ltx` companion, `game_type`, environment, deafness, console, `-snd_diag` | active (still describes OpenAL fallback in places; `snd_backend openal` is now an alias) |
| [`roadmap.md`](../roadmap.md) section 16 | summary of the sound plan and original goals | reference (section 16 text predates the plan: points 2 and 3 are replaced by `sound_plan.md`) |
| [`architecture_plan.md`](../architecture_plan.md) (A.5/A.6, A4) | `ISoundOutput` and "backend at run time" | active (plan of the next audio step) |
| [`framework_plan.md`](../framework_plan.md) section 3.4 | sound as a module over the framework (F3b) | done (net1175) |
| [`modules.md`](../modules.md) | module dependency overview | reference |

## Checkpoint notes for AI agents
- **Net numbers are global**: log every step as `### netNNNN — title` in `doc/roadmap.md`; the last number is 1443. Audio steps live mostly in net197–223, net367–370, net394, net626, net631, net1175.
- **No new effects in OpenAL** — OpenAL is gone; all effects are miniaudio-side. New code in `xrSound` follows the strict-flag rule from `sound_plan.md` (`/W4 /permissive-`, `enum class` + `/we4062`, `[[nodiscard]]`, no `VERIFY` for run-time conditions).
- **The emitter FSM, scene, `geom_SOM/ENV` and occlusion stay backend-independent** — they are engine logic, not backend code. Keep it so when implementing `ISoundOutput`.
- Mono only is positioned in the 3D world; stereo and multichannel files are 2D. Tell modders to downmix 3D sounds.
- Only `weapon_shooting` and `world_object_exploding` `game_type` produce echo; do not add echo to other types.
- The roadmap order is not strictly chronological near net626; use `grep -n '^### net626' doc/roadmap.md`.
- After a step: update this file (Done / In progress) and `doc/en/TODO.md`; add the log entry to `doc/roadmap.md`.
