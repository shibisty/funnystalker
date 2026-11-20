#include "stdafx.h"

#include "SdkCamera.h"
#include "CameraManager.h"
#include "IGame_Level.h"
#include "Render.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"
#include "IGame_Persistent.h"
#include "Environment.h"
#include "CustomHUD.h"
#include "world/World.h" // net640: состояние мира для вкладки «Мир»

CSdkCamera::CSdkCamera() : CEffectorCam(cefSdk, 0.0f)
{
    // Seed from the current view so that attaching does not snap the camera
    // somewhere else. Same decomposition CDemoRecord does in its constructor.
    Fmatrix camera;
    camera.invert(Device.mView);

    Fvector dir = camera.k;
    // net1176: до первого кадра уровня mView не задана (xrFrame цепляет камеру сразу по готовности актёра) - из мусора
    // выходил heading 8.8e16. Нет направления - камера в начало координат, взгляд по +Z; хост поставит свою позу.
    if (!_valid(camera.c) || !_valid(dir) || dir.square_magnitude() < EPS_S)
    {
        m_position.set(0.f, 0.f, 0.f);
        m_hpb.set(0.f, 0.f, 0.f);
        return;
    }

    Fvector yaw;
    yaw.set(dir.x, 0.f, dir.z);
    yaw.normalize_safe();
    if (yaw.x < 0)
        m_hpb.x = acosf(yaw.z);
    else
        m_hpb.x = 2 * PI - acosf(yaw.z);

    dir.normalize_safe();
    m_hpb.y = asinf(dir.y);
    m_hpb.z = 0.f;

    m_position.set(camera.c);
}

bool CSdkCamera::ProcessCam(SCamEffectorInfo& info)
{
    Fmatrix rotation;
    rotation.setHPB(m_hpb.x, m_hpb.y, m_hpb.z);

    info.p.set(m_position);
    info.d.set(rotation.k);
    info.n.set(rotation.j);
    info.r.set(rotation.i);
    info.fFov = m_fov;
    info.dont_apply = false;
    return true;
}

void CSdkCamera::Set(const Fvector& position, const Fvector& hpb, float fov)
{
    m_position.set(position);
    m_hpb.set(hpb);
    if (fov > 0.0f)
        m_fov = fov;
}

void CSdkCamera::Get(Fvector& position, Fvector& hpb, float& fov) const
{
    position.set(m_position);
    hpb.set(m_hpb);
    fov = m_fov;
}

namespace
{
// net1413: AddCamEffector кладёт эффектор в отложенный список, в рабочий он попадает только из
// CCameraManager::Update. GetCamEffector отложенных не видит, поэтому сразу после Attach камеры «не было»:
// на уровне без актёра Update не зовёт никто, и так оставалось навсегда - SdkCameraGet отвечал отказом, хост
// снимал камеру, а отложенные копии копились. Здесь помним только что созданную, пока менеджер её не примет.
CSdkCamera* s_pending = nullptr;
IGame_Level* s_pending_level = nullptr;

CSdkCamera* Current()
{
    if (!g_pGameLevel)
    {
        s_pending = nullptr;
        return nullptr;
    }
    auto listed = static_cast<CSdkCamera*>(g_pGameLevel->Cameras().GetCamEffector(cefSdk));
    if (listed)
    {
        if (listed == s_pending)
            s_pending = nullptr; // менеджер принял - дальше она его
        return listed->Dead() ? nullptr : listed;
    }
    if (s_pending && s_pending_level != g_pGameLevel)
        s_pending = nullptr; // уровень сменился - эффектор ушёл вместе с прежним менеджером
    return s_pending;
}
} // namespace

bool SdkCameraAttach()
{
    if (!g_pGameLevel)
        return false;
    if (Current())
        return true;

    s_pending = xr_new<CSdkCamera>();
    s_pending_level = g_pGameLevel;
    g_pGameLevel->Cameras().AddCamEffector(s_pending);
    return true;
}

