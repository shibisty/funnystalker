// net424 (B4, DG фаза 2.2 (б)): текстуры движка в обёртках Diligent - см. dg_textures.h.
// Без предкомпилированного заголовка и без xrCore (как dg_buffers.cpp).
// min/max из windows.h ломают заголовки Diligent
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>

#include "RenderDeviceD3D11.h"
#include "TextureD3D11.h"
#include "TextureViewD3D11.h"
#include "RefCntAutoPtr.hpp"

#include "dg_textures.h"
#include "Engine/Render/xrRender/RhiResourceDesc.h" // net858

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>
#include <unordered_set>

namespace xray::render::dg
{
namespace
{

// net791: форматы целей кадра движка (dx11TextureUtils::ConvertTextureFormat и глубина CRT::create)
Diligent::TEXTURE_FORMAT to_tex_format(DXGI_FORMAT f)
{
    using namespace Diligent;
    switch (f)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM: return TEX_FORMAT_RGBA8_UNORM;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return TEX_FORMAT_RGBA8_UNORM_SRGB;
    case DXGI_FORMAT_B8G8R8A8_UNORM: return TEX_FORMAT_BGRA8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_UNORM: return TEX_FORMAT_BGRX8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return TEX_FORMAT_RGB10A2_UNORM;
    case DXGI_FORMAT_R11G11B10_FLOAT: return TEX_FORMAT_R11G11B10_FLOAT;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return TEX_FORMAT_RGBA16_FLOAT;
    case DXGI_FORMAT_R16G16B16A16_UNORM: return TEX_FORMAT_RGBA16_UNORM;
    case DXGI_FORMAT_R16G16B16A16_SNORM: return TEX_FORMAT_RGBA16_SNORM;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return TEX_FORMAT_RGBA32_FLOAT;
    case DXGI_FORMAT_R32G32_FLOAT: return TEX_FORMAT_RG32_FLOAT;
    case DXGI_FORMAT_R16G16_FLOAT: return TEX_FORMAT_RG16_FLOAT;
    case DXGI_FORMAT_R16G16_UNORM: return TEX_FORMAT_RG16_UNORM;
    case DXGI_FORMAT_R16G16_SNORM: return TEX_FORMAT_RG16_SNORM;
    case DXGI_FORMAT_R8G8_UNORM: return TEX_FORMAT_RG8_UNORM;
    case DXGI_FORMAT_R32_FLOAT: return TEX_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R16_FLOAT: return TEX_FORMAT_R16_FLOAT;
    case DXGI_FORMAT_R16_UNORM: return TEX_FORMAT_R16_UNORM;
    case DXGI_FORMAT_R8_UNORM: return TEX_FORMAT_R8_UNORM;
    case DXGI_FORMAT_R32_UINT: return TEX_FORMAT_R32_UINT;
    case DXGI_FORMAT_R24G8_TYPELESS: return TEX_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_R32_TYPELESS: return TEX_FORMAT_R32_TYPELESS;
    case DXGI_FORMAT_R16_TYPELESS: return TEX_FORMAT_R16_TYPELESS;
    case DXGI_FORMAT_R32G8X24_TYPELESS: return TEX_FORMAT_R32G8X24_TYPELESS;
    // net793: форматы текстур из файлов (DDS)
    case DXGI_FORMAT_BC1_UNORM: return TEX_FORMAT_BC1_UNORM;
    case DXGI_FORMAT_BC1_UNORM_SRGB: return TEX_FORMAT_BC1_UNORM_SRGB;
    case DXGI_FORMAT_BC2_UNORM: return TEX_FORMAT_BC2_UNORM;
    case DXGI_FORMAT_BC2_UNORM_SRGB: return TEX_FORMAT_BC2_UNORM_SRGB;
    case DXGI_FORMAT_BC3_UNORM: return TEX_FORMAT_BC3_UNORM;
    case DXGI_FORMAT_BC3_UNORM_SRGB: return TEX_FORMAT_BC3_UNORM_SRGB;
    case DXGI_FORMAT_BC4_UNORM: return TEX_FORMAT_BC4_UNORM;
    case DXGI_FORMAT_BC4_SNORM: return TEX_FORMAT_BC4_SNORM;
    case DXGI_FORMAT_BC5_UNORM: return TEX_FORMAT_BC5_UNORM;
    case DXGI_FORMAT_BC5_SNORM: return TEX_FORMAT_BC5_SNORM;
    case DXGI_FORMAT_BC6H_UF16: return TEX_FORMAT_BC6H_UF16;
    case DXGI_FORMAT_BC6H_SF16: return TEX_FORMAT_BC6H_SF16;
    case DXGI_FORMAT_BC7_UNORM: return TEX_FORMAT_BC7_UNORM;
    case DXGI_FORMAT_BC7_UNORM_SRGB: return TEX_FORMAT_BC7_UNORM_SRGB;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return TEX_FORMAT_BGRA8_UNORM_SRGB;
    case DXGI_FORMAT_B5G6R5_UNORM: return TEX_FORMAT_B5G6R5_UNORM;
    case DXGI_FORMAT_B5G5R5A1_UNORM: return TEX_FORMAT_B5G5R5A1_UNORM;
    case DXGI_FORMAT_R8G8_SNORM: return TEX_FORMAT_RG8_SNORM;
    case DXGI_FORMAT_R8G8B8A8_SNORM: return TEX_FORMAT_RGBA8_SNORM;
    case DXGI_FORMAT_A8_UNORM: return TEX_FORMAT_A8_UNORM;
    // net796: форматы видов глубины
    case DXGI_FORMAT_D24_UNORM_S8_UINT: return TEX_FORMAT_D24_UNORM_S8_UINT;
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: return TEX_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT: return TEX_FORMAT_D32_FLOAT;
    case DXGI_FORMAT_D16_UNORM: return TEX_FORMAT_D16_UNORM;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return TEX_FORMAT_D32_FLOAT_S8X24_UINT;
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: return TEX_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    default: return TEX_FORMAT_UNKNOWN;
    }
}
} // namespace

