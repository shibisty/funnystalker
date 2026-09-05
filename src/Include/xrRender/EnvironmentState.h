// EnvironmentState.h: the renderer's view of the weather / environment.
//
// Contract only (architecture step 2b.3b). EnvDescriptorData carries every
// descriptor field the renderer reads; CEnvDescriptor (engine) derives from it,
// so the engine keeps using the members by name while the renderer reads the
// same live values through IEnvironmentState::Current(). The mixer-only fields
// (weight, fog_near/far, env_color) live here too: one struct, no diamond.
#pragma once

#include "xrCore/_vector3d.h"
#include "xrCommon/xr_vector.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/EnvironmentRender.h"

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
