#pragma once

#include "Engine/xrEngine/api/render/ThunderboltRender.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
// См. dxRainRender: описания геометрии построены поверх динамических буферов
// рендера и свопа не переживают.
class dxThunderboltRender : public IThunderboltRender, public renderer_rebuildable
{
public:
    dxThunderboltRender();
    virtual ~dxThunderboltRender();

    virtual void Copy(IThunderboltRender& _in);

    virtual void Render(ThunderboltData& owner);

    void renderer_release() override;
    void renderer_rebuild() override;

private:
    void create_resources();

    ref_geom hGeom_model;
    ref_geom hGeom_gradient;
};
} // namespace xray::render::RENDER_NAMESPACE