// net805 (A3.5.2.1): формат цели/глубины для PSO (dg_pso.cpp)
std::uint16_t tex_format_from_dxgi(int dxgi) { return static_cast<std::uint16_t>(to_tex_format(static_cast<DXGI_FORMAT>(dxgi))); }

namespace
{
// net847 (A3.5.4.3e2): формат DXGI по формату Diligent - обратная таблица to_tex_format (движку описания - в виде D3D11)
std::uint32_t dxgi_of(Diligent::TEXTURE_FORMAT f)
{
    static std::uint32_t table[256]{};
    static const bool built = [] {
        for (int d = 1; d < 200; ++d)
        {
            const Diligent::TEXTURE_FORMAT t = to_tex_format(static_cast<DXGI_FORMAT>(d));
            if (t != Diligent::TEX_FORMAT_UNKNOWN && unsigned(t) < 256 && !table[t])
                table[t] = std::uint32_t(d);
        }
        return true;
    }();
    (void)built;
    return unsigned(f) < 256 ? table[f] : 0u;
}
} // namespace

struct TextureRegistry::Impl
{
    Diligent::RefCntAutoPtr<Diligent::IRenderDevice> device;
    mutable std::mutex lock; // счётчики: текстуры создаются и из потоков загрузки
    TextureStats stats;
};

TextureRegistry::TextureRegistry(Diligent::IRenderDevice* device) : m(std::make_unique<Impl>())
{
    m->device = device;
}

TextureRegistry::~TextureRegistry() = default;

Diligent::ITexture* TextureRegistry::adopt(Diligent::ITexture* texture)
{
    if (texture)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        ++m->stats.adopted;
    }
    return texture;
}

