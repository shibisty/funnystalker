// mm8 (doc/library_plan.md LW3d): см. dg_library_gpu.h.
// Файл без предкомпилированного заголовка (определения и пути Diligent - как у dg_gi.cpp).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <atomic>
#include <d3d12.h>
#include "DeviceContextD3D12.h"
#include "RefCntAutoPtr.hpp"
#include "RenderDeviceD3D12.h"

#include "dg_internal.h"
#include "dg_library_gpu.h"
#include "dg_library_rt.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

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
std::atomic<unsigned> g_lw_generation{ 0 }; // читают и потоки каскадов тени (mm14)
// mm14: прежний буфер после роста (и прежний массив текстур после замены) живёт ещё несколько кадров. Списки команд
// каскадов тени пишут рабочие потоки и исполняются позже в том же кадре; если такой список всё же записан с прежним
// объектом, объект обязан дожить до исполнения. Порядок в кадре (шаг мира - до задач каскадов, lw_frame_step) этого
// не допускает; запас - на случай задачи, пережившей свой кадр.
const unsigned kLwOldFrames = 4;

struct LwOldBuffer
{
    RefCntAutoPtr<IBuffer> buffer;
    unsigned frames = 0;
};

struct LwOldTexture
{
    RefCntAutoPtr<ITexture> texture;
    unsigned frames = 0;
};

std::vector<LwOldBuffer> g_lw_old;
std::vector<LwOldTexture> g_lw_old_tex;
bool g_lw_dirty = false;                       // были записи или новый буфер: перед рисованием вернуть состояния чтения
std::vector<RefCntAutoPtr<ITexture>> g_lw_tex; // mm9: массивы текстур по номерам модуля мира
std::vector<bool> g_lw_tex_dirty;              // в массив писали: перед рисованием вернуть состояние чтения
RefCntAutoPtr<ITexture> g_lw_tex_none;         // заглушка: один белый блок
constexpr Uint32 kLwStride[3] = { 24, 4, 48 };
const char* const kLwName[3] = { "lw vertices", "lw indices", "lw matrices" };

// mm16: структуры ускорения сеток (уровень модели, плитка земли) по именам модуля мира
std::unordered_map<Uint64, RefCntAutoPtr<IBottomLevelAS>> g_lw_blas;
RefCntAutoPtr<IBuffer> g_lw_scratch; // рабочая память построения: за шаг мира раздаётся подряд
Uint64 g_lw_scratch_size = 0, g_lw_scratch_used = 0;
std::vector<std::string> g_lw_part_names; // имена частей структуры: Diligent сверяет описание и данные по именам
bool g_lw_rt_told = false;
constexpr Uint32 kLwBlasParts = 256; // частей в одной структуре сетки (больше - остальные не входят)
constexpr Uint64 kLwScratchStart = 64u << 20, kLwScratchMost = 512u << 20;

bool lw_rt_on(IRenderDevice* dev)
{
    return dev && !api_d3d11() && dev->GetDeviceInfo().Features.RayTracing == DEVICE_FEATURE_STATE_ENABLED;
}
} // namespace

