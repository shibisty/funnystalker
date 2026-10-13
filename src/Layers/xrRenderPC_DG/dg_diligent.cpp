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
#include "ShaderD3D11.h" // net799
#include "SamplerD3D11.h" // net799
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
// net813: отложенные контексты Diligent - за пулом движка (CHW::d3d_contexts_pool), и родные объекты всех контекстов
std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> g_deferred;
std::vector<std::pair<ID3D11DeviceContext*, Diligent::IDeviceContext*>> g_ctx_map;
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

void on_device_created(ID3D11Device* device, ID3D11DeviceContext* immediate, ID3D11DeviceContext** deferred,
    unsigned count)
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
    // net813: отложенные контексты движка - от Diligent; -dg_native_contexts - движок создаёт сам (сравнение)
    const bool own_deferred = deferred && count && !strstr(Core.Params, "-dg_native_contexts");
    if (own_deferred)
        ci.NumDeferredContexts = count;
    Diligent::IRenderDevice* dev = nullptr;
    std::vector<Diligent::IDeviceContext*> ctxs(1 + ci.NumDeferredContexts, nullptr);
    factory->AttachToD3D11Device(device, immediate, ci, &dev, ctxs.data());
    Diligent::IDeviceContext* ctx = ctxs[0];
    if (!dev || !ctx)
    {
        Msg("! dg: Diligent failed to attach to the D3D11 device");
        if (dev)
            dev->Release();
        for (Diligent::IDeviceContext* c : ctxs)
            if (c)
                c->Release();
        return;
    }
    g_device.Attach(dev);
    g_context.Attach(ctx);
    g_ctx_map.clear();
    g_ctx_map.emplace_back(immediate, ctx);
    unsigned given = 0;
    for (unsigned i = 0; i < ci.NumDeferredContexts; ++i)
    {
        Diligent::RefCntAutoPtr<Diligent::IDeviceContext> dc;
        dc.Attach(ctxs[1 + i]);
        Diligent::RefCntAutoPtr<Diligent::IDeviceContextD3D11> d11(dc, Diligent::IID_DeviceContextD3D11);
        ID3D11DeviceContext* native = d11 ? d11->GetD3D11DeviceContext() : nullptr;
        if (!native)
            continue;
        // очередь, к которой отложенный контекст относится (проверки Diligent); списки команд движок закрывает и
        // исполняет сам (FinishCommandList/ExecuteCommandList), Diligent о них не знает
        dc->Begin(0);
        native->AddRef(); // ссылка движка (CHW::DestroyDevice - _RELEASE)
        deferred[i] = native;
        g_ctx_map.emplace_back(native, dc.RawPtr());
        g_deferred.push_back(std::move(dc));
        ++given;
    }
    if (own_deferred)
        Msg("* dg: engine deferred contexts created by Diligent: %u of %u", given, count);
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
    pso_release(); // net805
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
        // net791 (A3.5.1): цели кадра, созданные самим Diligent
        Msg("* dg: textures created by Diligent %llu, natively (not supported) %llu",
            (unsigned long long)st.created, (unsigned long long)st.create_failed);
        Msg("* dg: file textures created by Diligent %llu, by DirectXTex (not supported) %llu",
            (unsigned long long)st.loaded, (unsigned long long)st.load_failed);
        g_textures.reset();
    }
    // контекст - первым: он держит устройство
    g_ctx_map.clear();
    g_deferred.clear(); // net813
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
    pso_frame_end(); // net805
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
Diligent::IDeviceContext* diligent_context_for(ID3D11DeviceContext* native)
{
    for (const auto& [n, c] : g_ctx_map)
        if (n == native)
            return c;
    return nullptr;
}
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

ID3D11Resource* create_texture_immutable(const TextureInit& init, const char* name)
{
    if (!g_textures)
        return nullptr;
    return g_textures->create_immutable(init, name);
}

namespace
{
// net799: шейдеры и сэмплеры через Diligent - счётчики (dg_resources)
std::atomic<std::uint64_t> g_shaders_dg{}, g_shaders_native{}, g_samplers_dg{}, g_samplers_native{};
bool g_native_shaders{}; // -dg_native_shaders
} // namespace

ID3D11DeviceChild* create_shader(int stage, const void* code, size_t size, const char* name)
{
    using namespace Diligent;
    static const bool native = strstr(Core.Params, "-dg_native_shaders") != nullptr;
    if (!g_device || native || !code || !size || stage < 0 || stage > 5)
    {
        ++g_shaders_native;
        return nullptr;
    }
    static constexpr SHADER_TYPE types[] = {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL, SHADER_TYPE_GEOMETRY, SHADER_TYPE_HULL,
        SHADER_TYPE_DOMAIN, SHADER_TYPE_COMPUTE};
    ShaderCreateInfo sci;
    sci.Desc.ShaderType = types[stage];
    sci.Desc.Name = name;
    sci.ByteCode = code;
    sci.ByteCodeSize = size;
    RefCntAutoPtr<IShader> shader;
    g_device->CreateShader(sci, &shader);
    RefCntAutoPtr<IShaderD3D11> s11(shader, IID_ShaderD3D11);
    ID3D11DeviceChild* d3d = s11 ? s11->GetD3D11Shader() : nullptr;
    if (!d3d)
    {
        ++g_shaders_native;
        return nullptr;
    }
    pso_register_shader(d3d, shader); // net805: объект Diligent - для PSO (до ссылки движка: считает свои ссылки)
    d3d->AddRef(); // ссылка движка
    ++g_shaders_dg;
    return d3d;
}

