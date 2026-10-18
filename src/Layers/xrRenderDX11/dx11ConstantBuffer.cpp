#include "stdafx.h"
#include "dx11ConstantBuffer.h"

#include "Layers/xrRender/BufferUtils.h"
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net828
#endif

namespace xray::render::RENDER_NAMESPACE
{
dx11ConstantBuffer::~dx11ConstantBuffer()
{
    // Exactly the context it was registered in - see m_context_id. Sweeping all
    // of them printed thousands of false errors during render init and buried
    // every message that mattered.
    if (m_context_id < R__NUM_CONTEXTS)
        RImplementation.Resources->_DeleteConstantBuffer(m_context_id, this);
    //	Flush();
    BufferUtils::ReleaseConstantBuffer(m_pBuffer); // net422: буфер мог создать Diligent (DG)
    xr_free(m_pBufferData);
}

dx11ConstantBuffer::dx11ConstantBuffer(u32 context_id, const rhi::SrConstantBuffer& cb)
    : m_context_id(context_id), m_bChanged(true)
{
    // net856: из rhi::SrConstantBuffer (прежде - ID3D11ShaderReflectionConstantBuffer)
    m_strBufferName._set(cb.name.c_str());
    m_uiBufferSize = cb.size;

    //	Fill member list with variable descriptions
    m_MembersList.assign(cb.vars.begin(), cb.vars.end()); // xr_vector - свой распределитель
    m_MembersNames.resize(cb.vars.size());
    //	Buffers with the same layout can contain totally different members
    u32 crc = 0;
    for (std::size_t i = 0; i < cb.vars.size(); ++i)
    {
        const rhi::SrVariable& v = cb.vars[i];
        m_MembersNames[i] = v.name.c_str();
        const u32 key[] = {v.offset, v.elements, u32(v.type), u32(v.cls), u32(v.rows), u32(v.cols)};
        crc = crc32(key, sizeof(key), crc);
    }
    m_uiMembersCRC = crc;

    struct
    {
        u32 Size;
        const char* Name;
    } Desc{cb.size, cb.name.c_str()};
    R_CHK(BufferUtils::CreateConstantBuffer(&m_pBuffer, Desc.Size, Desc.Name)); // net854: имя cbuffer - в Diligent
    VERIFY(m_pBuffer);
#ifdef XR_RENDER_DG
    m_dg = xray::render::dg::buffer_handle(m_pBuffer); // net828
#endif
    m_pBufferData = xr_malloc(Desc.Size);
    VERIFY(m_pBufferData);

#if defined(DEBUG) && !defined(XR_RENDER_DG) // net845: в модуле DG - IBuffer
    if (m_pBuffer)
    {
        m_pBuffer->SetPrivateData(WKPDID_D3DDebugObjectName, xr_strlen(Desc.Name), Desc.Name);
    }
#endif
}

bool dx11ConstantBuffer::Similar(dx11ConstantBuffer& _in)
{
    // net856: прежде сравнивалась память D3D11_SHADER_TYPE_DESC вместе с указателем Name (в памяти отражения своего
    // шейдера) - на D3D11 буферы разных шейдеров не совпадали никогда, у каждого шейдера свои. Описание теперь без
    // указателей, и общие буферы стали бы возможны (замысел исходного кода, D3D10) - это смена поведения, поэтому
    // только по ключу -cb_share (проверить отдельным прогоном)
    static const bool share = strstr(Core.Params, "-cb_share") != nullptr;
    if (!share)
        return false;
    if (m_strBufferName._get() != _in.m_strBufferName._get())
        return false;

    if (m_uiMembersCRC != _in.m_uiMembersCRC)
        return false;

    if (m_MembersList.size() != _in.m_MembersList.size())
        return false;

    for (std::size_t i = 0; i < m_MembersList.size(); ++i) // net856: поля, а не память (в описании - строки)
    {
        const rhi::SrVariable& a = m_MembersList[i];
        const rhi::SrVariable& b = _in.m_MembersList[i];
        if (a.offset != b.offset || a.elements != b.elements || a.type != b.type || a.cls != b.cls ||
            a.rows != b.rows || a.cols != b.cols || a.type_name != b.type_name)
            return false;
    }

    VERIFY(m_MembersNames.size() == _in.m_MembersNames.size());

    int iMemberNum = m_MembersNames.size();
    for (int i = 0; i < iMemberNum; ++i)
    {
        if (m_MembersNames[i].c_str() != _in.m_MembersNames[i].c_str())
            return false;
    }

    return true;
}

void dx11ConstantBuffer::Flush(u32 context_id)
{
    if (m_bChanged)
    {
        void* pData;
#ifdef USE_DX11
        // net828 (A3.5.3.3): через контекст Diligent (MapBuffer, DISCARD), иначе родной Map
        void* dg_data = nullptr;
#ifdef XR_RENDER_DG
        dg_data = xray::render::dg::map_buffer(HW.get_context(context_id), m_dg, true);
#endif
#ifdef XR_RENDER_DG
        pData = dg_data; // net845: родного Map нет
        if (!pData)
            return;
#else
        if (dg_data)
            pData = dg_data;
        else
        {
        D3D_MAPPED_SUBRESOURCE pSubRes;
        CHK_DX(HW.get_context(context_id)->Map(m_pBuffer, 0, D3D_MAP_WRITE_DISCARD, 0, &pSubRes));
        pData = pSubRes.pData;
        }
#endif
#else
        CHK_DX(m_pBuffer->Map(D3D_MAP_WRITE_DISCARD, 0, &pData));
#endif
        VERIFY(pData);
        VERIFY(m_pBufferData);
        CopyMemory(pData, m_pBufferData, m_uiBufferSize);
#ifdef USE_DX11
#ifdef XR_RENDER_DG
        xray::render::dg::unmap_buffer(HW.get_context(context_id), m_dg); // net845
#else
        HW.get_context(context_id)->Unmap(m_pBuffer, 0);
#endif
#else
        m_pBuffer->Unmap();
#endif
        m_bChanged = false;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
