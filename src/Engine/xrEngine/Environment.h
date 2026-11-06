#pragma once

#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/EnvironmentRender.h"
#include "Engine/xrEngine/api/render/EnvironmentState.h" // EnvDescriptorData, IEnvironmentState
#include "Core/xrCore/_vector3d.h"
#include "Core/xrCore/_quaternion.h"
#include "Core/xrCore/common/xr_vector.h"
#include "Core/xrCore/common/xr_map.h"
#include "Engine/xrEngine/api/sound/Sound.h"
#include "editor_base.h"

// refs
class ENGINE_API IRender_Visual;
class ENGINE_API CInifile;
class ENGINE_API CEnvironment;

// refs - effects
class ENGINE_API CEnvironment;
class ENGINE_API CLensFlare;
class ENGINE_API CEffect_Rain;
class ENGINE_API CEffect_Thunderbolt;

class ENGINE_API CPerlinNoise1D;

struct SThunderboltDesc;
struct SThunderboltCollection;
class CLensFlareDescriptor;

namespace xray::render
{
namespace render_r4
{
class dxEnvironmentRender;
}
namespace render_gl
{
class dxEnvironmentRender;
}
} // namespace xray::render

#define DAY_LENGTH 86400.f

// t-defs
class ENGINE_API CEnvModifier
{
public:
    Fvector3 position;
    float radius;
    float power;

    float far_plane;
    Fvector3 fog_color;
    float fog_density;
    Fvector3 ambient;
    Fvector3 sky_color;
    Fvector3 hemi_color;
    Flags16 use_flags;

    void load(IReader* fs, u32 version);
    float sum(CEnvModifier& _another, Fvector3& view);
};

class ENGINE_API CEnvAmbient
{
public:
    struct SEffect
    {
        u32 life_time;
        ref_sound sound;
        shared_str particles;
        Fvector offset;
        float wind_gust_factor;
        float wind_blast_in_time;
        float wind_blast_out_time;
        float wind_blast_strength;
        Fvector wind_blast_direction;
    };
    using EffectVec = xr_vector<SEffect*>;

    struct ENGINE_API SSndChannel
    {
        shared_str m_load_section;
        Fvector2 m_sound_dist;
        Ivector4 m_sound_period;

        void load(const CInifile& config, pcstr sect, pcstr sectionToReadFrom = nullptr);

        [[nodiscard]]
        ref_sound& get_rnd_sound() { return m_sounds[Random.randI(m_sounds.size())]; }

        [[nodiscard]]
        u32 get_rnd_sound_time() const
        {
            return (m_sound_period.z < m_sound_period.w) ? Random.randI(m_sound_period.z, m_sound_period.w) : 0;
        }

        [[nodiscard]]
        u32 get_rnd_sound_first_time() const
        {
            return (m_sound_period.x < m_sound_period.y) ? Random.randI(m_sound_period.x, m_sound_period.y) : 0;
        }

        [[nodiscard]]
        float get_rnd_sound_dist() const
        {
            return (m_sound_dist.x < m_sound_dist.y) ? Random.randF(m_sound_dist.x, m_sound_dist.y) : 0;
        }

        [[nodiscard]]
        auto& sounds() { return m_sounds; }

    protected:
        xr_vector<ref_sound> m_sounds;
    };
    using SSndChannelVec = xr_vector<SSndChannel*>;

protected:
    shared_str m_load_section;

    EffectVec m_effects;
    Ivector2 m_effect_period;

    SSndChannelVec m_sound_channels;
    shared_str m_ambients_config_filename;

public:
    const shared_str& name() { return m_load_section; }
    const shared_str& get_ambients_config_filename() { return m_ambients_config_filename; }
    virtual void load(const CInifile& ambients_config, const CInifile& sound_channels_config,
        const CInifile& effects_config, const shared_str& section);
    SEffect* get_rnd_effect() { return effects().empty() ? 0 : effects()[Random.randI(effects().size())]; }
    u32 get_rnd_effect_time() { return Random.randI(m_effect_period.x, m_effect_period.y); }
    virtual SEffect* create_effect(const CInifile& config, pcstr id);
    virtual SSndChannel* create_sound_channel(const CInifile& config, pcstr id, pcstr sectionToReadFrom = nullptr);
    virtual ~CEnvAmbient();
    void destroy();
    virtual EffectVec& effects() { return m_effects; }
    virtual SSndChannelVec& get_snd_channels() { return m_sound_channels; }
};

