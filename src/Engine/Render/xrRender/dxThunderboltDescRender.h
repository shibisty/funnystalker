#pragma once

#include "Engine/xrEngine/api/render/ThunderboltDescRender.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
class IRender_DetailModel;

class dxThunderboltDescRender : public IThunderboltDescRender, public renderer_rebuildable
{
public:
    virtual void Copy(IThunderboltDescRender& _in);

    virtual void CreateModel(LPCSTR m_name);
    virtual void DestroyModel();

    void renderer_release() override;
    void renderer_rebuild() override;

    // private:
public:
    IRender_DetailModel* l_model;

private:
    // Модель молнии лежит в пуле рендера; переживает своп только имя файла.
    shared_str m_model_name;
};
} // namespace xray::render::RENDER_NAMESPACE