void SdkCameraDetach()
{
    if (!g_pGameLevel)
        return;
    // Ещё в отложенном списке - оттуда её не достать: помечаем, менеджер удалит на первом же обновлении.
    if (CSdkCamera* camera = Current(); camera && camera == s_pending)
        camera->Kill();
    s_pending = nullptr;
    g_pGameLevel->Cameras().RemoveCamEffector(cefSdk);
}

// net1411: уровень без актёра (сетевая карта, открытая из SDK без симуляции): камеру уровня обычно обновляет актёр,
// без него эффектор свободной камеры не вызывался и вид стоял. Зовётся из IGame_Level::OnFrame после объектов.
bool LevelCameraIdleUpdate(const Fvector& P, const Fvector& D, const Fvector& N, float fov); // CameraManager.cpp

void SdkCameraDriveIdle()
{
    CSdkCamera* camera = Current();
    if (!camera)
        return;

    Fvector position, hpb;
    float fov = 0.f;
    camera->Get(position, hpb, fov);

    Fmatrix rotation;
    rotation.setHPB(hpb.x, hpb.y, hpb.z);
    LevelCameraIdleUpdate(position, rotation.k, rotation.j, fov);
}

bool SdkCameraAttached()
{
    return Current() != nullptr;
}

bool SdkCameraSet(const Fvector& position, const Fvector& hpb, float fov)
{
    CSdkCamera* camera = Current();
    if (!camera)
        return false;

    camera->Set(position, hpb, fov);
    return true;
}

bool SdkCameraGet(Fvector& position, Fvector& hpb, float& fov)
{
    CSdkCamera* camera = Current();
    if (!camera)
        return false;

    camera->Get(position, hpb, fov);
    return true;
}

namespace
{
pcstr SettingKind(IConsole_Command* cmd)
{
    // CCC_Mask covers the flag-style switches and CCC_ToggleMask the ones that
    // only flip; both read as booleans to a host UI.
    if (dynamic_cast<CCC_Mask*>(cmd) || dynamic_cast<CCC_ToggleMask*>(cmd))
        return "bool";
    if (dynamic_cast<CCC_Token*>(cmd))
        return "token";
    if (dynamic_cast<CCC_Float*>(cmd))
        return "float";
    if (dynamic_cast<CCC_Integer*>(cmd))
        return "int";
    if (dynamic_cast<CCC_String*>(cmd))
        return "string";
    return "other";
}
} // namespace