class ENGINE_API CEnvDescriptor : public EnvDescriptorData // render-facing fields live in the base
{
public:
    bool dont_save; // oh
    u32 dg_clouds_key_mask{}; // net576: поля облаков, заданные в самом ключе (таблица циклов их не трогает)
    // net576: облака DG - строка таблицы циклов (секция цикла в dg_clouds.ltx), кроме полей ключа
    void apply_dg_clouds_table(const CInifile& table, pcstr cycle);

    float exec_time;
    float exec_time_loaded;











    // SkyLoader: trees wave

    CLensFlareDescriptor* lens_flare;
    SThunderboltCollection* thunderbolt;

    CEnvAmbient* env_ambient;

    CEnvDescriptor(shared_str const& identifier);

    void load(CEnvironment& environment, const CInifile& config, pcstr section = nullptr);
    void save(CInifile& config, pcstr section = nullptr) const;
    void copy(const CEnvDescriptor& src)
    {
        float tm0 = exec_time;
        float tm1 = exec_time_loaded;
        *this = src;
        exec_time = tm0;
        exec_time_loaded = tm1;
    }

    void ed_show_params(const CEnvironment& env); // ImGui editor

    void on_device_create();
    void on_device_destroy();

    shared_str m_identifier;
};

class ENGINE_API CEnvDescriptorMixer : public CEnvDescriptor
{
public:
    float modif_power;

    bool soc_style;

public:
    CEnvDescriptorMixer();

    virtual void lerp(CEnvironment& parent, CEnvDescriptor& A, CEnvDescriptor& B,
        float f, CEnvModifier& M, float m_power);

    static std::pair<Fvector3, float> calculate_dynamic_sun_dir(float fGameTime, float azimuth);

    void ed_show_params(const CEnvironment& env); // ImGui editor
};

class ENGINE_API CEnvironment : public xray::editor::ide_tool, public IEnvironmentState
{
    friend class xray::render::render_r4::dxEnvironmentRender;
    friend class xray::render::render_gl::dxEnvironmentRender;

    struct str_pred
    {
        bool operator()(const shared_str& x, const shared_str& y) const { return xr_strcmp(x, y) < 0; }
    };

public:
    struct EnvVec : xr_vector<CEnvDescriptor*>
    {
        bool soc_style{};
    };
    using EnvsMap = xr_map<shared_str, EnvVec, str_pred>;
    using EnvAmbVec = xr_vector<CEnvAmbient*>;

private:
    // clouds
    xr_vector<Fvector> CloudsVerts;
    xr_vector<u16> CloudsIndices;

    float NormalizeTime(float tm);
    float TimeDiff(float prev, float cur);
    float TimeWeight(float val, float min_t, float max_t);
    void SelectEnvs(EnvVec* envs, CEnvDescriptor*& e0, CEnvDescriptor*& e1, float tm);
    void SelectEnv(EnvVec* envs, CEnvDescriptor*& e, float tm);

public:
    static bool sort_env_pred(const CEnvDescriptor* x, const CEnvDescriptor* y) { return x->exec_time < y->exec_time; }
    static bool sort_env_etl_pred(const CEnvDescriptor* x, const CEnvDescriptor* y)
    {
        return x->exec_time_loaded < y->exec_time_loaded;
    }

protected:
    CPerlinNoise1D* PerlinNoise1D;

    float fGameTime{};

public:
    FactoryPtr<IEnvironmentRender> m_pRender;

    float wind_strength_factor{};
    float wind_gust_factor{};

    // wind blast params
    float wind_blast_strength{};
    Fvector wind_blast_direction{};
    Fquaternion wind_blast_start_time;
    Fquaternion wind_blast_stop_time;
    float wind_blast_strength_start_value{};
    float wind_blast_strength_stop_value{};
    Fquaternion wind_blast_current;

    // Environments
    CEnvDescriptorMixer CurrentEnv;
    // SDK: live fine-weather override. When enabled, m_sdk_env_values are
    // applied to CurrentEnv after lerp() each frame (see OnFrame), so World
    // panel sliders hold against the day-cycle interpolation. Layout (24):
    // 0-2 fog_color,3 fog_density,4 fog_far,5-7 sky_color,8 sky_rotation,
    // 9-11 sun_color,12-14 sun_dir,15 wind_vel,16 wind_dir,17-19 ambient,
    // 20-22 hemi_color,23 rain_density.
    bool m_sdk_env_override = false;
    float m_sdk_env_values[24] = {};
    void sdk_capture_override();  // snapshot CurrentEnv -> m_sdk_env_values
    void sdk_apply_override();    // m_sdk_env_values -> CurrentEnv (if enabled)
    // net551: небесная механика - дата игры (ставит уровень каждый кадр), солнце и луна в CurrentEnv
    void SetGameDate(u32 year, u32 month, u32 day) { m_date_year = year, m_date_month = month, m_date_day = day; }
    // net564: дата мира = дата игры (alife, только вперёд) + сдвиг в днях (env_date_offset - назад и вперёд);
    // false - даты ещё нет (не уровень)
    bool GetWorldDate(u32& year, u32& month, u32& day) const;
    void celestial_apply();
    u32 m_date_year{}, m_date_month{}, m_date_day{};
    CEnvDescriptor* Current[2]{};

