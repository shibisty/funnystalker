#include "stdafx.h"
#pragma hdrstop

#ifndef _EDITOR
#include "Render.h"
#endif

#include "Environment.h"
#include "xr_efflensflare.h"
#include "Rain.h"
#include "thunderbolt.h"
#include "xrHemisphere.h"
#include "perlin.h"

#ifndef _EDITOR
#include "IGame_Level.h"
#include "world/Celestial.h" // net551
#endif

#include "Core/xrCore/xrCore.h"

#include "Engine/xrEngine/api/render/EnvironmentRender.h"
#include "Engine/xrEngine/api/render/LensFlareRender.h"
#include "Engine/xrEngine/api/render/RainRender.h"
#include "Engine/xrEngine/api/render/ThunderboltRender.h"

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
ENGINE_API float psVisDistance = 1.f;
// net688: дальняя плоскость вида не ближе (м): у погод ЗП far_plane 350 (x rs_vis_distance) - холмы за ~500 м
// отсекались и «появлялись на глазах»; дымку вдали у DG даёт свой туман и атмосфера. 0 - как у погоды
ENGINE_API float psFarMin = 0.f;
static const float MAX_NOISE_FREQ = 0.03f;

//#define WEATHER_LOGGING

// real WEATHER->WFX transition time
#define WFX_TRANS_TIME 5.f


//////////////////////////////////////////////////////////////////////////
// environment
CEnvironment::CEnvironment()
    : PerlinNoise1D(xr_new<CPerlinNoise1D>(Random.randI(0, 0xFFFF)))
{
    OnDeviceCreate();

    fTimeFactor = 12.f;

    wind_blast_direction.set(1.f, 0.f, 0.f);

    // fill clouds hemi verts & faces
    const Fvector* verts;
    CloudsVerts.resize(xrHemisphereVertices(2, verts));
    CopyMemory(&CloudsVerts.front(), verts, CloudsVerts.size() * sizeof(Fvector));
    const u16* indices;
    CloudsIndices.resize(xrHemisphereIndices(2, indices));
    CopyMemory(&CloudsIndices.front(), indices, CloudsIndices.size() * sizeof(u16));

    // perlin noise
    PerlinNoise1D->SetOctaves(2);
    PerlinNoise1D->SetAmplitude(0.66666f);

    // tsky0 = Device.Resources->_CreateTexture("$user$sky0");
    // tsky1 = Device.Resources->_CreateTexture("$user$sky1");

    string_path filePath;
    const auto load_config = [&filePath](pcstr path) -> CInifile*
    {
        if (FS.update_path(filePath, "$game_config$", path, false))
            return xr_new<CInifile>(filePath, true, true, false);
        return nullptr;
    };

    m_ambients_config                = load_config("environment\\ambients.ltx");
    m_sound_channels_config          = load_config("environment\\sound_channels.ltx");
    m_effects_config                 = load_config("environment\\effects.ltx");
}

CEnvironment::~CEnvironment()
{
    xr_delete(PerlinNoise1D);
    OnDeviceDestroy();

    CInifile::Destroy(m_ambients_config);
    m_ambients_config = nullptr;

    CInifile::Destroy(m_sound_channels_config);
    m_sound_channels_config = nullptr;

    CInifile::Destroy(m_effects_config);
    m_effects_config = nullptr;
}

void CEnvironment::Invalidate()
{
    bWFX = false;
    Current[0] = 0;
    Current[1] = 0;
    if (eff_LensFlare)
        eff_LensFlare->Invalidate();

    CurrentEnv.env_ambient = nullptr; // hack
    CurrentEnv.lens_flare  = nullptr; // hack
    CurrentEnv.thunderbolt = nullptr; // hack
}

float CEnvironment::TimeDiff(float prev, float cur)
{
    if (prev > cur)
        return (DAY_LENGTH - prev) + cur;
    else
        return cur - prev;
}

float CEnvironment::TimeWeight(float val, float min_t, float max_t)
{
    float weight = 0.f;
    float length = TimeDiff(min_t, max_t);
    if (!fis_zero(length, EPS))
    {
        if (min_t > max_t)
        {
            if ((val >= min_t) || (val <= max_t))
                weight = TimeDiff(min_t, val) / length;
        }
        else
        {
            if ((val >= min_t) && (val <= max_t))
                weight = TimeDiff(min_t, val) / length;
        }
        clamp(weight, 0.f, 1.f);
    }
    return weight;
}

