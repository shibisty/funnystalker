#pragma once

#include "Engine/xrEngine/api/render/WallMarkArray.h"
#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxWallMarkArray : public IWallMarkArray, public renderer_rebuildable
{
public:
    virtual ~dxWallMarkArray();
    virtual void Copy(IWallMarkArray& _in);

    virtual void AppendMark(LPCSTR s_textures);
    virtual void clear();
    virtual bool empty();
    virtual wm_shader GenerateWallmark();

    ref_shader* dxGenerateWallmark();

    void renderer_release() override;
    void renderer_rebuild() override;

private:
    using ShaderVec = xr_vector<ref_shader>;

    ShaderVec m_CollideMarks;

    // Списки текстур, из которых собраны следы: единственное, что переживает
    // смену рендера.
    xr_vector<shared_str> m_MarkNames;
};
} // namespace xray::render::RENDER_NAMESPACE