Diligent::ITexture* TextureRegistry::create2d(const xray::render::rhi::Texture2DDesc& d, const char* name) // net858
{
    TextureCreate tc;
    tc.dimension = 2;
    tc.width = d.Width;
    tc.height = d.Height;
    tc.array_size = d.ArraySize;
    tc.mip_levels = d.MipLevels;
    tc.dxgi_format = int(d.Format);
    tc.samples = d.SampleDesc.Count;
    tc.quality = d.SampleDesc.Quality;
    tc.usage = int(d.Usage);
    tc.bind = d.BindFlags;
    tc.cpu_access = d.CPUAccessFlags;
    tc.misc = d.MiscFlags;
    return create(tc, name);
}

Diligent::ITexture* TextureRegistry::create(const TextureCreate& c, const char* name)
{
    using namespace Diligent;
    const TEXTURE_FORMAT format = to_tex_format(static_cast<DXGI_FORMAT>(c.dxgi_format));
    const bool cube = (c.misc & xray::render::rhi::RESOURCE_MISC_TEXTURECUBE) != 0;
    // прочие флаги (GENERATE_MIPS, SHARED…), качество MSAA с особым шаблоном, незнакомый формат - движок сам
    const bool ok = m->device && format != TEX_FORMAT_UNKNOWN && c.quality == 0 &&
        (c.misc & ~std::uint32_t(xray::render::rhi::RESOURCE_MISC_TEXTURECUBE)) == 0 && (!cube || c.array_size % 6 == 0) &&
        c.mip_levels > 0 && (c.usage != xray::render::rhi::USAGE_IMMUTABLE || c.subs);
    if (!ok)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        ++m->stats.create_failed;
        return nullptr;
    }
    TextureDesc td;
    td.Name = name;
    switch (c.dimension)
    {
    case 1: td.Type = c.array_size > 1 ? RESOURCE_DIM_TEX_1D_ARRAY : RESOURCE_DIM_TEX_1D; break;
    case 3: td.Type = RESOURCE_DIM_TEX_3D; break;
    default:
        td.Type = cube ? (c.array_size > 6 ? RESOURCE_DIM_TEX_CUBE_ARRAY : RESOURCE_DIM_TEX_CUBE) :
                         (c.array_size > 1 ? RESOURCE_DIM_TEX_2D_ARRAY : RESOURCE_DIM_TEX_2D);
        break;
    }
    td.Width = c.width;
    td.Height = c.dimension == 1 ? 1 : c.height;
    if (c.dimension == 3)
        td.Depth = c.depth;
    else
        td.ArraySize = c.array_size;
    td.MipLevels = c.mip_levels;
    td.Format = format;
    td.SampleCount = c.samples ? c.samples : 1;
    switch (c.usage)
    {
    case xray::render::rhi::USAGE_IMMUTABLE: td.Usage = USAGE_IMMUTABLE; break;
    case xray::render::rhi::USAGE_DYNAMIC: td.Usage = USAGE_DYNAMIC; break;
    case xray::render::rhi::USAGE_STAGING: td.Usage = USAGE_STAGING; break;
    default: td.Usage = USAGE_DEFAULT; break;
    }
    td.BindFlags = BIND_NONE;
    if (c.bind & xray::render::rhi::BIND_SHADER_RESOURCE)
        td.BindFlags |= BIND_SHADER_RESOURCE;
    if (c.bind & xray::render::rhi::BIND_RENDER_TARGET)
        td.BindFlags |= BIND_RENDER_TARGET;
    if (c.bind & xray::render::rhi::BIND_DEPTH_STENCIL)
        td.BindFlags |= BIND_DEPTH_STENCIL;
    if (c.bind & xray::render::rhi::BIND_UNORDERED_ACCESS)
        td.BindFlags |= BIND_UNORDERED_ACCESS;
    td.CPUAccessFlags = CPU_ACCESS_NONE;
    if (c.cpu_access & xray::render::rhi::CPU_ACCESS_WRITE)
        td.CPUAccessFlags |= CPU_ACCESS_WRITE;
    if (c.cpu_access & xray::render::rhi::CPU_ACCESS_READ)
        td.CPUAccessFlags |= CPU_ACCESS_READ;
    std::vector<TextureSubResData> subs;
    TextureData data;
    if (c.subs)
    {
        const std::uint32_t arrays = c.dimension == 3 ? 1 : c.array_size;
        subs.resize(std::size_t(arrays) * c.mip_levels);
        for (std::size_t i = 0; i < subs.size(); ++i)
        {
            subs[i].pData = c.subs[i].data;
            subs[i].Stride = c.subs[i].row_pitch;
            subs[i].DepthStride = c.subs[i].slice_pitch;
        }
        data.pSubResources = subs.data();
        data.NumSubresources = static_cast<Uint32>(subs.size());
    }
    RefCntAutoPtr<ITexture> texture;
    m->device->CreateTexture(td, c.subs ? &data : nullptr, &texture);
    std::lock_guard<std::mutex> guard(m->lock);
    if (!texture)
    {
        ++m->stats.create_failed;
        return nullptr;
    }
    ++m->stats.created;
    return texture.Detach(); // net847: ссылка движка (rhi::Texture)
}