u32 SdkDumpSettings(pstr buffer, u32 size)
{
    if (!Console)
        return 0;

    xr_string out;
    out.reserve(64 * 1024);

    for (const auto& [name, cmd] : Console->Commands)
    {
        if (!cmd)
            continue;

        cpcstr kind = SettingKind(cmd);
        if (0 == xr_strcmp(kind, "other"))
            continue; // actions, not settings - nothing for a host to edit

        IConsole_Command::TStatus status{};
        cmd->GetStatus(status);

        string128 range{};
        if (0 == xr_strcmp(kind, "float"))
        {
            float mn = 0.f, mx = 0.f;
            Console->GetFloat(name, mn, mx);
            xr_sprintf(range, "%g\t%g", mn, mx);
        }
        else if (0 == xr_strcmp(kind, "int"))
        {
            int mn = 0, mx = 0;
            Console->GetInteger(name, mn, mx);
            xr_sprintf(range, "%d\t%d", mn, mx);
        }
        else
            xr_strcpy(range, "\t");

        out += name;
        out += "\t";
        out += kind;
        out += "\t";
        out += status;
        out += "\t";
        out += range;
        out += "\t";

        if (0 == xr_strcmp(kind, "token"))
        {
            const xr_token* token = Console->GetXRToken(name);
            for (; token && token->name; ++token)
            {
                out += token->name;
                if ((token + 1)->name)
                    out += ",";
            }
        }
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = std::min(needed, size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}

// net454: полный список команд консоли (с действиями) - автодополнение консоли SDK
u32 SdkConsoleList(pstr buffer, u32 size)
{
    if (!Console)
        return 0;

    // табы и переводы строк в значении/справке ломают формат строки
    const auto append_clean = [](xr_string& out, pcstr text)
    {
        for (pcstr c = text; c && *c; ++c)
            out += (*c == '\t' || *c == '\n' || *c == '\r') ? ' ' : *c;
    };

    xr_string out;
    out.reserve(96 * 1024);

    for (const auto& [name, cmd] : Console->Commands)
    {
        // bEnabled - protected в IConsole_Command; правка общего заголовка пересобрала бы всё ради мелочи,
        // а выключенных команд единицы - отдаём все
        if (!cmd)
            continue;

        IConsole_Command::TStatus status{};
        cmd->GetStatus(status);
        IConsole_Command::TInfo info{};
        cmd->Info(info);

        out += name;
        out += "\t";
        out += SettingKind(cmd);
        out += "\t";
        append_clean(out, status);
        out += "\t";
        append_clean(out, info);
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = std::min(needed, size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}

// --- world ----------------------------------------------------------------

namespace
{
CEnvironment* Env()
{
    return g_pGamePersistent ? &g_pGamePersistent->Environment() : nullptr;
}
} // namespace

void SdkPause(bool on)
{
    // Same arguments the script binding uses (device():pause), so pausing from
    // the SDK and from a script land in the same state: timer stops, sound
    // keeps playing - silence in a frozen frame is disorienting when framing a
    // shot, and the sound state is the one thing a resume cannot restore.
    Device.Pause(on, TRUE, FALSE, "sdk_pause");
}

bool SdkPaused()
{
    return Device.Paused();
}

u32 SdkWeatherList(pstr buffer, u32 size)
{
    CEnvironment* env = Env();
    if (!env)
        return 0;

    xr_string out;
    for (const auto& [name, cycle] : env->WeatherCycles)
    {
        out += name.c_str();
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = std::min(needed, size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}

pcstr SdkWeatherCurrent()
{
    static string_path buffer{};
    buffer[0] = 0;
    if (CEnvironment* env = Env())
        xr_strcpy(buffer, sizeof buffer, env->GetWeather().c_str());
    return buffer;
}

// net1429: на каком уровне оператор SDK выбрал погоду руками (вкладка «Мир»). Пока уровень тот же, погода его -
// скрипты игры её не трогают; уровень сменился - погодой снова управляет мир (level.set_weather из скриптов).
static const IGame_Level* s_weather_manual_level = nullptr;

bool SdkWeatherManual()
{
    return g_pGameLevel && s_weather_manual_level == g_pGameLevel;
}

bool SdkWeatherSet(pcstr name, bool forced)
{
    CEnvironment* env = Env();
    if (!env || !name || !*name)
        return false;

    if (env->WeatherCycles.find(name) == env->WeatherCycles.end())
        return false;

    env->SetWeather(name, forced);
    s_weather_manual_level = g_pGameLevel; // net1429
    return true;
}

float SdkRainFactor()
{
    CEnvironment* env = Env();
    return env ? env->CurrentEnv.rain_density : 0.0f;
}

// SDK: live fine-weather parameters (24 floats, layout documented in
// Environment.h). Get reads the current interpolated CurrentEnv; Set stores
// override values; Override toggles applying them after lerp() each frame.
int SdkEnvGet(float* out, int count)
{
    CEnvironment* env = Env();
    if (!env || !out || count < 24)
        return 0;
    const CEnvDescriptorMixer& e = env->CurrentEnv;
    out[0] = e.fog_color.x; out[1] = e.fog_color.y; out[2] = e.fog_color.z; out[3] = e.fog_density; out[4] = e.fog_far;
    out[5] = e.sky_color.x; out[6] = e.sky_color.y; out[7] = e.sky_color.z; out[8] = e.sky_rotation;
    out[9] = e.sun_color.x; out[10] = e.sun_color.y; out[11] = e.sun_color.z;
    out[12] = e.sun_dir.x; out[13] = e.sun_dir.y; out[14] = e.sun_dir.z;
    out[15] = e.wind_velocity; out[16] = e.wind_direction;
    out[17] = e.ambient.x; out[18] = e.ambient.y; out[19] = e.ambient.z;
    out[20] = e.hemi_color.x; out[21] = e.hemi_color.y; out[22] = e.hemi_color.z; out[23] = e.rain_density;
    return 24;
}

int SdkEnvSet(const float* in, int count)
{
    CEnvironment* env = Env();
    if (!env || !in || count < 24)
        return 0;
    std::memcpy(env->m_sdk_env_values, in, sizeof(float) * 24);
    return 24;
}

void SdkEnvOverride(bool on)
{
    CEnvironment* env = Env();
    if (!env)
        return;
    if (on && !env->m_sdk_env_override)
        env->sdk_capture_override();  // snapshot so enabling does not blank the scene
    env->m_sdk_env_override = on;
}

bool SdkEnvOverrideGet()
{
    CEnvironment* env = Env();
    return env && env->m_sdk_env_override;
}

// net640: состояние мира (W1-W3) и поверхностей (DG) для вкладки «Мир» SDK - 20 значений:
// 0 есть (1/0), 1 T °C, 2 влажность %, 3 точка росы °C, 4 день 0..1, 5 дождь, 6 туман, 7 ветер м/с (с порывом),
// 8 ветер средний, 9 курс ветра °, 10 порыв -1..1, 11 T у камеры, 12 влажность у камеры, 13 давление кПа,
// 14 «снаружи» у камеры 0..1, 15 поверхности есть (DG), 16 мокрость, 17 лужи, 18 роса, 19 иней
int SdkWorldGet(float* out, int count)
{
    if (!out || count < 20)
        return 0;
    for (int i = 0; i < 20; ++i)
        out[i] = 0.f;
    world::World& w = world::instance();
    if (!w.valid())
        return 20;
    const world::State& s = w.state();
    const world::Conditions& e = w.eye();
    const float T = s.temperature_c, RH = std::clamp(s.humidity, 1.f, 100.f);
    const float g = std::log(RH / 100.f) + 17.62f * T / (243.12f + T); // Магнус
    out[0] = 1.f;
    out[1] = T;
    out[2] = s.humidity;
    out[3] = 243.12f * g / (17.62f - g);
    out[4] = s.daylight;
    out[5] = s.rain;
    out[6] = s.fog;
    out[7] = s.wind_speed;
    out[8] = s.wind_mean;
    out[9] = s.wind_direction * 57.2958f;
    out[10] = s.gust;
    out[11] = e.temperature_c;
    out[12] = e.humidity;
    out[13] = e.pressure_kpa;
    out[14] = e.outdoor;
    float surf[4]{};
    if (GEnv.Render && GEnv.Render->DgSurfaceState(surf) >= 4)
    {
        out[15] = 1.f;
        out[16] = surf[0];
        out[17] = surf[1];
        out[18] = surf[2];
        out[19] = surf[3];
    }
    return 20;
}

// --- HUD -------------------------------------------------------------------

namespace
{
bool s_hud_hidden = false;
bool s_hud_saved_draw = true;
} // namespace

void SdkHudEnable(bool on)
{
    if (on == !s_hud_hidden)
        return;

    if (on)
    {
        psHUD_Flags.set(HUD_DRAW_RT2, s_hud_saved_draw);
        s_hud_hidden = false;
    }
    else
    {
        s_hud_saved_draw = !!psHUD_Flags.test(HUD_DRAW_RT2);
        psHUD_Flags.set(HUD_DRAW_RT2, FALSE);
        s_hud_hidden = true;
    }
}

bool SdkHudEnabled()
{
    return !s_hud_hidden;
}

// --- light -----------------------------------------------------------------
//
// A small set of lights the host owns. Slot 0 is created on demand and follows
// the rendering camera - the torch. The rest are placed in the world and stay
// where they are put, which is what a lighting rig is.
//
// Slots are addressed by index and freed slots stay as holes, so an id handed
// to the host never starts meaning a different light.

namespace
{
struct SdkLight
{
    ref_light light;
    int type{ IRender_Light::SPOT };
    float r{ 1.0f }, g{ 0.95f }, b{ 0.85f };
    float brightness{ 3.0f };
    float range{ 25.0f };
    float cone{ 60.0f };
    bool shadow{ true };
    bool follow_camera{ false };
    Fvector position{};
    Fvector direction{ 0.0f, 0.0f, 1.0f };
};

xr_vector<SdkLight*> s_lights;

SdkLight* LightAt(int id)
{
    if (id < 0 || static_cast<size_t>(id) >= s_lights.size())
        return nullptr;
    return s_lights[id];
}

void ApplyLightParams(SdkLight& slot)
{
    if (!slot.light)
        return;

    slot.light->set_type(static_cast<IRender_Light::LT>(slot.type));
    slot.light->set_shadow(slot.shadow);
    slot.light->set_cone(deg2rad(slot.cone));
    slot.light->set_range(slot.range);

    // Brightness as a multiplier on the colour rather than a control of its
    // own: the renderer has no intensity, and a colour above 1 is exactly how
    // the engine's own lights are made bright.
    const float k = slot.brightness;
    slot.light->set_color(slot.r * k, slot.g * k, slot.b * k);
}

void PlaceLight(SdkLight& slot)
{
    if (!slot.light || !slot.light->get_active())
        return;

    if (slot.follow_camera)
    {
        // Device's vectors, not the SDK camera's: the light has to follow
        // whichever camera is actually rendering, including the actor's own.
        slot.light->set_position(Device.vCameraPosition);
        slot.light->set_rotation(Device.vCameraDirection, Device.vCameraRight);
        return;
    }

    Fvector right;
    Fvector up{ 0.0f, 1.0f, 0.0f };
    right.crossproduct(up, slot.direction);
    if (right.square_magnitude() < EPS_S)
        right.set(1.0f, 0.0f, 0.0f); // смотрим строго вверх или вниз
    right.normalize_safe();

    slot.light->set_position(slot.position);
    slot.light->set_rotation(slot.direction, right);
}
} // namespace

int SdkLightAdd()
{
    if (!GEnv.Render)
        return -1;

    auto* slot = xr_new<SdkLight>();
    slot->light = GEnv.Render->light_create();
    if (!slot->light)
    {
        xr_delete(slot);
        return -1;
    }
    ApplyLightParams(*slot);

    // Переиспользуем дырку, если она есть: иначе список растёт от каждого
    // добавления-удаления, а идентификаторы всё равно должны быть стабильными.
    for (size_t i = 0; i < s_lights.size(); ++i)
    {
        if (!s_lights[i])
        {
            s_lights[i] = slot;
            return static_cast<int>(i);
        }
    }

    s_lights.push_back(slot);
    return static_cast<int>(s_lights.size() - 1);
}

bool SdkLightRemove(int id)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    slot->light->set_active(false);
    slot->light.destroy();
    xr_delete(slot);
    s_lights[id] = nullptr;
    return true;
}

void SdkLightClear()
{
    for (size_t i = 0; i < s_lights.size(); ++i)
        SdkLightRemove(static_cast<int>(i));
    s_lights.clear();
}

int SdkLightCount()
{
    return static_cast<int>(s_lights.size());
}

bool SdkLightExists(int id)
{
    return LightAt(id) != nullptr;
}

bool SdkLightConfigure(int id, int type, float r, float g, float b, float brightness, float range,
    float coneDegrees, bool shadow)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    slot->type = (type == IRender_Light::POINT) ? IRender_Light::POINT : IRender_Light::SPOT;
    slot->r = r;
    slot->g = g;
    slot->b = b;
    slot->brightness = brightness > 0.0f ? brightness : 0.0f;
    slot->range = range > 0.1f ? range : 0.1f;
    clamp(coneDegrees, 1.0f, 170.0f);
    slot->cone = coneDegrees;
    slot->shadow = shadow;
    ApplyLightParams(*slot);
    return true;
}

bool SdkLightPlace(int id, const Fvector& position, const Fvector& direction)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    slot->follow_camera = false;
    slot->position.set(position);
    slot->direction.set(direction);
    slot->direction.normalize_safe();
    PlaceLight(*slot);
    return true;
}

bool SdkLightFollowCamera(int id, bool follow)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    slot->follow_camera = follow;
    PlaceLight(*slot);
    return true;
}

bool SdkLightActivate(int id, bool on)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    slot->light->set_active(on);
    PlaceLight(*slot);
    return true;
}

bool SdkLightIsActive(int id)
{
    SdkLight* slot = LightAt(id);
    return slot && slot->light->get_active();
}

bool SdkLightEnsure(int id)
{
    // net91: слот с конкретным номером - у клиента идентификаторы приходят от
    // хоста, а SdkLightAdd раздаёт их сам и первым же несовпадением развёл бы
    // лампы по разным номерам.
    if (id < 0 || !GEnv.Render)
        return false;
    if (LightAt(id))
        return true;

    auto* slot = xr_new<SdkLight>();
    slot->light = GEnv.Render->light_create();
    if (!slot->light)
    {
        xr_delete(slot);
        return false;
    }
    ApplyLightParams(*slot);

    if (static_cast<size_t>(id) >= s_lights.size())
        s_lights.resize(static_cast<size_t>(id) + 1, nullptr);
    s_lights[id] = slot;
    return true;
}

bool SdkLightGetState(int id, int& type, float& r, float& g, float& b, float& brightness, float& range,
    float& coneDegrees, bool& shadow, bool& active, Fvector& position, Fvector& direction)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    type = slot->type;
    r = slot->r;
    g = slot->g;
    b = slot->b;
    brightness = slot->brightness;
    range = slot->range;
    coneDegrees = slot->cone;
    shadow = slot->shadow;
    active = slot->light && slot->light->get_active();
    return SdkLightGetPosition(id, position, direction);
}