// Заглушка текстуры - заводится вместе с первым буфером (поток рендера), чтобы рисованию не пришлось создавать её.
static void lw_gpu_tex_none(IRenderDevice* dev, IDeviceContext* ctx)
{
    if (g_lw_tex_none)
        return;
    TextureDesc td;
    td.Name = "lw texture none";
    td.Type = RESOURCE_DIM_TEX_2D_ARRAY;
    td.Width = td.Height = 4;
    td.ArraySize = 1;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_BC1_UNORM;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE;
    dev->CreateTexture(td, nullptr, &g_lw_tex_none);
    if (!g_lw_tex_none)
    {
        Msg("! [LW] gpu: the stand-in texture was not made");
        return;
    }
    static const Uint8 white[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0 };
    const Box box{ 0, 4, 0, 4, 0, 1 };
    TextureSubResData sub;
    sub.pData = white;
    sub.Stride = 8;
    ctx->UpdateTexture(g_lw_tex_none, 0, 0, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    StateTransitionDesc tr{ g_lw_tex_none.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE };
    ctx->TransitionResourceStates(1, &tr);
}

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
    if (pool < 2 && lw_rt_on(dev))
    {
        d.BindFlags |= BIND_RAY_TRACING | BIND_SHADER_RESOURCE; // mm16: вход структур ускорения; mm19: и чтение шейдером луча
        d.Mode = BUFFER_MODE_RAW;
    }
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
    lw_gpu_tex_none(dev, ctx);
    if (p.buffer && p.bytes) // прежнее содержимое остаётся на своих местах
        ctx->CopyBuffer(p.buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, fresh, 0, p.bytes, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    state_foreign(); // состояния ресурсов меняли мимо пути рисования движка
    Msg("* [LW] gpu: buffer '%s' - %.1f MB (was %.1f MB)", kLwName[pool], double(bytes) / 1048576.0, double(p.bytes) / 1048576.0);
    if (p.buffer) // mm14: отпускается в lw_gpu_flush через kLwOldFrames кадров
    {
        LwOldBuffer old;
        old.buffer = p.buffer;
        old.frames = kLwOldFrames;
        g_lw_old.push_back(old);
    }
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

unsigned lw_gpu_rt_caps(unsigned* limits)
{
    if (limits)
        limits[0] = limits[1] = limits[2] = 0;
    IRenderDevice* dev = diligent_device();
    if (!lw_rt_on(dev))
        return 0;
    const RayTracingProperties& rt = dev->GetAdapterInfo().RayTracing;
    if (limits)
    {
        limits[0] = rt.MaxInstancesPerTLAS;
        limits[1] = rt.MaxPrimitivesPerBLAS;
        limits[2] = rt.MaxGeometriesPerBLAS;
    }
    unsigned caps = 1;
    if ((rt.CapFlags & RAY_TRACING_CAP_FLAG_INLINE_RAY_TRACING) != RAY_TRACING_CAP_FLAG_NONE)
        caps |= 2;
    if ((rt.CapFlags & RAY_TRACING_CAP_FLAG_STANDALONE_SHADERS) != RAY_TRACING_CAP_FLAG_NONE)
        caps |= 4;
    return caps;
}

int lw_gpu_blas_build(unsigned long long id, unsigned v0, unsigned nv, const unsigned* parts, unsigned count, unsigned long long* bytes)
{
    bytes[0] = bytes[1] = 0;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    IBuffer* vb = g_lw_pool[0].buffer;
    IBuffer* ib = g_lw_pool[1].buffer;
    if (!lw_rt_on(dev) || !ctx || !vb || !ib || !parts || !count || !nv)
        return 0;
    if ((vb->GetDesc().BindFlags & BIND_RAY_TRACING) == 0 || (ib->GetDesc().BindFlags & BIND_RAY_TRACING) == 0)
        return 0; // буферы заведены без трассировки
    if (Uint64(v0) + nv > g_lw_pool[0].bytes / kLwStride[0])
        return 0;
    if (count > kLwBlasParts)
    {
        if (!g_lw_rt_told)
            Msg("~ [LW] gpu: a mesh of %u parts - only the first %u go into its acceleration structure", count, kLwBlasParts);
        g_lw_rt_told = true;
        count = kLwBlasParts;
    }
    while (g_lw_part_names.size() < count)
        g_lw_part_names.push_back("p" + std::to_string(g_lw_part_names.size()));
    std::vector<BLASTriangleDesc> descs(count);
    std::vector<BLASBuildTriangleData> data(count);
    for (unsigned k = 0; k < count; ++k)
    {
        const unsigned first = parts[k * 3], n = parts[k * 3 + 1];
        if (n < 3 || Uint64(first) + n > g_lw_pool[1].bytes / kLwStride[1])
            return 0;
        const char* name = g_lw_part_names[k].c_str();
        BLASTriangleDesc& d = descs[k];
        d.GeometryName = name;
        d.MaxVertexCount = nv;
        d.VertexValueType = VT_FLOAT32;
        d.VertexComponentCount = 3;
        d.MaxPrimitiveCount = n / 3;
        d.IndexType = VT_UINT32;
        BLASBuildTriangleData& t = data[k];
        t.GeometryName = name;
        t.pVertexBuffer = vb;
        t.VertexOffset = Uint64(v0) * kLwStride[0]; // место вершины - первые три float записи
        t.VertexStride = kLwStride[0];
        t.VertexCount = nv;
        t.VertexValueType = VT_FLOAT32;
        t.VertexComponentCount = 3;
        t.PrimitiveCount = n / 3;
        t.pIndexBuffer = ib;
        t.IndexOffset = Uint64(first) * kLwStride[1];
        t.IndexType = VT_UINT32;
        // mm23: 2 - стекло и наклейки: о каждом треугольнике луч спрашивают один раз, иначе свет прошёл бы его дважды
        t.Flags = parts[k * 3 + 2] == 1u ? RAYTRACING_GEOMETRY_FLAG_OPAQUE :
            parts[k * 3 + 2] == 2u       ? RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANY_HIT_INVOCATION :
                                           RAYTRACING_GEOMETRY_FLAG_NONE;
    }
    BottomLevelASDesc bd;
    bd.Name = "lw blas";
    bd.pTriangles = descs.data();
    bd.TriangleCount = count;
    bd.Flags = RAYTRACING_BUILD_AS_PREFER_FAST_TRACE; // сетки мира не меняются: строится один раз
    RefCntAutoPtr<IBottomLevelAS> as;
    dev->CreateBLAS(bd, &as);
    if (!as)
        return 0;
    const Uint64 need = as->GetScratchBufferSizes().Build;
    const Uint64 align = (std::max)(Uint64(dev->GetAdapterInfo().RayTracing.ScratchBufferAlignment), Uint64(256));
    Uint64 at = (g_lw_scratch_used + align - 1) / align * align;
    if (!g_lw_scratch || need > g_lw_scratch_size)
    {
        // рабочей памяти нет или она мала для этой сетки - новая, больше; прежняя доживает как прежние буферы
        const Uint64 size = (std::max)((need + (Uint64(1) << 20) - 1) >> 20 << 20, (std::max)(g_lw_scratch_size, kLwScratchStart));
        if (size > kLwScratchMost)
            return 0;
        BufferDesc sd;
        sd.Name = "lw blas scratch";
        sd.Size = size;
        sd.Usage = USAGE_DEFAULT;
        sd.BindFlags = BIND_RAY_TRACING;
        RefCntAutoPtr<IBuffer> fresh;
        dev->CreateBuffer(sd, nullptr, &fresh);
        if (!fresh)
            return 0;
        if (g_lw_scratch)
        {
            LwOldBuffer old;
            old.buffer = g_lw_scratch;
            old.frames = kLwOldFrames;
            g_lw_old.push_back(old);
        }
        g_lw_scratch = fresh;
        g_lw_scratch_size = size;
        g_lw_scratch_used = 0;
        at = 0;
    }
    else if (at + need > g_lw_scratch_size)
        return -1; // в этом шаге память построения занята - в следующем
    BuildBLASAttribs a;
    a.pBLAS = as;
    a.BLASTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    a.GeometryTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    a.pTriangleData = data.data();
    a.TriangleDataCount = count;
    a.pScratchBuffer = g_lw_scratch;
    a.ScratchBufferOffset = at;
    a.ScratchBufferTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    ctx->BuildBLAS(a);
    state_foreign();
    g_lw_scratch_used = at + need;
    g_lw_dirty = true; // буферы вершин и индексов ушли в состояние входа построения - lw_gpu_flush вернёт
    if (dev->GetDeviceInfo().Type == RENDER_DEVICE_TYPE_D3D12)
        if (ID3D12Resource* native = reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(as->GetNativeHandle())))
        {
            bytes[0] = native->GetDesc().Width;
            bytes[1] = (bytes[0] + 65535) / 65536 * 65536; // свой ресурс у каждой структуры - целыми страницами по 64 КБ
        }
    g_lw_blas[id] = as;
    return 1;
}

void lw_gpu_blas_drop(unsigned long long id)
{
    g_lw_blas.erase(id);
}

unsigned long long lw_gpu_blas_address(unsigned long long id)
{
    const auto it = g_lw_blas.find(id);
    if (it == g_lw_blas.end() || !it->second)
        return 0;
    ID3D12Resource* native = reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(it->second->GetNativeHandle()));
    return native ? native->GetGPUVirtualAddress() : 0;
}

