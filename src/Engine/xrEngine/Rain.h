// Rain.h: interface for the CRain class.
//
//////////////////////////////////////////////////////////////////////

#ifndef RainH
#define RainH
#pragma once
#include "Engine/xrEngine/api/engine/RainData.h"

#include "Core/xrCore/cdb/xr_collide_defs.h"

#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/RainRender.h"

// refs
class ENGINE_API IRender_DetailModel;

namespace xray::render
{
namespace render_r4
{
class dxRainRender;
}
namespace render_gl
{
class dxRainRender;
}
} // namespace xray::render

class ENGINE_API CEffect_Rain : public IRainSim // render contract: data + simulation hooks
{
    friend class xray::render::render_r4::dxRainRender;
    friend class xray::render::render_gl::dxRainRender;

private:
    enum States
    {
        stIdle = 0,
        stWorking
    };

private:
    // Visualization (rain) and (drops)
    FactoryPtr<IRainRender> m_pRender;

    // Data and logic
    States state;

    // Particles
    Particle* particle_idle;

    // Sounds
    ref_sound snd_Ambient;
    // net625: дождь по крыше над головой - «барабан» (ambient\rainonroof), сам дождь под крышей тише
    ref_sound snd_Roof;
    float roof_factor{};  // 0 - небо над головой, 1 - крыша (сглажено)
    float roof_target{};
    float roof_timer{};

    // Utilities
    void p_create();
    void p_destroy();

    void p_remove(Particle* P, Particle*& LST);
    void p_insert(Particle* P, Particle*& LST);
    int p_size(Particle* LST);
    Particle* p_allocate();
    void p_free(Particle* P) override;

    // Some methods
    void Born(Item& dest, float radius) override;
    void Hit(Fvector& pos) override;
    bool RayPick(const Fvector& s, const Fvector& d, float& range, collide::rq_target tgt) override;
    void RenewItem(Item& dest, float height, bool bHit) override;

public:
    CEffect_Rain();
    ~CEffect_Rain();

    void Render();
    void OnFrame();
};

#endif // RainH
