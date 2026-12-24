# Внешние библиотеки (Externals)

Подмодули git (net745) — после клонирования:

    git submodule update --init --recursive

| Каталог | Источник | Закреплено |
|---|---|---|
| `JoltPhysics` | jrouwe/JoltPhysics | `v5.6.0` (`e77f175`) |
| `miniaudio` | mackron/miniaudio | `0.11.25` (`9634bed`) |
| `AGS_SDK` | GPUOpen-LibrariesAndSDKs/AGS_SDK | `v6.3.0` (`5d8812d`) |
| `gli` | g-truc/gli | `779b99a` |
| `imgui` | ocornut/imgui, ветка docking | `913a3c6` (1.92.5 docking) |
| `LuaJIT` | OpenXRay/LuaJIT, ветка v2.1 | `5a5cd82` |
| `luabind` | OpenXRay/luabind-deboostified, ветка xray | `8da131b` |
| `xrLuaFix` | OpenXRay/xrLuaFix | `0e89050` |
| `sse2neon` | DLTcollab/sse2neon | `f1bc16e` (1.9.1) |
| `GameNetworkingSockets` | ValveSoftware/GameNetworkingSockets | `2cb93a0` |
| `protobuf` | protocolbuffers/protobuf | `f0dc78d` |
| `RmlUi` | mikke89/RmlUi | `6.3` (`ba95ffe`) — проект `rmlui-proj` (net747) |
| `quickjs-ng` | quickjs-ng/quickjs | `v0.17.0` (`6d46d07`) — проект `quickjs-proj` |
| `freetype` | freetype/freetype (зеркало GitLab freedesktop) | `VER-2-14-3` (`0a0221a`) — проект `freetype-proj`; лицензия FTL |
| `sentry-native` | getsentry/sentry-native (с Crashpad) | `0.17.2` (`d043b2b`) — проект `sentry-proj` (net755): CMake-сборка в `build/sentry`, `sentry.dll` + `crashpad_handler.exe` рядом с exe; Crashpad тянет свои подмодули (`--recursive`); лицензия MIT |

Копии в репозитории (с правками или частью дерева — подмодуль не нужен): `DiligentCore` (правка net424,
`DiligentCore/XRAY.md`), `DLSS` (`DLSS/XRAY.md`), `tracy` (правка OpenXRay в `TracyLua.hpp`), `ozz-animation`,
`meshoptimizer`, `doctest`, `OPCODE`, `DiscordGameSDK`, `renderdoc`, `zstd` (mm1: только распаковщик Zstandard 1.5.7
одним файлом, `zstd/XRAY.md`).

Обновление подмодуля: `cd Externals/<каталог> && git fetch && git checkout <тег>`, затем `git add
Externals/<каталог>` в основном репозитории и поправить таблицу.

## Jolt Physics

Версия 5.6.0 (https://github.com/jrouwe/JoltPhysics, тег `v5.6.0`, коммит
`e77f175595e64cb44218cc9d9d56fc365ad0e36a`), лицензия MIT (`LICENSE`). Подмодуль (весь репозиторий); собирается только каталог `Jolt` (без примеров, тестов, JoltViewer и сборки Jolt).

Сборка: `Externals/jolt-proj` (`jolt.vcxproj` для engine.sln, `CMakeLists.txt`, цель `xrJolt`).
Собирается ядро - исходники из `Jolt/Jolt.cmake` без Renderer (JPH_DEBUG_RENDERER), ObjectStream
и GPU-вычислений (JPH_USE_DX12/VK/MTL). Определения `JPH_*` не задаются нигде: версия Jolt
проверяет их совпадение у библиотеки и у кода, включающего её заголовки (`RegisterTypes`).
SIMD - базовый для платформы (SSE2 на x64, NEON на ARM64).

Используется только `src/xrPhysics/jolt` (`xrPhysicsJolt`, net242, doc/physics_plan.md §7);
типы Jolt наружу не выходят (`ph::IWorld`).

Обновление: переключить подмодуль на новый тег, сверить список исходников с
`Jolt.cmake` (jolt.vcxproj, .filters, CMakeLists.txt) и прогнать `xrTests -tc="physics*"`.

## miniaudio

Однофайловая библиотека звука: <https://github.com/mackron/miniaudio>.
Лицензия - на выбор public domain (Unlicense) или MIT No Attribution (`LICENSE`).

Закреплена версия **0.11.25** (коммит `9634bedb5b5a2ca38c1ee7108a9358a4e233f14d`,
2026-03-04), подмодуль - `miniaudio.h` из корня репозитория без изменений.

Где используется:

- `src/xrSound/SoundRender_Miniaudio.cpp` - единственная единица с
  `MINIAUDIO_IMPLEMENTATION`: декодеры WAV / FLAC / MP3 (net200) и устройство
  вывода (net201). Настройки сборки - `SoundRender_MiniaudioConfig.h`, общие
  для всех включений: движок, граф узлов, менеджер ресурсов, кодировщики и
  генераторы выключены макросами `MA_NO_*`.
- `src/xrSound/SoundRender_Mixer.cpp` - свой микшер на `ma_device`
  (ресэмплер, спин-блокировки miniaudio), только объявления.
- `src/xrTests` собирает ту же единицу для `test_sound_formats.cpp`.

Обновление: переключить подмодуль на новый тег, поправить версию и коммит
здесь, прогнать xrTests.
