#include "stdafx.h"
#include "dx11SamplerStateCache.h"
#include "Layers/xrRenderDX11/dx11BindTable.h" // net820
#include "Layers/xrRenderDX11/dx11ResourceCreate.h" // net799
#include "Layers/xrRenderDX11/dx11StateUtils.h"
#include "Layers/xrRenderDX11/dx11StateDesc.h" // net832

namespace xray::render::RENDER_NAMESPACE
{
using dx11StateUtils::operator==;

dx11SamplerStateCache SSManager;

dx11SamplerStateCache::dx11SamplerStateCache() : m_uiMaxAnisotropy(1), m_uiMipLODBias(0.0f)
{
    static const int iMaxRSStates = 10;
    m_StateArray.reserve(iMaxRSStates);
}

dx11SamplerStateCache::~dx11SamplerStateCache() { ClearStateArray(); }
dx11SamplerStateCache::SHandle dx11SamplerStateCache::GetState(D3D_SAMPLER_DESC& desc)
{
    SHandle hResult;

    //	MaxAnisitropy is reset by ValidateState if not aplicable
    //	to the filter mode used.
    desc.MaxAnisotropy = m_uiMaxAnisotropy;
    // RZ
    desc.MipLODBias = m_uiMipLODBias;

    dx11StateUtils::ValidateState(desc);

    u32 crc = dx11StateUtils::GetHash(desc);

    hResult = FindState(desc, crc);

    if (hResult == hInvalidHandle)
    {
        StateRecord rec;
        rec.m_crc = crc;
        CreateState(desc, &rec.m_pState);
        rec.m_desc = desc; // net832
        state_desc_note(rec.m_pState, desc);
        hResult = m_StateArray.size();
        m_StateArray.push_back(rec);
    }

    return hResult;
}

void dx11SamplerStateCache::CreateState(StateDecs desc, IDeviceState** ppIState)
{
    CHK_DX(CreateSamplerState(desc, ppIState)); // net799 (A3.5.1): Diligent в модуле DG
}

dx11SamplerStateCache::SHandle dx11SamplerStateCache::FindState(const StateDecs& desc, u32 StateCRC)
{
    u32 res = 0xffffffff;
    u32 i = 0;
    while (i < m_StateArray.size())
    {
        if (m_StateArray[i].m_crc == StateCRC)
        {
            const StateDecs& descCandidate = m_StateArray[i].m_desc; // net832
            if (descCandidate == desc)
            // return i;
            //	TEST
            {
                // return i;
                res = i;
                break;
            }
            // else
            //{
            //	VERIFY(0);
            //}
        }
        i++;
    }

    return res != 0xffffffff ? i : (u32)hInvalidHandle;
}

void dx11SamplerStateCache::ClearStateArray()
{
    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        state_desc_forget(m_StateArray[i].m_pState); // net832
        rhi::release(m_StateArray[i].m_pState); // net843: и ISampler Diligent
        m_StateArray[i].m_pState = nullptr;
    }

    m_StateArray.clear();
}

void dx11SamplerStateCache::PrepareSamplerStates(HArray& samplers,
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT]) const
{
    VERIFY(samplers.size() <= D3D_COMMONSHADER_SAMPLER_SLOT_COUNT);
    for (u32 i = 0; i < samplers.size(); ++i)
    {
        if (samplers[i] != hInvalidHandle)
        {
            VERIFY(samplers[i] < m_StateArray.size());
            pSS[i] = m_StateArray[samplers[i]].m_pState;
        }
    }
}

void dx11SamplerStateCache::VSApplySamplers(u32 context_id, HArray& samplers)
{
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    PrepareSamplerStates(samplers, pSS);
#ifndef XR_RENDER_DG // net843: в модуле DG сэмплеры - объекты Diligent, ставит SRB (таблица привязок)
    if (bind_native(context_id, HW.get_context(context_id))) // net821
        HW.get_context(context_id)->VSSetSamplers(0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS);
#endif
    bind_note_smp(context_id, bs_vs, 0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS); // net820
}

void dx11SamplerStateCache::PSApplySamplers(u32 context_id, HArray& samplers)
{
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    PrepareSamplerStates(samplers, pSS);
#ifndef XR_RENDER_DG // net843: в модуле DG сэмплеры - объекты Diligent, ставит SRB (таблица привязок)
    if (bind_native(context_id, HW.get_context(context_id))) // net821
        HW.get_context(context_id)->PSSetSamplers(0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS);
#endif
    bind_note_smp(context_id, bs_ps, 0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS); // net820
}

