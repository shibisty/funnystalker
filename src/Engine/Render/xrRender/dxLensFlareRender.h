#pragma once

#include "Engine/xrEngine/api/render/LensFlareRender.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
// Солнечный блик и градиент рисуются НА УЛИЦЕ КАЖДЫЙ КАДР - в отличие от дождя
// и молний, которым нужна погода. Поэтому именно они и дают ту самую грань над
// небом и полупрозрачные полотнища на улице, которых нет в помещении.
class dxFlareRender : public IFlareRender, public renderer_rebuildable
{
public:
    virtual void Copy(IFlareRender& _in);

    virtual void CreateShader(LPCSTR sh_name, LPCSTR tex_name);
    virtual void DestroyShader();

    void renderer_release() override;
    void renderer_rebuild() override;

    // private:
public:
    ref_shader hShader;

private:
    // Пережить своп может только имя - см. dxUIShader.
    shared_str m_shader_name;
    shared_str m_texture_name;
};

class dxLensFlareRender : public ILensFlareRender, public renderer_rebuildable
{
public:
    virtual void Copy(ILensFlareRender& _in);

    virtual void Render(LensFlareData& owner, BOOL bSun, BOOL bFlares, BOOL bGradient);

    virtual void OnDeviceCreate();
    virtual void OnDeviceDestroy();

    void renderer_release() override;
    void renderer_rebuild() override;

private:
    ref_geom hGeom;
};
} // namespace xray::render::RENDER_NAMESPACE