Diligent::ITexture* TextureRegistry::create_immutable(const TextureInit& init, const char* name)
{
    using namespace Diligent;
    const TEXTURE_FORMAT format = to_tex_format(static_cast<DXGI_FORMAT>(init.dxgi_format));
    if (!m->device || format == TEX_FORMAT_UNKNOWN || !init.subs || !init.mip_levels || !init.array_size ||
        (init.cube && init.array_size % 6) || (init.volume && init.array_size != 1))
    {
        std::lock_guard<std::mutex> guard(m->lock);
        ++m->stats.load_failed;
        return nullptr;
    }
    TextureDesc td;
    td.Name = name;
    if (init.volume)
        td.Type = RESOURCE_DIM_TEX_3D;
    else if (init.cube)
        td.Type = init.array_size > 6 ? RESOURCE_DIM_TEX_CUBE_ARRAY : RESOURCE_DIM_TEX_CUBE;
    else
        td.Type = init.array_size > 1 ? RESOURCE_DIM_TEX_2D_ARRAY : RESOURCE_DIM_TEX_2D;
    td.Width = init.width;
    td.Height = init.height;
    if (init.volume)
        td.Depth = init.depth;
    else
        td.ArraySize = init.array_size;
    td.MipLevels = init.mip_levels;
    td.Format = format;
    td.Usage = USAGE_IMMUTABLE;
    td.BindFlags = BIND_SHADER_RESOURCE;
    const std::uint32_t count = init.array_size * init.mip_levels;
    std::vector<TextureSubResData> subs(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        subs[i].pData = init.subs[i].data;
        subs[i].Stride = init.subs[i].row_pitch;
        subs[i].DepthStride = init.subs[i].slice_pitch;
    }
    TextureData data{subs.data(), count};
    RefCntAutoPtr<ITexture> texture;
    m->device->CreateTexture(td, &data, &texture);
    std::lock_guard<std::mutex> guard(m->lock);
    if (!texture)
    {
        ++m->stats.load_failed;
        return nullptr;
    }
    ++m->stats.loaded;
    return texture.Detach();
}