void CEnvironment::ChangeGameTime(float game_time)
{
    fGameTime = NormalizeTime(fGameTime + game_time);
    // net554: скачок времени (скрипт change_game_time, SDK «прибавить время») - описатели погоды выбрать заново.
    // SelectEnvs умеет только ползти вперёд по одному ключу, а SetGameTime скачка уже не увидит (время сдвинуто
    // здесь): пара ключей оставалась от прежнего часа - в 00:00 утреннее небо, солнце и hemi
    if (game_time > 60.f && !bWFX)
        Invalidate();
}

void CEnvironment::SetGameTime(float game_time, float time_factor)
{
    if (bWFX)
        wfx_time -= TimeDiff(fGameTime, game_time);
    else if (Current[0] && Current[1])
    {
        // net111: при скачке времени описатели надо выбирать заново.
        //
        // SelectEnvs в установившемся режиме умеет только ползти вперёд: он
        // сдвигает пару на один описатель, когда gt перевалило за Current[1].
        // Для часов, идущих своим ходом, этого достаточно. Но время может
        // прыгнуть - клиент подхватывает часы среды с хоста, скрипт или SDK
        // переставляют время суток, - и тогда ползком не догнать: назад он не
        // умеет вовсе, и пара описателей остаётся от прежнего часа навсегда.
        //
        // Так и было: кукла стартует со своими 12:00:00, хост в этот момент на
        // 06:19, первая же синхронизация уводит время суток НАЗАД - и клиент
        // остаётся на полуденных описателях. Замер это и показал: цвет солнца у
        // клиента 0.906/0.839/0.694 (полдень) в двух прогонах подряд, до бита
        // одинаковый, у хоста в это время 0.21/0.17/0.13 (рассвет). Имя цикла и
        // время при этом совпадали - расходилась только выборка описателей.
        //
        // Прежняя страховка в game_cl_base.cpp звала Invalidate() при
        // OldTime > GameEnvironmentTime, но сравнивала АБСОЛЮТНОЕ время: 12:00
        // нулевой эпохи меньше настоящего игрового времени, и она не срабатывала.
        // Спрашивать надо про время суток.
        //
        // Скачком считаем шаг, которого один кадр дать не мог. TimeDiff меряет
        // вперёд с учётом полуночи, поэтому обычный переход через полночь даёт
        // маленький шаг и сюда не попадает, а прыжок назад выглядит как большой
        // прыжок вперёд - и то и другое надо ловить одинаково.
        const float step = TimeDiff(fGameTime, game_time);
        const float frame_step = Device.fTimeDelta * fTimeFactor;
        if (step > frame_step * 4.f + 1.f)
            Invalidate();
    }

    fGameTime = game_time;
    fTimeFactor = time_factor;
}

void CEnvironment::SplitTime(float time, u32& hours, u32& minutes, u32& seconds) const
{
    u32 current_time_u32 = iFloor(time);
    current_time_u32 = current_time_u32 % (24 * 60 * 60);

    hours = current_time_u32 / (60 * 60);
    current_time_u32 %= (60 * 60);

    minutes = current_time_u32 / 60;
    seconds = current_time_u32 % 60;
}

float CEnvironment::NormalizeTime(float tm)
{
    if (tm < 0.f)
        return tm + DAY_LENGTH;
    else if (tm > DAY_LENGTH)
        return tm - DAY_LENGTH;
    else
        return tm;
}

