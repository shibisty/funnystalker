#pragma once

#include "DeviceObjectCounters.h"
#if defined(USE_DX11) && defined(XR_RENDER_DG)
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net829: запросы через Diligent (IQuery)
#endif

namespace xray::render::RENDER_NAMESPACE
{
//	Interface
#if defined(USE_DX11)
IC HRESULT CreateQuery(rhi::Query** ppQuery);
IC HRESULT GetData(rhi::Query* pQuery, void* pData, u32 DataSize);
IC HRESULT BeginQuery(rhi::Query* pQuery);
IC HRESULT EndQuery(rhi::Query* pQuery);
IC HRESULT ReleaseQuery(rhi::Query *pQuery);
#elif defined(USE_OGL)
IC HRESULT CreateQuery(GLuint* pQuery, D3D_QUERY type);
IC HRESULT GetData(GLuint query, void* pData, u32 DataSize);
IC HRESULT BeginQuery(GLuint query);
IC HRESULT EndQuery(GLuint query);
IC HRESULT ReleaseQuery(GLuint pQuery);
#else
#   error No graphics API selected or enabled!
#endif

//	Implementation

#if defined(USE_DX11)

#ifdef XR_RENDER_DG
// net842 (A3.5.4.3): rhi::Query - IQuery Diligent, родного пути нет
IC HRESULT CreateQuery(rhi::Query** ppQuery, D3D_QUERY type)
{
    xray::render::note_device_object(xray::render::dok_query);
    *ppQuery = xray::render::dg::create_query(int(type));
    return *ppQuery ? S_OK : E_FAIL;
}

IC HRESULT GetData(rhi::Query* pQuery, void* pData, u32 DataSize)
{
    const int ready = xray::render::dg::query_get(pQuery, pData, DataSize);
    return ready > 0 ? S_OK : ready == 0 ? S_FALSE : E_FAIL;
}

IC HRESULT BeginQuery(rhi::Query* pQuery)
{
    return xray::render::dg::query_begin(pQuery) ? S_OK : E_FAIL;
}

IC HRESULT EndQuery(rhi::Query* pQuery)
{
    return xray::render::dg::query_end(pQuery) ? S_OK : E_FAIL;
}

IC HRESULT ReleaseQuery(rhi::Query* pQuery)
{
    xray::render::dg::release_query(pQuery);
    return S_OK;
}
#else
IC HRESULT CreateQuery(rhi::Query** ppQuery, D3D_QUERY type)
{
    D3D_QUERY_DESC desc;
    desc.MiscFlags = 0;
    desc.Query = type;
    xray::render::note_device_object(xray::render::dok_query);
    return HW.pDevice->CreateQuery(&desc, ppQuery);
}

IC HRESULT GetData(rhi::Query* pQuery, void* pData, u32 DataSize)
{
    //	Use D3Dxx_ASYNC_GETDATA_DONOTFLUSH for prevent flushing
    return HW.get_context(CHW::IMM_CTX_ID)->GetData(pQuery, pData, DataSize, 0); // we can fetch data on imm only
}

IC HRESULT BeginQuery(rhi::Query* pQuery)
{
    HW.get_context(CHW::IMM_CTX_ID)->Begin(pQuery);
    return S_OK;
}

IC HRESULT EndQuery(rhi::Query* pQuery)
{
    HW.get_context(CHW::IMM_CTX_ID)->End(pQuery);
    return S_OK;
}

IC HRESULT ReleaseQuery(rhi::Query* pQuery)
{
    _RELEASE(pQuery);
    return S_OK;
}
#endif // XR_RENDER_DG

#elif defined(USE_OGL)

IC HRESULT CreateQuery(GLuint* pQuery, D3D_QUERY type)
{
    R_ASSERT(type == D3D_QUERY_OCCLUSION);
    glGenQueries(1, pQuery);
    return S_OK;
}

IC HRESULT GetData(GLuint query, void* pData, u32 DataSize)
{
    if (DataSize == sizeof(GLint64))
        CHK_GL(glGetQueryObjecti64v(query, GL_QUERY_RESULT, (GLint64*)pData));
    else
        CHK_GL(glGetQueryObjectiv(query, GL_QUERY_RESULT, (GLint*)pData));
    return S_OK;
}

IC HRESULT BeginQuery(GLuint query)
{
    CHK_GL(glBeginQuery(GL_SAMPLES_PASSED, query));
    return S_OK;
}

IC HRESULT EndQuery(GLuint query)
{
    CHK_GL(glEndQuery(GL_SAMPLES_PASSED));
    return S_OK;
}

IC HRESULT ReleaseQuery(GLuint query)
{
    CHK_GL(glDeleteQueries(1, &query));
    return S_OK;
}

#else
#   error No graphics API selected or enabled!
#endif
} // namespace xray::render::RENDER_NAMESPACE
