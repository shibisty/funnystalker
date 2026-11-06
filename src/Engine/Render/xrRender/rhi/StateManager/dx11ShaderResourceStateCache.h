#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class dx11ShaderResourceStateCache
{
public:
    dx11ShaderResourceStateCache();

    void ResetDeviceState();

    void Apply(u32 context_id);

    void SetPSResource(u32 uiSlot, rhi::SRV* pRes);
    void SetGSResource(u32 uiSlot, rhi::SRV* pRes);
    void SetVSResource(u32 uiSlot, rhi::SRV* pRes);
    void SetDSResource(u32 uiSlot, rhi::SRV* pRes);
    void SetHSResource(u32 uiSlot, rhi::SRV* pRes);
    void SetCSResource(u32 uiSlot, rhi::SRV* pRes);

private:
    rhi::SRV* m_PSViews[CTexture::mtMaxPixelShaderTextures];
    rhi::SRV* m_GSViews[CTexture::mtMaxGeometryShaderTextures];
    rhi::SRV* m_VSViews[CTexture::mtMaxVertexShaderTextures];
    rhi::SRV* m_HSViews[CTexture::mtMaxHullShaderTextures];
    rhi::SRV* m_DSViews[CTexture::mtMaxDomainShaderTextures];
    rhi::SRV* m_CSViews[CTexture::mtMaxComputeShaderTextures];

    u32 m_uiMinPSView;
    u32 m_uiMaxPSView;

    u32 m_uiMinGSView;
    u32 m_uiMaxGSView;

    u32 m_uiMinVSView;
    u32 m_uiMaxVSView;

    u32 m_uiMinHSView;
    u32 m_uiMaxHSView;

    u32 m_uiMinDSView;
    u32 m_uiMaxDSView;

    u32 m_uiMinCSView;
    u32 m_uiMaxCSView;

    bool m_bUpdatePSViews;
    bool m_bUpdateGSViews;
    bool m_bUpdateVSViews;
    bool m_bUpdateHSViews;
    bool m_bUpdateDSViews;
    bool m_bUpdateCSViews;
};
} // namespace xray::render::RENDER_NAMESPACE
