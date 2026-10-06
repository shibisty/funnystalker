#include "stdafx.h"
#include "dxThunderboltRender.h"

#include "Include/xrEngine/ThunderboltData.h"
#include "dxThunderboltDescRender.h"
#include "dxLensFlareRender.h"
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_passes.h" // net585: молния - только под облаками DG
#endif

namespace xray::render::RENDER_NAMESPACE
{
dxThunderboltRender::dxThunderboltRender() { create_resources(); }

void dxThunderboltRender::create_resources()
{
    // geom
    hGeom_model.create(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, RImplementation.Vertex.Buffer(), RImplementation.Index.Buffer());
    hGeom_gradient.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
}

dxThunderboltRender::~dxThunderboltRender()
{
    hGeom_model.destroy();
    hGeom_gradient.destroy();
}

void dxThunderboltRender::renderer_release()
{
    hGeom_model.destroy();
    hGeom_gradient.destroy();
}

void dxThunderboltRender::renderer_rebuild() { create_resources(); }

void dxThunderboltRender::Copy(IThunderboltRender& _in) { *this = *(dxThunderboltRender*)&_in; }
void dxThunderboltRender::Render(ThunderboltData& owner)
{
    VERIFY(owner.current);

#ifdef XR_RENDER_DG
    // net585: облака DG есть, а над точкой удара ясно (пропускание > 0,85) - разряд не рисуем: молния из ясного неба
    if (g_dg_clouds[0] > 0.f)
    {
        const float t = dg::cloud_shadow_at(owner.lightning_center.x, owner.lightning_center.z);
        if (t > 0.85f)
            return;
    }
    // net575: молния этого кадра - облакам DG (вспышка внутри облака над точкой удара); только сборка DG (R4 и GL
    // этих переменных не имеют)
    g_dg_bolt[0] = owner.lightning_center.x;
    g_dg_bolt[1] = owner.lightning_center.y;
    g_dg_bolt[2] = owner.lightning_center.z;
    g_dg_bolt[3] = owner.lightning_phase;
    g_dg_bolt[4] = float(RHost().Frame().dwFrame & 0xFFFFFF);
#endif

    // lightning model
    float dv = owner.lightning_phase * 0.5f;
    dv = (owner.lightning_phase > 0.5f) ? Random.randI(2) * 0.5f : dv;

    RCache.set_CullMode(CULL_NONE);
    u32 v_offset, i_offset;

    dxThunderboltDescRender* pThRen = (dxThunderboltDescRender*)&*owner.current->m_pRender;

    u32 vCount_Lock = pThRen->l_model->number_vertices;
    u32 iCount_Lock = pThRen->l_model->number_indices;
    IRender_DetailModel::fvfVertexOut* v_ptr =
        (IRender_DetailModel::fvfVertexOut*)RImplementation.Vertex.Lock(vCount_Lock, hGeom_model->vb_stride, v_offset);
    u16* i_ptr = RImplementation.Index.Lock(iCount_Lock, i_offset);
    // XForm verts
    pThRen->l_model->transfer(owner.current_xform, v_ptr, 0xffffffff, i_ptr, 0, 0.f, dv);
    // Flush if needed
    RImplementation.Vertex.Unlock(vCount_Lock, hGeom_model->vb_stride);
    RImplementation.Index.Unlock(iCount_Lock);
    RCache.set_xform_world(Fidentity);
    RCache.set_Shader(pThRen->l_model->shader);
    RCache.set_Geometry(hGeom_model);
    RCache.Render(D3DPT_TRIANGLELIST, v_offset, 0, vCount_Lock, i_offset, iCount_Lock / 3);
    RCache.set_CullMode(CULL_CCW);

    // gradient
    Fvector vecSx, vecSy;
    u32 VS_Offset;
    FVF::LIT* pv = (FVF::LIT*)RImplementation.Vertex.Lock(8, hGeom_gradient.stride(), VS_Offset);
    // top
    {
        u32 c_val = iFloor(owner.current->m_GradientTop->fOpacity * owner.lightning_phase * 255.f);
        u32 c = color_rgba(c_val, c_val, c_val, c_val);
        vecSx.mul(RHost().View().vCameraRight, owner.current->m_GradientTop->fRadius.x * owner.lightning_size);
        vecSy.mul(RHost().View().vCameraTop, -owner.current->m_GradientTop->fRadius.y * owner.lightning_size);
        pv->set(owner.current_xform.c.x + vecSx.x - vecSy.x, owner.current_xform.c.y + vecSx.y - vecSy.y,
            owner.current_xform.c.z + vecSx.z - vecSy.z, c, 0, 0);
        pv++;
        pv->set(owner.current_xform.c.x + vecSx.x + vecSy.x, owner.current_xform.c.y + vecSx.y + vecSy.y,
            owner.current_xform.c.z + vecSx.z + vecSy.z, c, 0, 1);
        pv++;
        pv->set(owner.current_xform.c.x - vecSx.x - vecSy.x, owner.current_xform.c.y - vecSx.y - vecSy.y,
            owner.current_xform.c.z - vecSx.z - vecSy.z, c, 1, 0);
        pv++;
        pv->set(owner.current_xform.c.x - vecSx.x + vecSy.x, owner.current_xform.c.y - vecSx.y + vecSy.y,
            owner.current_xform.c.z - vecSx.z + vecSy.z, c, 1, 1);
        pv++;
    }
    // center
    {
        u32 c_val = iFloor(owner.current->m_GradientTop->fOpacity * owner.lightning_phase * 255.f);
        u32 c = color_rgba(c_val, c_val, c_val, c_val);
        vecSx.mul(RHost().View().vCameraRight, owner.current->m_GradientCenter->fRadius.x * owner.lightning_size);
        vecSy.mul(RHost().View().vCameraTop, -owner.current->m_GradientCenter->fRadius.y * owner.lightning_size);
        pv->set(owner.lightning_center.x + vecSx.x - vecSy.x, owner.lightning_center.y + vecSx.y - vecSy.y,
            owner.lightning_center.z + vecSx.z - vecSy.z, c, 0, 0);
        pv++;
        pv->set(owner.lightning_center.x + vecSx.x + vecSy.x, owner.lightning_center.y + vecSx.y + vecSy.y,
            owner.lightning_center.z + vecSx.z + vecSy.z, c, 0, 1);
        pv++;
        pv->set(owner.lightning_center.x - vecSx.x - vecSy.x, owner.lightning_center.y - vecSx.y - vecSy.y,
            owner.lightning_center.z - vecSx.z - vecSy.z, c, 1, 0);
        pv++;
        pv->set(owner.lightning_center.x - vecSx.x + vecSy.x, owner.lightning_center.y - vecSx.y + vecSy.y,
            owner.lightning_center.z - vecSx.z + vecSy.z, c, 1, 1);
        pv++;
    }
    RImplementation.Vertex.Unlock(8, hGeom_gradient.stride());
    RCache.set_xform_world(Fidentity);
    RCache.set_Geometry(hGeom_gradient);
    RCache.set_Shader(((dxFlareRender*)&*owner.current->m_GradientTop->m_pFlare)->hShader);
#if defined(USE_DX11) // XXX: check if it's needed on OGL
    //	Hack. Since lightning gradient uses sun shader override z write settings manually
    RCache.set_Z(TRUE);
    RCache.set_ZFunc(D3DCMP_LESSEQUAL);
#endif
    RCache.Render(D3DPT_TRIANGLELIST, VS_Offset, 0, 4, 0, 2);

    RCache.set_Shader(((dxFlareRender*)&*owner.current->m_GradientCenter->m_pFlare)->hShader);
#if defined(USE_DX11) // XXX: check if it's needed on OGL
    //	Hack. Since lightning gradient uses sun shader override z write settings manually
    RCache.set_Z(TRUE);
    RCache.set_ZFunc(D3DCMP_LESSEQUAL);
#endif
    RCache.Render(D3DPT_TRIANGLELIST, VS_Offset + 4, 0, 4, 0, 2);
}
} // namespace xray::render::RENDER_NAMESPACE