    bool bWFX{};
    float wfx_time;
    u32 m_weather_revision{}; // net86
    bool m_weather_forced{};  // net86
    CEnvDescriptor* WFX_end_desc[2];

    EnvVec* CurrentWeather{};
    shared_str CurrentWeatherName;
    shared_str CurrentCycleName;

    EnvsMap WeatherCycles;
    EnvsMap WeatherFXs;
    xr_vector<CEnvModifier> Modifiers;
    EnvAmbVec Ambients;

    CEffect_Rain* eff_Rain{};
    CLensFlare* eff_LensFlare{};
    CEffect_Thunderbolt* eff_Thunderbolt{};

    float fTimeFactor;

    void SelectEnvs(float gt);

    void UpdateAmbient();
    virtual CEnvAmbient* AppendEnvAmb(const shared_str& sect, CInifile const* pIni = nullptr);

    void Invalidate();

public:
    CEnvironment();

    virtual ~CEnvironment();

    virtual void load();
    virtual void unload();
    void save() const;

    void mods_load();
    void mods_unload();

    void OnFrame();
    void on_tool_frame() override;
    void lerp();

    // IEnvironmentState
    void RenderSky() override;
    void RenderClouds() override;
    void RenderFlares() override;
    void RenderLast() override;
    void RenderLensFlare(bool bSun, bool bFlares, bool bGradient) override; // Environment_render.cpp
    EnvDescriptorData& Descriptor() override { return CurrentEnv; }
    float WindStrengthFactor() const override { return wind_strength_factor; }
    const xr_vector<Fvector>& CloudVertices() const override { return CloudsVerts; }
    const xr_vector<u16>& CloudIndices() const override { return CloudsIndices; }

    bool SetWeatherFX(shared_str name);
    bool StartWeatherFXFromTime(shared_str name, float time);
    bool IsWFXPlaying() { return bWFX; }
    void StopWFX();

    void SetWeather(shared_str name, bool forced = false);
    shared_str GetWeather() { return CurrentWeatherName; }
    // net82: имя текущего ЦИКЛА погоды. GetWeather() во время эффекта (выброс)
    // возвращает имя эффекта, а синхронизировать клиенту нужно именно цикл -
    // SetWeather ждёт имя из WeatherCycles.
    shared_str GetWeatherCycle() { return CurrentCycleName; }
    // net86: счётчик смен погоды и флаг последней. Клиенту мало имени цикла:
    // "применить резко" (forced) и "применить повторно то же самое" по одному
    // имени не отличить, а SDK даёт выбирать и то, и другое.
    u32 GetWeatherRevision() const { return m_weather_revision; }
    bool GetWeatherForced() const { return m_weather_forced; }
    void ChangeGameTime(float game_time);
    void SetGameTime(float game_time, float time_factor);

    void OnDeviceCreate();
    void OnDeviceDestroy();

    float GetGameTime() { return fGameTime; }
    void GetGameTime(u32& hours, u32& minutes, u32& seconds) const
    {
        SplitTime(fGameTime, hours, minutes, seconds);
    }

    void SplitTime(float time, u32& hours, u32& minutes, u32& seconds) const;

    // editor-related
    void ED_Reload();

    CInifile* m_ambients_config{};
    CInifile* m_sound_channels_config{};
    CInifile* m_effects_config{};

protected:
    virtual CEnvDescriptor* create_descriptor(shared_str const& identifier, CInifile const* config, pcstr section = nullptr);
    virtual void load_weathers();
    virtual void load_weather_effects();

    void load_level_specific_ambients();

    void save_weathers(CInifile* environment_config = nullptr) const;
    void save_weather_effects(CInifile* environment_config = nullptr) const;

private:
    pcstr tool_name() const override { return "Weather Editor"; }
};

ENGINE_API extern Flags32 psEnvFlags;
ENGINE_API extern float psVisDistance;
ENGINE_API extern float psFarMin; // net688: rs_far_min
ENGINE_API extern float SunshaftsIntensity;