Diligent::ITextureView* TextureRegistry::create_view(Diligent::ITexture* texture, const ViewCreate& v)
{
    using namespace Diligent;
    TEXTURE_FORMAT format = TEX_FORMAT_UNKNOWN;
    if (v.dxgi_format)
        format = to_tex_format(static_cast<DXGI_FORMAT>(v.dxgi_format));
    if (!texture || (v.dxgi_format && format == TEX_FORMAT_UNKNOWN))
    {
        std::lock_guard<std::mutex> guard(m->lock);
        ++m->stats.views_native;
        return nullptr;
    }
    TextureViewDesc vd;
    static constexpr TEXTURE_VIEW_TYPE kinds[] = {TEXTURE_VIEW_SHADER_RESOURCE, TEXTURE_VIEW_RENDER_TARGET,
        TEXTURE_VIEW_DEPTH_STENCIL, TEXTURE_VIEW_UNORDERED_ACCESS};
    vd.ViewType = kinds[v.kind & 3];
    static constexpr RESOURCE_DIMENSION dims[] = {RESOURCE_DIM_UNDEFINED, RESOURCE_DIM_TEX_1D,
        RESOURCE_DIM_TEX_1D_ARRAY, RESOURCE_DIM_TEX_2D, RESOURCE_DIM_TEX_2D_ARRAY, RESOURCE_DIM_TEX_3D,
        RESOURCE_DIM_TEX_CUBE, RESOURCE_DIM_TEX_CUBE_ARRAY};
    vd.TextureDim = dims[(v.dimension >= 0 && v.dimension <= 7) ? v.dimension : 0];
    // net1145: SRV одного среза массива (srv_per_slice: каскады теней солнца, s_smap в шейдере - Texture2D) - на Vulkan
    // вид обязан быть 2D, иначе выборка не определена (тени нулевые, сцена тёмная); D3D терпел массив из одного среза
    if (vd.ViewType == TEXTURE_VIEW_SHADER_RESOURCE && vd.TextureDim == RESOURCE_DIM_TEX_2D_ARRAY && v.slices == 1 &&
        texture->GetDesc().ArraySize > 1 && m->device && m->device->GetDeviceInfo().IsVulkanDevice())
        vd.TextureDim = RESOURCE_DIM_TEX_2D;
    vd.Format = format;
    vd.MostDetailedMip = v.first_mip;
    vd.NumMipLevels = v.mips;
    if (vd.TextureDim == RESOURCE_DIM_TEX_3D)
    {
        vd.FirstDepthSlice = v.first_slice;
        vd.NumDepthSlices = v.slices;
    }
    else
    {
        vd.FirstArraySlice = v.first_slice;
        vd.NumArraySlices = v.slices;
    }
    if (vd.ViewType == TEXTURE_VIEW_UNORDERED_ACCESS)
        vd.AccessFlags = UAV_ACCESS_FLAG_READ_WRITE;
    RefCntAutoPtr<ITextureView> view;
    texture->CreateView(vd, &view);
    std::lock_guard<std::mutex> guard(m->lock);
    if (!view)
    {
        ++m->stats.views_native;
        return nullptr;
    }
    ++m->stats.views;
    return view.Detach(); // ссылка движка (rhi::SRV/RTV/DSV/UAV)
}

