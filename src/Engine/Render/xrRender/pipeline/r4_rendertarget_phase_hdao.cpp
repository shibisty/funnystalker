#include "stdafx.h"
#include "Engine/Render/xrRender/rhi/dx11BindTable.h" // net824

namespace xray::render::RENDER_NAMESPACE
{
static unsigned int g_uGroupTexelDimension = 56;
static unsigned int g_uGroupTexelOverlap = 12;
static unsigned int g_uGroupTexelDimensionAfterOverlap = g_uGroupTexelDimension - 2 * g_uGroupTexelOverlap;

void CRenderTarget::phase_hdao()
{
    if (ps_r_ssao > 0)
    {
        SPass& P = *s_hdao_cs->E[0]->passes[0];
        RCache.set_States(P.state);
        RCache.set_CS(P.cs);
        RCache.set_Constants(P.constants);
        RCache.set_Textures(P.T);

        RCache.set_RT(nullptr, 0);
        RCache.set_RT(nullptr, 1);
        RCache.set_RT(nullptr, 2);
        RCache.set_RT(nullptr, 3);

        // set the cs shader output
        u32 UAVInitialCounts = 1;
        rhi::UAV* uav[1] = {0};
        rhi::SRV* srv[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        // ID3D11ShaderResourceView* new_srv[2]={rt_ssao_temp1->pTexture->m_pSRView,rt_ssao_temp2->pTexture->m_pSRView};
        // HW.pContext->CSSetShaderResources( 0, 2, new_srv );
        // net824: через таблицу привязок (DG: SRB вычислений берёт UAV оттуда, Dispatch - контекстом Diligent)
        bind_set_cs_uav(RCache.context_id, HW.get_context(RCache.context_id), 0, 1, &rt_ssao_temp->pUAView, &UAVInitialCounts);

        int iGroupsX = (int)ceil((float)dwWidth[RCache.context_id] / (float)g_uGroupTexelDimensionAfterOverlap);
        int iGroupsY = (int)ceil((float)dwHeight[RCache.context_id] / (float)g_uGroupTexelDimensionAfterOverlap);
        RCache.Compute(iGroupsX, iGroupsY, 1);

        bind_set_cs_uav(RCache.context_id, HW.get_context(RCache.context_id), 0, 1, uav, &UAVInitialCounts);
        bind_set_cs_srv(RCache.context_id, HW.get_context(RCache.context_id), 0, 16, srv);
    }
}
} // namespace xray::render::RENDER_NAMESPACE
