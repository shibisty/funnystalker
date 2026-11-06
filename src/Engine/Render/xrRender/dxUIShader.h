#pragma once

#include "Engine/xrEngine/api/render/UIShader.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxUIShader : public IUIShader, public renderer_rebuildable
{
    friend class dxUIRender;
    friend class dxDebugRender;
    friend class dxWallMarkArray;
    friend class CRender;

public:
    virtual void Copy(IUIShader& _in);
    virtual void create(LPCSTR sh, LPCSTR tex = nullptr);
    virtual bool inited() { return hShader; }
    virtual void destroy();

    void renderer_release() override;
    void renderer_rebuild() override;
    // net855: в опись при выходе - только с живым шейдером
    const char* renderer_name() const override
    {
        return hShader ? (m_texture_name.size() ? m_texture_name.c_str() : "(ui shader without texture name)") : nullptr;
    }

    bool operator==(const IUIShader& other) const override;

    CTexture* GetBaseTexture() const;
    bool GetBaseTextureResolution(Fvector2& res) override;
    xrImTextureData GetImGuiTextureId() override;

private:
    ref_shader hShader;
    shared_str baseTexture{ "s_base" };

    // Имена, по которым шейдер создавался: пережить смену рендера может только
    // имя, сам ref_shader принадлежит умершему ресурсному менеджеру.
    shared_str m_shader_name;
    shared_str m_texture_name;
};
} // namespace xray::render::RENDER_NAMESPACE
