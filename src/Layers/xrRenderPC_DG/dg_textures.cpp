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

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xray::render::dg
{
namespace
{
// Текущее число ссылок (внешних) - AddRef/Release атомарны
ULONG refs(IUnknown* u)
{
    u->AddRef();
    return u->Release();
}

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

struct TextureRegistry::Impl
{
    struct Entry
    {
        Diligent::RefCntAutoPtr<Diligent::ITexture> texture;
        ID3D11Resource* native{};
        ULONG own{}; // ссылок на родную текстуру у самого Diligent (текстура и её виды по умолчанию)
    };
    Diligent::RefCntAutoPtr<Diligent::IRenderDeviceD3D11> device;
    // текстуры грузятся и из потоков загрузки; sweep() - главный поток
    mutable std::mutex lock;
    std::vector<Entry> entries;
    std::unordered_map<ID3D11Resource*, std::size_t> index;
    std::size_t cursor{};
    TextureStats stats;

    // убрать запись i (последняя - на её место); обёртку отдать вызывающему
    Diligent::RefCntAutoPtr<Diligent::ITexture> remove(std::size_t i)
    {
        Diligent::RefCntAutoPtr<Diligent::ITexture> t = std::move(entries[i].texture);
        index.erase(entries[i].native);
        if (i + 1 != entries.size())
        {
            entries[i] = std::move(entries.back());
            index[entries[i].native] = i;
        }
        entries.pop_back();
        return t;
    }
};

TextureRegistry::TextureRegistry(Diligent::IRenderDevice* device) : m(std::make_unique<Impl>())
{
    m->device = Diligent::RefCntAutoPtr<Diligent::IRenderDeviceD3D11>(device, Diligent::IID_RenderDeviceD3D11);
}

TextureRegistry::~TextureRegistry() { clear(); }

bool TextureRegistry::wrap(ID3D11Resource* native)
{
    if (!m->device || !native)
        return false;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        if (m->index.count(native))
        {
            ++m->stats.repeated;
            return true;
        }
    }
    using namespace Diligent;
    const ULONG before = refs(native);
    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    native->GetType(&dim);
    RefCntAutoPtr<ITexture> texture;
    // интерфейсы текстур D3D11 наследуют ID3D11Resource - тот же объект, без QueryInterface (не трогает счётчик)
    switch (dim)
    {
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
        m->device->CreateTexture1DFromD3DResource(static_cast<ID3D11Texture1D*>(native), RESOURCE_STATE_UNDEFINED, &texture);
        break;
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D:
        m->device->CreateTexture2DFromD3DResource(static_cast<ID3D11Texture2D*>(native), RESOURCE_STATE_UNDEFINED, &texture);
        break;
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
        m->device->CreateTexture3DFromD3DResource(static_cast<ID3D11Texture3D*>(native), RESOURCE_STATE_UNDEFINED, &texture);
        break;
    default: break;
    }
    const ULONG after = refs(native);
    std::lock_guard<std::mutex> guard(m->lock);
    // Diligent обязан держать текстуру; иначе не по чему судить, отпустил ли её движок
    if (!texture || after <= before)
    {
        ++m->stats.failed;
        return false;
    }
    if (m->index.count(native)) // другой поток успел раньше
    {
        ++m->stats.repeated;
        return true;
    }
    m->index[native] = m->entries.size();
    m->entries.push_back({std::move(texture), native, after - before});
    ++m->stats.wrapped;
    ++m->stats.alive;
    return true;
}

ID3D11Texture2D* TextureRegistry::create2d(const D3D11_TEXTURE2D_DESC& d, const char* name)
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
    return static_cast<ID3D11Texture2D*>(create(tc, name));
}

ID3D11Resource* TextureRegistry::create(const TextureCreate& c, const char* name)
{
    using namespace Diligent;
    const TEXTURE_FORMAT format = to_tex_format(static_cast<DXGI_FORMAT>(c.dxgi_format));
    const bool cube = (c.misc & D3D11_RESOURCE_MISC_TEXTURECUBE) != 0;
    // прочие флаги (GENERATE_MIPS, SHARED…), качество MSAA с особым шаблоном, незнакомый формат - движок сам
    const bool ok = m->device && format != TEX_FORMAT_UNKNOWN && c.quality == 0 &&
        (c.misc & ~std::uint32_t(D3D11_RESOURCE_MISC_TEXTURECUBE)) == 0 && (!cube || c.array_size % 6 == 0) &&
        c.mip_levels > 0 && (c.usage != D3D11_USAGE_IMMUTABLE || c.subs);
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
    case D3D11_USAGE_IMMUTABLE: td.Usage = USAGE_IMMUTABLE; break;
    case D3D11_USAGE_DYNAMIC: td.Usage = USAGE_DYNAMIC; break;
    case D3D11_USAGE_STAGING: td.Usage = USAGE_STAGING; break;
    default: td.Usage = USAGE_DEFAULT; break;
    }
    td.BindFlags = BIND_NONE;
    if (c.bind & D3D11_BIND_SHADER_RESOURCE)
        td.BindFlags |= BIND_SHADER_RESOURCE;
    if (c.bind & D3D11_BIND_RENDER_TARGET)
        td.BindFlags |= BIND_RENDER_TARGET;
    if (c.bind & D3D11_BIND_DEPTH_STENCIL)
        td.BindFlags |= BIND_DEPTH_STENCIL;
    if (c.bind & D3D11_BIND_UNORDERED_ACCESS)
        td.BindFlags |= BIND_UNORDERED_ACCESS;
    td.CPUAccessFlags = CPU_ACCESS_NONE;
    if (c.cpu_access & D3D11_CPU_ACCESS_WRITE)
        td.CPUAccessFlags |= CPU_ACCESS_WRITE;
    if (c.cpu_access & D3D11_CPU_ACCESS_READ)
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
    RefCntAutoPtr<ITextureD3D11> t11(texture, IID_TextureD3D11);
    ID3D11Resource* native = t11 ? t11->GetD3D11Texture() : nullptr;
    std::lock_guard<std::mutex> guard(m->lock);
    if (!native)
    {
        ++m->stats.create_failed;
        return nullptr;
    }
    // доля Diligent (текстура и её виды по умолчанию) - до ссылки движка; ниже неё - движок отпустил
    const ULONG own = refs(native);
    native->AddRef();
    m->index[native] = m->entries.size();
    m->entries.push_back({std::move(texture), native, own});
    ++m->stats.created;
    ++m->stats.alive;
    return native;
}

