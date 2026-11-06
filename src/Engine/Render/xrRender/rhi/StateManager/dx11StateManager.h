#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class dx11StateManager
{
public:
    explicit dx11StateManager(CBackend& cmd_list_in);
    ~dx11StateManager();

    //	Set all states to default
    void Reset();
    //	Sends states to DX11 runtime, creates new state objects if nesessary
    void Apply();

    //	Unmaps all constant bindings.
    void UnmapConstants();

    //	Set appropriate state. The fastest method. Prefer this code.
    void SetRasterizerState(rhi::RasterizerState* pRState);
    void SetDepthStencilState(rhi::DepthStencilState* pDSState);
    void SetBlendState(rhi::BlendState* pBlendState);
    // net800 (A3.5.2.0): текущие объекты состояний - для подсчёта будущих PSO (pso_census)
    rhi::RasterizerState* rasterizer() const { return m_pRState; }
    rhi::DepthStencilState* depth_stencil() const { return m_pDepthStencilState; }
    rhi::BlendState* blend() const { return m_pBlendState; }
    u32 stencil_ref() const { return m_uiStencilRef; } // net810: r_pso_draw
    // net837 (A3.5.3.5): при r_pso_draw 7 смешивание/растеризацию/глубину ставит PSO Diligent - родные OMSet*/RSSetState
    // только перед родным вызовом (CBackend::pipe_flush_if_dirty)
    void FlushNativeIfDirty();
    u32 sample_mask() const { return m_uiSampleMask; }
    void SetStencilRef(u32 uiStencilRef);
    void SetAlphaRef(u32 uiAlphaRef);

    void BindAlphaRef(R_constant* C);

    //	The slowest (but finer) method
    //	Can create state objects in runtime
    //	These functions accept only DX9 style constants
    //	Don't use these directly. Only via RCache to allow it
    //	to route calls to DX9
    //	TODO: replace u32 with appropriate DX9 enums to avoid confusion
    void SetStencil(u32 Enable, u32 Func, u32 Ref, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail);
    void SetDepthFunc(u32 Func);
    void SetDepthEnable(u32 Enable);
    void SetColorWriteEnable(u32 WriteMask);
    void SetCullMode(u32 Mode);
    void SetFillMode(u32 Mode);
    void SetMultisample(u32 Enable);
    void SetSampleMask(u32 Mask);

    void EnableScissoring(BOOL bEnable = TRUE);

    //	Functions which override value even if new state was set up.
    //	Reset value to current state's value if override is disabled.
    void OverrideScissoring(bool bOverride = true, BOOL bValue = TRUE);

    //	Live wireframe. The existing r4_wireframe writes the fill mode into the
    //	shader element while the blender compiles it (uber_deffer.cpp), which is
    //	why it is marked "need restart" and why it only reaches the passes that
    //	blender builds. Overriding it here catches every pass and switches
    //	without rebuilding a thing.
    void OverrideFillMode(bool bOverride = true, u32 Mode = D3DFILL_WIREFRAME);

private:
    void ValidateRDesc();
    void ValidateDSDesc();
    void ValidateBDesc();

private:
    //	All states are supposed to live along all application lifetime
    rhi::RasterizerState* m_pRState; //	Weak link
    rhi::DepthStencilState* m_pDepthStencilState; //	Weak link
    rhi::BlendState* m_pBlendState; //	Weak link

    u32 m_uiStencilRef;
    u32 m_uiAlphaRef;

    //	If will need more constants create support class instead
    R_constant* m_cAlphaRef;

    //	Appropriate state should be applied
    bool m_bRSNeedApply;
    bool m_bDSSNeedApply;
    bool m_bBSNeedApply;

    //	Appropriate state is invalid.
    //	Get a new state from cache by description before apply.
    bool m_bRSChanged;
    bool m_bDSSChanged;
    bool m_bBSChanged;

    //	Appropriate description is invalid.
    //	Init description before changing.
    bool m_bRDInvalid;
    bool m_bDSDInvalid;
    bool m_bBDInvalid;

    //	Cached state descriptions
    //	Valid only if *Valid flag is set
    D3D_RASTERIZER_DESC m_RDesc;
    D3D_DEPTH_STENCIL_DESC m_DSDesc;
    D3D_BLEND_DESC m_BDesc;

    bool m_bOverrideScissoring;
    BOOL m_bOverrideScissoringValue;
    bool m_bOverrideFillMode;
    u32 m_uiOverrideFillModeValue;
    u32 m_uiSampleMask;

    CBackend& cmd_list;
    bool m_bNativeDirty{true}; // net837: родной контекст отстал от состояний движка
};
} // namespace xray::render::RENDER_NAMESPACE