bool TextureRegistry::info(Diligent::ITexture* t, NativeTexInfo& o) const
{
    using namespace Diligent;
    o = {};
    if (!t)
        return false;
    const TextureDesc& d = t->GetDesc();
    switch (d.Type)
    {
    case RESOURCE_DIM_TEX_1D:
    case RESOURCE_DIM_TEX_1D_ARRAY: o.dim = 1; break;
    case RESOURCE_DIM_TEX_3D: o.dim = 3; break;
    default: o.dim = 2; break;
    }
    const bool cube = d.Type == RESOURCE_DIM_TEX_CUBE || d.Type == RESOURCE_DIM_TEX_CUBE_ARRAY;
    o.width = d.Width;
    o.height = o.dim == 1 ? 1 : d.Height;
    o.depth = o.dim == 3 ? d.Depth : 1;
    o.array = o.dim == 3 ? 1 : d.ArraySize;
    o.mips = d.MipLevels;
    o.format = dxgi_of(d.Format);
    o.samples = d.SampleCount;
    o.quality = 0;
    switch (d.Usage)
    {
    case USAGE_IMMUTABLE: o.usage = xray::render::rhi::USAGE_IMMUTABLE; break;
    case USAGE_DYNAMIC: o.usage = xray::render::rhi::USAGE_DYNAMIC; break;
    case USAGE_STAGING: o.usage = xray::render::rhi::USAGE_STAGING; break;
    default: o.usage = xray::render::rhi::USAGE_DEFAULT; break;
    }
    o.bind = ((d.BindFlags & BIND_SHADER_RESOURCE) ? xray::render::rhi::BIND_SHADER_RESOURCE : 0u) |
        ((d.BindFlags & BIND_RENDER_TARGET) ? xray::render::rhi::BIND_RENDER_TARGET : 0u) |
        ((d.BindFlags & BIND_DEPTH_STENCIL) ? xray::render::rhi::BIND_DEPTH_STENCIL : 0u) |
        ((d.BindFlags & BIND_UNORDERED_ACCESS) ? xray::render::rhi::BIND_UNORDERED_ACCESS : 0u);
    o.cpu = ((d.CPUAccessFlags & CPU_ACCESS_WRITE) ? xray::render::rhi::CPU_ACCESS_WRITE : 0u) |
        ((d.CPUAccessFlags & CPU_ACCESS_READ) ? xray::render::rhi::CPU_ACCESS_READ : 0u);
    o.misc = (cube ? xray::render::rhi::RESOURCE_MISC_TEXTURECUBE : 0u) |
        ((d.MiscFlags & MISC_TEXTURE_FLAG_GENERATE_MIPS) ? xray::render::rhi::RESOURCE_MISC_GENERATE_MIPS : 0u);
    return true;
}

bool TextureRegistry::view_info(Diligent::ITextureView* v, NativeViewInfo& o) const
{
    using namespace Diligent;
    o = {};
    if (!v)
        return false;
    const TextureViewDesc& d = v->GetDesc();
    ITexture* t = v->GetTexture();
    o.texture = t;
    switch (d.ViewType)
    {
    case TEXTURE_VIEW_SHADER_RESOURCE: o.kind = 0; break;
    case TEXTURE_VIEW_RENDER_TARGET: o.kind = 1; break;
    case TEXTURE_VIEW_DEPTH_STENCIL:
    case TEXTURE_VIEW_READ_ONLY_DEPTH_STENCIL: o.kind = 2; break;
    default: o.kind = 3; break;
    }
    o.format = dxgi_of(d.Format != TEX_FORMAT_UNKNOWN ? d.Format : (t ? t->GetDesc().Format : TEX_FORMAT_UNKNOWN));
    const bool ms = t && t->GetDesc().SampleCount > 1;
    // размерность вида D3D11 (SRV/RTV/UAV: 1D=2, 1D массив=3, 2D=4, 2D массив=5, 2DMS=6, 2DMS массив=7, 3D=8, куб=9,
    // массив кубов=10; DSV: 1D=1, 1D массив=2, 2D=3, 2D массив=4, 2DMS=5, 2DMS массив=6)
    unsigned dim = 0;
    switch (d.TextureDim)
    {
    case RESOURCE_DIM_TEX_1D: dim = 2; break;
    case RESOURCE_DIM_TEX_1D_ARRAY: dim = 3; break;
    case RESOURCE_DIM_TEX_2D: dim = ms ? 6 : 4; break;
    case RESOURCE_DIM_TEX_2D_ARRAY: dim = ms ? 7 : 5; break;
    case RESOURCE_DIM_TEX_3D: dim = 8; break;
    case RESOURCE_DIM_TEX_CUBE: dim = 9; break;
    case RESOURCE_DIM_TEX_CUBE_ARRAY: dim = 10; break;
    default: break;
    }
    if (o.kind == 2 && dim >= 2 && dim <= 7)
        dim -= 1;
    o.dimension = dim;
    return true;
}

TextureStats TextureRegistry::stats() const
{
    std::lock_guard<std::mutex> guard(m->lock);
    return m->stats;
}
} // namespace xray::render::dg
