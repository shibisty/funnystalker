#pragma once

#include "Effector.h"

// Externally driven camera for the embedded SDK.
//
// CDemoRecord is the engine's existing free camera, but it reads the keyboard
// itself and streams key frames into an .xrdemo file - it owns the interaction.
// For a scripted host the ownership is the other way round: the position and
// orientation come in from outside, one frame at a time, so a timeline living
// in Python can place the camera, advance exactly one frame and grab it. That
// determinism is what makes frame-by-frame capture usable for machinima.
class ENGINE_API CSdkCamera final : public CEffectorCam
{
    Fvector m_position{};
    Fvector m_hpb{}; // heading, pitch, bank - radians
    float m_fov{ 67.5f };
    bool m_dead{ false }; // net1413: снята до того, как попала в список менеджера - он удалит её сам

public:
    CSdkCamera();

    bool Valid() override { return !m_dead; } // lives until explicitly removed
    void Kill() { m_dead = true; }
    bool Dead() const { return m_dead; }
    bool AbsolutePositioning() override { return true; }
    bool ProcessCam(SCamEffectorInfo& info) override;

    void Set(const Fvector& position, const Fvector& hpb, float fov);
    void Get(Fvector& position, Fvector& hpb, float& fov) const;
};

// All of these need a loaded level and return false otherwise.
// Attach seeds itself from the current view, so taking over does not jump.
ENGINE_API bool SdkCameraAttach();
ENGINE_API void SdkCameraDetach();
ENGINE_API bool SdkCameraAttached();
void SdkCameraDriveIdle(); // net1411: кадр без актёра - камеру уровня ведёт свободная камера
ENGINE_API bool SdkCameraSet(const Fvector& position, const Fvector& hpb, float fov);
ENGINE_API bool SdkCameraGet(Fvector& position, Fvector& hpb, float& fov);

// mode maps to IRender::ScreenshotMode; 0 (SM_NORMAL) writes a numbered jpeg
// into $screenshots$ and ignores the name.
ENGINE_API void SdkScreenshot(u32 mode, pcstr name);

// Dumps every console variable the engine knows, one per line:
//     name \t kind \t value \t min \t max \t token1,token2,...
// kind is bool | token | float | int | string | other. Enumerated live from
// CConsole::Commands rather than hardcoded, so a host UI built on this cannot
// drift out of sync with the engine.
// Returns the number of characters the dump needs; pass a null buffer to ask.
ENGINE_API u32 SdkDumpSettings(pstr buffer, u32 size);

// net454: every console command, actions included, for the host console's
// autocomplete, one per line:
//     name \t kind \t value \t info
// Same buffer contract as SdkDumpSettings().
ENGINE_API u32 SdkConsoleList(pstr buffer, u32 size);

// --- world ----------------------------------------------------------------

// Freezes simulation and the game clock while the host keeps rendering and
// keeps feeding input, which is what a capture tool wants from a "pause":
// the frame stays live, the world stops.
ENGINE_API void SdkPause(bool on);
ENGINE_API bool SdkPaused();

// Weather cycles, one name per line, exactly the keys CEnvironment loaded from
// gamedata - so the host lists what this resource set actually has instead of
// hardcoding a table per game. Same buffer contract as SdkDumpSettings().
ENGINE_API u32 SdkWeatherList(pstr buffer, u32 size);
ENGINE_API pcstr SdkWeatherCurrent();

// False for a name the environment does not know: CEnvironment::SetWeather()
// asserts on one, and an SDK dropdown is exactly where a stale name shows up.
ENGINE_API bool SdkWeatherSet(pcstr name, bool forced);
ENGINE_API bool SdkWeatherManual(); // net1429: погоду на этом уровне выбрал оператор SDK - скрипты её не меняют
ENGINE_API float SdkRainFactor();
ENGINE_API int SdkEnvGet(float* out, int count);
ENGINE_API int SdkEnvSet(const float* in, int count);
ENGINE_API void SdkEnvOverride(bool on);
ENGINE_API bool SdkEnvOverrideGet();
ENGINE_API int SdkWorldGet(float* out, int count); // net640: состояние мира (20 значений, см. SdkCamera.cpp)

// --- HUD and the SDK light -------------------------------------------------

// Hides every HUD and UI layer by clearing HUD_DRAW_RT2 - the one flag the game
// never recomputes per frame (Actor::UpdateCL rewrites HUD_DRAW_RT and the
// crosshair bits every frame, so zeroing the whole mask does not stay zeroed).
// The previous value of that bit is remembered and put back on enable.
ENGINE_API void SdkHudEnable(bool on);
ENGINE_API bool SdkHudEnabled();

// A set of dynamic lights the host owns: a torch riding the active camera and
// as many placed lights as a rig needs. Lights are addressed by id; a freed id
// leaves a hole rather than shifting the rest, so an id never starts meaning a
// different light. type maps to IRender_Light::LT - 1 = point, 2 = spot.
ENGINE_API int SdkLightAdd(); // -1 if the renderer refused
ENGINE_API bool SdkLightRemove(int id);
ENGINE_API void SdkLightClear();
ENGINE_API int SdkLightCount(); // upper bound on ids, holes included
ENGINE_API bool SdkLightExists(int id);

ENGINE_API bool SdkLightConfigure(int id, int type, float r, float g, float b, float brightness,
    float range, float coneDegrees, bool shadow);
ENGINE_API bool SdkLightPlace(int id, const Fvector& position, const Fvector& direction);
ENGINE_API bool SdkLightFollowCamera(int id, bool follow);
ENGINE_API bool SdkLightActivate(int id, bool on);
ENGINE_API bool SdkLightIsActive(int id);
ENGINE_API bool SdkLightGetPosition(int id, Fvector& position, Fvector& direction);

// net91: свет, поставленный в SDK хоста, живёт только в его процессе - это
// рендерный ref_light, а не сущность мира, поэтому сеть о нём не знает и у
// клиента его нет. Эти две функции дают каналу репликации то, чего не хватало:
// снять состояние лампы целиком и завести лампу с ЗАДАННЫМ номером, чтобы
// идентификаторы у клиента совпадали с хостовыми. Позиция отдаётся уже
// разрешённой: у лампы, привязанной к камере, - позиция камеры, потому что у
// клиента своя камера и «следовать» ему нечему.
ENGINE_API bool SdkLightGetState(int id, int& type, float& r, float& g, float& b, float& brightness,
    float& range, float& coneDegrees, bool& shadow, bool& active, Fvector& position, Fvector& direction);
ENGINE_API bool SdkLightEnsure(int id); // заводит лампу в слоте id, если его ещё нет

// Call once per frame: puts every light where it belongs. Separate from
// ProcessCam because the camera light must also work with the actor's camera.
ENGINE_API void SdkLightFrame();

// Release the lights before the renderer goes away.
ENGINE_API void SdkLightShutdown();

// Where the rendering camera actually is, whatever owns it - the actor's own
// camera, the SDK's free camera, a cutscene effector. SdkCameraGet() answers
// only while the SDK camera is attached, which is why anything placed "at the
// camera" landed at the origin without it.
ENGINE_API bool SdkViewGet(Fvector& position, Fvector& direction);

// Rendered frames per second as the engine itself counts them - the host's own
// timer would measure its Qt loop, which includes everything else it does.
ENGINE_API float SdkFps();

// Name of the loaded level ("l01_escape"), empty string when none is loaded.
// Lives here rather than in xrGame because IGame_Level::name() is an xrEngine
// interface - this file has grown into the engine-side home for SDK services,
// not just the camera.
ENGINE_API pcstr SdkLevelName();
