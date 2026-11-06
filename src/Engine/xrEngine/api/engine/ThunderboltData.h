#pragma once

#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/ThunderboltDescRender.h"
#include "Engine/xrEngine/api/render/LensFlareRender.h" // IFlareRender

// Render-facing data of the thunderbolt effect (architecture step 2b.3d).
// SThunderboltDesc / CEffect_Thunderbolt (engine) derive from these; the
// renderer draws from them and never sees the engine classes.
struct ThunderboltDescData
{
    FactoryPtr<IThunderboltDescRender> m_pRender;

    struct SFlare
    {
        float fOpacity{};
        Fvector2 fRadius{};
        shared_str shader;
        shared_str texture;
        FactoryPtr<IFlareRender> m_pFlare;
        SFlare() = default;
        SFlare(float opacity, Fvector2 radius, pcstr sh, pcstr tex)
            : fOpacity(opacity), fRadius(radius), shader(sh), texture(tex)
        {
            m_pFlare->CreateShader(shader.c_str(), texture.c_str());
        }
        ~SFlare()
        {
            m_pFlare->DestroyShader();
        }
    };
    SFlare* m_GradientTop;
    SFlare* m_GradientCenter;
};

struct ThunderboltData
{
    ThunderboltDescData* current;
    Fmatrix current_xform;
    Fvector lightning_center;
    float lightning_size;
    float lightning_phase;
};
