// net422 (B4, DG фаза 2.2): буферы движка через Diligent - см. dg_buffers.h.
// Без предкомпилированного заголовка и без xrCore (как dg_diligent.cpp - свои определения Diligent).
// min/max из windows.h ломают заголовки Diligent
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>

// имена вроде Buffer.h есть и у движка: через заголовки D3D11 Diligent (они включают общие по относительному пути)
#include "BufferD3D11.h"
#include "RenderDeviceD3D11.h"
#include "RefCntAutoPtr.hpp"

#include "dg_buffers.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <tuple>
#include <unordered_map>

namespace xray::render::dg
{
struct BufferRegistry::Impl
{
    struct Entry
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        std::uint32_t size{};
        bool dynamic{};
        buffer_kind kind{}; // net423
    };
    Diligent::RefCntAutoPtr<Diligent::IRenderDevice> device;
    // буферы создаются и из потоков загрузки
    mutable std::mutex lock;
    std::unordered_map<ID3D11Buffer*, Entry> live;
    std::unordered_map<Diligent::IBuffer*, Entry> objects; // net845: учёт без ссылки (Entry::buffer пуст)
    BufferStats stats;
};

BufferRegistry::BufferRegistry(Diligent::IRenderDevice* device) : m(std::make_unique<Impl>())
{
    m->device = device;
}

BufferRegistry::~BufferRegistry() { clear(); }

namespace
{
Diligent::RefCntAutoPtr<Diligent::IBuffer> make_buffer(Diligent::IRenderDevice* device, buffer_kind kind,
    std::uint32_t size, bool dynamic, const void* data, const char* name)
{
    using namespace Diligent;
    BufferDesc desc;
    desc.Name = name ? name :
        kind == buffer_kind::vertex ? "xr vertex buffer" :
        kind == buffer_kind::index  ? "xr index buffer" :
                                      "xr constant buffer";
    desc.Size = size;
    desc.BindFlags = kind == buffer_kind::vertex ? BIND_VERTEX_BUFFER :
        kind == buffer_kind::index               ? BIND_INDEX_BUFFER :
                                                   BIND_UNIFORM_BUFFER;
    // как dx11BufferUtils::CreateBuffer: динамический - запись ЦП (Map DISCARD/NO_OVERWRITE), иначе DEFAULT
    // net852 (A3.5.4.4c): на D3D12/Vulkan потоки вершин/индексов - DEFAULT (запись - UpdateBuffer, dg::map_stream):
    // динамическая память Diligent там своя у контекста и кадра, а кольцо движка живёт между кадрами и контекстами
    if (dynamic && kind != buffer_kind::constant && device->GetDeviceInfo().Type != RENDER_DEVICE_TYPE_D3D11)
        dynamic = false;
    desc.Usage = dynamic ? USAGE_DYNAMIC : USAGE_DEFAULT;
    desc.CPUAccessFlags = dynamic ? CPU_ACCESS_WRITE : CPU_ACCESS_NONE;

    BufferData init;
    const bool with_data = data && !dynamic; // у USAGE_DYNAMIC начальных данных не бывает (как и у движка)
    if (with_data)
    {
        init.pData = data;
        init.DataSize = size;
    }
    RefCntAutoPtr<IBuffer> buffer;
    device->CreateBuffer(desc, with_data ? &init : nullptr, &buffer);
    return buffer;
}
} // namespace

ID3D11Buffer* BufferRegistry::create(
    buffer_kind kind, std::uint32_t size, bool dynamic, const void* data, const char* name)
{
    if (!m->device || !size)
        return nullptr;
    using namespace Diligent;
    RefCntAutoPtr<IBuffer> buffer = make_buffer(m->device, kind, size, dynamic, data, name);
    RefCntAutoPtr<IBufferD3D11> b11(buffer, IID_BufferD3D11);
    ID3D11Buffer* native = b11 ? b11->GetD3D11Buffer() : nullptr;
    std::lock_guard<std::mutex> guard(m->lock);
    if (!native)
    {
        ++m->stats.failed;
        return nullptr;
    }
    native->AddRef(); // ссылка движка; вторую держит объект Diligent
    Impl::Entry& e = m->live[native];
    e.buffer = std::move(buffer);
    e.size = size;
    e.dynamic = dynamic;
    e.kind = kind;
    ++m->stats.created;
    ++m->stats.alive;
    m->stats.alive_bytes += size;
    m->stats.alive_dynamic += dynamic ? 1 : 0;
    return native;
}