void CEnvironment::SetWeather(shared_str name, bool forced)
{
    //. static bool bAlready = false;
    //. if(bAlready) return;
    if (name.size())
    {
        //. bAlready = true;
        ++m_weather_revision; // net86: клиенту - чтобы отличить повтор от новой смены
        m_weather_forced = forced;
        auto it = WeatherCycles.find(name);
        if (it == WeatherCycles.end())
        {
            Msg("! Invalid weather name: %s", name.c_str());
            return;
        }
        R_ASSERT3(it != WeatherCycles.end(), "Invalid weather name.", name.c_str());
        CurrentCycleName = it->first;
        if (forced)
        {
            Invalidate();
        }
        if (!bWFX)
        {
            CurrentWeather = &it->second;
            CurrentWeatherName = it->first;
            CurrentEnv.soc_style = CurrentWeather->soc_style;
        }
        if (forced)
        {
            SelectEnvs(fGameTime);
        }
#ifdef WEATHER_LOGGING
        Msg("Starting Cycle: %s [%s]", name.c_str(), forced ? "forced" : "deferred");
#endif
    }
    else
    {
#ifndef _EDITOR
        FATAL("! Empty weather name");
#endif
    }
}

bool CEnvironment::SetWeatherFX(shared_str name)
{
    if (bWFX)
        return false;
    if (name.size())
    {
        ++m_weather_revision; // net86
        auto it = WeatherFXs.find(name);
        R_ASSERT3(it != WeatherFXs.end(), "Invalid weather effect name.", name.c_str());
        EnvVec* PrevWeather = CurrentWeather;
        VERIFY(PrevWeather);
        CurrentWeather = &it->second;
        CurrentWeatherName = it->first;
        CurrentEnv.soc_style = CurrentWeather->soc_style;

        float rewind_tm = WFX_TRANS_TIME * fTimeFactor;
        float start_tm = fGameTime + rewind_tm;
        float current_length;
        float current_weight;
        if (Current[0]->exec_time > Current[1]->exec_time)
        {
            float x = fGameTime > Current[0]->exec_time ? fGameTime - Current[0]->exec_time :
                                                          (DAY_LENGTH - Current[0]->exec_time) + fGameTime;
            current_length = (DAY_LENGTH - Current[0]->exec_time) + Current[1]->exec_time;
            current_weight = x / current_length;
        }
        else
        {
            current_length = Current[1]->exec_time - Current[0]->exec_time;
            current_weight = (fGameTime - Current[0]->exec_time) / current_length;
        }
        clamp(current_weight, 0.f, 1.f);

        std::sort(CurrentWeather->begin(), CurrentWeather->end(), sort_env_etl_pred);
        CEnvDescriptor* C0 = CurrentWeather->at(0);
        CEnvDescriptor* C1 = CurrentWeather->at(1);
        CEnvDescriptor* CE = CurrentWeather->at(CurrentWeather->size() - 2);
        CEnvDescriptor* CT = CurrentWeather->at(CurrentWeather->size() - 1);
        C0->copy(*Current[0]);
        C0->exec_time =
            NormalizeTime(fGameTime - ((rewind_tm / (Current[1]->exec_time - fGameTime)) * current_length - rewind_tm));
        C1->copy(*Current[1]);
        C1->exec_time = NormalizeTime(start_tm);
        for (auto t_it = CurrentWeather->begin() + 2; t_it != CurrentWeather->end() - 1; ++t_it)
            (*t_it)->exec_time = NormalizeTime(start_tm + (*t_it)->exec_time_loaded);
        SelectEnv(PrevWeather, WFX_end_desc[0], CE->exec_time);
        SelectEnv(PrevWeather, WFX_end_desc[1], WFX_end_desc[0]->exec_time + 0.5f);
        CT->copy(*WFX_end_desc[0]);
        CT->exec_time = NormalizeTime(CE->exec_time + rewind_tm);
        wfx_time = TimeDiff(fGameTime, CT->exec_time);
        bWFX = true;

        // sort wfx envs
        std::sort(CurrentWeather->begin(), CurrentWeather->end(), sort_env_pred);

        Current[0] = C0;
        Current[1] = C1;
#ifdef WEATHER_LOGGING
        Msg("Starting WFX: '%s' - %3.2f sec", name.c_str(), wfx_time);
// for (auto l_it=CurrentWeather->begin(); l_it!=CurrentWeather->end(); l_it++)
// Msg (". Env: '%s' Tm: %3.2f",*(*l_it)->m_identifier.c_str(),(*l_it)->exec_time);
#endif
    }
    else
    {
#ifndef _EDITOR
        FATAL("! Empty weather effect name");
#endif
    }
    return true;
}

