#pragma once
#include <type_traits>
// net795 (A3.5.1, doc/architecture_plan.md): создание текстур движка - одно место вместо HW.pDevice->CreateTexture*D.
// В модуле DG текстуру создаёт Diligent (dg_textures.cpp: TextureRegistry::create); не по силам (формат, флаги) или
// Diligent не подключён / -dg_native_textures - D3D11, как раньше, и обёртка Diligent. В R4/GL - D3D11.
// Требует stdafx модуля (HW). Виды (SRV/RTV/DSV/UAV) - пока D3D11 (A3.5.2).
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h"
#endif

namespace xray::render::RENDER_NAMESPACE
{
namespace rc
{
#ifdef XR_RENDER_DG
inline rhi::Resource* via_diligent(int dimension, u32 w, u32 h, u32 depth, u32 arrays, u32 mips, DXGI_FORMAT fmt,
    u32 samples, u32 quality, D3D_USAGE usage, u32 bind, u32 cpu, u32 misc, const D3D_SUBRESOURCE_DATA* init,
    const char* name)
{
    xr_vector<dg::TextureSubData> subs;
    if (init)
    {
        const u32 n = (dimension == 3 ? 1 : arrays) * mips;
        subs.resize(n);
        for (u32 i = 0; i < n; ++i)
            subs[i] = { init[i].pSysMem, init[i].SysMemPitch, init[i].SysMemSlicePitch };
    }
    dg::TextureCreate c;
    c.dimension = dimension;
    c.width = w;
    c.height = h;
    c.depth = depth;
    c.array_size = arrays;
    c.mip_levels = mips ? mips : 1; // 0 - «все мипы» у D3D11: не по силам здесь - движок сам
    c.dxgi_format = int(fmt);
    c.samples = samples;
    c.quality = quality;
    c.usage = int(usage);
    c.bind = bind;
    c.cpu_access = cpu;
    c.misc = misc;
    c.subs = init ? subs.data() : nullptr;
    if (!mips)
        return nullptr;
    return dg::create_texture(c, name);
}
#endif
} // namespace rc

inline HRESULT CreateTexture1D(const D3D_TEXTURE1D_DESC& d, const D3D_SUBRESOURCE_DATA* init,
    rhi::Texture1D** out, const char* name = nullptr)
{
#ifdef XR_RENDER_DG
    // net847 (A3.5.4.3e2): rhi::Texture - ITexture Diligent, родного пути нет
    *out = rc::via_diligent(1, d.Width, 1, 1, d.ArraySize, d.MipLevels, d.Format, 1, 0, d.Usage,
            d.BindFlags, d.CPUAccessFlags, d.MiscFlags, init, name);
    return *out ? S_OK : E_FAIL;
#else
    return HW.pDevice->CreateTexture1D(&d, init, out);
#endif
}

inline HRESULT CreateTexture2D(const D3D_TEXTURE2D_DESC& d, const D3D_SUBRESOURCE_DATA* init,
    rhi::Texture2D** out, const char* name = nullptr)
{
#ifdef XR_RENDER_DG
    // net847 (A3.5.4.3e2): rhi::Texture - ITexture Diligent, родного пути нет
    *out = rc::via_diligent(2, d.Width, d.Height, 1, d.ArraySize, d.MipLevels, d.Format,
            d.SampleDesc.Count, d.SampleDesc.Quality, d.Usage, d.BindFlags, d.CPUAccessFlags, d.MiscFlags, init, name);
    return *out ? S_OK : E_FAIL;
#else
    return HW.pDevice->CreateTexture2D(&d, init, out);
#endif
}

inline HRESULT CreateTexture3D(const D3D_TEXTURE3D_DESC& d, const D3D_SUBRESOURCE_DATA* init,
    rhi::Texture3D** out, const char* name = nullptr)
{
#ifdef XR_RENDER_DG
    // net847 (A3.5.4.3e2): rhi::Texture - ITexture Diligent, родного пути нет
    *out = rc::via_diligent(3, d.Width, d.Height, d.Depth, 1, d.MipLevels, d.Format, 1, 0, d.Usage,
            d.BindFlags, d.CPUAccessFlags, d.MiscFlags, init, name);
    return *out ? S_OK : E_FAIL;
#else
    return HW.pDevice->CreateTexture3D(&d, init, out);
#endif
}
// net796 (A3.5.1): виды текстур - Diligent для текстур из реестра (созданных/обёрнутых им), иначе D3D11
namespace rc
{
#ifdef XR_RENDER_DG
constexpr u32 all(u32 n) { return n == u32(-1) ? 0 : n; } // D3D11 «все» (-1) = Diligent «все оставшиеся» (0)

inline bool srv_params(const D3D_SHADER_RESOURCE_VIEW_DESC& d, dg::ViewCreate& v)
{
    switch (d.ViewDimension)
    {
    case D3D_SRV_DIMENSION_TEXTURE1D: v.dimension = 1; v.first_mip = d.Texture1D.MostDetailedMip; v.mips = all(d.Texture1D.MipLevels); return true;
    case D3D_SRV_DIMENSION_TEXTURE1DARRAY: v.dimension = 2; v.first_mip = d.Texture1DArray.MostDetailedMip; v.mips = all(d.Texture1DArray.MipLevels); v.first_slice = d.Texture1DArray.FirstArraySlice; v.slices = d.Texture1DArray.ArraySize; return true;
    case D3D_SRV_DIMENSION_TEXTURE2D: v.dimension = 3; v.first_mip = d.Texture2D.MostDetailedMip; v.mips = all(d.Texture2D.MipLevels); return true;
    case D3D_SRV_DIMENSION_TEXTURE2DARRAY: v.dimension = 4; v.first_mip = d.Texture2DArray.MostDetailedMip; v.mips = all(d.Texture2DArray.MipLevels); v.first_slice = d.Texture2DArray.FirstArraySlice; v.slices = d.Texture2DArray.ArraySize; return true;
    case D3D_SRV_DIMENSION_TEXTURE2DMS: v.dimension = 3; return true;
    case D3D_SRV_DIMENSION_TEXTURE2DMSARRAY: v.dimension = 4; v.first_slice = d.Texture2DMSArray.FirstArraySlice; v.slices = d.Texture2DMSArray.ArraySize; return true;
    case D3D_SRV_DIMENSION_TEXTURE3D: v.dimension = 5; v.first_mip = d.Texture3D.MostDetailedMip; v.mips = all(d.Texture3D.MipLevels); return true;
    case D3D_SRV_DIMENSION_TEXTURECUBE: v.dimension = 6; v.first_mip = d.TextureCube.MostDetailedMip; v.mips = all(d.TextureCube.MipLevels); v.slices = 6; return true;
    case D3D_SRV_DIMENSION_TEXTURECUBEARRAY: v.dimension = 7; v.first_mip = d.TextureCubeArray.MostDetailedMip; v.mips = all(d.TextureCubeArray.MipLevels); v.first_slice = d.TextureCubeArray.First2DArrayFace; v.slices = d.TextureCubeArray.NumCubes * 6; return true;
    default: return false; // буфер и прочее - D3D11
    }
}

inline bool rtv_params(const D3D_RENDER_TARGET_VIEW_DESC& d, dg::ViewCreate& v)
{
    v.mips = 1;
    switch (d.ViewDimension)
    {
    case D3D_RTV_DIMENSION_TEXTURE1D: v.dimension = 1; v.first_mip = d.Texture1D.MipSlice; return true;
    case D3D_RTV_DIMENSION_TEXTURE1DARRAY: v.dimension = 2; v.first_mip = d.Texture1DArray.MipSlice; v.first_slice = d.Texture1DArray.FirstArraySlice; v.slices = d.Texture1DArray.ArraySize; return true;
    case D3D_RTV_DIMENSION_TEXTURE2D: v.dimension = 3; v.first_mip = d.Texture2D.MipSlice; return true;
    case D3D_RTV_DIMENSION_TEXTURE2DARRAY: v.dimension = 4; v.first_mip = d.Texture2DArray.MipSlice; v.first_slice = d.Texture2DArray.FirstArraySlice; v.slices = d.Texture2DArray.ArraySize; return true;
    case D3D_RTV_DIMENSION_TEXTURE2DMS: v.dimension = 3; return true;
    case D3D_RTV_DIMENSION_TEXTURE2DMSARRAY: v.dimension = 4; v.first_slice = d.Texture2DMSArray.FirstArraySlice; v.slices = d.Texture2DMSArray.ArraySize; return true;
    case D3D_RTV_DIMENSION_TEXTURE3D: v.dimension = 5; v.first_mip = d.Texture3D.MipSlice; v.first_slice = d.Texture3D.FirstWSlice; v.slices = all(d.Texture3D.WSize); return true;
    default: return false;
    }
}

inline bool dsv_params(const D3D_DEPTH_STENCIL_VIEW_DESC& d, dg::ViewCreate& v)
{
    if (d.Flags)
        return false; // только чтение глубины/трафарета - D3D11
    v.mips = 1;
    switch (d.ViewDimension)
    {
    case D3D_DSV_DIMENSION_TEXTURE1D: v.dimension = 1; v.first_mip = d.Texture1D.MipSlice; return true;
    case D3D_DSV_DIMENSION_TEXTURE1DARRAY: v.dimension = 2; v.first_mip = d.Texture1DArray.MipSlice; v.first_slice = d.Texture1DArray.FirstArraySlice; v.slices = d.Texture1DArray.ArraySize; return true;
    case D3D_DSV_DIMENSION_TEXTURE2D: v.dimension = 3; v.first_mip = d.Texture2D.MipSlice; return true;
    case D3D_DSV_DIMENSION_TEXTURE2DARRAY: v.dimension = 4; v.first_mip = d.Texture2DArray.MipSlice; v.first_slice = d.Texture2DArray.FirstArraySlice; v.slices = d.Texture2DArray.ArraySize; return true;
    case D3D_DSV_DIMENSION_TEXTURE2DMS: v.dimension = 3; return true;
    case D3D_DSV_DIMENSION_TEXTURE2DMSARRAY: v.dimension = 4; v.first_slice = d.Texture2DMSArray.FirstArraySlice; v.slices = d.Texture2DMSArray.ArraySize; return true;
    default: return false;
    }
}

inline bool uav_params(const D3D_UNORDERED_ACCESS_VIEW_DESC& d, dg::ViewCreate& v)
{
    v.mips = 1;
    switch (d.ViewDimension)
    {
    case D3D_UAV_DIMENSION_TEXTURE1D: v.dimension = 1; v.first_mip = d.Texture1D.MipSlice; return true;
    case D3D_UAV_DIMENSION_TEXTURE1DARRAY: v.dimension = 2; v.first_mip = d.Texture1DArray.MipSlice; v.first_slice = d.Texture1DArray.FirstArraySlice; v.slices = d.Texture1DArray.ArraySize; return true;
    case D3D_UAV_DIMENSION_TEXTURE2D: v.dimension = 3; v.first_mip = d.Texture2D.MipSlice; return true;
    case D3D_UAV_DIMENSION_TEXTURE2DARRAY: v.dimension = 4; v.first_mip = d.Texture2DArray.MipSlice; v.first_slice = d.Texture2DArray.FirstArraySlice; v.slices = d.Texture2DArray.ArraySize; return true;
    case D3D_UAV_DIMENSION_TEXTURE3D: v.dimension = 5; v.first_mip = d.Texture3D.MipSlice; v.first_slice = d.Texture3D.FirstWSlice; v.slices = all(d.Texture3D.WSize); return true;
    default: return false;
    }
}

template <typename Desc, typename View>
View* view_via_diligent(rhi::Resource* res, const Desc* desc, int kind, bool (*params)(const Desc&, dg::ViewCreate&))
{
    dg::ViewCreate v;
    v.kind = kind;
    if (desc)
    {
        if (!params(*desc, v))
        {
            dg::note_view_unmapped(res, kind, int(desc->ViewDimension), int(desc->Format)); // net839
            return nullptr;
        }
        v.dxgi_format = int(desc->Format);
    }
    return static_cast<View*>(dg::create_view(res, v));
}
#endif
} // namespace rc

inline HRESULT CreateShaderResourceView(rhi::Resource* res, const D3D_SHADER_RESOURCE_VIEW_DESC* desc,
    rhi::SRV** out)
{
#ifdef XR_RENDER_DG
    if (auto* view = rc::view_via_diligent<D3D_SHADER_RESOURCE_VIEW_DESC, rhi::SRV>(res, desc, 0, rc::srv_params))
    {
        *out = view;
        return S_OK;
    }
    *out = nullptr; // net847: родного пути нет
    return E_FAIL;
#else
    return HW.pDevice->CreateShaderResourceView(res, desc, out);
#endif
}

inline HRESULT CreateRenderTargetView(rhi::Resource* res, const D3D_RENDER_TARGET_VIEW_DESC* desc,
    rhi::RTV** out)
{
#ifdef XR_RENDER_DG
    if (auto* view = rc::view_via_diligent<D3D_RENDER_TARGET_VIEW_DESC, rhi::RTV>(res, desc, 1, rc::rtv_params))
    {
        *out = view;
        return S_OK;
    }
    *out = nullptr; // net847: родного пути нет
    return E_FAIL;
#else
    return HW.pDevice->CreateRenderTargetView(res, desc, out);
#endif
}

inline HRESULT CreateDepthStencilView(rhi::Resource* res, const D3D_DEPTH_STENCIL_VIEW_DESC* desc,
    rhi::DSV** out)
{
#ifdef XR_RENDER_DG
    if (auto* view = rc::view_via_diligent<D3D_DEPTH_STENCIL_VIEW_DESC, rhi::DSV>(res, desc, 2, rc::dsv_params))
    {
        *out = view;
        return S_OK;
    }
    *out = nullptr; // net847: родного пути нет
    return E_FAIL;
#else
    return HW.pDevice->CreateDepthStencilView(res, desc, out);
#endif
}

inline HRESULT CreateUnorderedAccessView(rhi::Resource* res, const D3D_UNORDERED_ACCESS_VIEW_DESC* desc,
    rhi::UAV** out)
{
#ifdef XR_RENDER_DG
    if (auto* view = rc::view_via_diligent<D3D_UNORDERED_ACCESS_VIEW_DESC, rhi::UAV>(res, desc, 3, rc::uav_params))
    {
        *out = view;
        return S_OK;
    }
    *out = nullptr; // net847: родного пути нет
    return E_FAIL;
#else
    return HW.pDevice->CreateUnorderedAccessView(res, desc, out);
#endif
}
// net799 (A3.5.1): шейдеры из байт-кода и состояния сэмплеров - Diligent в модуле DG (без связывания классов)
template <typename T>
HRESULT CreateShaderFromBytecode(int stage, const void* code, size_t size, D3D_CLASS_LINKAGE* linkage, T** out,
    const char* name = nullptr)
{
#ifdef XR_RENDER_DG
    // net844 (A3.5.4.3): rhi::*Shader - IShader Diligent, родного пути нет (связывание классов не поддерживается)
    *out = linkage ? nullptr : dg::create_shader(stage, code, size, name);
    return *out ? S_OK : E_FAIL;
#else
    UNUSED(name);
    UNUSED(stage);
    if constexpr (std::is_same_v<T, rhi::VertexShader>)
        return HW.pDevice->CreateVertexShader(code, size, linkage, out);
    else if constexpr (std::is_same_v<T, rhi::PixelShader>)
        return HW.pDevice->CreatePixelShader(code, size, linkage, out);
    else if constexpr (std::is_same_v<T, rhi::GeometryShader>)
        return HW.pDevice->CreateGeometryShader(code, size, linkage, out);
    else if constexpr (std::is_same_v<T, rhi::HullShader>)
        return HW.pDevice->CreateHullShader(code, size, linkage, out);
    else if constexpr (std::is_same_v<T, rhi::DomainShader>)
        return HW.pDevice->CreateDomainShader(code, size, linkage, out);
    else
        return HW.pDevice->CreateComputeShader(code, size, linkage, out);
#endif
}

inline HRESULT CreateSamplerState(const D3D_SAMPLER_DESC& d, rhi::SamplerState** out) // net857: в DG - rhi::SamplerDesc
{
#ifdef XR_RENDER_DG
    *out = dg::create_sampler(d); // net843: rhi::SamplerState - ISampler Diligent, родного пути нет
    return *out ? S_OK : E_FAIL;
#else
    return HW.pDevice->CreateSamplerState(&d, out);
#endif
}
} // namespace xray::render::RENDER_NAMESPACE