void lw_gpu_touch()
{
    g_lw_dirty = true;
}

int lw_gpu_texture_arrays()
{
    return static_cast<int>(g_lw_tex.size());
}

void lw_gpu_flush()
{
    g_lw_scratch_used = 0; // mm16: память построения структур ускорения - со следующего шага снова с начала
    // mm14: раз в кадр (конец шага мира) - отпустить прежние буферы и массивы, пережившие свой срок
    for (std::size_t k = 0; k < g_lw_old.size();)
    {
        if (g_lw_old[k].frames > 1)
        {
            --g_lw_old[k].frames;
            ++k;
        }
        else
            g_lw_old.erase(g_lw_old.begin() + static_cast<std::ptrdiff_t>(k));
    }
    for (std::size_t k = 0; k < g_lw_old_tex.size();)
    {
        if (g_lw_old_tex[k].frames > 1)
        {
            --g_lw_old_tex[k].frames;
            ++k;
        }
        else
            g_lw_old_tex.erase(g_lw_old_tex.begin() + static_cast<std::ptrdiff_t>(k));
    }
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
    for (std::size_t k = 0; k < g_lw_tex.size(); ++k)
        if (g_lw_tex_dirty[k] && g_lw_tex[k])
        {
            g_lw_tex_dirty[k] = false;
            StateTransitionDesc one{ g_lw_tex[k].RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE };
            ctx->TransitionResourceStates(1, &one);
        }
    state_foreign();
}