bool CEnvironment::StartWeatherFXFromTime(shared_str name, float time)
{
    if (!SetWeatherFX(name))
        return false;

    for (auto& env : *CurrentWeather)
        env->exec_time = NormalizeTime(env->exec_time - wfx_time + time);

    wfx_time = time;
    return true;
}

void CEnvironment::StopWFX()
{
    VERIFY(CurrentCycleName.size());
    bWFX = false;
    SetWeather(CurrentCycleName, false);
    Current[0] = WFX_end_desc[0];
    Current[1] = WFX_end_desc[1];
#ifdef WEATHER_LOGGING
    Msg("WFX - end. Weather: '%s' Desc: '%s'/'%s' GameTime: %3.2f", CurrentWeatherName.c_str(),
        Current[0]->m_identifier.c_str(), Current[1]->m_identifier.c_str(), fGameTime);
#endif
}

IC bool lb_env_pred(const CEnvDescriptor* x, float val) { return x->exec_time < val; }
void CEnvironment::SelectEnv(EnvVec* envs, CEnvDescriptor*& e, float gt)
{
    auto env = std::lower_bound(envs->begin(), envs->end(), gt, lb_env_pred);
    if (env == envs->end())
    {
        e = envs->front();
    }
    else
    {
        e = *env;
    }
}

void CEnvironment::SelectEnvs(EnvVec* envs, CEnvDescriptor*& e0, CEnvDescriptor*& e1, float gt)
{
    auto env = std::lower_bound(envs->begin(), envs->end(), gt, lb_env_pred);
    if (env == envs->end())
    {
        e0 = *(envs->end() - 1);
        e1 = envs->front();
    }
    else
    {
        e1 = *env;
        if (env == envs->begin())
            e0 = *(envs->end() - 1);
        else
            e0 = *(env - 1);
    }
}

void CEnvironment::SelectEnvs(float gt)
{
    VERIFY(CurrentWeather);
    if ((Current[0] == Current[1]) && (Current[0] == 0))
    {
        VERIFY(!bWFX);
        // first or forced start
        SelectEnvs(CurrentWeather, Current[0], Current[1], gt);
    }
    else
    {
        bool bSelect = false;
        if (Current[0]->exec_time > Current[1]->exec_time)
        {
            // terminator
            bSelect = (gt > Current[1]->exec_time) && (gt < Current[0]->exec_time);
        }
        else
        {
            bSelect = (gt > Current[1]->exec_time);
        }
        if (bSelect)
        {
            Current[0] = Current[1];
            SelectEnv(CurrentWeather, Current[1], gt);
#ifdef WEATHER_LOGGING
            Msg("Weather: '%s' Desc: '%s' Time: %3.2f/%3.2f", CurrentWeatherName.c_str(),
                Current[1]->m_identifier.c_str(), Current[1]->exec_time, fGameTime);
#endif
        }
    }
}

void CEnvironment::lerp()
{
    if (bWFX && (wfx_time <= 0.f))
        StopWFX();

    SelectEnvs(fGameTime);
    VERIFY(Current[0] && Current[1]);

    // modifiers
    CEnvModifier EM;
    EM.far_plane = 0;
    EM.fog_color.set(0, 0, 0);
    EM.fog_density = 0;
    EM.ambient.set(0, 0, 0);
    EM.sky_color.set(0, 0, 0);
    EM.hemi_color.set(0, 0, 0);
    EM.use_flags.zero();

    Fvector view = Device.vCameraPosition;
    float mpower = 0;
    for (auto& mit : Modifiers)
        mpower += EM.sum(mit, view);

    // final lerp
    const float current_weight = TimeWeight(fGameTime, Current[0]->exec_time, Current[1]->exec_time);
    CurrentEnv.lerp(*this, *Current[0], *Current[1], current_weight, EM, mpower);
    m_pRender->lerp(CurrentEnv, &*Current[0]->m_pDescriptor, &*Current[1]->m_pDescriptor);
}

