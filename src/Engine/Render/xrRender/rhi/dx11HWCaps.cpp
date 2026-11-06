#include "stdafx.h"
#pragma hdrstop

#include "Engine/Render/xrRender/HWCaps.h"
#include "dx11HW.h"

#include "Engine/Render/xrRender/dg/dg_diligent.h" // net862: число GPU (NVAPI/AGS) - у бэкенда

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
// net862 (G.3 e): NVAPI/AGS (AGS создаёт своё устройство D3D11) - в бэкенде (dg_native.cpp)
u32 GetGpuNum(u32* real = nullptr)
{
    u32 res = dg::gpu_count();
    if (real) // net431: до подъёма до 2
        *real = _max(res, 1u);
    res = _max(res, 2);
    res = _min(res, CHWCaps::MAX_GPUS);
    Msg("* Starting rendering as %d-GPU (found %u; exposure pool by found - net431).", res, real ? *real : res);
    return res;
}
}

void CHWCaps::Update()
{
    // ***************** GEOMETRY
    switch (HW.FeatureLevel)
    {
    case D3D_FEATURE_LEVEL_10_0:
        geometry_profile = "vs_4_0";
        geometry_major = 4;
        geometry_minor = 0;
        break;
    case D3D_FEATURE_LEVEL_10_1:
        geometry_profile = "vs_4_1";
        geometry_major = 4;
        geometry_minor = 1;
        break;
    case D3D_FEATURE_LEVEL_11_0:
    case D3D_FEATURE_LEVEL_11_1:
    case D3D_FEATURE_LEVEL_12_0:
    case D3D_FEATURE_LEVEL_12_1:
        geometry_profile = "vs_5_0";
        geometry_major = 5;
        geometry_minor = 0;
        break;
    default: NODEFAULT;
    }
    geometry.bSoftware = FALSE;
    geometry.bPointSprites = FALSE;
    geometry.bNPatches = FALSE;
    u32 cnt = 256;
    clamp<u32>(cnt, 0, 256);
    geometry.dwRegisters = cnt;
    geometry.dwInstructions = 256;
    geometry.dwClipPlanes = _min(6, 15);
    geometry.bVTF = TRUE;

    // ***************** PIXEL processing
    switch (HW.FeatureLevel)
    {
    case D3D_FEATURE_LEVEL_10_0:
        raster_profile = "ps_4_0";
        raster_major = 4;
        raster_minor = 0;
        break;
    case D3D_FEATURE_LEVEL_10_1:
        raster_profile = "ps_4_1";
        raster_major = 4;
        raster_minor = 1;
        break;
    case D3D_FEATURE_LEVEL_11_0:
    case D3D_FEATURE_LEVEL_11_1:
    case D3D_FEATURE_LEVEL_12_0:
    case D3D_FEATURE_LEVEL_12_1:
        raster_profile = "ps_5_0";
        raster_major = 5;
        raster_minor = 0;
        break;
    default: NODEFAULT;
    }
    // XXX: review this
    raster.dwStages = 15; // Previuos value is 16, but it's out of bounds
    raster.bNonPow2 = TRUE;
    raster.bCubemap = TRUE;
    raster.dwMRT_count = 4;
    // raster.b_MRT_mixdepth		= FALSE;
    raster.b_MRT_mixdepth = TRUE;
    raster.dwInstructions = 256;
    //	TODO: DX11: Find a way to detect cache size
    geometry.dwVertexCache = 24;

    // ***************** Info
    Msg("* GPU shading: vs(%x/%d.%d/%d), ps(%x/%d.%d/%d)", 0, geometry_major, geometry_minor,
        CAP_VERSION(geometry_major, geometry_minor), 0, raster_major, raster_minor,
        CAP_VERSION(raster_major, raster_minor));
    // *******1********** Vertex cache
    Msg("* GPU vertex cache: %s, %d", "unrecognized", u32(geometry.dwVertexCache));

    //
    bTableFog = FALSE; // BOOL	(caps.RasterCaps&D3DPRASTERCAPS_FOGTABLE);

    // Detect if stencil available
    bStencil = TRUE;

    // Scissoring
    bScissor = TRUE;

    // Stencil relative caps
    soInc = D3DSTENCILOP_INCRSAT;
    soDec = D3DSTENCILOP_DECRSAT;
    dwMaxStencilValue = (1 << 8) - 1;

    // FFP lights
    max_ffp_lights = 0;

    // DEV INFO

    iGPUNum = GetGpuNum(&iGPUNumReal);
}
} // namespace xray::render::RENDER_NAMESPACE
