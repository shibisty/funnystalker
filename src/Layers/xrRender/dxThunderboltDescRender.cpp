#include "stdafx.h"
#include "dxThunderboltDescRender.h"

namespace xray::render::RENDER_NAMESPACE
{
void dxThunderboltDescRender::Copy(IThunderboltDescRender& _in) { *this = *((dxThunderboltDescRender*)&_in); }
void dxThunderboltDescRender::CreateModel(LPCSTR m_name)
{
    m_model_name = m_name;

    IReader* F = nullptr;
    F = FS.r_open("$game_meshes$", m_name);
    R_ASSERT2(F, "Empty 'lightning_model'.");
    l_model = RImplementation.model_CreateDM(F);
    FS.r_close(F);
}

void dxThunderboltDescRender::DestroyModel() { RImplementation.model_Delete(l_model); }

void dxThunderboltDescRender::renderer_release()
{
    if (l_model)
        RImplementation.model_Delete(l_model);
    l_model = nullptr;
}

void dxThunderboltDescRender::renderer_rebuild()
{
    if (m_model_name.size())
        CreateModel(m_model_name.c_str());
}
} // namespace xray::render::RENDER_NAMESPACE