bool SdkLightGetPosition(int id, Fvector& position, Fvector& direction)
{
    SdkLight* slot = LightAt(id);
    if (!slot)
        return false;

    if (slot->follow_camera)
    {
        position.set(Device.vCameraPosition);
        direction.set(Device.vCameraDirection);
    }
    else
    {
        position.set(slot->position);
        direction.set(slot->direction);
    }
    return true;
}

void SdkLightShutdown()
{
    // Освобождать до того, как уедет рендер: держать ref_light дольше него
    // означает уронить движок на выгрузке.
    SdkLightClear();
}

void SdkLightFrame()
{
    for (auto* slot : s_lights)
        if (slot)
            PlaceLight(*slot);
}

bool SdkViewGet(Fvector& position, Fvector& direction)
{
    if (!g_pGameLevel)
        return false;

    position.set(Device.vCameraPosition);
    direction.set(Device.vCameraDirection);
    return true;
}

float SdkFps()
{
    return Device.GetStats().fFPS;
}

pcstr SdkLevelName()
{
    // Static buffer on purpose: IGame_Level::name() returns shared_str by
    // value, so handing out c_str() of that temporary would dangle. Called
    // from the host's single thread.
    static string_path buffer{};
    buffer[0] = 0;

    if (g_pGameLevel)
    {
        // shared_str::c_str() is `p_ ? p_->value : nullptr` (xrstring.h:147),
        // and the level's name is empty for the whole of its loading. A host
        // polling this - the SDK's telemetry does, four times a second - would
        // then hand a null to strcpy_s, which does not crash but calls the CRT
        // invalid-parameter handler, i.e. pops a FATAL box out of nowhere.
        const shared_str name = g_pGameLevel->name();
        if (name.c_str())
            xr_strcpy(buffer, sizeof buffer, name.c_str());
    }

    return buffer;
}

void SdkScreenshot(u32 mode, pcstr name)
{
    if (GEnv.Render)
        GEnv.Render->Screenshot(static_cast<IRender::ScreenshotMode>(mode), name);
}
