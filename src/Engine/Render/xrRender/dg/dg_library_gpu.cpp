// mm8 (doc/library_plan.md LW3d): см. dg_library_gpu.h.
// Файл без предкомпилированного заголовка (определения и пути Diligent - как у dg_gi.cpp).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d12.h>
#include "DeviceContextD3D12.h"
#include "RefCntAutoPtr.hpp"
#include "RenderDeviceD3D12.h"

#include "dg_internal.h"
#include "dg_library_gpu.h"

namespace xray::render::dg
{
using namespace Diligent;

namespace
{
struct LwPool
{
    RefCntAutoPtr<IBuffer> buffer;
    Uint64 bytes = 0;
};

LwPool g_lw_pool[3];
unsigned g_lw_generation = 0;
bool g_lw_dirty = false; // были записи или новый буфер: перед рисованием вернуть состояния чтения
constexpr Uint32 kLwStride[3] = { 24, 4, 48 };
const char* const kLwName[3] = { "lw vertices", "lw indices", "lw matrices" };
} // namespace

bool lw_gpu_resize(int pool, unsigned units)
{
    if (pool < 0 || pool > 2)
        return false;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || api_d3d11())
    {
        Msg("! [LW] gpu: no D3D12 / Vulkan device of Diligent - buffer '%s' is not made", kLwName[pool]);
        return false;
    }
    LwPool& p = g_lw_pool[pool];
    const Uint64 bytes = Uint64(units ? units : 1u) * kLwStride[pool];
    if (p.buffer && bytes <= p.bytes)
        return true;
    BufferDesc d;
    d.Name = kLwName[pool];
    d.Size = bytes;
    d.Usage = USAGE_DEFAULT;
    d.BindFlags = pool == 0 ? BIND_VERTEX_BUFFER : (pool == 1 ? BIND_INDEX_BUFFER : BIND_SHADER_RESOURCE);
    if (pool == 2)
    {
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = kLwStride[2];
    }
    RefCntAutoPtr<IBuffer> fresh;
    dev->CreateBuffer(d, nullptr, &fresh);
    if (!fresh)
    {
        Msg("! [LW] gpu: buffer '%s' of %.1f MB was not made", kLwName[pool], double(bytes) / 1048576.0);
        return false;
    }
    if (p.buffer && p.bytes) // прежнее содержимое остаётся на своих местах
        ctx->CopyBuffer(p.buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, fresh, 0, p.bytes, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    state_foreign(); // состояния ресурсов меняли мимо пути рисования движка
    Msg("* [LW] gpu: buffer '%s' - %.1f MB (was %.1f MB)", kLwName[pool], double(bytes) / 1048576.0, double(p.bytes) / 1048576.0);
    p.buffer = fresh;
    p.bytes = bytes;
    ++g_lw_generation;
    g_lw_dirty = true;
    return true;
}

void lw_gpu_write(int pool, unsigned at, const void* data, unsigned count)
{
    if (pool < 0 || pool > 2 || !data || !count)
        return;
    LwPool& p = g_lw_pool[pool];
    IDeviceContext* ctx = diligent_context();
    const Uint64 offset = Uint64(at) * kLwStride[pool];
    const Uint64 bytes = Uint64(count) * kLwStride[pool];
    if (!p.buffer || !ctx || offset + bytes > p.bytes)
        return;
    ctx->UpdateBuffer(p.buffer, offset, bytes, data, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    state_foreign();
    g_lw_dirty = true;
}

void lw_gpu_flush()
{
    if (!g_lw_dirty)
        return;
    g_lw_dirty = false;
    IDeviceContext* ctx = diligent_context();
    if (!ctx)
        return;
    static const RESOURCE_STATE want[3] = { RESOURCE_STATE_VERTEX_BUFFER, RESOURCE_STATE_INDEX_BUFFER, RESOURCE_STATE_SHADER_RESOURCE };
    StateTransitionDesc tr[3];
    Uint32 n = 0;
    for (int k = 0; k < 3; ++k)
        if (g_lw_pool[k].buffer)
            tr[n++] = StateTransitionDesc{ g_lw_pool[k].buffer.RawPtr(), RESOURCE_STATE_UNKNOWN, want[k], STATE_TRANSITION_FLAG_UPDATE_STATE };
    if (n)
        ctx->TransitionResourceStates(n, tr);
    state_foreign();
}

void lw_gpu_release()
{
    bool any = false;
    for (LwPool& p : g_lw_pool)
    {
        any = any || p.buffer;
        p.buffer.Release();
        p.bytes = 0;
    }
    g_lw_dirty = false;
    if (any)
    {
        ++g_lw_generation;
        state_foreign();
    }
}

Diligent::IBuffer* lw_gpu_vertices()
{
    return g_lw_pool[0].buffer.RawPtr();
}

Diligent::IBuffer* lw_gpu_indices()
{
    return g_lw_pool[1].buffer.RawPtr();
}

Diligent::IBufferView* lw_gpu_instances()
{
    return g_lw_pool[2].buffer ? g_lw_pool[2].buffer->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE) : nullptr;
}

unsigned lw_gpu_generation()
{
    return g_lw_generation;
}
} // namespace xray::render::dg
