#pragma once

#include "Core/xrCore/common/xr_vector.h"
#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/LensFlareRender.h" // IFlareRender

// Render-facing data of the lens-flare effect (architecture step 2b.3d).
// CLensFlareDescriptor / CLensFlare (engine) derive from these.
struct LensFlareDescData
{
    struct SFlare
    {
        float fOpacity;
        float fRadius;
        float fPosition;
        shared_str texture;
        shared_str shader;
        FactoryPtr<IFlareRender> m_pRender;
        SFlare() { fOpacity = fRadius = fPosition = 0; }
    };
    struct SSource : public SFlare
    {
        bool ignore_color;
    };
    using FlareVec = xr_vector<SFlare>;
    FlareVec m_Flares;

    enum
    {
        flFlare = (1 << 0),
        flSource = (1 << 1),
        flGradient = (1 << 2)
    };
    Flags32 m_Flags{};
    SSource m_Source;
    SFlare m_Gradient;
    float m_StateBlendUpSpeed;
    float m_StateBlendDnSpeed;
};

struct LensFlareData
{
    float fBlend;
    Fvector vecLight;
    Fvector vecX, vecY, vecDir, vecAxis, vecCenter;
    Fcolor LightColor;
    float fGradientValue;
    LensFlareDescData* m_Current;
    float m_StateBlend;
};