bool BufferRegistry::release(ID3D11Buffer* buffer)
{
    if (!buffer)
        return false;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> drop;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        const auto it = m->live.find(buffer);
        if (it == m->live.end())
            return false;
        drop = std::move(it->second.buffer);
        ++m->stats.released;
        --m->stats.alive;
        m->stats.alive_bytes -= it->second.size;
        m->stats.alive_dynamic -= it->second.dynamic ? 1 : 0;
        m->live.erase(it);
    }
    buffer->Release(); // ссылка движка
    drop.Release(); // объект Diligent - с ним и родной буфер, если больше никто не держит
    return true;
}

Diligent::IBuffer* BufferRegistry::create_object(
    buffer_kind kind, std::uint32_t size, bool dynamic, const void* data, const char* name)
{
    if (!m->device || !size)
        return nullptr;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer = make_buffer(m->device, kind, size, dynamic, data, name);
    std::lock_guard<std::mutex> guard(m->lock);
    if (!buffer)
    {
        ++m->stats.failed;
        return nullptr;
    }
    Impl::Entry& e = m->objects[buffer.RawPtr()];
    e.size = size;
    e.dynamic = dynamic;
    e.kind = kind;
    ++m->stats.created;
    ++m->stats.alive;
    m->stats.alive_bytes += size;
    m->stats.alive_dynamic += dynamic ? 1 : 0;
    return buffer.Detach();
}

bool BufferRegistry::release_object(Diligent::IBuffer* buffer)
{
    if (!buffer)
        return false;
    bool ours = false;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        const auto it = m->objects.find(buffer);
        if (it != m->objects.end())
        {
            ours = true;
            ++m->stats.released;
            --m->stats.alive;
            m->stats.alive_bytes -= it->second.size;
            m->stats.alive_dynamic -= it->second.dynamic ? 1 : 0;
            m->objects.erase(it);
        }
    }
    buffer->Release();
    return ours;
}

std::uint32_t BufferRegistry::object_bytes(Diligent::IBuffer* buffer) const
{
    std::lock_guard<std::mutex> guard(m->lock);
    const auto it = m->objects.find(buffer);
    return it == m->objects.end() ? 0 : it->second.size;
}

Diligent::IBuffer* BufferRegistry::find(ID3D11Buffer* buffer) const
{
    std::lock_guard<std::mutex> guard(m->lock);
    const auto it = m->live.find(buffer);
    return it == m->live.end() ? nullptr : it->second.buffer.RawPtr();
}

std::uint32_t BufferRegistry::bytes(ID3D11Buffer* buffer) const
{
    std::lock_guard<std::mutex> guard(m->lock);
    const auto it = m->live.find(buffer);
    return it == m->live.end() ? 0 : it->second.size;
}

bool BufferRegistry::owns(ID3D11Buffer* buffer) const
{
    std::lock_guard<std::mutex> guard(m->lock);
    return m->live.count(buffer) != 0;
}

BufferStats BufferRegistry::stats() const
{
    std::lock_guard<std::mutex> guard(m->lock);
    return m->stats;
}

std::vector<BufferGroup> BufferRegistry::alive_groups() const
{
    std::map<std::tuple<int, std::uint32_t, bool>, std::uint32_t> groups;
    {
        std::lock_guard<std::mutex> guard(m->lock);
        for (const auto& [native, e] : m->live) // native - не нужен
        {
            ++groups[{int(e.kind), e.size, e.dynamic}];
        }
        for (const auto& [obj, e] : m->objects) // net845
            ++groups[{int(e.kind), e.size, e.dynamic}];
    }
    std::vector<BufferGroup> out;
    out.reserve(groups.size());
    for (const auto& [key, count] : groups)
        out.push_back({buffer_kind(std::get<0>(key)), std::get<1>(key), std::get<2>(key), count});
    std::stable_sort(out.begin(), out.end(), [](const BufferGroup& a, const BufferGroup& b) { return a.count > b.count; });
    return out;
}

std::vector<std::string> BufferRegistry::alive_names(std::size_t max) const
{
    std::vector<std::string> out;
    std::lock_guard<std::mutex> guard(m->lock);
    for (const auto& [obj, e] : m->objects)
    {
        if (out.size() >= max)
            break;
        const char* n = obj ? obj->GetDesc().Name : nullptr;
        out.emplace_back(n && *n ? n : "?");
    }
    return out;
}

std::uint32_t BufferRegistry::clear()
{
    std::unordered_map<ID3D11Buffer*, Impl::Entry> drop;
    std::size_t objs = 0; // net845: объекты держит движок - только учёт
    {
        std::lock_guard<std::mutex> guard(m->lock);
        drop.swap(m->live);
        objs = m->objects.size();
        m->objects.clear();
        m->stats.alive = 0;
        m->stats.alive_bytes = 0;
        m->stats.alive_dynamic = 0;
    }
    return static_cast<std::uint32_t>(drop.size() + objs);
}
} // namespace xray::render::dg