bool lw_gpu_tex_array(int array, int format, unsigned width, unsigned height, unsigned mips, unsigned layers)
{
    IRenderDevice* dev = diligent_device();
    if (array < 0 || array > 4095 || !dev || api_d3d11() || !width || !height || !mips || !layers)
        return false;
    TextureDesc td;
    td.Name = "lw textures";
    td.Type = RESOURCE_DIM_TEX_2D_ARRAY;
    td.Width = width;
    td.Height = height;
    td.ArraySize = layers;
    td.MipLevels = mips;
    td.Format = format == 1 ? TEX_FORMAT_BC1_UNORM : (format == 7 ? TEX_FORMAT_BC7_UNORM : (format == 5 ? TEX_FORMAT_BC5_UNORM : TEX_FORMAT_BC3_UNORM)); // mm10: BC7 - уровни файла как есть; mm21: BC5 - рельеф
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE;
    RefCntAutoPtr<ITexture> tex;
    dev->CreateTexture(td, nullptr, &tex);
    if (!tex)
    {
        Msg("! [LW] gpu: texture array %d (BC%d %ux%u, %u levels, %u layers) was not made", array, format, width, height, mips, layers);
        return false;
    }
    if (g_lw_tex.size() <= static_cast<std::size_t>(array))
    {
        g_lw_tex.resize(static_cast<std::size_t>(array) + 1);
        g_lw_tex_dirty.resize(static_cast<std::size_t>(array) + 1, false);
    }
    if (g_lw_tex[static_cast<std::size_t>(array)]) // mm14: прежний массив под этим номером - как прежний буфер
    {
        LwOldTexture old;
        old.texture = g_lw_tex[static_cast<std::size_t>(array)];
        old.frames = kLwOldFrames;
        g_lw_old_tex.push_back(old);
    }
    g_lw_tex[static_cast<std::size_t>(array)] = tex;
    g_lw_tex_dirty[static_cast<std::size_t>(array)] = true;
    g_lw_dirty = true;
    return true;
}

void lw_gpu_tex_write(int array, unsigned layer, unsigned mip, unsigned width, unsigned height, const void* data, unsigned bytes)
{
    IDeviceContext* ctx = diligent_context();
    if (array < 0 || static_cast<std::size_t>(array) >= g_lw_tex.size() || !g_lw_tex[static_cast<std::size_t>(array)] || !ctx || !data)
        return;
    ITexture* tex = g_lw_tex[static_cast<std::size_t>(array)];
    const TextureDesc& td = tex->GetDesc();
    const Uint32 block = td.Format == TEX_FORMAT_BC1_UNORM ? 8u : 16u;
    const Uint64 row = Uint64((width + 3) / 4) * block;
    if (layer >= td.ArraySize || mip >= td.MipLevels || Uint64(bytes) < row * ((height + 3) / 4))
        return;
    const Box box{ 0, width, 0, height, 0, 1 };
    TextureSubResData sub;
    sub.pData = data;
    sub.Stride = row;
    ctx->UpdateTexture(tex, mip, layer, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    state_foreign();
    g_lw_tex_dirty[static_cast<std::size_t>(array)] = true;
    g_lw_dirty = true;
}

void lw_gpu_tex_drop(int array) // mm24
{
    if (array < 0 || static_cast<std::size_t>(array) >= g_lw_tex.size() || !g_lw_tex[static_cast<std::size_t>(array)])
        return;
    LwOldTexture old;
    old.texture = g_lw_tex[static_cast<std::size_t>(array)];
    old.frames = kLwOldFrames;
    g_lw_old_tex.push_back(old);
    g_lw_tex[static_cast<std::size_t>(array)].Release();
    g_lw_tex_dirty[static_cast<std::size_t>(array)] = false;
}

unsigned long long lw_gpu_memory() // mm24
{
    IRenderDevice* dev = diligent_device();
    return dev ? static_cast<unsigned long long>(dev->GetAdapterInfo().Memory.LocalMemory) : 0ull;
}

Diligent::ITextureView* lw_gpu_texture(int array, bool& real)
{
    real = array >= 0 && static_cast<std::size_t>(array) < g_lw_tex.size() && g_lw_tex[static_cast<std::size_t>(array)];
    ITexture* tex = real ? g_lw_tex[static_cast<std::size_t>(array)].RawPtr() : g_lw_tex_none.RawPtr();
    return tex ? tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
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
    any = any || !g_lw_tex.empty() || g_lw_tex_none;
    lw_rt_scene_drop(); // mm19: сцена держит адреса структур
    g_lw_blas.clear(); // mm16
    g_lw_scratch.Release();
    g_lw_scratch_size = g_lw_scratch_used = 0;
    g_lw_old.clear();
    g_lw_old_tex.clear();
    g_lw_tex.clear();
    g_lw_tex_dirty.clear();
    g_lw_tex_none.Release();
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
    return g_lw_generation.load(std::memory_order_acquire);
}
} // namespace xray::render::dg
