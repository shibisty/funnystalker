#pragma once

#include "Engine/xrEngine/api/render/RainRender.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
// Дождь держит НЕ ТОЛЬКО шейдер: hGeom_* создаются поверх динамических буферов
// самого рендера (RImplementation.Vertex.Buffer(), QuadIB, Index.Buffer()).
// После свопа буферов уже нет, а описание геометрии на них ссылается - рисование
// уходит по мёртвым вершинам и даёт на экране огромные полупрозрачные полотнища.
// Отсюда наследование renderer_rebuildable: отпустить до сноса, собрать заново
// после подъёма.
class dxRainRender : public IRainRender, public renderer_rebuildable
{
public:
    dxRainRender();
    virtual ~dxRainRender();
    virtual void Copy(IRainRender& _in);

    virtual void Render(IRainSim& owner);

    virtual const Fsphere& GetDropBounds() const;

    void renderer_release() override;
    void renderer_rebuild() override;

private:
    void create_resources();
    void destroy_resources();

    // Visualization	(rain)
    ref_shader SH_Rain;
    ref_geom hGeom_Rain;

    // Visualization	(drops)
    IRender_DetailModel* DM_Drop{ nullptr };
    ref_geom hGeom_Drops;
};
} // namespace xray::render::RENDER_NAMESPACE
