#pragma once
// net835 (A3.5.3.5d/e, doc/architecture_plan.md): вопросы движка к ресурсам (размер буфера, описание текстуры, текстура
// и формат вида) - одно место. В модуле DG ответ - из реестров Diligent (описание снято при регистрации), иначе (R4 /
// объект не в реестре) - GetDesc/GetResource родного объекта D3D11. На D3D12/Vulkan останется только первая ветка.
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h"
#endif

namespace xray::render::rhi
{
#ifdef XR_RENDER_DG
using TexUsage = Usage; // net858: свои описания (RhiResourceDesc.h)
using Tex2DDescT = Texture2DDesc;
#else
using TexUsage = D3D11_USAGE;
using Tex2DDescT = D3D11_TEXTURE2D_DESC;
#endif
struct TexInfo
{
    int dim{}; // 1/2/3; 0 - нет
    u32 width{}, height{}, depth{}, mips{}, array{};
    DXGI_FORMAT format{DXGI_FORMAT_UNKNOWN};
    u32 samples{}, quality{};
    TexUsage usage{TexUsage(0)}; // DEFAULT
    u32 bind{}, cpu{}, misc{};
};

inline bool tex_info(rhi::Resource* r, TexInfo& o)
{
    o = {};
    if (!r)
        return false;
#ifdef XR_RENDER_DG
    xray::render::dg::NativeTexInfo i;
    if (xray::render::dg::texture_info(r, i))
    {
        o = {i.dim, i.width, i.height, i.depth, i.mips, i.array, DXGI_FORMAT(i.format), i.samples, i.quality,
            TexUsage(i.usage), i.bind, i.cpu, i.misc};
        return true;
    }
    return false; // net846: в модуле DG описание - только из реестра (на D3D12/Vulkan GetDesc объекта D3D11 нет)
#else
    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    r->GetType(&dim);
    if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE1D)
    {
        D3D11_TEXTURE1D_DESC d{};
        static_cast<rhi::Texture1D*>(r)->GetDesc(&d);
        o = {1, d.Width, 1, 1, d.MipLevels, d.ArraySize, d.Format, 1, 0, d.Usage, d.BindFlags, d.CPUAccessFlags, d.MiscFlags};
    }
    else if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
    {
        D3D11_TEXTURE2D_DESC d{};
        static_cast<rhi::Texture2D*>(r)->GetDesc(&d);
        o = {2, d.Width, d.Height, 1, d.MipLevels, d.ArraySize, d.Format, d.SampleDesc.Count, d.SampleDesc.Quality, d.Usage,
            d.BindFlags, d.CPUAccessFlags, d.MiscFlags};
    }
    else if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE3D)
    {
        D3D11_TEXTURE3D_DESC d{};
        static_cast<rhi::Texture3D*>(r)->GetDesc(&d);
        o = {3, d.Width, d.Height, d.Depth, d.MipLevels, 1, d.Format, 1, 0, d.Usage, d.BindFlags, d.CPUAccessFlags, d.MiscFlags};
    }
    return o.dim != 0;
#endif
}

// 2D-описание в виде D3D11 (для мест, что хранят D3D_TEXTURE2D_DESC); false - не 2D
inline bool tex2d_desc(rhi::Resource* r, Tex2DDescT& d)
{
    TexInfo i;
    if (!tex_info(r, i) || i.dim != 2)
        return false;
    d = {};
    d.Width = i.width;
    d.Height = i.height;
    d.MipLevels = i.mips;
    d.ArraySize = i.array;
    d.Format = i.format;
    d.SampleDesc.Count = i.samples;
    d.SampleDesc.Quality = i.quality;
    d.Usage = i.usage;
    d.BindFlags = i.bind;
    d.CPUAccessFlags = i.cpu;
    d.MiscFlags = i.misc;
    return true;
}

inline u32 buffer_bytes(rhi::Buffer* b)
{
    if (!b)
        return 0;
#ifdef XR_RENDER_DG
    return xray::render::dg::buffer_bytes(b); // net845: IBuffer - размер у реестра DG
#else
    D3D11_BUFFER_DESC d{};
    b->GetDesc(&d);
    return d.ByteWidth;
#endif
}

// текстура вида со ссылкой (как GetResource): вызывающий отпускает
inline rhi::Resource* view_resource(rhi::View* v)
{
    if (!v)
        return nullptr;
#ifdef XR_RENDER_DG
    xray::render::dg::NativeViewInfo i;
    if (xray::render::dg::view_info(v, i))
    {
        rhi::add_ref(i.texture);
        return i.texture;
    }
    return nullptr; // net846
#else
    rhi::Resource* r = nullptr;
    v->GetResource(&r);
    return r;
#endif
}

// формат и размерность цели/глубины (ключ PSO)
inline void rtv_format(rhi::RTV* v, u32& format, u32& dimension)
{
    format = dimension = 0;
    if (!v)
        return;
#ifdef XR_RENDER_DG
    xray::render::dg::NativeViewInfo i;
    if (xray::render::dg::view_info(v, i))
    {
        format = i.format;
        dimension = i.dimension;
        return;
    }
#else
    D3D11_RENDER_TARGET_VIEW_DESC d{};
    v->GetDesc(&d);
    format = d.Format;
    dimension = d.ViewDimension;
#endif
}

inline void dsv_format(rhi::DSV* v, u32& format, u32& dimension)
{
    format = dimension = 0;
    if (!v)
        return;
#ifdef XR_RENDER_DG
    xray::render::dg::NativeViewInfo i;
    if (xray::render::dg::view_info(v, i))
    {
        format = i.format;
        dimension = i.dimension;
        return;
    }
#else
    D3D11_DEPTH_STENCIL_VIEW_DESC d{};
    v->GetDesc(&d);
    format = d.Format;
    dimension = d.ViewDimension;
#endif
}
} // namespace xray::render::rhi
