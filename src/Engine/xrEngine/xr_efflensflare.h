#pragma once

#include "Core/xrCore/cdb/xr_collide_defs.h"

#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/LensFlareRender.h"
#include "Engine/xrEngine/api/engine/LensFlareData.h"

class ENGINE_API CInifile;
class ENGINE_API CEnvDescriptorMixer;
class ENGINE_API CEnvironment;

namespace xray::render
{
namespace render_r4
{
class dxLensFlareRender;
}
namespace render_gl
{
class dxLensFlareRender;
}
} // namespace xray::render

class ENGINE_API CLensFlareDescriptor : public LensFlareDescData // render-facing part in the base
{
public:




    // source

    // gradient


    void SetGradient(float fMaxRadius, float fOpacity, pcstr tex_name, pcstr sh_name);
    void SetSource(float fRadius, bool ign_color, pcstr tex_name, pcstr sh_name);
    void AddFlare(float fRadius, float fOpacity, float fPosition, pcstr tex_name, pcstr sh_name);
    // ref_shader CreateShader (pcstr tex_name, pcstr sh_name);

    shared_str section;

public:
    CLensFlareDescriptor(shared_str section, CInifile const* pIni);
    void OnDeviceCreate();
    void OnDeviceDestroy();
};

class ENGINE_API CLensFlare : public LensFlareData // render-facing part in the base
{
    friend class xray::render::render_r4::dxLensFlareRender;
    friend class xray::render::render_gl::dxLensFlareRender;

public:
    enum
    {
        MAX_RAYS = 5
    };

private:
    collide::rq_results r_dest;
#ifndef _EDITOR
    collide::ray_cache m_ray_cache[MAX_RAYS];
#endif

protected:
    u32 dwFrame;

    Fvector vSunDir;
    bool bRender;

    // variable

    FactoryPtr<ILensFlareRender> m_pRender;

    xr_vector<CLensFlareDescriptor*> m_Palette;
    CInifile* m_suns_config{};

public:
    enum LFState
    {
        lfsNone,
        lfsIdle,
        lfsHide,
        lfsShow,
    };

protected:
    LFState m_State;

public:
    CLensFlare();
    virtual ~CLensFlare();

    void OnFrame(const CEnvDescriptorMixer& currentEnv, float time_factor);
    void __fastcall Render(bool bSun, bool bFlares, bool bGradient);
    void OnDeviceCreate();
    void OnDeviceDestroy();

    CLensFlareDescriptor* AppendDef(shared_str sect);

    void Invalidate() { m_State = lfsNone; }

    [[nodiscard]]
    auto& GetDescriptors() { return m_Palette; }
};
