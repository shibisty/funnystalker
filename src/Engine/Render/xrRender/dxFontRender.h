#pragma once

#include "Engine/xrEngine/api/render/FontRender.h"

#include "Engine/xrEngine/api/engine/GameFontData.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxFontRender : public IFontRender, public renderer_rebuildable
{
public:
    dxFontRender() = default;
    ~dxFontRender() override;

    void Initialize(cpcstr cShader, cpcstr cTexture) override;
    void OnRender(IGameFont& font, GameFontData& data) override;

    void renderer_release() override;
    void renderer_rebuild() override;

private:
    inline void ImprintChar(Fvector l, const GameFontData& data, FVF::TL*& v, float& X, float Y2, u32 clr2, float Y, u32 clr, xr_wide_char* wsStr, int j);

private:
    ref_shader pShader;
    ref_geom pGeom;

    shared_str m_shader_name;
    shared_str m_texture_name;
};
} // namespace xray::render::RENDER_NAMESPACE
