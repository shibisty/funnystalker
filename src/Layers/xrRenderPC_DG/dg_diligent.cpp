// net421 (B4, DG фаза 2.1): Diligent поверх устройства D3D11 модуля DG - см. dg_diligent.h.
// Файл без предкомпилированного заголовка: заголовкам Diligent нужны свои определения (PLATFORM_WIN32,
// *_SUPPORTED - как у Externals/diligent-proj) и пути, остальному DG - нет.
#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrCore/frame_census.h"

#include <d3d11.h>

// VERIFY есть и у xrCore, и у Diligent (DebugUtilities.hpp): ниже xrCore-версия не нужна
#undef VERIFY
#include "EngineFactoryD3D11.h"
#include "RenderDeviceD3D11.h"
#include "DeviceContextD3D11.h"
#include "RefCntAutoPtr.hpp"

#include "dg_diligent.h"
#include "dg_internal.h" // net434

#include <cstring>
#include <atomic>
#include <memory>
#include <vector>

namespace xray::render::dg
{
namespace
{
Diligent::RefCntAutoPtr<Diligent::IRenderDevice> g_device;
Diligent::RefCntAutoPtr<Diligent::IDeviceContext> g_context;
u64 g_frames{};
std::unique_ptr<BufferRegistry> g_buffers; // net422
std::atomic<bool> g_buffer_fail_logged{};
std::unique_ptr<TextureRegistry> g_textures; // net424
std::atomic<bool> g_texture_fail_logged{}; // буферы создаются и из потоков загрузки

// Сообщения Diligent - в лог движка
void DILIGENT_CALL_TYPE on_message(Diligent::DEBUG_MESSAGE_SEVERITY severity, const Diligent::Char* message,
    const Diligent::Char* function, const Diligent::Char* /*file*/, int /*line*/)
{
    const char* tag = severity >= Diligent::DEBUG_MESSAGE_SEVERITY_ERROR ? "!" :
        severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING             ? "~" :
                                                                           "*";
    if (function)
        Msg("%s dg: Diligent: %s (%s)", tag, message ? message : "", function);
    else
        Msg("%s dg: Diligent: %s", tag, message ? message : "");
}
} // namespace

void on_device_created(ID3D11Device* device, ID3D11DeviceContext* immediate)
{
    if (g_device || !device || !immediate)
        return;
    if (strstr(Core.Params, "-dg_no_diligent"))
    {
        Msg("* dg: Diligent is not attached (-dg_no_diligent)");
        return;
    }
    Diligent::IEngineFactoryD3D11* factory = Diligent::GetEngineFactoryD3D11();
    if (!factory)
    {
        Msg("! dg: no Diligent D3D11 engine factory");
        return;
    }
    factory->SetMessageCallback(on_message);
    Diligent::EngineD3D11CreateInfo ci;
    Diligent::IRenderDevice* dev = nullptr;
    Diligent::IDeviceContext* ctx = nullptr;
    factory->AttachToD3D11Device(device, immediate, ci, &dev, &ctx);
    if (!dev || !ctx)
    {
        Msg("! dg: Diligent failed to attach to the D3D11 device");
        if (dev)
            dev->Release();
        if (ctx)
            ctx->Release();
        return;
    }
    g_device.Attach(dev);
    g_context.Attach(ctx);
    g_frames = 0;
    // net422: буферы движка - через Diligent; ключ -dg_native_buffers - по-старому (сравнение A/B)
    if (strstr(Core.Params, "-dg_native_buffers"))
        Msg("* dg: engine buffers are created natively (-dg_native_buffers)");
    else
        g_buffers = std::make_unique<BufferRegistry>(dev);
    g_buffer_fail_logged = false;
    // net424: текстуры из файлов - в обёртках Diligent; -dg_native_textures - нет
    if (strstr(Core.Params, "-dg_native_textures"))
        Msg("* dg: textures are not wrapped by Diligent (-dg_native_textures)");
    else
        g_textures = std::make_unique<TextureRegistry>(dev);
    g_texture_fail_logged = false;
    const Diligent::GraphicsAdapterInfo& ai = dev->GetAdapterInfo();
    const Diligent::RenderDeviceInfo& di = dev->GetDeviceInfo();
    Msg("* dg: Diligent attached to the D3D11 device - adapter '%s', API %u.%u", ai.Description,
        unsigned(di.APIVersion.Major), unsigned(di.APIVersion.Minor));
}

void on_device_destroy()
{
    if (!g_device)
        return;
    passes_release(); // net434: PSO и SRB проходов держат устройство
    if (g_buffers)
    {
        const BufferStats st = g_buffers->stats();
        const std::vector<BufferGroup> groups = g_buffers->alive_groups(); // net423
        const std::uint32_t alive = g_buffers->clear();
        // живые к концу устройства - кто-то отпускает буфер мимо release_buffer (родной буфер живёт, пока его держат)
        Msg("%s dg: buffers via Diligent - created %llu, released %llu, failed %llu, alive at device destroy %u (%llu KB)",
            alive ? "~" : "*", (unsigned long long)st.created, (unsigned long long)st.released,
            (unsigned long long)st.failed, alive, (unsigned long long)(st.alive_bytes >> 10));
        // net423: кто остался - вид, размер, сколько (первые 8 групп)
        static const char* kinds[] = {"vertex", "index", "constant"};
        for (std::size_t i = 0; i < groups.size() && i < 8; ++i)
            DiagMsg("~ dg: alive buffer %s %u B%s x%u", kinds[unsigned(groups[i].kind) % 3], groups[i].size,
                groups[i].dynamic ? " dynamic" : "", groups[i].count);
        g_buffers.reset();
    }
    if (g_textures)
    {
        // net425: сначала полный проход - движок к этому месту отпустил ресурсы (xr_delete(Resources)), «живые» после
        // него - то, что он правда держит до выхода
        const std::uint32_t swept = g_textures->sweep(2 * g_textures->stats().alive + 1);
        const TextureStats st = g_textures->stats();
        const std::uint32_t alive = g_textures->clear();
        // живые к концу устройства - норма для того, что движок держит до выхода; обёртки сняты, текстуры - у движка
        Msg("%s dg: textures wrapped by Diligent - wrapped %llu, dropped %llu (%u at device destroy), forgotten %llu, failed %llu, repeated %llu, alive at device destroy %u",
            alive ? "~" : "*", (unsigned long long)st.wrapped, (unsigned long long)st.dropped, swept,
            (unsigned long long)st.forgotten, (unsigned long long)st.failed, (unsigned long long)st.repeated, alive);
        g_textures.reset();
    }
    // контекст - первым: он держит устройство
    g_context.Release();
    g_device.Release();
    Msg("* dg: Diligent released (%llu frames)", (unsigned long long)g_frames);
}

void on_frame_end()
{
    if (!g_context)
        return;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    g_context->FinishFrame();
    ++g_frames;
    // net424: снять обёртки текстур, которые движок отпустил (часть реестра за кадр)
    std::uint32_t tex_dropped = 0;
    const u64 t1 = t0 ? frame_census::now_ns() : 0;
    if (g_textures)
        tex_dropped = g_textures->sweep(g_textures->sweep_budget());
    const u64 t2 = t0 ? frame_census::now_ns() : 0;
    if (t0)
    {
        frame_census::add_time("dg", "finish_frame", t1 - t0);
        if (g_buffers)
        {
            const BufferStats st = g_buffers->stats();
            frame_census::add_count("dg", "buffers_alive", st.alive);
            frame_census::add_count("dg", "buffers_kb", st.alive_bytes >> 10);
        }
        if (g_textures)
        {
            frame_census::add_time("dg", "tex_sweep", t2 - t1);
            frame_census::add_count("dg", "textures_alive", g_textures->stats().alive);
            frame_census::add_count("dg", "textures_dropped", tex_dropped);
        }
    }
}

bool attached() { return g_device != nullptr; }

// net434: для проходов DG (dg_internal.h)
Diligent::IRenderDevice* diligent_device() { return g_device; }
Diligent::IDeviceContext* diligent_context() { return g_context; }
TextureRegistry* texture_registry() { return g_textures.get(); }

ID3D11Buffer* create_buffer(buffer_kind kind, unsigned size, bool dynamic, const void* data)
{
    if (!g_buffers)
        return nullptr;
    ID3D11Buffer* b = g_buffers->create(kind, size, dynamic, data);
    if (!b && !g_buffer_fail_logged.exchange(true))
    {
        // дальше - только счётчик (в итоге при выходе)
        Msg("! dg: Diligent failed to create a buffer (kind %u, %u bytes, dynamic %d) - created natively",
            unsigned(kind), size, int(dynamic));
    }
    return b;
}

bool release_buffer(ID3D11Buffer* buffer) { return g_buffers && g_buffers->release(buffer); }

void forget_texture(ID3D11Resource* texture)
{
    if (g_textures && texture)
        g_textures->forget(texture);
}

void wrap_texture(ID3D11Resource* texture)
{
    if (!g_textures || !texture)
        return;
    if (!g_textures->wrap(texture) && !g_texture_fail_logged.exchange(true))
    {
        D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
        texture->GetType(&dim);
        // дальше - только счётчик (итог при выходе); причина - выше, сообщением Diligent
        Msg("! dg: Diligent failed to wrap a texture (dimension %d) - it works natively", int(dim));
    }
}
} // namespace xray::render::dg