void CEnvironment::sdk_capture_override()
{
    const CEnvDescriptorMixer& e = CurrentEnv; float* v = m_sdk_env_values;
    v[0]=e.fog_color.x; v[1]=e.fog_color.y; v[2]=e.fog_color.z; v[3]=e.fog_density; v[4]=e.fog_far;
    v[5]=e.sky_color.x; v[6]=e.sky_color.y; v[7]=e.sky_color.z; v[8]=e.sky_rotation;
    v[9]=e.sun_color.x; v[10]=e.sun_color.y; v[11]=e.sun_color.z;
    v[12]=e.sun_dir.x; v[13]=e.sun_dir.y; v[14]=e.sun_dir.z;
    v[15]=e.wind_velocity; v[16]=e.wind_direction;
    v[17]=e.ambient.x; v[18]=e.ambient.y; v[19]=e.ambient.z;
    v[20]=e.hemi_color.x; v[21]=e.hemi_color.y; v[22]=e.hemi_color.z; v[23]=e.rain_density;
}

void CEnvironment::sdk_apply_override()
{
    if (!m_sdk_env_override) return;
    const float* v = m_sdk_env_values; CEnvDescriptorMixer& e = CurrentEnv;
    e.fog_color.set(v[0], v[1], v[2]); e.fog_density = v[3]; e.fog_far = v[4]; e.fog_near = v[4] * 0.5f;
    e.sky_color.set(v[5], v[6], v[7]); e.sky_rotation = v[8];
    // net552: при небесной механике направление и сила света - от солнца/луны (снимок SDK держал бы дневное
    // солнце ночью); остальное - из SDK
    if (!e.celestial)
    {
        e.sun_color.set(v[9], v[10], v[11]);
        e.sun_dir.set(v[12], v[13], v[14]); if (e.sun_dir.square_magnitude() > EPS) e.sun_dir.normalize();
    }
    e.wind_velocity = v[15]; e.wind_direction = v[16];
    e.ambient.set(v[17], v[18], v[19]);
    e.hemi_color.set(v[20], v[21], v[22], e.hemi_color.w);
    e.rain_density = v[23];
}

// net551: небесная механика - вкл, сила лунного света, поворот уровня (азимут +z мира, град)
int ps_env_celestial = 1;
int ps_env_date_offset = 0; // net564: сдвиг даты мира от даты игры, дни (назад и вперёд; часы alife не трогает)

bool CEnvironment::GetWorldDate(u32& year, u32& month, u32& day) const
{
    if (m_date_year == 0)
        return false;
    int y, m, d;
    world::sky::civil_from_days(
        world::sky::days_from_civil(int(m_date_year), int(m_date_month), int(m_date_day)) + ps_env_date_offset, y, m, d);
    year = u32(y), month = u32(m), day = u32(d);
    return true;
}
float ps_env_moon_light = 1.f;
float ps_env_night_ambient = 1.f; // net556: свет неба ночью (hemi, ambient пресета) - насколько тёмная ночь
// net556: цвет лунного света при полной луне в зените (пресеты ЗП ночью дают sun_color 0 - свет луны от них не зависит)
static const Fvector kMoonColor{0.055f, 0.065f, 0.085f};
float ps_env_north = 0.f;

