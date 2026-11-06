#pragma once

#include "Engine/xrEngine/api/render/EnvironmentRender.h"
#include "Engine/xrEngine/api/render/EnvironmentState.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxEnvironmentRender;

class dxEnvDescriptorRender : public IEnvDescriptorRender
{
    friend class dxEnvironmentRender;

public:
    virtual void OnDeviceCreate(EnvDescriptorData& owner);
    virtual void OnDeviceDestroy();

    virtual void Copy(IEnvDescriptorRender& _in);

private:
    ref_texture sky_texture;
    ref_texture sky_texture_env;
    ref_texture clouds_texture;
};

class dxEnvironmentRender : public IEnvironmentRender
{
public:
    dxEnvironmentRender();
    virtual void Copy(IEnvironmentRender& _in);

    virtual void RenderSky(IEnvironmentState& env);
    virtual void RenderClouds(IEnvironmentState& env);
    virtual void OnDeviceCreate();
    virtual void OnDeviceDestroy();
    virtual void Clear();
    void refresh_stages(); // net788: стадии текстур неба по текущим элементам шейдеров (смена конвейера)
    static dxEnvironmentRender* s_active; // net788: созданный (OnDeviceCreate) - для CRender::switch_pipeline
    virtual void lerp(EnvDescriptorData& currentEnv, IEnvDescriptorRender* inA, IEnvDescriptorRender* inB);
    virtual particles_systems::library_interface const& particles_systems_library();

private:
    STextureList sky_r_textures;
    STextureList clouds_r_textures;

    ref_shader sh_2sky;
    ref_geom sh_2geom;

    ref_shader clouds_sh;
    ref_geom clouds_geom;

    u32 tsky0_tstage{};
    u32 tsky1_tstage{};
    u32 tclouds0_tstage{};
    u32 tclouds1_tstage{};

    ref_texture tsky0, tsky1;
    ref_texture t_envmap_0, t_envmap_1;

    ref_texture tonemap;
    u32 tonemap_tstage_2sky{ u32(-1) };
    ref_texture dg_sky_tex; // net538: таблица атмосферы (DG) - в список текстур неба (set_Textures заменяет список прохода)
    u32 dg_sky_tstage{u32(-1)};
    ref_texture dg_sky_tone_tex; // net542
    ref_texture dg_clouds_tex; // net549: облака DG - в список текстур неба
    u32 dg_clouds_tstage{u32(-1)};
    ref_texture dg_epi_tex; // net583: эпиполярные лучи солнца - и на небе
    u32 dg_epi_tstage{u32(-1)};
    ref_texture dg_stars_tex, dg_star_cells_tex; // net557
    u32 dg_stars_tstage{u32(-1)}, dg_star_cells_tstage{u32(-1)};
    u32 dg_sky_tone_tstage{u32(-1)};
    u32 tonemap_tstage_clouds{ u32(-1) };
};
} // namespace xray::render::RENDER_NAMESPACE
