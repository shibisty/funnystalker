// Rain.h: interface for the CRain class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/LensFlareRender.h"
#include "Engine/xrEngine/api/render/ThunderboltDescRender.h"
#include "Engine/xrEngine/api/engine/ThunderboltData.h"
#include "Engine/xrEngine/api/render/ThunderboltRender.h"

// refs
class ENGINE_API IRender_DetailModel;
class ENGINE_API CLAItem;
class ENGINE_API CEnvDescriptorMixer;

namespace xray::render
{
namespace render_r4
{
class dxThunderboltRender;
}
namespace render_gl
{
class dxThunderboltRender;
}
} // namespace xray::render

struct ENGINE_API SThunderboltDesc : public ThunderboltDescData // render-facing part in the base
{
    // geom
    // IRender_DetailModel* l_model;
    // sound
    ref_sound snd;
    // gradient
    shared_str name;
    CLAItem* color_anim;

public:
    SThunderboltDesc(const CInifile& pIni, shared_str const& sect);
    ~SThunderboltDesc();
    static SFlare* create_gradient(pcstr gradient_name, const CInifile& config, shared_str const& sect);
};

struct ENGINE_API SThunderboltCollection
{
    using DescVec = xr_vector<SThunderboltDesc*>;
    DescVec palette;
    shared_str section;

    SThunderboltCollection(shared_str sect, CInifile const* pIni, CInifile const* thunderbolts);
    ~SThunderboltCollection();

    SThunderboltDesc* GetRandomDesc()
    {
        VERIFY(palette.size() > 0);
        return palette[Random.randI(palette.size())];
    }
};

#define THUNDERBOLT_CACHE_SIZE 8
//
class ENGINE_API CEffect_Thunderbolt : public ThunderboltData // render-facing part in the base
{
    friend class xray::render::render_r4::dxThunderboltRender;
    friend class xray::render::render_gl::dxThunderboltRender;

protected:
    xr_vector<SThunderboltCollection*> collections;
    // 'current' lives in ThunderboltData typed as the contract base; the engine
    // needs the full descriptor (sound, colour animation) here.
    SThunderboltDesc* current_desc() const { return static_cast<SThunderboltDesc*>(current); }

private:
    Fvector3 current_direction;

    FactoryPtr<IThunderboltRender> m_pRender;
    // ref_geom hGeom_model;
    // states
    enum EState
    {
        stIdle,
        stWorking
    };
    EState state;

    // ref_geom hGeom_gradient;


    float life_time;
    float current_time;
    float next_lightning_time;
    bool bEnabled;

    CInifile* m_thunderbolt_collections_config{};
    CInifile* m_thunderbolts_config{};


    // params
    static constexpr float MAX_DIST_FACTOR = 0.95f;
    Fvector2 p_var_alt;
    float p_var_long;
    float p_min_dist;
    float p_tilt;
    float p_second_prop;
    float p_sky_color;
    float p_sun_color;
    float p_fog_color;

private:
    static bool RayPick(const Fvector& s, const Fvector& d, float& range);
    void Bolt(const CEnvDescriptorMixer& currentEnv);

public:
    CEffect_Thunderbolt();
    ~CEffect_Thunderbolt();

    void OnFrame(CEnvDescriptorMixer& currentEnv);
    void Render();

    SThunderboltCollection* AppendDef(shared_str sect);

    [[nodiscard]]
    auto& GetCollections() { return collections; }

    void ED_ShowParams(); // ImGui editor
};