void CEnvironment::celestial_apply()
{
    CEnvDescriptorMixer& e = CurrentEnv;
    e.celestial = false;
    e.moon_light = 0.f;
    // net552: разбор - раз в 30 с состояние (вкл, дата, солнце/луна, свет, ручная погода SDK)
    static u32 s_log_ms = 0;
    const bool log = Device.dwTimeGlobal - s_log_ms > 30000;
    if (log)
        s_log_ms = Device.dwTimeGlobal;
    if (!ps_env_celestial)
    {
        if (log)
            Msg("~ sky: celestial off (env_celestial 0) - sun from weather presets");
        return;
    }
    // даты ещё нет (не уровень игры) - старт ЗП: 03.08.2012; net564: дата мира - со сдвигом env_date_offset
    u32 year = 2012, month = 8, dayn = 3;
    GetWorldDate(year, month, dayn);
    world::sky::Observer o;
    o.north_deg = ps_env_north;
    const auto s = world::sky::evaluate(int(year), int(month), int(dayn), fGameTime / 3600.0,
        world::sky::kyiv_utc_offset(int(month)), o);
    const Fvector to_sun{float(s.sun_dir.x), float(s.sun_dir.y), float(s.sun_dir.z)};
    const Fvector to_moon{float(s.moon_dir.x), float(s.moon_dir.y), float(s.moon_dir.z)};
    e.celestial = true;
    e.sky_sun_dir.invert(to_sun);
    e.moon_dir.invert(to_moon);
    e.moon_illum = float(s.moon_illuminated);
    e.moon_waxing = s.moon_waxing;
    e.sidereal = float(s.sidereal);
    world::sky::equatorial_to_world(s.sidereal, o, e.eq_to_world); // net557: звёзды
    // свет сцены: солнце над горизонтом; в сумерках (солнце -2..-8°) - тьма; ночью - луна (сила - фаза^1,5, у
    // горизонта гаснет). Цвет: днём - sun_color пресета; ночью (net556) - свой лунный цвет x env_moon_light
    const auto smooth = [](float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    };
    const float sun_el = rad2deg(std::asin(std::clamp(to_sun.y, -1.f, 1.f)));
    const float moon_el = rad2deg(std::asin(std::clamp(to_moon.y, -1.f, 1.f)));
    const bool day = sun_el > -2.5f;
    const float k = day ? smooth(-2.f, 2.f, sun_el) :
                          (1.f - smooth(-8.f, -3.f, sun_el)) * smooth(-2.f, 5.f, moon_el) *
            std::pow(e.moon_illum, 1.5f) * ps_env_moon_light;
    Fvector L = day ? to_sun : to_moon;
    // не ниже 3°: тени и проверки движка ждут свет сверху (под горизонтом сила света и так 0)
    const float min_y = std::sin(deg2rad(3.f));
    if (L.y < min_y)
    {
        Fvector h{L.x, 0.f, L.z};
        if (h.square_magnitude() < 1e-6f)
            h.set(0.f, 0.f, 1.f);
        h.normalize();
        L.set(h.x * std::cos(deg2rad(3.f)), min_y, h.z * std::cos(deg2rad(3.f)));
    }
    e.sun_dir.invert(L);
    if (day)
        e.sun_color.mul(k);
    else
        e.sun_color.mul(kMoonColor, k);
    e.moon_light = day ? 0.f : k;
    e.world_seconds = double(world::sky::days_from_civil(int(year), int(month), int(dayn))) * 86400.0 + double(fGameTime); // net585
    // net556: ночь - свет неба пресета (hemi, ambient) x env_night_ambient, по мере ухода солнца под горизонт
    const float night = 1.f - smooth(-12.f, -4.f, sun_el);
    const float amb_k = 1.f + (ps_env_night_ambient - 1.f) * night;
    e.hemi_color.x *= amb_k, e.hemi_color.y *= amb_k, e.hemi_color.z *= amb_k;
    e.ambient.mul(amb_k);
    e.env_color.x *= amb_k, e.env_color.y *= amb_k, e.env_color.z *= amb_k;
    if (log)
        DiagMsg("~ sky: %04u-%02u-%02u%s %05.2f h | sun alt %.1f az %.0f | moon alt %.1f az %.0f lit %.2f%s | light %s x%.2f%s",
            year, month, dayn, m_date_year ? "" : " (default)", fGameTime / 3600.f, sun_el, rad2deg(float(s.sun.azimuth)),
            moon_el, rad2deg(float(s.moon.azimuth)), e.moon_illum, e.moon_waxing ? " waxing" : " waning",
            day ? "sun" : "moon", k, m_sdk_env_override ? " | SDK weather override ON (sun from SDK)" : "");
}

void CEnvironment::OnFrame()
{
    ZoneScoped;

    if (!g_pGameLevel)
        return;

    lerp();
    celestial_apply(); // net551: до SDK - ручная погода SDK главнее
    sdk_apply_override();

    PerlinNoise1D->SetFrequency(wind_gust_factor * MAX_NOISE_FREQ);
    wind_strength_factor = clampr(PerlinNoise1D->GetContinious(Device.fTimeGlobal) + 0.5f, 0.f, 1.f);

    eff_LensFlare->OnFrame(CurrentEnv, fTimeFactor);
    eff_Thunderbolt->OnFrame(CurrentEnv);
    eff_Rain->OnFrame();
}