void dx11SamplerStateCache::GSApplySamplers(u32 context_id, HArray& samplers)
{
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    PrepareSamplerStates(samplers, pSS);
#ifndef XR_RENDER_DG // net843: в модуле DG сэмплеры - объекты Diligent, ставит SRB (таблица привязок)
    if (bind_native(context_id, HW.get_context(context_id))) // net821
        HW.get_context(context_id)->GSSetSamplers(0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS);
#endif
    bind_note_smp(context_id, bs_gs, 0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS); // net820
}

void dx11SamplerStateCache::HSApplySamplers(u32 context_id, HArray& samplers)
{
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    PrepareSamplerStates(samplers, pSS);
#ifndef XR_RENDER_DG // net843: в модуле DG сэмплеры - объекты Diligent, ставит SRB (таблица привязок)
    if (bind_native(context_id, HW.get_context(context_id))) // net821
        HW.get_context(context_id)->HSSetSamplers(0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS);
#endif
    bind_note_smp(context_id, bs_hs, 0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS); // net820
}

void dx11SamplerStateCache::DSApplySamplers(u32 context_id, HArray& samplers)
{
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    PrepareSamplerStates(samplers, pSS);
#ifndef XR_RENDER_DG // net843: в модуле DG сэмплеры - объекты Diligent, ставит SRB (таблица привязок)
    if (bind_native(context_id, HW.get_context(context_id))) // net821
        HW.get_context(context_id)->DSSetSamplers(0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS);
#endif
    bind_note_smp(context_id, bs_ds, 0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS); // net820
}

void dx11SamplerStateCache::CSApplySamplers(u32 context_id, HArray& samplers)
{
    rhi::SamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    PrepareSamplerStates(samplers, pSS);
#ifndef XR_RENDER_DG // net843: в модуле DG сэмплеры - объекты Diligent, ставит SRB (таблица привязок)
    if (bind_native(context_id, HW.get_context(context_id))) // net821
        HW.get_context(context_id)->CSSetSamplers(0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS);
#endif
    bind_note_smp(context_id, bs_cs, 0, D3D_COMMONSHADER_SAMPLER_SLOT_COUNT, pSS); // net820
}

void dx11SamplerStateCache::SetMaxAnisotropy(u32 uiMaxAniso)
{
    clamp(uiMaxAniso, (u32)1, (u32)16);

    if (m_uiMaxAnisotropy == uiMaxAniso)
        return;

    m_uiMaxAnisotropy = uiMaxAniso;

    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        StateRecord& rec = m_StateArray[i];
        StateDecs desc = rec.m_desc; // net832: без GetDesc объекта D3D11

        //	MaxAnisitropy is reset by ValidateState if not aplicable
        //	to the filter mode used.
        //	Reason: all checks for aniso applicability are done
        //	in ValidateState.
        desc.MaxAnisotropy = m_uiMaxAnisotropy;
        dx11StateUtils::ValidateState(desc);

        //	This can cause fragmentation if called too often
        state_desc_forget(rec.m_pState); // net832
        rhi::release(rec.m_pState); // net843
        CreateState(desc, &rec.m_pState);
        rec.m_desc = desc;
        state_desc_note(rec.m_pState, desc);
    }
}

void dx11SamplerStateCache::SetMipLODBias(float uiMipLODBias)
{
    if (m_uiMipLODBias == uiMipLODBias)
        return;

    m_uiMipLODBias = uiMipLODBias;

    for (u32 i = 0; i < m_StateArray.size(); ++i)
    {
        StateRecord& rec = m_StateArray[i];
        StateDecs desc = rec.m_desc; // net832: без GetDesc объекта D3D11

        desc.MipLODBias = m_uiMipLODBias;
        dx11StateUtils::ValidateState(desc);

        // This can cause fragmentation if called too often
        state_desc_forget(rec.m_pState); // net832
        rhi::release(rec.m_pState); // net843
        CreateState(desc, &rec.m_pState);
        rec.m_desc = desc;
        state_desc_note(rec.m_pState, desc);
    }
}
} // namespace xray::render::RENDER_NAMESPACE
