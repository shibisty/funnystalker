#pragma once

#include "DeviceObjectCounters.h"
#if defined(USE_DX11)
#include "Engine/Render/xrRender/dg/dg_diligent.h" // net829: запросы через Diligent (IQuery)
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
#else
#   error No graphics API selected or enabled!
#endif

//	Implementation

#if defined(USE_DX11)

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
#   error No graphics API selected or enabled!
#endif
} // namespace xray::render::RENDER_NAMESPACE
