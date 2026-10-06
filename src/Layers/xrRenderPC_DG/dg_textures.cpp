// net424 (B4, DG фаза 2.2 (б)): текстуры движка в обёртках Diligent - см. dg_textures.h.
// Без предкомпилированного заголовка и без xrCore (как dg_buffers.cpp).
// min/max из windows.h ломают заголовки Diligent
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>

#include "RenderDeviceD3D11.h"
#include "TextureD3D11.h"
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
} // namespace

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
