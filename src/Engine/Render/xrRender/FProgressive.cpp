// FProgressive.cpp: implementation of the FProgressive class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "Core/xrCore/FMesh.hpp"
#include "FProgressive.h"

namespace xray::render::RENDER_NAMESPACE
{
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

FProgressive::FProgressive() : Fvisual()
{
    xSWI = nullptr;
    last_lod = 0;
}

FProgressive::~FProgressive() {}
void FProgressive::Release()
{
    Fvisual::Release();
    xr_free(nSWI.sw);
    if (xSWI)
    {
        xr_free(xSWI->sw);
        xr_delete(xSWI);
    }
}

void FProgressive::Load(const char* N, IReader* data, u32 dwFlags)
{
    Fvisual::Load(N, data, dwFlags);

    // normal SWI
    destructor<IReader> lods(data->open_chunk(OGF_SWIDATA));
    nSWI.reserved[0] = lods().r_u32(); // reserved 16 bytes
    nSWI.reserved[1] = lods().r_u32();
    nSWI.reserved[2] = lods().r_u32();
    nSWI.reserved[3] = lods().r_u32();
    nSWI.count = lods().r_u32();
    VERIFY(NULL == nSWI.sw);
    nSWI.sw = xr_alloc<FSlideWindow>(nSWI.count);
    lods().r(nSWI.sw, nSWI.count * sizeof(FSlideWindow));

// fast
#if RENDER != R_R1
    if (m_fast)
    {
        destructor<IReader> geomdef(data->open_chunk(OGF_FASTPATH));
        destructor<IReader> def(geomdef().open_chunk(OGF_SWIDATA));

        xSWI = xr_new<FSlideWindowItem>();
        xSWI->reserved[0] = def().r_u32(); // reserved 16 bytes
        xSWI->reserved[1] = def().r_u32();
        xSWI->reserved[2] = def().r_u32();
        xSWI->reserved[3] = def().r_u32();
        xSWI->count = def().r_u32();
        VERIFY(NULL == xSWI->sw);
        xSWI->sw = xr_alloc<FSlideWindow>(xSWI->count);
        def().r(xSWI->sw, xSWI->count * sizeof(FSlideWindow));
    }
#endif
}

// net379 (B3.2): прокси строился из полного окна быстрого пути (sw[0]) - как LevelSource.cpp (apply_slide)
bool FProgressive::ProxyWindow(u32& iBase_, u32& iCount_, u32& vCount_) const
{
    if (!m_fast || !xSWI || !xSWI->count)
        return false;
    const FSlideWindow& SW = xSWI->sw[0];
    iBase_ = m_fast->iBase + SW.offset;
    iCount_ = u32(SW.num_tris) * 3;
    vCount_ = SW.num_verts ? std::min<u32>(m_fast->vCount, SW.num_verts) : m_fast->vCount;
    return true;
}

// net882 (GD2): окно SWI - как в Render основного прохода (по LOD, иначе прошлое)
SGeometry* FProgressive::DrawArgs(float LOD, u32 args[5], u32& polys, u32& verts)
{
    int lod_id = last_lod;
    if (LOD >= 0.f)
    {
        clamp(LOD, 0.f, 1.f);
        lod_id = iFloor((1.f - LOD) * float(nSWI.count - 1) + 0.5f);
        last_lod = lod_id;
    }
    lod_id = std::clamp(lod_id, 0, int(nSWI.count) - 1);
    const FSlideWindow& SW = nSWI.sw[lod_id];
    args[0] = SW.num_tris * 3;
    args[1] = 1;
    args[2] = iBase + SW.offset;
    args[3] = vBase;
    args[4] = 0;
    polys = SW.num_tris;
    verts = SW.num_verts;
    return &*rm_geom;
}

u32 FProgressive::gd_lod_rows(bool fast, xr_vector<u32>& rows) const
{
    const FSlideWindowItem* swi = fast ? xSWI : &nSWI;
    const u32 base = fast ? (m_fast ? m_fast->iBase : 0) : iBase;
    if (!swi || !swi->sw || !swi->count || (fast && !m_fast))
        return 0;
    for (u32 l = 0; l < swi->count; ++l)
    {
        rows.push_back(swi->sw[l].num_tris * 3);
        rows.push_back(base + swi->sw[l].offset);
    }
    return swi->count;
}

void FProgressive::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
#if RENDER != R_R1
    // net379 (B3.2): тень по прокси (level.b3) - вместо любого окна SWI (прокси грубее самого грубого)
    if (m_proxy && use_fast_geo && cmd_list.proxy_geo && !cmd_list.is_TessEnabled())
    {
        cmd_list.set_Geometry(m_proxy->rm_geom);
        cmd_list.Render(D3DPT_TRIANGLELIST, m_proxy->vBase, 0, m_proxy->vCount, m_proxy->iBase, m_proxy->dwPrimitives);
        cmd_list.stat.r.s_static.add(m_proxy->vCount);
        // net381: перепись - против окна SWI, которое нарисовалось бы (как ветка быстрого пути ниже)
        const int lod_id = iFloor((1.f - clampr(LOD, 0.f, 1.f)) * float(xSWI->count - 1) + 0.5f);
        const u32 would = xSWI->sw[std::clamp(lod_id, 0, int(xSWI->count) - 1)].num_tris;
        cmd_list.stat.proxy_tris += m_proxy->dwPrimitives;
        cmd_list.stat.proxy_saved += would > m_proxy->dwPrimitives ? would - m_proxy->dwPrimitives : 0;
        return;
    }
    if (m_fast && use_fast_geo)
    {
        int lod_id = iFloor((1.f - clampr(LOD, 0.f, 1.f)) * float(xSWI->count - 1) + 0.5f);
        VERIFY(lod_id >= 0 && lod_id < int(xSWI->count));
        FSlideWindow& SW = xSWI->sw[lod_id];
        cmd_list.set_Geometry(m_fast->rm_geom);
        cmd_list.Render(D3DPT_TRIANGLELIST, m_fast->vBase, 0, SW.num_verts, m_fast->iBase + SW.offset, SW.num_tris);
        cmd_list.stat.r.s_static.add(SW.num_verts);
    }
    else
    {
        int lod_id = last_lod;
        if (LOD >= 0.f)
        {
            clamp(LOD, 0.f, 1.f);
            lod_id = iFloor((1.f - LOD) * float(nSWI.count - 1) + 0.5f);
            last_lod = lod_id;
        }
        VERIFY(lod_id >= 0 && lod_id < int(nSWI.count));
        FSlideWindow& SW = nSWI.sw[lod_id];
        cmd_list.set_Geometry(rm_geom);
        cmd_list.Render(D3DPT_TRIANGLELIST, vBase, 0, SW.num_verts, iBase + SW.offset, SW.num_tris);
        cmd_list.stat.r.s_static.add(SW.num_verts);
    }
#else
    int lod_id = last_lod;
    if (LOD >= 0.f)
    {
        clamp(LOD, 0.f, 1.f);
        lod_id = iFloor((1.f - LOD) * float(nSWI.count - 1) + 0.5f);
        last_lod = lod_id;
    }
    VERIFY(lod_id >= 0 && lod_id < int(nSWI.count));
    FSlideWindow& SW = nSWI.sw[lod_id];
    RCache.set_Geometry(rm_geom);
    RCache.Render(D3DPT_TRIANGLELIST, vBase, 0, SW.num_verts, iBase + SW.offset, SW.num_tris);
    RCache.stat.r.s_static.add(SW.num_verts);
#endif
}

#define PCOPY(a) a = pFrom->a
void FProgressive::Copy(dxRender_Visual* pSrc)
{
    Fvisual::Copy(pSrc);
    FProgressive* pFrom = (FProgressive*)pSrc;
    PCOPY(nSWI);
    PCOPY(xSWI);
}
} // namespace xray::render::RENDER_NAMESPACE
