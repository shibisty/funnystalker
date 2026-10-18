#include "stdafx.h"
#pragma hdrstop
#include "Layers/xrRenderDX11/dx11BindTable.h" // net824
#include "Layers/xrRenderDX11/dx11RhiOps.h" // net835
#include "Layers/xrRenderDX11/dx11ResourceCreate.h" // net795

#include "Layers/xrRender/ResourceManager.h"
#include "dx11TextureUtils.h"

#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net425 (B4, DG фаза 2.2 (в)): текстуры и цели в обёртках Diligent
#endif

namespace xray::render::RENDER_NAMESPACE
{
CRT::~CRT()
{
    destroy();

    // release external reference
    RImplementation.Resources->_DeleteRT(this);
}

void CRT::create(LPCSTR Name, u32 w, u32 h, D3DFORMAT f, u32 SampleCount /*= 1*/, u32 slices_num /*=1*/, Flags32 flags /*= {}*/)
{
    if (pSurface)
        return;

    R_ASSERT(HW.pDevice && Name && Name[0] && w && h);
    _order = CPU::QPC(); // Device.GetTimerGlobal()->GetElapsed_clk();

    dwWidth = w;
    dwHeight = h;
    fmt = f;
    sampleCount = SampleCount;
    n_slices = slices_num;

    //	DirectX 10 supports non-power of two textures
    // Pow2
    // if (!btwIsPow2(w) || !btwIsPow2(h))
    //{
    //	if (!HW.Caps.raster.bNonPow2)	return;
    //}

    // Check width-and-height of render target surface
    if (w > D3D_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return;
    if (h > D3D_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return;

    // Select usage
    u32 usage = D3DUSAGE_RENDERTARGET;
    DXGI_FORMAT dx11FMT;

    switch (fmt)
    {
    case D3DFMT_D32S8X24:
        dx11FMT = DXGI_FORMAT_R32G8X24_TYPELESS;
        usage = D3DUSAGE_DEPTHSTENCIL;
        break;

    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
    case D3DFMT_D24X4S4:
        dx11FMT = DXGI_FORMAT_R24G8_TYPELESS;
        usage = D3DUSAGE_DEPTHSTENCIL;
        break;

    case D3DFMT_D32F_LOCKABLE:
        dx11FMT = DXGI_FORMAT_R32_TYPELESS;
        usage = D3DUSAGE_DEPTHSTENCIL;
        break;

    case D3DFMT_D16:
    case D3DFMT_D16_LOCKABLE:
        dx11FMT = DXGI_FORMAT_R16_TYPELESS;
        usage = D3DUSAGE_DEPTHSTENCIL;
        break;

    default:
        dx11FMT = dx11TextureUtils::ConvertTextureFormat(fmt);
        break;
    }

    const bool useAsDepth = usage == D3DUSAGE_DEPTHSTENCIL;

    // Validate render-target usage
    u32 required = D3D_FORMAT_SUPPORT_TEXTURE2D;

    if (useAsDepth)
        required |= D3D_FORMAT_SUPPORT_DEPTH_STENCIL;
    else
        required |= D3D_FORMAT_SUPPORT_RENDER_TARGET;

    if (!HW.CheckFormatSupport(dx11FMT, required))
    {
        Msg("! CRT: '%s' not created - format %d is not supported for %s", Name, int(dx11FMT),
            useAsDepth ? "depth-stencil" : "render target"); // net838
        return;
    }

    if (flags.test(CreateBase))
    {
        dwFlags |= CreateBase;
        if (!useAsDepth)
        {
            u32 idx;
            char const* str = strrchr(Name, '_');
            sscanf(++str, "%u", &idx);
#ifdef XR_RENDER_DG
            // net841 (A3.5.4.2): задний буфер - текстура цепочки обмена Diligent (без GetBuffer и обёртки)
            // net847: родного пути нет - цепочка обмена только Diligent (-dg_native_swapchain не годится)
            pSurface = xray::render::dg::back_buffer(idx);
            R_ASSERT2(pSurface, "DG: back buffer of the Diligent swap chain is required (-dg_native_swapchain is not supported)");
#else
            R_CHK(HW.m_pSwapChain->GetBuffer(idx, __uuidof(rhi::Texture2D), (LPVOID*)&pSurface));
#endif
        }
    }

    // Try to create texture/surface
    RImplementation.Resources->Evict();

    // Create the render target texture
    D3D_TEXTURE2D_DESC desc{};
    if (pSurface)
        rhi::tex2d_desc(pSurface, desc); // net835: задний буфер - в реестре (net827), не GetDesc
    else
    {
        desc.Width = dwWidth;
        desc.Height = dwHeight;
        desc.MipLevels = 1;
        desc.ArraySize = n_slices;
        desc.Format = dx11FMT;
        desc.SampleDesc.Count = SampleCount;
        desc.Usage = D3D_USAGE_DEFAULT;
        desc.BindFlags = D3D_BIND_SHADER_RESOURCE | (useAsDepth ? D3D_BIND_DEPTH_STENCIL : D3D_BIND_RENDER_TARGET);

        if (SampleCount > 1)
        {
            // For feature level 10.0 and lower we can't have both SRV and DSV for a texture
            if (HW.FeatureLevel <= D3D_FEATURE_LEVEL_10_0 && useAsDepth)
                desc.BindFlags &= ~D3D_BIND_SHADER_RESOURCE; // remove SRV flag

            if (RImplementation.o.msaa_opt)
            {
                desc.SampleDesc.Quality = u32(D3D_STANDARD_MULTISAMPLE_PATTERN);
            }
        }

#ifdef USE_DX11
        if (flags.test(CreateUAV))
        {
            dwFlags |= CreateUAV;

            if (HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0 && !useAsDepth && SampleCount == 1 &&
                HW.CheckFormatSupport(dx11FMT, D3D_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW))
            {
                desc.BindFlags |= D3D_BIND_UNORDERED_ACCESS;
            }
        }
#endif

        // net791/795 (A3.5.1): цель создаёт Diligent (dx11ResourceCreate.h; не по силам - D3D11 с обёрткой)
        CHK_DX(CreateTexture2D(desc, nullptr, &pSurface, Name));
    }

#ifdef DEBUG
    if (pSurface)
    {
        HW.stats_manager.increment_stats_rtarget(pSurface);
#ifndef XR_RENDER_DG // net847: ITexture - имя в описании Diligent
        pSurface->SetPrivateData(WKPDID_D3DDebugObjectName, cName.size(), cName.c_str());
#endif
        Msg("* created RT(%s), %dx%d, format = %d samples = %d", Name, w, h, desc.Format, SampleCount);
    }
#endif

    // OK
    if (useAsDepth)
    {
        D3D_DEPTH_STENCIL_VIEW_DESC ViewDesc{};

        if (SampleCount <= 1)
        {
            ViewDesc.ViewDimension = n_slices > 1 ? D3D_DSV_DIMENSION_TEXTURE2DARRAY : D3D_DSV_DIMENSION_TEXTURE2D;
            if (n_slices > 1)
                ViewDesc.Texture2DArray.ArraySize = n_slices;
        }
        else
        {
            ViewDesc.ViewDimension = n_slices > 1 ? D3D_DSV_DIMENSION_TEXTURE2DMSARRAY : D3D_DSV_DIMENSION_TEXTURE2DMS;
            if (n_slices > 1)
                ViewDesc.Texture2DMSArray.ArraySize = n_slices;
        }

        switch (desc.Format)
        {
        case DXGI_FORMAT_R16_TYPELESS:
            ViewDesc.Format = DXGI_FORMAT_D16_UNORM;
            break;

        case DXGI_FORMAT_R24G8_TYPELESS:
            ViewDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            break;

        case DXGI_FORMAT_R32_TYPELESS:
            ViewDesc.Format = DXGI_FORMAT_D32_FLOAT;
            break;

        case DXGI_FORMAT_R32G8X24_TYPELESS:
            ViewDesc.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            break;

        default:
            ViewDesc.Format = desc.Format;
        }

        CHK_DX(CreateDepthStencilView(pSurface, &ViewDesc, &dsv_all));
#if defined(DEBUG) && !defined(XR_RENDER_DG)
        {
            char name[128];
            xr_sprintf(name, "%s:all", Name);
            dsv_all->SetPrivateData(WKPDID_D3DDebugObjectName, xr_strlen(name), name);
        }
#endif

        dsv_per_slice.resize(n_slices);
        for (int idx = 0; idx < n_slices; ++idx)
        {
            if (SampleCount <= 1)
            {
                ViewDesc.Texture2DArray.ArraySize = 1;
                ViewDesc.Texture2DArray.FirstArraySlice = idx;
            }
            else
            {
                ViewDesc.Texture2DMSArray.ArraySize = 1;
                ViewDesc.Texture2DMSArray.FirstArraySlice = idx;
            }
            CHK_DX(CreateDepthStencilView(pSurface, &ViewDesc, &dsv_per_slice[idx]));
#if defined(DEBUG) && !defined(XR_RENDER_DG)
            {
                char name[128];
                xr_sprintf(name, "%s:s%d", Name, idx);
                dsv_per_slice[idx]->SetPrivateData(WKPDID_D3DDebugObjectName, xr_strlen(name), name);
            }
#endif
        }
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
        {
            set_slice_write(id, -1);
        }
    }
    else
        CHK_DX(CreateRenderTargetView(pSurface, nullptr, &pRT));

#ifdef USE_DX11
    if (desc.BindFlags & D3D_BIND_UNORDERED_ACCESS)
    {
        D3D_UNORDERED_ACCESS_VIEW_DESC UAVDesc{};
        UAVDesc.Format = dx11FMT;
        UAVDesc.ViewDimension = n_slices > 1 ? D3D_UAV_DIMENSION_TEXTURE2DARRAY : D3D_UAV_DIMENSION_TEXTURE2D;
        if (n_slices > 1)
            UAVDesc.Texture2DArray.ArraySize = n_slices;
        CHK_DX(CreateUnorderedAccessView(pSurface, &UAVDesc, &pUAView));
    }
#endif
    if (!(desc.BindFlags & D3D_BIND_SHADER_RESOURCE))
    {
        // pTexture->surface_set(pSurface) creates shader resource view
        // which requires D3D_BIND_SHADER_RESOURCE flag to be set.
        // Usually, it isn't set swapchain's buffers.
        return;
    }

    pTexture = RImplementation.Resources->_CreateTexture(Name);
    pTexture->surface_set(pSurface);
}

void CRT::destroy()
{
    if (pTexture._get())
    {
        pTexture->surface_set(0);
        pTexture = NULL;
    }
    _RELEASE(pRT);
    for (auto& dsv : dsv_per_slice)
    {
        _RELEASE(dsv);
    }
    _RELEASE(dsv_all);

#ifdef XR_RENDER_DG
    xray::render::dg::forget_texture(pSurface); // net425: обёртку - сразу, не ждать прохода (смена разрешения)
#endif
    HW.stats_manager.decrement_stats_rtarget(pSurface);
    _RELEASE(pSurface);
#ifdef USE_DX11
    _RELEASE(pUAView);
#endif
}

void CRT::set_slice_read(int slice)
{
    VERIFY(slice <= n_slices || slice == -1);
    pTexture->set_slice(slice);
}

void CRT::set_slice_write(u32 context_id, int slice)
{
    VERIFY(slice <= n_slices || slice == -1);
    pZRT[context_id] = (slice < 0) ? dsv_all : dsv_per_slice[slice];
}


void CRT::reset_begin() { destroy(); }
void CRT::reset_end() { create(cName.c_str(), dwWidth, dwHeight, fmt, sampleCount, n_slices, { dwFlags }); }

void CRT::resolve_into(CRT& destination) const // TODO: this should be moved into backend
{
    VERIFY(fmt == destination.fmt); // only RTs with same format supported
    auto srcSurf = pTexture->surface_get();
    auto destSurf = destination.pTexture->surface_get();
    // net824: контекстом Diligent (r_pso_draw 7, обе текстуры в реестре), иначе родной вызов
    dg_resolve(HW.get_context(CHW::IMM_CTX_ID), destSurf, 0, srcSurf, 0, dx11TextureUtils::ConvertTextureFormat(fmt));
    _RELEASE(srcSurf);
    _RELEASE(destSurf);
}

void resptrcode_crt::create(LPCSTR Name, u32 w, u32 h, D3DFORMAT f, u32 SampleCount /*= 1*/, u32 slices_num /*=1*/, Flags32 flags /*= 0*/)
{
    _set(RImplementation.Resources->_CreateRT(Name, w, h, f, SampleCount, slices_num, flags));
}

//////////////////////////////////////////////////////////////////////////
/*	DX10 cut
CRTC::CRTC			()
{
    if (pSurface)	return;

    pSurface									= NULL;
    pRT[0]=pRT[1]=pRT[2]=pRT[3]=pRT[4]=pRT[5]	= NULL;
    dwSize										= 0;
    fmt											= D3DFMT_UNKNOWN;
}
CRTC::~CRTC			()
{
    destroy			();

    // release external reference
    DEV->_DeleteRTC	(this);
}

void CRTC::create	(LPCSTR Name, u32 size,	D3DFORMAT f)
{
    R_ASSERT	(HW.pDevice && Name && Name[0] && size && btwIsPow2(size));
    _order		= CPU::QPC();	//Device.GetTimerGlobal()->GetElapsed_clk();

    HRESULT		_hr;

    dwSize		= size;
    fmt			= f;

    // Get caps
    //D3DCAPS9	caps;
    //R_CHK		(HW.pDevice->GetDeviceCaps(&caps));

    //	DirectX 10 supports non-power of two textures
    // Pow2
    //if (!btwIsPow2(size))
    //{
    //	if (!HW.Caps.raster.bNonPow2)	return;
    //}

    // Check width-and-height of render target surface
    if (size>D3Dxx_REQ_TEXTURECUBE_DIMENSION)		return;

    //	TODO: DX11: Validate cube texture format
    // Validate render-target usage
    //_hr = HW.pD3D->CheckDeviceFormat(
    //	HW.DevAdapter,
    //	HW.m_DriverType,
    //	HW.Caps.fTarget,
    //	D3DUSAGE_RENDERTARGET,
    //	D3DRTYPE_CUBETEXTURE,
    //	f
    //	);
    //if (FAILED(_hr))					return;

    // Try to create texture/surface
    DEV->Evict					();
    _hr = HW.pDevice->CreateCubeTexture	(size, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &pSurface,NULL);
    if (FAILED(_hr) || (0==pSurface))	return;

    // OK
    Msg			("* created RTc(%s), 6(%d)",Name,size);
    for (u32 face=0; face<6; face++)
        R_CHK	(pSurface->GetCubeMapSurface	((D3DCUBEMAP_FACES)face, 0, pRT+face));
    pTexture	= DEV->_CreateTexture	(Name);
    pTexture->surface_set						(pSurface);
}

void CRTC::destroy		()
{
    pTexture->surface_set	(0);
    pTexture				= NULL;
    for (u32 face=0; face<6; face++)
        _RELEASE	(pRT[face]	);
    _RELEASE	(pSurface	);
}
void CRTC::reset_begin	()
{
    destroy		();
}
void CRTC::reset_end	()
{
    create		(*cName,dwSize,fmt);
}

void resptrcode_crtc::create(LPCSTR Name, u32 size, D3DFORMAT f)
{
    _set		(DEV->_CreateRTC(Name,size,f));
}
*/
} // namespace xray::render::RENDER_NAMESPACE