ID3D11SamplerState* create_sampler(const D3D11_SAMPLER_DESC& d)
{
    using namespace Diligent;
    if (!g_device)
    {
        ++g_samplers_native;
        return nullptr;
    }
    // фильтр D3D11: бит 0 - мип линейный, 2 - увеличение, 4 - уменьшение, 0x40 - анизотропия, биты 7-8 - сведение
    // (0 обычное, 1 сравнение, 2 минимум, 3 максимум)
    const unsigned f = unsigned(d.Filter);
    const unsigned reduction = (f >> 7) & 3;
    const bool aniso = (f & 0x40) != 0;
    static constexpr FILTER_TYPE table[4][3] = {
        {FILTER_TYPE_POINT, FILTER_TYPE_LINEAR, FILTER_TYPE_ANISOTROPIC},
        {FILTER_TYPE_COMPARISON_POINT, FILTER_TYPE_COMPARISON_LINEAR, FILTER_TYPE_COMPARISON_ANISOTROPIC},
        {FILTER_TYPE_MINIMUM_POINT, FILTER_TYPE_MINIMUM_LINEAR, FILTER_TYPE_MINIMUM_ANISOTROPIC},
        {FILTER_TYPE_MAXIMUM_POINT, FILTER_TYPE_MAXIMUM_LINEAR, FILTER_TYPE_MAXIMUM_ANISOTROPIC}};
    const auto pick = [&](bool linear) { return table[reduction][aniso ? 2 : (linear ? 1 : 0)]; };
    const auto addr = [](D3D11_TEXTURE_ADDRESS_MODE m) {
        switch (m)
        {
        case D3D11_TEXTURE_ADDRESS_MIRROR: return TEXTURE_ADDRESS_MIRROR;
        case D3D11_TEXTURE_ADDRESS_CLAMP: return TEXTURE_ADDRESS_CLAMP;
        case D3D11_TEXTURE_ADDRESS_BORDER: return TEXTURE_ADDRESS_BORDER;
        case D3D11_TEXTURE_ADDRESS_MIRROR_ONCE: return TEXTURE_ADDRESS_MIRROR_ONCE;
        default: return TEXTURE_ADDRESS_WRAP;
        }
    };
    SamplerDesc sd;
    sd.MinFilter = pick((f >> 4) & 1);
    sd.MagFilter = pick((f >> 2) & 1);
    sd.MipFilter = pick(f & 1);
    sd.AddressU = addr(d.AddressU);
    sd.AddressV = addr(d.AddressV);
    sd.AddressW = addr(d.AddressW);
    sd.MipLODBias = d.MipLODBias;
    sd.MaxAnisotropy = d.MaxAnisotropy;
    sd.ComparisonFunc = static_cast<COMPARISON_FUNCTION>(d.ComparisonFunc); // порядок NEVER..ALWAYS тот же (1..8)
    for (int i = 0; i < 4; ++i)
        sd.BorderColor[i] = d.BorderColor[i];
    sd.MinLOD = d.MinLOD;
    sd.MaxLOD = d.MaxLOD;
    RefCntAutoPtr<ISampler> sampler;
    g_device->CreateSampler(sd, &sampler);
    RefCntAutoPtr<ISamplerD3D11> s11(sampler, IID_SamplerD3D11);
    ID3D11SamplerState* state = s11 ? s11->GetD3D11SamplerState() : nullptr;
    if (!state)
    {
        ++g_samplers_native;
        return nullptr;
    }
    state->AddRef();
    ++g_samplers_dg;
    return state;
}

void log_resources()
{
    if (g_buffers)
    {
        const BufferStats st = g_buffers->stats();
        Msg("* dg_resources: buffers - created by Diligent %llu, natively %llu, alive %u (%llu KB)",
            (unsigned long long)st.created, (unsigned long long)st.failed, st.alive,
            (unsigned long long)(st.alive_bytes >> 10));
    }
    if (g_textures)
    {
        const TextureStats st = g_textures->stats();
        Msg("* dg_resources: textures - created by Diligent %llu, natively %llu; from files by Diligent %llu, by "
            "DirectXTex %llu; wrapped %llu (failed %llu); alive in registry %u; views by Diligent %llu, natively %llu",
            (unsigned long long)st.created, (unsigned long long)st.create_failed, (unsigned long long)st.loaded,
            (unsigned long long)st.load_failed, (unsigned long long)st.wrapped, (unsigned long long)st.failed,
            st.alive, (unsigned long long)st.views, (unsigned long long)st.views_native);
    }
    Msg("* dg_resources: shaders - created by Diligent %llu, natively %llu; samplers - by Diligent %llu, natively %llu",
        (unsigned long long)g_shaders_dg.load(), (unsigned long long)g_shaders_native.load(),
        (unsigned long long)g_samplers_dg.load(), (unsigned long long)g_samplers_native.load());
    pso_log(); // net805
    if (!g_buffers && !g_textures)
        Msg("* dg_resources: Diligent is not attached");
}

ID3D11View* create_view(ID3D11Resource* texture, const ViewCreate& v)
{
    if (!g_textures)
        return nullptr;
    return g_textures->create_view(texture, v);
}

ID3D11Resource* create_texture(const TextureCreate& c, const char* name)
{
    if (!g_textures)
        return nullptr;
    return g_textures->create(c, name);
}

ID3D11Texture2D* create_texture2d(const D3D11_TEXTURE2D_DESC& desc, const char* name)
{
    if (!g_textures)
        return nullptr;
    return g_textures->create2d(desc, name);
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