ID3D11Resource* TextureRegistry::create_immutable(const TextureInit& init, const char* name)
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
    RefCntAutoPtr<ITextureD3D11> t11(texture, IID_TextureD3D11);
    ID3D11Resource* native = t11 ? t11->GetD3D11Texture() : nullptr;
    std::lock_guard<std::mutex> guard(m->lock);
    if (!native)
    {
        ++m->stats.load_failed;
        return nullptr;
    }
    const ULONG own = refs(native);
    native->AddRef();
    m->index[native] = m->entries.size();
    m->entries.push_back({std::move(texture), native, own});
    ++m->stats.loaded;
    ++m->stats.alive;
    return native;
}

ID3D11View* TextureRegistry::create_view(ID3D11Resource* native, const ViewCreate& v)
{
    using namespace Diligent;
    ITexture* texture = native ? find(native) : nullptr;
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
    RefCntAutoPtr<ITextureViewD3D11> v11(view, IID_TextureViewD3D11);
    ID3D11View* native_view = v11 ? v11->GetD3D11View() : nullptr;
    std::lock_guard<std::mutex> guard(m->lock);
    if (!native_view)
    {
        ++m->stats.views_native;
        return nullptr;
    }
    native_view->AddRef(); // ссылка движка; обёртка Diligent уходит с view
    ++m->stats.views;
    return native_view;
}

Diligent::ITexture* TextureRegistry::find(ID3D11Resource* native) const
{
    std::lock_guard<std::mutex> guard(m->lock);
    const auto it = m->index.find(native);
    return it == m->index.end() ? nullptr : m->entries[it->second].texture.RawPtr();
}

std::uint32_t TextureRegistry::sweep(std::uint32_t budget)
{
    std::vector<Diligent::RefCntAutoPtr<Diligent::ITexture>> drop;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        for (std::uint32_t n = 0; n < budget && !m->entries.empty(); ++n)
        {
            if (m->cursor >= m->entries.size())
                m->cursor = 0;
            Impl::Entry& e = m->entries[m->cursor];
            ++m->stats.checked;
            // ниже доли Diligent счётчик не падает, пока обёртка жива; ровно она - движок отпустил всё
            if (refs(e.native) <= e.own)
                drop.push_back(m->remove(m->cursor)); // на место - последняя, курсор не двигаем
            else
                ++m->cursor;
        }
        m->stats.dropped += drop.size();
        m->stats.alive = static_cast<std::uint32_t>(m->entries.size());
    }
    // обёртки - вне замка: с ними уходят виды и сама текстура
    const auto n = static_cast<std::uint32_t>(drop.size());
    drop.clear();
    return n;
}

bool TextureRegistry::forget(ID3D11Resource* native)
{
    Diligent::RefCntAutoPtr<Diligent::ITexture> drop;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        const auto it = m->index.find(native);
        if (it == m->index.end())
            return false;
        const std::size_t i = it->second;
        drop = m->remove(i);
        if (m->cursor > i && m->cursor > 0)
            --m->cursor; // не обязательно точно: проход всё равно круговой
        ++m->stats.forgotten;
        m->stats.alive = static_cast<std::uint32_t>(m->entries.size());
    }
    return true; // обёртка уходит здесь, вне замка
}

std::uint32_t TextureRegistry::sweep_budget() const
{
    std::lock_guard<std::mutex> guard(m->lock);
    return std::max<std::uint32_t>(32, static_cast<std::uint32_t>(m->entries.size() / 30));
}

TextureStats TextureRegistry::stats() const
{
    std::lock_guard<std::mutex> guard(m->lock);
    return m->stats;
}

std::uint32_t TextureRegistry::clear()
{
    std::vector<Impl::Entry> drop;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        drop.swap(m->entries);
        m->index.clear();
        m->cursor = 0;
        m->stats.alive = 0;
    }
    return static_cast<std::uint32_t>(drop.size());
}
} // namespace xray::render::dg
