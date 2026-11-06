// EnvironmentState.h: the renderer's view of the weather / environment.
//
// Contract only (architecture step 2b.3b). EnvDescriptorData carries every
// descriptor field the renderer reads; CEnvDescriptor (engine) derives from it,
// so the engine keeps using the members by name while the renderer reads the
// same live values through IEnvironmentState::Current(). The mixer-only fields
// (weight, fog_near/far, env_color) live here too: one struct, no diamond.
#pragma once

#include "Core/xrCore/_vector3d.h"
#include "Core/xrCore/common/xr_vector.h"
#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/EnvironmentRender.h"

struct EnvDescriptorData
{
    shared_str sky_texture_name;
    shared_str sky_texture_env_name;
    shared_str clouds_texture_name;

    FactoryPtr<IEnvDescriptorRender> m_pDescriptor;

    Fvector4 clouds_color;
    float clouds_rotation;

    Fvector3 sky_color;
    float sky_rotation;

    float far_plane;

    Fvector3 fog_color;
    float fog_density;
    float fog_distance;

    float rain_density;
    Fvector3 rain_color;

    float bolt_period;
    float bolt_duration;

    float wind_velocity;
    float wind_direction;

    Fvector3 ambient;
    Fvector4 hemi_color; // w = R2 correction
    Fvector3 sun_color;
    Fvector3 sun_dir;
    float sun_azimuth; // for dynamic sun dir
    bool use_dynamic_sun_dir;

    float m_fSunShaftsIntensity;
    float m_fWaterIntensity;

    float m_fTreeAmplitude { 0.005f };
    float m_fTreeSpeed     { 1.00f };
    float m_fTreeRotation  { 10.0f };
    Fvector3 m_fTreeWave   { 0.1f, 0.01f, 0.11f };

    // net551: небесная механика (CEnvironment::celestial_apply) - истинное солнце и луна по дате и времени игры.
    // celestial = false - выкл (env_celestial 0): всё из пресетов. sun_dir/sun_color при вкл - свет сцены: днём
    // солнце, ночью луна (не ниже 3° над горизонтом); sky_sun_dir - истинное солнце (может быть под горизонтом)
    bool celestial{};
    bool moon_waxing{};
    Fvector3 sky_sun_dir{0.f, -1.f, 0.f}; // ОТ солнца (как sun_dir)
    Fvector3 moon_dir{0.f, -1.f, 0.f};    // ОТ луны
    float moon_illum{};  // освещённая доля диска 0..1
    float moon_light{};  // доля лунного света в свете сцены (0 - днём или луна за горизонтом)
    float sidereal{};    // местное звёздное время, рад (поворот звёзд)
    float eq_to_world[9]{1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f}; // net557: экватор J2000 -> мир (построчно)

    // net576: облака DG по погоде - у каждого ключа (час цикла): умолчания по дождю/туману/грозе ключа, поверх -
    // таблица циклов configs\environment\dg_clouds.ltx, поверх - строки dg_clouds_<поле> в самом ключе; смешиваются
    // как прочие поля (переход между часами и погодами - плавный). Рендер: cvar >= 0 перекрывает, -1 - отсюда
    enum DgCloudField
    {
        dgc_cover, dgc_type, dgc_alto, dgc_alto_type, dgc_cirrus, dgc_cirrus_veil, dgc_cirrocumulus, dgc_storm,
        dgc_nimbo, dgc_rain_shafts, dgc_flash_rate, dgc_count
    };
    float dg_clouds[dgc_count]{};
    // net585: время мира, с (день даты мира x 86400 + время суток) - облака сдвигаются ветром и при перемотке
    double world_seconds{};
    // net585: ветер мира (W1: умолчания по циклу и шум - в ключах ЗП ветер 0), средний без порывов, м/с, и курс (рад) -
    // облака DG плывут им (по ветру ключей стояли: везде 0)
    float world_wind_speed{}, world_wind_dir{};
    // net640: температура (°C) и влажность (%) воздуха мира - роса и иней (рендер DG)
    float world_temperature_c{15.f}, world_humidity{60.f};

    // Mixer-only: computed by CEnvDescriptorMixer::lerp for the current frame.
    float weight;
    float fog_near;
    float fog_far;
    Fvector4 env_color;
};

class XR_NOVTABLE IEnvironmentState
{
public:
    virtual ~IEnvironmentState() = default;

    virtual EnvDescriptorData& Descriptor() = 0;           // the blended descriptor for this frame
    virtual float WindStrengthFactor() const = 0;
    virtual const xr_vector<Fvector>& CloudVertices() const = 0;
    virtual const xr_vector<u16>& CloudIndices() const = 0;

    // Frame hooks the renderer drives; the host applies its own guards
    // (no level, clouds alpha) and dispatches to the effect objects.
    virtual void RenderSky() = 0;
    virtual void RenderClouds() = 0;
    virtual void RenderFlares() = 0;
    virtual void RenderLast() = 0;
    virtual void RenderLensFlare(bool bSun, bool bFlares, bool bGradient) = 0;
};
