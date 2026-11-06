#include "stdafx.h"
#include "xr_effgamma.h"
#include "Engine/Render/xrRender/dg/dg_diligent.h" // net861: гамма выхода

namespace xray::render::RENDER_NAMESPACE
{
IC u16 clr2gamma(float c)
{
    int C = iFloor(c);
    clamp(C, 0, 65535);
    return u16(C);
}

void CGammaControl::GenLUT(u16* r, u16* g, u16* b, u16 count) const
{
    const float og = 1.f / (fGamma + EPS);
    const float B = fBrightness / 2.f;
    const float C = fContrast / 2.f;
    for (u16 i = 0; i < count; i++)
    {
        //	const	float	c	= 65535.f*(powf(float(i)/255, og) + fBrightness);
        const float c = (C + .5f) * powf(float(i) / 255.f, og) * 65535.f + (B - 0.5f) * 32768.f - C * 32768.f + 16384.f;
        r[i] = clr2gamma(c * cBalance.r);
        g[i] = clr2gamma(c * cBalance.g);
        b[i] = clr2gamma(c * cBalance.b);
    }
}


void CGammaControl::Update() const
{
    // net861 (G.3 e): гамма выхода - у бэкенда (цепочка DXGI там); кривая - та же, что у DXGI-версии GenLUT
    if (HW.pDevice)
    {
        const float og = 1.f / (fGamma + EPS);
        const float B = fBrightness / 2.f;
        const float C = fContrast / 2.f;
        const auto curve = [&](float x, float* rgb) {
            const float c = (C + .5f) * powf(x, og) + (B - 0.5f) * 0.5f - C * 0.5f + 0.25f;
            rgb[0] = c * cBalance.r;
            rgb[1] = c * cBalance.g;
            rgb[2] = c * cBalance.b;
        };
        if (xray::render::dg::set_output_gamma(curve))
            return;
    }
    u16 red[256], green[256], blue[256];
    GenLUT(red, green, blue, 256);
    SDL_SetWindowGammaRamp(RHost().Window(), red, green, blue);
}
} // namespace xray::render::RENDER_NAMESPACE
