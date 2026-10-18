#include "stdafx.h"
#include "dx11StateManager.h"
#include "Layers/xrRenderDX11/dx11StateUtils.h"
#include "dx11StateCache.h"
#include "Layers/xrRenderDX11/dx11StateDesc.h" // net832

namespace xray::render::RENDER_NAMESPACE
{
//  DX11: TODO: Implement alpha referense control

dx11StateManager::dx11StateManager(CBackend& cmd_list_in)
    : cmd_list(cmd_list_in)
{
    //  If dx11StateManager would ever own any object
    //  implement correct state manager
    Reset();
}

dx11StateManager::~dx11StateManager()
{
    //  Don't own any object so no release is needed
}

//  Set all states to default
void dx11StateManager::Reset()
{
    UnmapConstants();

    m_pRState = 0;
    m_pDepthStencilState = 0;
    m_pBlendState = 0;

    m_uiStencilRef = 0;
    m_uiAlphaRef = 0;

    m_bRSNeedApply = true;
    m_bDSSNeedApply = true;
    m_bBSNeedApply = true;

    m_bRSChanged = false;
    m_bDSSChanged = false;
    m_bBSChanged = false;

    m_bRDInvalid = false;
    m_bDSDInvalid = false;
    m_bBDInvalid = false;

    dx11StateUtils::ResetDescription(m_RDesc);
    dx11StateUtils::ResetDescription(m_DSDesc);
    dx11StateUtils::ResetDescription(m_BDesc);

    m_bOverrideScissoring = false;
    m_bOverrideScissoringValue = FALSE;
    m_bOverrideFillMode = false;
    m_uiOverrideFillModeValue = D3DFILL_SOLID;
    m_uiSampleMask = 0xffffffff;
}

void dx11StateManager::UnmapConstants() { m_cAlphaRef = 0; }
void dx11StateManager::SetRasterizerState(rhi::RasterizerState* pRState)
{
    m_bRSChanged = false;
    m_bRDInvalid = true;

    if (pRState != m_pRState)
    {
        m_pRState = pRState;
        m_bRSNeedApply = true;
    }

    if (m_bOverrideScissoring)
        EnableScissoring(m_bOverrideScissoringValue);

    // Same reason as scissoring above: a shader element that brings its own
    // rasterizer state would otherwise put the fill mode back to solid.
    if (m_bOverrideFillMode)
        SetFillMode(m_uiOverrideFillModeValue);
}

void dx11StateManager::SetDepthStencilState(rhi::DepthStencilState* pDSState)
{
    m_bDSSChanged = false;
    m_bDSDInvalid = true;

    if (pDSState != m_pDepthStencilState)
    {
        m_pDepthStencilState = pDSState;
        m_bDSSNeedApply = true;
    }
}

void dx11StateManager::SetBlendState(rhi::BlendState* pBlendState)
{
    m_bBSChanged = false;
    m_bBDInvalid = true;

    if (pBlendState != m_pBlendState)
    {
        m_pBlendState = pBlendState;
        m_bBSNeedApply = true;
    }
}

void dx11StateManager::SetStencilRef(u32 uiStencilRef)
{
    if (m_uiStencilRef != uiStencilRef)
    {
        m_uiStencilRef = uiStencilRef;
        m_bDSSNeedApply = true;
    }
}

void dx11StateManager::SetAlphaRef(u32 uiAlphaRef)
{
    if (m_uiAlphaRef != uiAlphaRef)
    {
        m_uiAlphaRef = uiAlphaRef;
        if (m_cAlphaRef)
            cmd_list.set_c(m_cAlphaRef, (float)m_uiAlphaRef / 255.0f);
    }
}

void dx11StateManager::BindAlphaRef(R_constant* C)
{
    m_cAlphaRef = C;
    if (m_cAlphaRef)
        cmd_list.set_c(m_cAlphaRef, (float)m_uiAlphaRef / 255.0f);
}

void dx11StateManager::ValidateRDesc()
{
    if (m_bRDInvalid)
    {
        state_desc_of(m_pRState, m_RDesc); // net832

        m_bRDInvalid = false;
    }
}

void dx11StateManager::ValidateDSDesc()
{
    if (m_bDSDInvalid)
    {
        state_desc_of(m_pDepthStencilState, m_DSDesc); // net832

        m_bDSDInvalid = false;
    }
}

void dx11StateManager::ValidateBDesc()
{
    if (m_bBDInvalid)
    {
        state_desc_of(m_pBlendState, m_BDesc); // net832

        m_bBDInvalid = false;
    }
}

//  Sends states to DX11 runtime, creates new state objects if necessary
void dx11StateManager::Apply()
{
    auto* d3d_context = HW.get_context(cmd_list.context_id);
#ifdef XR_RENDER_DG
    (void)d3d_context; // net843: состояния - объекты движка, ставит только PSO Diligent
#endif

    //  Apply rasterizer state
    if (m_bRSNeedApply || m_bRSChanged)
    {
        if (m_bRSChanged)
        {
            m_pRState = RSManager.GetState(m_RDesc);
            m_bRSChanged = false;
        }

#ifdef XR_RENDER_DG
        m_bNativeDirty = true; // net837
#else
        d3d_context->RSSetState(m_pRState);
#endif
        m_bRSNeedApply = false;
    }

    //  Apply depth stencil state
    if (m_bDSSNeedApply || m_bDSSChanged)
    {
        if (m_bDSSChanged)
        {
            m_pDepthStencilState = DSSManager.GetState(m_DSDesc);
            m_bDSSChanged = false;
        }

#ifdef XR_RENDER_DG
        m_bNativeDirty = true; // net837
#else
        d3d_context->OMSetDepthStencilState(m_pDepthStencilState, m_uiStencilRef);
#endif
        m_bDSSNeedApply = false;
    }

    //  Apply blend state
    if (m_bBSNeedApply || m_bBSChanged)
    {
        if (m_bBSChanged)
        {
            m_pBlendState = BSManager.GetState(m_BDesc);
            m_bBSChanged = false;
        }

        static const float BlendFactor[4] = {0.000f, 0.000f, 0.000f, 0.000f};

#ifdef XR_RENDER_DG
        (void)BlendFactor;
        m_bNativeDirty = true; // net837
#else
        d3d_context->OMSetBlendState(m_pBlendState, BlendFactor, m_uiSampleMask);
#endif
        m_bBSNeedApply = false;
    }
}

// net837: родной контекст - состояниями движка (перед родным вызовом рисования при r_pso_draw 7)
void dx11StateManager::FlushNativeIfDirty()
{
    if (!m_bNativeDirty)
        return;
    m_bNativeDirty = false;
#ifndef XR_RENDER_DG // net843: в модуле DG родных объектов состояний нет - родной вызов рисования без них
    auto* d3d_context = HW.get_context(cmd_list.context_id);
    static const float BlendFactor[4] = {0.000f, 0.000f, 0.000f, 0.000f};
    d3d_context->RSSetState(m_pRState);
    d3d_context->OMSetDepthStencilState(m_pDepthStencilState, m_uiStencilRef);
    d3d_context->OMSetBlendState(m_pBlendState, BlendFactor, m_uiSampleMask);
#endif
}

void dx11StateManager::SetStencil(u32 Enable, u32 Func, u32 Ref, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail)
{
    ValidateDSDesc();

    // Simple filter
    // if (stencil_enable       != _enable)     { stencil_enable=_enable;       CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILENABLE,     _enable             )); }
    BOOL BEnable = (BOOL)Enable;
    if (m_DSDesc.StencilEnable != BEnable)
    {
        m_bDSSChanged = true;
        m_DSDesc.StencilEnable = BEnable;
    }

    if (!m_DSDesc.StencilEnable)
        return;

    // if (stencil_func != _func)       { stencil_func=_func;           CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILFUNC,
    // _func                )); }
    D3D_COMPARISON_FUNC SFunc = dx11StateUtils::ConvertCmpFunction(D3DCMPFUNC(Func));

    if ((m_DSDesc.FrontFace.StencilFunc != SFunc) || (m_DSDesc.BackFace.StencilFunc != SFunc))
    {
        m_bDSSChanged = true;
        m_DSDesc.FrontFace.StencilFunc = SFunc;
        m_DSDesc.BackFace.StencilFunc = SFunc;
    }

    // if (stencil_ref          != _ref)        { stencil_ref=_ref;             CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_STENCILREF,
    // _ref
    // )); }
    SetStencilRef(Ref);

    // if (stencil_mask     != _mask)       { stencil_mask=_mask;           CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILMASK,
    // _mask                )); }
    u8 SMask = (u8)Mask;
    if (m_DSDesc.StencilReadMask != SMask)
    {
        m_bDSSChanged = true;
        m_DSDesc.StencilReadMask = SMask;
    }

    // if (stencil_writemask    != _writemask)  { stencil_writemask=_writemask; CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILWRITEMASK,  _writemask          )); }
    SMask = (u8)WriteMask;
    if (m_DSDesc.StencilWriteMask != SMask)
    {
        m_bDSSChanged = true;
        m_DSDesc.StencilWriteMask = SMask;
    }

    // if (stencil_fail     != _fail)       { stencil_fail=_fail;           CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILFAIL,
    // _fail                )); }
    D3D_STENCIL_OP SOp = dx11StateUtils::ConvertStencilOp(D3DSTENCILOP(Fail));
    if ((m_DSDesc.FrontFace.StencilFailOp != SOp) || (m_DSDesc.BackFace.StencilFailOp != SOp))
    {
        m_bDSSChanged = true;
        m_DSDesc.FrontFace.StencilFailOp = SOp;
        m_DSDesc.BackFace.StencilFailOp = SOp;
    }

    // if (stencil_pass     != _pass)       { stencil_pass=_pass;           CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILPASS,
    // _pass                )); }
    SOp = dx11StateUtils::ConvertStencilOp(D3DSTENCILOP(Pass));
    if ((m_DSDesc.FrontFace.StencilPassOp != SOp) || (m_DSDesc.BackFace.StencilPassOp != SOp))
    {
        m_bDSSChanged = true;
        m_DSDesc.FrontFace.StencilPassOp = SOp;
        m_DSDesc.BackFace.StencilPassOp = SOp;
    }

    // if (stencil_zfail        != _zfail)      { stencil_zfail=_zfail;         CHK_DX(HW.pDevice->SetRenderState   (
    // D3DRS_STENCILZFAIL,
    // _zfail               )); }
    SOp = dx11StateUtils::ConvertStencilOp(D3DSTENCILOP(ZFail));
    if ((m_DSDesc.FrontFace.StencilDepthFailOp != SOp) || (m_DSDesc.BackFace.StencilDepthFailOp != SOp))
    {
        m_bDSSChanged = true;
        m_DSDesc.FrontFace.StencilDepthFailOp = SOp;
        m_DSDesc.BackFace.StencilDepthFailOp = SOp;
    }
}

void dx11StateManager::SetDepthFunc(u32 Func)
{
    ValidateDSDesc();

    // if (z_func!=_func)
    //{
    //  z_func = _func;
    //  CHK_DX(HW.pDevice->SetRenderState( D3DRS_ZFUNC, _func));
    //}

    D3D_COMPARISON_FUNC DFunc = dx11StateUtils::ConvertCmpFunction(D3DCMPFUNC(Func));
    if (m_DSDesc.DepthFunc != DFunc)
    {
        m_bDSSChanged = true;
        m_DSDesc.DepthFunc = DFunc;
    }
}

void dx11StateManager::SetDepthEnable(u32 Enable)
{
    ValidateDSDesc();

    // if (z_enable != _enable)
    //{
    //  z_enable=_enable;
    //  CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_ZENABLE, _enable ));
    //}

    BOOL BEnable = (BOOL)Enable;
    if (m_DSDesc.DepthEnable != BEnable)
    {
        m_bDSSChanged = true;
        m_DSDesc.DepthEnable = BEnable;
    }
}

void dx11StateManager::SetColorWriteEnable(u32 WriteMask)
{
    ValidateBDesc();

    // if (colorwrite_mask      != _mask)       {
    //  colorwrite_mask=_mask;
    //  CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_COLORWRITEENABLE,   _mask   ));
    //  CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_COLORWRITEENABLE1,  _mask   ));
    //  CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_COLORWRITEENABLE2,  _mask   ));
    //  CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_COLORWRITEENABLE3,  _mask   ));
    //}

    u8 WMask = (u8)WriteMask;

    bool bNeedUpdate = false;
    for (int i = 0; i < 4; ++i)
    {
#ifdef USE_DX11
        if (m_BDesc.RenderTarget[i].RenderTargetWriteMask != WMask)
#else
        if (m_BDesc.RenderTargetWriteMask[i] != WMask)
#endif
            bNeedUpdate = true;
    }

    if (bNeedUpdate)
    {
        m_bBSChanged = true;
        for (int i = 0; i < 4; ++i)
#ifdef USE_DX11
            m_BDesc.RenderTarget[i].RenderTargetWriteMask = WMask;
#else
            m_BDesc.RenderTargetWriteMask[i] = WMask;
#endif
    }
}

void dx11StateManager::SetSampleMask(u32 SampleMask)
{
    if (m_uiSampleMask != SampleMask)
    {
        m_uiSampleMask = SampleMask;
        m_bBSNeedApply = true;
    }
}

void dx11StateManager::SetCullMode(u32 Mode)
{
    ValidateRDesc();
    // if (cull_mode        != _mode)       { cull_mode = _mode;            CHK_DX(HW.pDevice->SetRenderState   ( D3DRS_CULLMODE,
    // _mode
    // )); }

    D3D_CULL_MODE CMode = dx11StateUtils::ConvertCullMode((D3DCULL)Mode);
    if (m_RDesc.CullMode != CMode)
    {
        m_bRSChanged = true;
        m_RDesc.CullMode = CMode;
    }
}

void dx11StateManager::SetFillMode(u32 Mode)
{
    ValidateRDesc();

    D3D_FILL_MODE CMode = dx11StateUtils::ConvertFillMode((D3DFILLMODE)Mode);
    if (m_RDesc.FillMode != CMode)
    {
        m_bRSChanged = true;
        m_RDesc.FillMode = CMode;
    }
}

void dx11StateManager::SetMultisample(u32 Enable)
{
    ValidateRDesc();

    if (m_RDesc.MultisampleEnable != BOOL(Enable))
    {
        m_bRSChanged = true;
        m_RDesc.MultisampleEnable = BOOL(Enable);
    }
}

void dx11StateManager::EnableScissoring(BOOL bEnable)
{
    ValidateRDesc();

    if (m_RDesc.ScissorEnable != bEnable)
    {
        m_bRSChanged = true;
        m_RDesc.ScissorEnable = bEnable;
    }
}

void dx11StateManager::OverrideScissoring(bool bOverride, BOOL bValue)
{
    m_bOverrideScissoring = bOverride;
    m_bOverrideScissoringValue = bValue;

    if (m_bOverrideScissoring)
        EnableScissoring(m_bOverrideScissoringValue);
    else
    {
        if (m_bRSChanged)
        {
            D3D_RASTERIZER_DESC tmpDesc;

            state_desc_of(m_pRState, tmpDesc); // net832

            m_RDesc.ScissorEnable = tmpDesc.ScissorEnable;
        }
    }
}

void dx11StateManager::OverrideFillMode(bool bOverride, u32 Mode)
{
    m_bOverrideFillMode = bOverride;
    m_uiOverrideFillModeValue = Mode;

    if (m_bOverrideFillMode)
        SetFillMode(m_uiOverrideFillModeValue);
    else if (m_bRSChanged)
    {
        D3D_RASTERIZER_DESC tmpDesc;

        state_desc_of(m_pRState, tmpDesc); // net832

        m_RDesc.FillMode = tmpDesc.FillMode;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
