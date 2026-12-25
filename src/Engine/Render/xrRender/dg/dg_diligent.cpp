// net421 (B4, DG фаза 2.1): Diligent поверх устройства D3D11 модуля DG - см. dg_diligent.h.
// Файл без предкомпилированного заголовка: заголовкам Diligent нужны свои определения (PLATFORM_WIN32,
// *_SUPPORTED - как у Externals/diligent-proj) и пути, остальному DG - нет.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/frame_census.h"
#include "Core/xrCore/xr_diag.h" // net861: DiagMsg (отчёт слоя отладки)
#include <iterator> // net861

#include <d3d11.h>

// VERIFY есть и у xrCore, и у Diligent (DebugUtilities.hpp): ниже xrCore-версия не нужна
#undef VERIFY
#include "EngineFactoryD3D11.h"
#include "RenderDeviceD3D11.h"
#include "DeviceContextD3D11.h"
#include "ShaderD3D11.h" // net799
#include "ShaderD3D.h" // net856: IShaderD3D::GetHLSLResource (регистры HLSL)
#include "ObjectBase.hpp" // net856: источник include для пробы DXC
#include "DataBlobImpl.hpp"
#include "MemoryFileStream.hpp"
#include "Engine/Render/xrRender/ShaderReflection.h" // net856
#include "Engine/Render/xrRender/RhiStateDesc.h" // net857
// net857: свои описания состояний повторяют D3D11 байт в байт - проверка там, где d3d11.h есть
#define XR_SAME_LAYOUT(A, B) static_assert(sizeof(A) == sizeof(B) && alignof(A) == alignof(B), #A " != " #B)
XR_SAME_LAYOUT(xray::render::rhi::BlendDesc, D3D11_BLEND_DESC);
XR_SAME_LAYOUT(xray::render::rhi::RenderTargetBlendDesc, D3D11_RENDER_TARGET_BLEND_DESC);
XR_SAME_LAYOUT(xray::render::rhi::RasterizerDesc, D3D11_RASTERIZER_DESC);
XR_SAME_LAYOUT(xray::render::rhi::DepthStencilDesc, D3D11_DEPTH_STENCIL_DESC);
XR_SAME_LAYOUT(xray::render::rhi::DepthStencilOpDesc, D3D11_DEPTH_STENCILOP_DESC);
XR_SAME_LAYOUT(xray::render::rhi::SamplerDesc, D3D11_SAMPLER_DESC);
#undef XR_SAME_LAYOUT
static_assert(offsetof(xray::render::rhi::BlendDesc, RenderTarget) == offsetof(D3D11_BLEND_DESC, RenderTarget));
static_assert(offsetof(xray::render::rhi::RenderTargetBlendDesc, RenderTargetWriteMask) ==
    offsetof(D3D11_RENDER_TARGET_BLEND_DESC, RenderTargetWriteMask));
static_assert(offsetof(xray::render::rhi::DepthStencilDesc, StencilReadMask) == offsetof(D3D11_DEPTH_STENCIL_DESC, StencilReadMask));
static_assert(offsetof(xray::render::rhi::DepthStencilDesc, BackFace) == offsetof(D3D11_DEPTH_STENCIL_DESC, BackFace));
static_assert(offsetof(xray::render::rhi::SamplerDesc, BorderColor) == offsetof(D3D11_SAMPLER_DESC, BorderColor));
static_assert(offsetof(xray::render::rhi::SamplerDesc, MaxLOD) == offsetof(D3D11_SAMPLER_DESC, MaxLOD));
static_assert(int(xray::render::rhi::BLEND_INV_SRC1_ALPHA) == int(D3D11_BLEND_INV_SRC1_ALPHA));
static_assert(int(xray::render::rhi::BLEND_BLEND_FACTOR) == int(D3D11_BLEND_BLEND_FACTOR));
static_assert(int(xray::render::rhi::BLEND_OP_MAX) == int(D3D11_BLEND_OP_MAX));
static_assert(int(xray::render::rhi::FILL_SOLID) == int(D3D11_FILL_SOLID));
static_assert(int(xray::render::rhi::CULL_BACK) == int(D3D11_CULL_BACK));
static_assert(int(xray::render::rhi::COMPARISON_ALWAYS) == int(D3D11_COMPARISON_ALWAYS));
static_assert(int(xray::render::rhi::STENCIL_OP_DECR) == int(D3D11_STENCIL_OP_DECR));
static_assert(int(xray::render::rhi::DEPTH_WRITE_MASK_ALL) == int(D3D11_DEPTH_WRITE_MASK_ALL));
static_assert(int(xray::render::rhi::FILTER_ANISOTROPIC) == int(D3D11_FILTER_ANISOTROPIC));
static_assert(int(xray::render::rhi::FILTER_COMPARISON_ANISOTROPIC) == int(D3D11_FILTER_COMPARISON_ANISOTROPIC));
static_assert(int(xray::render::rhi::FILTER_COMPARISON_MIN_MAG_MIP_LINEAR) == int(D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR));
static_assert(int(xray::render::rhi::TEXTURE_ADDRESS_MIRROR_ONCE) == int(D3D11_TEXTURE_ADDRESS_MIRROR_ONCE));
static_assert(int(xray::render::rhi::COLOR_WRITE_ENABLE_ALL) == int(D3D11_COLOR_WRITE_ENABLE_ALL));
static_assert(xray::render::rhi::COMMONSHADER_SAMPLER_SLOT_COUNT == D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT);
// net858: описания ресурсов и видов
#include "Engine/Render/xrRender/RhiResourceDesc.h"
#define XR_SAME_LAYOUT(A, B) static_assert(sizeof(A) == sizeof(B) && alignof(A) == alignof(B), #A " != " #B)
XR_SAME_LAYOUT(xray::render::rhi::Texture1DDesc, D3D11_TEXTURE1D_DESC);
XR_SAME_LAYOUT(xray::render::rhi::Texture2DDesc, D3D11_TEXTURE2D_DESC);
XR_SAME_LAYOUT(xray::render::rhi::Texture3DDesc, D3D11_TEXTURE3D_DESC);
XR_SAME_LAYOUT(xray::render::rhi::BufferDesc, D3D11_BUFFER_DESC);
XR_SAME_LAYOUT(xray::render::rhi::SubresourceData, D3D11_SUBRESOURCE_DATA);
XR_SAME_LAYOUT(xray::render::rhi::MappedSubresource, D3D11_MAPPED_SUBRESOURCE);
XR_SAME_LAYOUT(xray::render::rhi::Box, D3D11_BOX);
XR_SAME_LAYOUT(xray::render::rhi::ShaderResourceViewDesc, D3D11_SHADER_RESOURCE_VIEW_DESC);
XR_SAME_LAYOUT(xray::render::rhi::RenderTargetViewDesc, D3D11_RENDER_TARGET_VIEW_DESC);
XR_SAME_LAYOUT(xray::render::rhi::DepthStencilViewDesc, D3D11_DEPTH_STENCIL_VIEW_DESC);
XR_SAME_LAYOUT(xray::render::rhi::UnorderedAccessViewDesc, D3D11_UNORDERED_ACCESS_VIEW_DESC);
#undef XR_SAME_LAYOUT
static_assert(offsetof(xray::render::rhi::Texture2DDesc, SampleDesc) == offsetof(D3D11_TEXTURE2D_DESC, SampleDesc));
static_assert(offsetof(xray::render::rhi::Texture2DDesc, MiscFlags) == offsetof(D3D11_TEXTURE2D_DESC, MiscFlags));
static_assert(offsetof(xray::render::rhi::Texture3DDesc, Usage) == offsetof(D3D11_TEXTURE3D_DESC, Usage));
static_assert(offsetof(xray::render::rhi::BufferDesc, StructureByteStride) == offsetof(D3D11_BUFFER_DESC, StructureByteStride));
static_assert(offsetof(xray::render::rhi::ShaderResourceViewDesc, TextureCubeArray.NumCubes) ==
    offsetof(D3D11_SHADER_RESOURCE_VIEW_DESC, TextureCubeArray.NumCubes));
static_assert(offsetof(xray::render::rhi::RenderTargetViewDesc, Texture3D.WSize) ==
    offsetof(D3D11_RENDER_TARGET_VIEW_DESC, Texture3D.WSize));
static_assert(offsetof(xray::render::rhi::DepthStencilViewDesc, Texture2DArray.ArraySize) ==
    offsetof(D3D11_DEPTH_STENCIL_VIEW_DESC, Texture2DArray.ArraySize));
static_assert(offsetof(xray::render::rhi::UnorderedAccessViewDesc, Buffer.Flags) ==
    offsetof(D3D11_UNORDERED_ACCESS_VIEW_DESC, Buffer.Flags));
static_assert(int(xray::render::rhi::USAGE_STAGING) == int(D3D11_USAGE_STAGING));
static_assert(unsigned(xray::render::rhi::BIND_UNORDERED_ACCESS) == unsigned(D3D11_BIND_UNORDERED_ACCESS));
static_assert(unsigned(xray::render::rhi::CPU_ACCESS_READ) == unsigned(D3D11_CPU_ACCESS_READ));
static_assert(unsigned(xray::render::rhi::RESOURCE_MISC_GDI_COMPATIBLE) == unsigned(D3D11_RESOURCE_MISC_GDI_COMPATIBLE));
static_assert(int(xray::render::rhi::MAP_WRITE_NO_OVERWRITE) == int(D3D11_MAP_WRITE_NO_OVERWRITE));
static_assert(int(xray::render::rhi::SRV_DIMENSION_BUFFEREX) == int(D3D11_SRV_DIMENSION_BUFFEREX));
static_assert(int(xray::render::rhi::RTV_DIMENSION_TEXTURE3D) == int(D3D11_RTV_DIMENSION_TEXTURE3D));
static_assert(int(xray::render::rhi::DSV_DIMENSION_TEXTURE2DMSARRAY) == int(D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY));
static_assert(int(xray::render::rhi::UAV_DIMENSION_TEXTURE3D) == int(D3D11_UAV_DIMENSION_TEXTURE3D));
static_assert(unsigned(xray::render::rhi::DSV_READ_ONLY_STENCIL) == unsigned(D3D11_DSV_READ_ONLY_STENCIL));
// net860: запросы, входной формат, область вывода, поддержка формата, очистка, размерность, пределы
#include "Engine/Render/xrRender/RhiMiscDesc.h"
#define XR_SAME_LAYOUT(A, B) static_assert(sizeof(A) == sizeof(B) && alignof(A) == alignof(B), #A " != " #B)
XR_SAME_LAYOUT(xray::render::rhi::QueryDesc, D3D11_QUERY_DESC);
XR_SAME_LAYOUT(xray::render::rhi::InputElementDesc, D3D11_INPUT_ELEMENT_DESC);
XR_SAME_LAYOUT(xray::render::rhi::Viewport, D3D11_VIEWPORT);
XR_SAME_LAYOUT(xray::render::rhi::Rect, D3D11_RECT);
#undef XR_SAME_LAYOUT
static_assert(offsetof(xray::render::rhi::InputElementDesc, InputSlotClass) == offsetof(D3D11_INPUT_ELEMENT_DESC, InputSlotClass));
static_assert(offsetof(xray::render::rhi::InputElementDesc, InstanceDataStepRate) ==
    offsetof(D3D11_INPUT_ELEMENT_DESC, InstanceDataStepRate));
static_assert(offsetof(xray::render::rhi::Viewport, MaxDepth) == offsetof(D3D11_VIEWPORT, MaxDepth));
static_assert(offsetof(xray::render::rhi::Rect, bottom) == offsetof(D3D11_RECT, bottom));
static_assert(int(xray::render::rhi::QUERY_TIMESTAMP_DISJOINT) == int(D3D11_QUERY_TIMESTAMP_DISJOINT));
static_assert(int(xray::render::rhi::QUERY_SO_OVERFLOW_PREDICATE_STREAM3) == int(D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM3));
static_assert(int(xray::render::rhi::INPUT_PER_INSTANCE_DATA) == int(D3D11_INPUT_PER_INSTANCE_DATA));
static_assert(xray::render::rhi::APPEND_ALIGNED_ELEMENT == D3D11_APPEND_ALIGNED_ELEMENT);
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_TEXTURE2D) == unsigned(D3D11_FORMAT_SUPPORT_TEXTURE2D));
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_SHADER_SAMPLE) == unsigned(D3D11_FORMAT_SUPPORT_SHADER_SAMPLE));
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_RENDER_TARGET) == unsigned(D3D11_FORMAT_SUPPORT_RENDER_TARGET));
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_DEPTH_STENCIL) == unsigned(D3D11_FORMAT_SUPPORT_DEPTH_STENCIL));
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_DISPLAY) == unsigned(D3D11_FORMAT_SUPPORT_DISPLAY));
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET) ==
    unsigned(D3D11_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET));
static_assert(unsigned(xray::render::rhi::FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW) ==
    unsigned(D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW));
static_assert(unsigned(xray::render::rhi::CLEAR_STENCIL) == unsigned(D3D11_CLEAR_STENCIL));
static_assert(int(xray::render::rhi::RESOURCE_DIMENSION_TEXTURE3D) == int(D3D11_RESOURCE_DIMENSION_TEXTURE3D));
static_assert(xray::render::rhi::REQ_TEXTURE2D_U_OR_V_DIMENSION == D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);
static_assert(xray::render::rhi::STANDARD_MULTISAMPLE_PATTERN == unsigned(D3D11_STANDARD_MULTISAMPLE_PATTERN));
static_assert(xray::render::rhi::VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE ==
    D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE);
#include "SamplerD3D11.h" // net799
#include "SwapChainD3D11.h" // net827
#include "QueryD3D11.h" // net829
#include <d3d12.h> // net852 (A3.5.4.4c): бэкенд D3D12
#include <d3d11sdklayers.h> // net854: очереди сообщений слоёв отладки
#include <d3d12sdklayers.h>
#pragma comment(lib, "version.lib") // net870: версия D3D12Core.dll в отчёте
#include "EngineFactoryD3D12.h"
#include "EngineFactoryVk.h" // net1125 (A3.5.4.5 V2): бэкенд Vulkan
#include "RenderDeviceD3D12.h"
#include "SwapChainD3D12.h"
#include "RefCntAutoPtr.hpp"

#include "dg_diligent.h"
#include "dg_internal.h" // net434

#include <cstring>
#include <algorithm> // net855
#include <string> // net854
#include <atomic>
#include <memory>
#include <vector>
#include <unordered_map>
#include <mutex>

namespace xray::render::dg
{
namespace
{
Diligent::RefCntAutoPtr<Diligent::IRenderDevice> g_device;
Diligent::RefCntAutoPtr<Diligent::IDeviceContext> g_context;
// net813: отложенные контексты Diligent - за пулом движка (CHW::d3d_contexts_pool), и родные объекты всех контекстов
std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> g_deferred;
Diligent::RefCntAutoPtr<Diligent::ISwapChain> g_swapchain; // net827 (A3.5.3.2); net852: любого API
Diligent::RefCntAutoPtr<Diligent::ISwapChainD3D11> g_swapchain11; // net852: D3D11 - результат Present
// net852: не-D3D11 - движок рисует в свою цель (задний буфер у Diligent свой на каждый кадр), на present - копия
Diligent::RefCntAutoPtr<Diligent::ITexture> g_offscreen;
// net829 (A3.5.3.3): запросы движка (окклюзия, метки времени) - объекты Diligent; net842: движок держит сам IQuery
std::atomic<u64> g_query_made{}, g_query_native{}, g_query_released{};
// net831 (A3.5.3.5): точки синхронизации кадра - IFence Diligent (на D3D12/Vulkan - родной забор, на D3D11 - событие)
std::vector<Diligent::RefCntAutoPtr<Diligent::IFence>> g_fences;
std::mutex g_fences_lock;
// net848: контексты движка - сами контексты Diligent: 0 - немедленный, дальше отложенные (без ссылок - их держат
// g_context / g_deferred)
std::vector<Diligent::IDeviceContext*> g_ctx_list;
Diligent::RefCntAutoPtr<Diligent::IDeviceContext> g_async; // net1110 (O2): immediate-контекст очереди compute (-dg_async), нет - nullptr
bool g_async_want = false;
// net816 (A3.5.2.5): сэмплеры Diligent - для SRB (их десятки, движок держит их до конца устройства)
u64 g_frames{};
std::unique_ptr<BufferRegistry> g_buffers; // net422
std::atomic<bool> g_buffer_fail_logged{};
std::unique_ptr<TextureRegistry> g_textures; // net424
std::atomic<bool> g_texture_fail_logged{}; // буферы создаются и из потоков загрузки

// Сообщения Diligent - в лог движка
// net853: частые предупреждения D3D12, ожидаемые у слоя DG, - счётчиком (итог в on_device_destroy), не строкой на каждое:
// InvalidateState на стыках проходов при записанных командах; чтение буферов проходов кольцом без ожидания GPU
std::atomic<u64> g_msg_invalidate{}, g_msg_readback{};

thread_local int tl_quiet = 0; // net856: проба DXC - ошибки компиляции собирает сама, без потока сообщений

void DILIGENT_CALL_TYPE on_message(Diligent::DEBUG_MESSAGE_SEVERITY severity, const Diligent::Char* message,
    const Diligent::Char* function, const Diligent::Char* /*file*/, int /*line*/)
{
    if (tl_quiet)
        return;
    if (message && severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING)
    {
        if (strstr(message, "Invalidating context that has outstanding commands"))
        {
            ++g_msg_invalidate;
            return;
        }
        if (strstr(message, "never waits for GPU when mapping staging buffers"))
        {
            ++g_msg_readback;
            return;
        }
    }
    const char* tag = severity >= Diligent::DEBUG_MESSAGE_SEVERITY_ERROR ? "!" :
        severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING             ? "~" :
                                                                           "*";
    if (function)
        Msg("%s dg: Diligent: %s (%s)", tag, message ? message : "", function);
    else
        Msg("%s dg: Diligent: %s", tag, message ? message : "");
}
} // namespace

namespace
{
// net826 (A3.5.3.1): общее для подключения к готовому устройству и создания устройства Diligent - объекты Diligent
// (со ссылками из фабрики) забираются в g_*, отложенные контексты отдаются движку, реестры заводятся
void adopt(Diligent::IRenderDevice* dev, std::vector<Diligent::IDeviceContext*>& ctxs); // net848

Diligent::IEngineFactoryD3D11* factory_or_null()
{
    if (strstr(Core.Params, "-dg_no_diligent")) // net843: модуль DG без Diligent не рисует (состояния, сэмплеры)
        Msg("! dg: -dg_no_diligent is not supported since net843 - ignored");
    Diligent::IEngineFactoryD3D11* factory = Diligent::GetEngineFactoryD3D11();
    if (!factory)
    {
        Msg("! dg: no Diligent D3D11 engine factory");
        return nullptr;
    }
    factory->SetMessageCallback(on_message);
    return factory;
}

void release_all(Diligent::IRenderDevice* dev, std::vector<Diligent::IDeviceContext*>& ctxs)
{
    if (dev)
        dev->Release();
    for (Diligent::IDeviceContext*& c : ctxs)
        if (c)
            c->Release(), c = nullptr;
}
} // namespace

// net826 (A3.5.3.1): -r_api - какой бэкенд Diligent создаёт устройство. net864 (H.3 шаг 1): по умолчанию d3d12 -
// основной бэкенд; d3d11 - наследие (явно `-r_api d3d11` или откат, если D3D12 не поднялся / ниже базы)
namespace
{
const char* g_api = nullptr; // бэкенд созданного устройства (после отката - d3d11)
unsigned g_sm_max = 0; // net864: наибольшая модель шейдеров устройства D3D12 (0x60 = 6.0), 0 - не D3D12
unsigned g_fl12 = 0; // net864: уровень функций устройства D3D12 (D3D_FEATURE_LEVEL)

const char* requested_api()
{
    const char* p = strstr(Core.Params, "-r_api ");
    if (!p)
        return "d3d12";
    p += strlen("-r_api ");
    if (!strncmp(p, "d3d11", 5))
        return "d3d11";
    if (!strncmp(p, "d3d12", 5)) // net852 (A3.5.4.4c)
        return "d3d12";
    if (!strncmp(p, "vulkan", 6) || !strncmp(p, "vk", 2)) // net1125 (A3.5.4.5 V2)
        return "vulkan";
    Msg("~ dg: -r_api %.8s is unknown - using d3d12", p);
    return "d3d12";
}

// net864: наибольшая модель шейдеров (D3D12_FEATURE_SHADER_MODEL): спросить сверху - рантайм, не знающий значения,
// отвечает E_INVALIDARG; значения числами (в старом SDK констант 6_7+ нет)
unsigned d3d12_shader_model(ID3D12Device* d)
{
    if (!d)
        return 0;
    for (unsigned sm = 0x69; sm >= 0x60; --sm)
    {
        D3D12_FEATURE_DATA_SHADER_MODEL m{static_cast<D3D_SHADER_MODEL>(sm)};
        if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &m, sizeof(m))))
            return unsigned(m.HighestShaderModel);
    }
    return 0x51; // ответа нет - только DXBC
}

unsigned d3d12_feature_level(ID3D12Device* d)
{
    if (!d)
        return 0;
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL(0xc200), D3D_FEATURE_LEVEL_12_1,
        D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D12_FEATURE_DATA_FEATURE_LEVELS f{UINT(std::size(levels)), levels};
    if (FAILED(d->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &f, sizeof(f))))
    {
        f.NumFeatureLevels = UINT(std::size(levels) - 1); // рантайм без 12_2
        f.pFeatureLevelsRequested = levels + 1;
        if (FAILED(d->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &f, sizeof(f))))
            return 0;
    }
    return unsigned(f.MaxSupportedFeatureLevel);
}
} // namespace

const char* render_api()
{
    if (!g_api)
        g_api = requested_api();
    return g_api;
}

unsigned shader_model_max() { return g_sm_max; }

// net867 (H.3 шаг 4): ступень шейдеров D3D12 - модель для DXC и возможности (макросы DG_* в шейдерах)
namespace
{
ShaderTier g_tier{};
std::vector<std::pair<std::string, std::string>> g_tier_macros;

// net870 (H.3 шаг 3): какая сборка ядра D3D12 загружена - Agility SDK из bin\D3D12\ (экспорт D3D12SDKVersion/
// D3D12SDKPath в xrEngine.exe, entry_point.cpp) или системная из System32
void d3d12_runtime_log()
{
    HMODULE core = GetModuleHandleA("D3D12Core.dll");
    if (!core)
    {
        Msg("* dg: D3D12 runtime - D3D12Core.dll not loaded (old system runtime)");
        return;
    }
    char path[MAX_PATH]{};
    GetModuleFileNameA(core, path, MAX_PATH);
    char ver[64] = "?";
    DWORD dummy = 0;
    const DWORD sz = GetFileVersionInfoSizeA(path, &dummy);
    if (sz)
    {
        std::vector<char> buf(sz);
        VS_FIXEDFILEINFO* fi = nullptr;
        UINT len = 0;
        if (GetFileVersionInfoA(path, 0, sz, buf.data()) && VerQueryValueA(buf.data(), "\\", (void**)&fi, &len) && fi)
            xr_sprintf(ver, "%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
                HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
    }
    const bool agility = strstr(path, "\\D3D12\\D3D12Core.dll") != nullptr;
    Msg("* dg: D3D12 runtime %s - %s (%s)", ver, agility ? "Agility SDK" : "system", path);
}

void tier_setup(ID3D12Device* d)
{
    g_tier = {};
    g_tier_macros.clear();
    if (!d || g_sm_max < 0x60)
        return;
    // ступень A - 6.6 (база H.2), ниже - 6.0; 6.9 (ступень C) - только явно: -dg_sm 69 (функций 6.9 в шейдерах пока нет)
    unsigned sm = g_sm_max >= 0x66 ? 0x66u : 0x60u;
    if (const char* p = strstr(Core.Params, "-dg_sm "))
    {
        const unsigned want = unsigned(strtoul(p + 7, nullptr, 16)); // "66" -> 0x66
        if (want >= 0x60 && want <= 0x69)
            sm = want;
    }
    if (sm > g_sm_max)
        sm = g_sm_max;
    g_tier.sm = sm;
    D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
    if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o))))
        g_tier.bindless = o.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_3 && sm >= 0x66;
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
    if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof(o1))))
    {
        // net869: -dg_no_wave - волновые операции в шейдерах выключить (сравнение; DG_WAVE 0)
        g_tier.wave = o1.WaveOps != FALSE && !strstr(Core.Params, "-dg_no_wave");
        g_tier.int64 = o1.Int64ShaderOps != FALSE;
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 o4{};
    if (SUCCEEDED(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &o4, sizeof(o4))))
        g_tier.fp16 = o4.Native16BitShaderOpsSupported != FALSE;
    char v[8];
    xr_sprintf(v, "%x", sm);
    g_tier_macros = {{"DG_SM", v}, {"DG_WAVE", g_tier.wave ? "1" : "0"}, {"DG_FP16", g_tier.fp16 ? "1" : "0"},
        {"DG_INT64", g_tier.int64 ? "1" : "0"}, {"DG_BINDLESS", g_tier.bindless ? "1" : "0"}};
    Msg("* dg: shader tier - SM %u.%u (device %u.%u)%s; wave ops %d, fp16 %d, int64 %d, bindless %d", sm >> 4, sm & 0xF,
        g_sm_max >> 4, g_sm_max & 0xF, strstr(Core.Params, "-dg_sm ") ? " (-dg_sm)" : "", int(g_tier.wave),
        int(g_tier.fp16), int(g_tier.int64), int(g_tier.bindless));
}
} // namespace

// net1127 (A3.5.4.5 V3): ступень шейдеров Vulkan - пока минимальная (SM 6.0 как база DXC, без волн/fp16/int64/bindless): сначала
// собрать все шейдеры, возможности - потом по таблице устройства
namespace
{
void tier_setup_vk()
{
    g_tier = {};
    g_tier.sm = 0x60;
    g_tier_macros = {{"DG_SM", "60"}, {"DG_WAVE", "0"}, {"DG_FP16", "0"}, {"DG_INT64", "0"}, {"DG_BINDLESS", "0"},
        {"DG_VULKAN", "1"}};
    Msg("* dg: shader tier (Vulkan) - SM 6.0 base (DXC -> SPIR-V), wave/fp16/int64/bindless off");
}
} // namespace

const ShaderTier& shader_tier() { return g_tier; }
const std::vector<std::pair<std::string, std::string>>& shader_tier_macros() { return g_tier_macros; }

// net854 (F.4) ----------------------------------------------------------------------------------------------------
// Сообщения слоёв отладки D3D11/D3D12 идут в очередь устройства (без отладчика их не видно): раз в кадр - в лог движка.
// Каждое сообщение (по ID) - первые 3 раза строкой, дальше счётом; итог - при конце устройства
namespace
{
ID3D11InfoQueue* g_iq11{};
ID3D12InfoQueue* g_iq12{};
std::unordered_map<int, u64> g_iq_counts;
std::unordered_map<int, std::string> g_iq_text; // net855: первый текст вида - для итога
std::unordered_map<int, int> g_iq_sev;
u64 g_iq_total{}, g_iq_errors{};

template <class Queue, class Message>
void debug_queue_drain_impl(Queue* q, const char* api)
{
    const UINT64 n = q->GetNumStoredMessages();
    std::vector<unsigned char> buf;
    for (UINT64 i = 0; i < n; ++i)
    {
        SIZE_T len = 0;
        if (FAILED(q->GetMessage(i, nullptr, &len)) || !len)
            continue;
        buf.resize(len);
        Message* m = reinterpret_cast<Message*>(buf.data());
        if (FAILED(q->GetMessage(i, m, &len)))
            continue;
        const int sev = int(m->Severity); // 0 повреждение, 1 ошибка, 2 предупреждение, 3 сведения, 4 сообщение
        if (sev > 2)
            continue;
        ++g_iq_total;
        if (sev <= 1)
            ++g_iq_errors;
        u64& cnt = g_iq_counts[int(m->ID)];
        if (cnt == 0)
        {
            g_iq_text[int(m->ID)].assign(m->pDescription, std::min<size_t>(m->DescriptionByteLength, 200));
            g_iq_sev[int(m->ID)] = sev;
        }
        if (++cnt <= 3)
            Msg("%s dg: %s debug: %.*s%s", sev <= 1 ? "!" : "~", api, int(m->DescriptionByteLength), m->pDescription,
                cnt == 3 ? " (further ones - counted)" : "");
    }
    q->ClearStoredMessages();
}
} // namespace

void debug_queue_open()
{
    if (ID3D12Device* d12 = native_device12())
        d12->QueryInterface(__uuidof(ID3D12InfoQueue), reinterpret_cast<void**>(&g_iq12));
    else if (ID3D11Device* d11 = native_device())
        d11->QueryInterface(__uuidof(ID3D11InfoQueue), reinterpret_cast<void**>(&g_iq11));
    Msg("%s dg: debug layer messages %s", (g_iq11 || g_iq12) ? "*" : "~",
        (g_iq11 || g_iq12) ? "go to this log every frame" : "are not available (no info queue)");
}

void debug_queue_drain()
{
    if (g_iq12)
        debug_queue_drain_impl<ID3D12InfoQueue, D3D12_MESSAGE>(g_iq12, "D3D12");
    if (g_iq11)
        debug_queue_drain_impl<ID3D11InfoQueue, D3D11_MESSAGE>(g_iq11, "D3D11");
}

void debug_queue_close()
{
    if (!g_iq11 && !g_iq12)
        return;
    debug_queue_drain();
    Msg("%s dg: debug layer: %llu messages (%llu errors), %u kinds", g_iq_errors ? "!" : "*",
        (unsigned long long)g_iq_total, (unsigned long long)g_iq_errors, unsigned(g_iq_counts.size()));
    {
        // net855: итог по видам - сколько раз и начало первого сообщения
        std::vector<std::pair<u64, int>> kinds;
        for (const auto& [id, n] : g_iq_counts)
            kinds.emplace_back(n, id);
        std::sort(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < kinds.size() && i < 16; ++i)
        {
            const int id = kinds[i].second;
            const std::string& t = g_iq_text[id];
            Msg("%s dg: debug layer kind %d x%llu: %.*s", g_iq_sev[id] <= 1 ? "!" : "~", id,
                (unsigned long long)kinds[i].first, int(std::min<size_t>(t.size(), 160)), t.c_str());
        }
    }
    g_iq_text.clear();
    g_iq_sev.clear();
    if (g_iq11)
        g_iq11->Release(), g_iq11 = nullptr;
    if (g_iq12)
        g_iq12->Release(), g_iq12 = nullptr;
    g_iq_counts.clear();
    g_iq_total = g_iq_errors = 0;
}

namespace
{
// net861 (G.3 e): адаптер - первый аппаратный в списке Diligent (порядок DXGI EnumAdapters1: прежний CHW::CreateD3D
// брал адаптер 0); программного - только если других нет (решает Diligent)
template <class Factory>
Diligent::Uint32 pick_adapter(Factory* factory, const Diligent::Version& ver)
{
    Diligent::Uint32 n = 0;
    factory->EnumerateAdapters(ver, n, nullptr);
    std::vector<Diligent::GraphicsAdapterInfo> infos(n);
    if (n)
        factory->EnumerateAdapters(ver, n, infos.data());
    // net1173 (F5.2): -dg_software - программный адаптер (WARP; на Linux - lavapipe, если ICD установлен): кадр на
    // машине без видеокарты (xrFrame)
    if (strstr(Core.Params, "-dg_software"))
    {
        for (Diligent::Uint32 i = 0; i < n; ++i)
            if (infos[i].Type == Diligent::ADAPTER_TYPE_SOFTWARE)
            {
                Msg("* dg: -dg_software - software adapter '%s'", infos[i].Description);
                return i;
            }
        Msg("! dg: -dg_software - no software adapter in Diligent's list (%u adapters)", n);
    }
    for (Diligent::Uint32 i = 0; i < n; ++i)
        if (infos[i].Type != Diligent::ADAPTER_TYPE_SOFTWARE)
            return i;
    Msg("~ dg: no hardware adapter in Diligent's list (%u adapters) - Diligent picks the adapter", n);
    return Diligent::DEFAULT_ADAPTER_ID;
}

template <class CI>
void common_info(CI& ci, bool debug, unsigned count)
{
    ci.EnableValidation = debug;
    ci.GraphicsAPIVersion = Diligent::Version{11, 0};
    ci.Features.OcclusionQueries = Diligent::DEVICE_FEATURE_STATE_OPTIONAL; // net829: запросы движка - IQuery
    ci.Features.TimestampQueries = Diligent::DEVICE_FEATURE_STATE_OPTIONAL;
    ci.Features.BindlessResources = Diligent::DEVICE_FEATURE_STATE_OPTIONAL; // net887 (GD2.3): таблица материалов статики
    // mm16 (LW12a): трассировка лучей - структуры ускорения и лучи из любого шейдера (ray query), если устройство
    // умеет: без запроса Diligent её не включает. Ключ запуска -no_rt - устройство как до mm16
    if (!strstr(Core.Params, "-no_rt"))
        ci.Features.RayTracing = Diligent::DEVICE_FEATURE_STATE_OPTIONAL;
    ci.NumDeferredContexts = count;
}
} // namespace

namespace
{
// net1125 (A3.5.4.5, V2): устройство Vulkan. Очереди -dg_async - те же, что у D3D12: ищем отдельную очередь compute.
// Шейдеры движка пока не собираются (V3): без них игра до рисования не дойдёт - проверяется создание устройства,
// адаптер, очереди, цепочка обмена
bool create_vulkan(bool debug, unsigned count, Diligent::IRenderDevice*& dev, std::vector<Diligent::IDeviceContext*>& ctxs)
{
    Diligent::IEngineFactoryVk* factory = Diligent::GetEngineFactoryVk();
    if (!factory)
    {
        Msg("! dg: no Diligent Vulkan engine factory");
        return false;
    }
    factory->SetMessageCallback(on_message);
    Diligent::EngineVkCreateInfo ci;
    common_info(ci, debug, count);
    ci.GraphicsAPIVersion = Diligent::Version{1, 3}; // Vulkan 1.3 (H, ступень A)
    // net1135: динамическая куча Vulkan (8 МБ по умолчанию) кончалась за кадр - константы и потоковые вершины движка
    ci.DynamicHeapSize = 256u << 20;
    // net1136: пулы запросов Vulkan - как у D3D12 (net854): метки времени переписи кадра и окклюзия движка
    ci.QueryPoolSizes[Diligent::QUERY_TYPE_OCCLUSION] = 4096;
    ci.QueryPoolSizes[Diligent::QUERY_TYPE_BINARY_OCCLUSION] = 1024;
    ci.QueryPoolSizes[Diligent::QUERY_TYPE_TIMESTAMP] = 8192;
    ci.QueryPoolSizes[Diligent::QUERY_TYPE_DURATION] = 1024;
    ci.AdapterId = pick_adapter(factory, ci.GraphicsAPIVersion);
    Diligent::ImmediateContextCreateInfo ictx[2];
    // net1141: вторая очередь на Vulkan - шаг V4 (слои изображений между очередями не учитываются: задний буфер
    // оставался UNDEFINED, сцена чёрная); до него -dg_async на Vulkan не действует
    if (strstr(Core.Params, "-dg_async"))
        Msg("~ dg: -dg_async is ignored on Vulkan until V4 (queue layout tracking)");
    if (false)
    {
        Diligent::Uint32 an = 0;
        factory->EnumerateAdapters(ci.GraphicsAPIVersion, an, nullptr);
        std::vector<Diligent::GraphicsAdapterInfo> ainfos(an);
        if (an)
            factory->EnumerateAdapters(ci.GraphicsAPIVersion, an, ainfos.data());
        int cq = -1;
        if (ci.AdapterId < an)
        {
            const Diligent::GraphicsAdapterInfo& a = ainfos[ci.AdapterId];
            for (Diligent::Uint32 q = 0; q < a.NumQueues; ++q)
                if ((a.Queues[q].QueueType & Diligent::COMMAND_QUEUE_TYPE_PRIMARY_MASK) == Diligent::COMMAND_QUEUE_TYPE_COMPUTE &&
                    a.Queues[q].MaxDeviceContexts > 0)
                {
                    cq = int(q);
                    break;
                }
        }
        if (cq >= 0)
        {
            ictx[0] = Diligent::ImmediateContextCreateInfo("dg graphics", 0);
            ictx[1] = Diligent::ImmediateContextCreateInfo("dg compute", Diligent::Uint8(cq));
            ci.pImmediateContextInfo = ictx;
            ci.NumImmediateContexts = 2;
            ctxs.assign(2 + count, nullptr);
            g_async_want = true;
            Msg("* dg: -dg_async: compute queue %d (Vulkan)", cq);
        }
        else
            Msg("~ dg: -dg_async: no separate compute queue on the adapter - async compute off");
    }
    try
    {
        factory->CreateDeviceAndContextsVk(ci, &dev, ctxs.data());
    }
    catch (...)
    {
        dev = nullptr;
    }
    bool ok = dev != nullptr;
    for (Diligent::IDeviceContext* c : ctxs)
        ok = ok && c;
    if (ok)
    {
        const Diligent::GraphicsAdapterInfo& a = dev->GetAdapterInfo();
        Msg("* dg: Vulkan device - %s (vendor %04x, device %04x), %llu MB local, API %u.%u", a.Description, a.VendorId,
            a.DeviceId, (unsigned long long)(a.Memory.LocalMemory >> 20), dev->GetDeviceInfo().APIVersion.Major,
            dev->GetDeviceInfo().APIVersion.Minor);
        if (!GetModuleHandleA("spv_dxcompiler.dll"))
        {
            // net1128: имя без пути ищется по правилам поиска DLL процесса - пробуем и рядом с exe, и рядом с модулем DG
            HMODULE self = nullptr;
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(&create_vulkan), &self);
            char dir[MAX_PATH]{};
            GetModuleFileNameA(self, dir, MAX_PATH);
            if (char* sl = strrchr(dir, '\\'))
                sl[1] = 0;
            char full[MAX_PATH + 32]{};
            xr_sprintf(full, "%sspv_dxcompiler.dll", dir);
            HMODULE m = LoadLibraryA(full);
            if (!m)
                m = LoadLibraryA("spv_dxcompiler.dll");
            if (m)
                Msg("* dg: spv_dxcompiler.dll loaded (%s)", full);
            else
                Msg("! dg: spv_dxcompiler.dll (DXC with SPIR-V) not loaded from '%s' - error %lu - shaders will not build", full,
                    GetLastError());
        }
    }
    else
        Msg("! dg: Diligent failed to create the Vulkan device");
    return ok;
}
} // namespace

bool create_device(bool debug, Diligent::IRenderDevice** out_device, Diligent::IDeviceContext** contexts, unsigned count)
{
    if (g_device || !out_device || !contexts)
        return false;
    // net848 (A3.5.4.3f): контексты движка - контексты Diligent, подключения к устройству движка больше нет
    if (strstr(Core.Params, "-dg_native_device"))
        Msg("! dg: -dg_native_device is not supported since net848 - ignored");
    if (strstr(Core.Params, "-dg_native_contexts"))
        Msg("! dg: -dg_native_contexts is not supported since net848 - ignored");
    bool d3d12 = !strcmp(render_api(), "d3d12"); // net852 (A3.5.4.4c); net864 - по умолчанию
    bool vk = !strcmp(render_api(), "vulkan"); // net1125 (A3.5.4.5 V2)
    Diligent::IRenderDevice* dev = nullptr;
    std::vector<Diligent::IDeviceContext*> ctxs(1 + count, nullptr);
    if (vk && !create_vulkan(debug, count, dev, ctxs))
    {
        Msg("! dg: Vulkan did not start - falling back to D3D12");
        release_all(dev, ctxs);
        ctxs.assign(1 + count, nullptr);
        g_async_want = false;
        dev = nullptr;
        vk = false;
        d3d12 = true;
    }
    Diligent::IEngineFactoryD3D12* factory12 = d3d12 ? Diligent::GetEngineFactoryD3D12() : nullptr;
    if (d3d12 && (!factory12 || !factory12->LoadD3D12()))
    {
        Msg("! dg: no Diligent D3D12 engine factory or d3d12.dll - falling back to D3D11 (legacy)");
        d3d12 = false;
    }
    if (d3d12)
    {
        Diligent::IEngineFactoryD3D12* factory = factory12;
        factory->SetMessageCallback(on_message);
        Diligent::EngineD3D12CreateInfo ci;
        common_info(ci, debug, count);
        // net854 (F.4): слой отладки D3D12 - -d3d_debug (Debug/Mixed); без остановок в отладчике (по умолчанию Diligent
        // ставит BREAK_ON_CORRUPTION - без отладчика это падение), -d3d_break - останавливаться; -d3d_gbv - проверка
        // на GPU (медленно, только проверочные прогоны)
        ci.D3D12ValidationFlags = Diligent::D3D12_VALIDATION_FLAG_NONE;
        if (debug && strstr(Core.Params, "-d3d_break"))
            ci.D3D12ValidationFlags |= Diligent::D3D12_VALIDATION_FLAG_BREAK_ON_ERROR |
                Diligent::D3D12_VALIDATION_FLAG_BREAK_ON_CORRUPTION;
        if (strstr(Core.Params, "-d3d_gbv"))
        {
            if (debug)
                ci.D3D12ValidationFlags |= Diligent::D3D12_VALIDATION_FLAG_ENABLE_GPU_BASED_VALIDATION;
            else
                Msg("~ dg: -d3d_gbv needs the debug layer (-d3d_debug, Debug/Mixed build) - ignored");
        }
        // SRB движка - на каждый PSO и контекст (переменные MUTABLE): видимая шейдерам куча дескрипторов - с запасом
        ci.GPUDescriptorHeapSize[0] = 262144;
        ci.GPUDescriptorHeapDynamicSize[0] = 131072;
        // сэмплеры: предел D3D12 - 2048 на всю кучу (статическая + динамическая части). SRB движка держат сэмплеры
        // в статической - при нехватке Diligent пишет об этом в лог (тогда - отдельная сигнатура сэмплеров)
        ci.GPUDescriptorHeapSize[1] = 1792;
        ci.GPUDescriptorHeapDynamicSize[1] = 256;
        // net854: пулы запросов D3D12 - фиксированные кучи (по умолчанию 128 окклюзий, 512 меток времени): окклюзия
        // движка и метки переписи кадра (DurationQueryHelper на каждый проход DG) их выбирали - «Failed to allocate
        // D3D12 query», затем вылет в QueryManagerD3D12::ReadQueryData (Mixed, -frame_diag)
        ci.QueryPoolSizes[Diligent::QUERY_TYPE_OCCLUSION] = 4096;
        ci.QueryPoolSizes[Diligent::QUERY_TYPE_BINARY_OCCLUSION] = 1024;
        ci.QueryPoolSizes[Diligent::QUERY_TYPE_TIMESTAMP] = 8192;
        ci.QueryPoolSizes[Diligent::QUERY_TYPE_DURATION] = 1024;
        ci.AdapterId = pick_adapter(factory, ci.GraphicsAPIVersion);
        // net1110 (O2): -dg_async - вторая очередь (compute) для асинхронных проходов. Контексты Diligent: [0] графика,
        // [1] compute, затем отложенные; ищем отдельную очередь compute на адаптере (не графическую)
        Diligent::ImmediateContextCreateInfo ictx[2];
        if (strstr(Core.Params, "-dg_async"))
        {
            Diligent::Uint32 an = 0;
            factory->EnumerateAdapters(ci.GraphicsAPIVersion, an, nullptr);
            std::vector<Diligent::GraphicsAdapterInfo> ainfos(an);
            if (an)
                factory->EnumerateAdapters(ci.GraphicsAPIVersion, an, ainfos.data());
            int cq = -1;
            if (ci.AdapterId < an)
            {
                const Diligent::GraphicsAdapterInfo& a = ainfos[ci.AdapterId];
                for (Diligent::Uint32 q = 0; q < a.NumQueues; ++q)
                    if ((a.Queues[q].QueueType & Diligent::COMMAND_QUEUE_TYPE_PRIMARY_MASK) == Diligent::COMMAND_QUEUE_TYPE_COMPUTE &&
                        a.Queues[q].MaxDeviceContexts > 0)
                    {
                        cq = int(q);
                        break;
                    }
            }
            if (cq >= 0)
            {
                ictx[0] = Diligent::ImmediateContextCreateInfo("dg graphics", 0);
                ictx[1] = Diligent::ImmediateContextCreateInfo("dg compute", Diligent::Uint8(cq));
                ci.pImmediateContextInfo = ictx;
                ci.NumImmediateContexts = 2;
                ctxs.assign(2 + count, nullptr);
                g_async_want = true;
                Msg("* dg: -dg_async: compute queue %d", cq);
            }
            else
                Msg("~ dg: -dg_async: no separate compute queue on the adapter - async compute off");
        }
        // net1048: DRED - при потере устройства (зависание GPU, TDR, сбой страницы) знать, на какой команде; включается
        // до создания устройства, без слоя отладки, цена - несколько процентов (только -dg_dred)
        if (strstr(Core.Params, "-dg_dred"))
        {
            using GetDbg = HRESULT(WINAPI*)(REFIID, void**);
            HMODULE m = GetModuleHandleA("d3d12.dll");
            GetDbg get = m ? reinterpret_cast<GetDbg>(GetProcAddress(m, "D3D12GetDebugInterface")) : nullptr;
            ID3D12DeviceRemovedExtendedDataSettings* st = nullptr;
            if (get && SUCCEEDED(get(IID_PPV_ARGS(&st))) && st)
            {
                st->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
                st->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
                ID3D12DeviceRemovedExtendedDataSettings1* st1 = nullptr;
                if (SUCCEEDED(st->QueryInterface(IID_PPV_ARGS(&st1))) && st1)
                {
                    st1->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
                    st1->Release();
                }
                st->Release();
                Msg("* dg: DRED on (breadcrumbs, page faults)");
            }
            else
                Msg("! dg: DRED not available");
        }
        try
        {
            factory->CreateDeviceAndContextsD3D12(ci, &dev, ctxs.data());
        }
        catch (...)
        {
            dev = nullptr;
        }
        // net864 (H.3 шаг 1): база D3D12 - устройство и контексты есть, модель шейдеров не ниже kBaseSM; иначе - D3D11.
        // Порог 6.0, пока ступени (шаг 4) не сделаны; затем 6.6
        constexpr unsigned kBaseSM = 0x60;
        bool ok = dev != nullptr;
        for (Diligent::IDeviceContext* c : ctxs)
            ok = ok && c;
        if (ok)
        {
            Diligent::RefCntAutoPtr<Diligent::IRenderDeviceD3D12> d12(dev, Diligent::IID_RenderDeviceD3D12);
            g_sm_max = d3d12_shader_model(d12 ? d12->GetD3D12Device() : nullptr);
            g_fl12 = d3d12_feature_level(d12 ? d12->GetD3D12Device() : nullptr);
            d3d12_runtime_log(); // net870
            tier_setup(d12 ? d12->GetD3D12Device() : nullptr); // net867
            if (g_sm_max < kBaseSM)
            {
                Msg("! dg: D3D12 device shader model %u.%u is below the base %u.%u - falling back to D3D11 (legacy)",
                    g_sm_max >> 4, g_sm_max & 0xF, kBaseSM >> 4, kBaseSM & 0xF);
                ok = false;
            }
        }
        else
            Msg("! dg: Diligent failed to create the D3D12 device - falling back to D3D11 (legacy)");
        if (!ok)
        {
            release_all(dev, ctxs);
            ctxs.assign(1 + count, nullptr); // net1110: откат на D3D11 - без второй очереди
            g_async_want = false;
            dev = nullptr;
            g_sm_max = g_fl12 = 0;
            tier_setup(nullptr);
            d3d12 = false;
        }
    }
    if (vk)
    {
        g_sm_max = 0x60; // net1127: ступень Vulkan - база DXC SM 6.0
        tier_setup_vk();
    }
    g_api = vk ? "vulkan" : d3d12 ? "d3d12" : "d3d11"; // net864: бэкенд устройства (с учётом отката)
    if (!d3d12 && !vk)
    {
        Diligent::IEngineFactoryD3D11* factory = factory_or_null();
        if (!factory)
            return false;
        Diligent::EngineD3D11CreateInfo ci;
        common_info(ci, debug, count);
        ci.AdapterId = pick_adapter(factory, ci.GraphicsAPIVersion);
        try
        {
            factory->CreateDeviceAndContextsD3D11(ci, &dev, ctxs.data());
        }
        catch (...)
        {
            dev = nullptr;
        }
    }
    bool all = dev != nullptr;
    for (Diligent::IDeviceContext* c : ctxs)
        all = all && c;
    if (!all)
    {
        Msg("! dg: Diligent failed to create the %s device and %u contexts", vk ? "Vulkan" : d3d12 ? "D3D12" : "D3D11",
            unsigned(ctxs.size()));
        release_all(dev, ctxs);
        return false;
    }
    if (dev->GetAdapterInfo().Type == Diligent::ADAPTER_TYPE_SOFTWARE)
        Msg("~ dg: Diligent created a software (WARP) device");
    dev->AddRef(); // net849: устройство движка - IRenderDevice, ссылка движка (CHW::DestroyDevice - _RELEASE)
    *out_device = dev;
    if (g_async_want && ctxs.size() == 2 + count)
    {
        g_async.Attach(ctxs[1]); // net1110: контекст compute - у модуля, не у движка
        ctxs.erase(ctxs.begin() + 1);
    }
    // ссылки движка (CHW::DestroyDevice - _RELEASE): отложенные - [0..count), немедленный - [count]
    for (unsigned i = 0; i < count; ++i)
    {
        contexts[i] = ctxs[1 + i];
        contexts[i]->AddRef();
    }
    contexts[count] = ctxs[0];
    contexts[count]->AddRef();
    adopt(dev, ctxs);
    if (debug) // net854 (F.4): сообщения слоя отладки - в лог движка (on_frame_end)
        debug_queue_open();
    return true;
}

ID3D11Device* native_device(Diligent::IRenderDevice* device)
{
    if (!device)
        device = g_device;
    if (!device)
        return nullptr;
    Diligent::RefCntAutoPtr<Diligent::IRenderDeviceD3D11> d11(device, Diligent::IID_RenderDeviceD3D11);
    return d11 ? d11->GetD3D11Device() : nullptr;
}

// net852: родное устройство D3D12 - только бэкенд D3D12 (возможности, форматы); без ссылки
ID3D12Device* native_device12()
{
    if (!g_device)
        return nullptr;
    Diligent::RefCntAutoPtr<Diligent::IRenderDeviceD3D12> d12(g_device, Diligent::IID_RenderDeviceD3D12);
    return d12 ? d12->GetD3D12Device() : nullptr;
}

// net1048: DRED - потеря устройства: причина, по каждому списку команд - последняя выполненная команда (и метки
// проходов рядом), сбой страницы - адрес и ресурсы около него
void dred_check(const char* where)
{
    static std::atomic<bool> s_done{false};
    ID3D12Device* d = native_device12();
    if (!d || s_done.load())
        return;
    const HRESULT why = d->GetDeviceRemovedReason();
    if (SUCCEEDED(why) || s_done.exchange(true))
        return;
    Msg("! dg: D3D12 device removed (0x%08X) - noticed at %s", unsigned(why), where);
    {   // net1396: последний начатый проход DG на этом потоке (точный с -dg_gpu_serial: GPU ждётся на стыке проходов)
        extern thread_local const char* tl_gpu_scope;
        Msg("! dg: last DG pass entered on this thread: '%s'", tl_gpu_scope && *tl_gpu_scope ? tl_gpu_scope : "-");
    }
    debug_queue_drain(); // net1119: сообщения слоя отладки, накопленные до потери устройства (раньше выводились только в конце кадра - до него не доходили)
    static const char* const kOp[] = {"SetMarker", "BeginEvent", "EndEvent", "DrawInstanced", "DrawIndexedInstanced",
        "ExecuteIndirect", "Dispatch", "CopyBufferRegion", "CopyTextureRegion", "CopyResource", "CopyTiles",
        "ResolveSubresource", "ClearRTV", "ClearUAV", "ClearDSV", "ResourceBarrier", "ExecuteBundle", "Present",
        "ResolveQueryData", "BeginSubmission", "EndSubmission"};
    const auto op_name = [](D3D12_AUTO_BREADCRUMB_OP op) {
        return unsigned(op) < std::size(kOp) ? kOp[op] : "op";
    };
    const auto narrow = [](const wchar_t* w) {
        std::string r;
        for (; w && *w; ++w)
            r += *w < 128 ? char(*w) : '?';
        return r;
    };
    ID3D12DeviceRemovedExtendedData1* dred1 = nullptr;
    ID3D12DeviceRemovedExtendedData* dred = nullptr;
    if (FAILED(d->QueryInterface(IID_PPV_ARGS(&dred))) || !dred)
    {
        Msg("! dg: DRED: no data (start with -dg_dred)");
        return;
    }
    d->QueryInterface(IID_PPV_ARGS(&dred1));
    u32 lists = 0;
    if (dred1)
    {
        D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 out{};
        if (SUCCEEDED(dred1->GetAutoBreadcrumbsOutput1(&out)))
            for (const D3D12_AUTO_BREADCRUMB_NODE1* n = out.pHeadAutoBreadcrumbNode; n && lists < 64; n = n->pNext)
            {
                const u32 last = n->pLastBreadcrumbValue ? *n->pLastBreadcrumbValue : 0;
                if (last >= n->BreadcrumbCount)
                    continue; // список выполнен целиком
                ++lists;
                Msg("! dg: DRED list '%s' queue '%s': %u of %u done", narrow(n->pCommandListDebugNameW).c_str(),
                    narrow(n->pCommandQueueDebugNameW).c_str(), last, n->BreadcrumbCount);
                std::string ctx;
                for (u32 c = 0; c < n->BreadcrumbContextsCount; ++c)
                    if (n->pBreadcrumbContexts[c].BreadcrumbIndex <= last)
                        ctx = narrow(n->pBreadcrumbContexts[c].pContextString);
                if (!ctx.empty())
                    Msg("! dg: DRED   last marker before the stop: %s", ctx.c_str());
                const u32 b = last > 6 ? last - 6 : 0, e = std::min(n->BreadcrumbCount, last + 4);
                for (u32 i = b; i < e; ++i)
                    Msg("! dg: DRED   %s%u %s", i == last ? "> " : "  ", i, op_name(n->pCommandHistory[i]));
            }
    }
    else
    {
        D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT out{};
        if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&out)))
            for (const D3D12_AUTO_BREADCRUMB_NODE* n = out.pHeadAutoBreadcrumbNode; n && lists < 64; n = n->pNext)
            {
                const u32 last = n->pLastBreadcrumbValue ? *n->pLastBreadcrumbValue : 0;
                if (last >= n->BreadcrumbCount)
                    continue;
                ++lists;
                Msg("! dg: DRED list '%s': %u of %u done, next %s", narrow(n->pCommandListDebugNameW).c_str(), last,
                    n->BreadcrumbCount, op_name(n->pCommandHistory[last]));
            }
    }
    if (!lists)
        Msg("! dg: DRED: all command lists completed (no breadcrumbs - started without -dg_dred?)");
    D3D12_DRED_PAGE_FAULT_OUTPUT pf{};
    if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&pf)) && pf.PageFaultVA)
    {
        Msg("! dg: DRED page fault at VA 0x%llX", (unsigned long long)pf.PageFaultVA);
        u32 k = 0;
        for (const D3D12_DRED_ALLOCATION_NODE* a = pf.pHeadExistingAllocationNode; a && k < 8; a = a->pNext, ++k)
            Msg("! dg: DRED   existing: %s (type %u)", narrow(a->ObjectNameW).c_str(), unsigned(a->AllocationType));
        k = 0;
        for (const D3D12_DRED_ALLOCATION_NODE* a = pf.pHeadRecentFreedAllocationNode; a && k < 8; a = a->pNext, ++k)
            Msg("! dg: DRED   freed: %s (type %u)", narrow(a->ObjectNameW).c_str(), unsigned(a->AllocationType));
    }
    if (dred1)
        dred1->Release();
    dred->Release();
    FlushLog();
}

bool device_caps(DeviceCaps& caps)
{
    caps = {};
    if (!g_device)
        return false;
    const Diligent::DeviceFeatures& f = g_device->GetDeviceInfo().Features;
    caps.compute = f.ComputeShaders != Diligent::DEVICE_FEATURE_STATE_DISABLED;
    if (ID3D11Device* d = native_device())
    {
        caps.feature_level = unsigned(d->GetFeatureLevel());
        D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
        d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options));
        D3D11_FEATURE_DATA_DOUBLES doubles{};
        d->CheckFeatureSupport(D3D11_FEATURE_DOUBLES, &doubles, sizeof(doubles));
        caps.doubles = doubles.DoublePrecisionFloatShaderOps != 0;
        caps.sad4 = options.SAD4ShaderInstructions != 0;
        caps.ext_doubles = options.ExtendedDoublesShaderInstructions != 0;
    }
    else if (ID3D12Device* d12 = native_device12()) // net852
    {
        caps.feature_level = unsigned(D3D_FEATURE_LEVEL_11_0); // движку - SM5 (байт-код DXBC)
        D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
        if (SUCCEEDED(d12->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o))))
            caps.doubles = o.DoublePrecisionFloatShaderOps != 0;
    }
    else
        caps.feature_level = unsigned(D3D_FEATURE_LEVEL_11_0); // Vulkan Diligent - не ниже 11_0
    return true;
}

ID3D11DeviceContext* native_context(Diligent::IDeviceContext* ctx)
{
    if (!ctx)
        return nullptr;
    Diligent::RefCntAutoPtr<Diligent::IDeviceContextD3D11> d11(ctx, Diligent::IID_DeviceContextD3D11);
    return d11 ? d11->GetD3D11DeviceContext() : nullptr;
}

namespace
{
void adopt(Diligent::IRenderDevice* dev, std::vector<Diligent::IDeviceContext*>& ctxs)
{
    g_device.Attach(dev);
    g_context.Attach(ctxs[0]);
    g_ctx_list.assign(ctxs.begin(), ctxs.end());
    for (std::size_t i = 1; i < ctxs.size(); ++i)
    {
        Diligent::RefCntAutoPtr<Diligent::IDeviceContext> dc;
        dc.Attach(ctxs[i]);
        // очередь, к которой отложенный контекст относится; список команд закрывает submit_deferred (net848 - через
        // Diligent: FinishCommandList / ExecuteCommandLists, затем Begin заново)
        dc->Begin(0);
        g_deferred.push_back(std::move(dc));
    }
    Msg("* dg: engine contexts are Diligent contexts: immediate and %u deferred", unsigned(ctxs.size() - 1));
    g_frames = 0;
    // net422: буферы движка - через Diligent; net845: -dg_native_buffers снят (rhi::Buffer - IBuffer)
    if (strstr(Core.Params, "-dg_native_buffers"))
        Msg("! dg: -dg_native_buffers is not supported since net845 - ignored");
    g_buffers = std::make_unique<BufferRegistry>(dev);
    g_buffer_fail_logged = false;
    // net424: текстуры - Diligent; net847: -dg_native_textures снят (rhi::Texture - ITexture)
    if (strstr(Core.Params, "-dg_native_textures"))
        Msg("! dg: -dg_native_textures is not supported since net847 - ignored");
    g_textures = std::make_unique<TextureRegistry>(dev);
    g_texture_fail_logged = false;
    const Diligent::GraphicsAdapterInfo& ai = dev->GetAdapterInfo();
    const Diligent::RenderDeviceInfo& di = dev->GetDeviceInfo();
    {
        Diligent::RefCntAutoPtr<Diligent::IRenderDeviceD3D11> d11(dev, Diligent::IID_RenderDeviceD3D11);
        const bool is12 = di.Type == Diligent::RENDER_DEVICE_TYPE_D3D12; // net852
        // net864: у D3D12 уровень - из D3D12_FEATURE_FEATURE_LEVELS (прежде печаталось 0.0)
        const unsigned fl = is12 ? g_fl12 :
            d11 && d11->GetD3D11Device() ? unsigned(d11->GetD3D11Device()->GetFeatureLevel()) : 0u;
        Msg("* dg: Diligent created the %s device - adapter '%s', API %u.%u, feature level %u.%u", is12 ? "D3D12" : di.Type == Diligent::RENDER_DEVICE_TYPE_VULKAN ? "Vulkan" : "D3D11",
            ai.Description, unsigned(di.APIVersion.Major), unsigned(di.APIVersion.Minor), (fl >> 12) & 0xF, (fl >> 8) & 0xF);
        if (is12 && ai.Type == Diligent::ADAPTER_TYPE_SOFTWARE)
            Msg("~ dg: D3D12 on a software adapter");
        if (is12) // net864: таблица возможностей (H.2) - пока модель шейдеров устройства и рантайма
            Msg("* dg: D3D12 shader model %u.%u (device and runtime)", g_sm_max >> 4, g_sm_max & 0xF);
        Msg("* dg: bindless resources %s", di.Features.BindlessResources == Diligent::DEVICE_FEATURE_STATE_ENABLED ?
            "enabled" : "not available"); // net887 (GD2.3)
    }
    pso_draw_init(); // net823: рисование CBackend через Diligent - по умолчанию
}
} // namespace

// net827 (A3.5.3.2) ------------------------------------------------------------------------------------------------
void release_bound_targets()
{
    for (Diligent::IDeviceContext* ctx : g_ctx_list)
    {
        Diligent::RefCntAutoPtr<Diligent::IDeviceContextD3D11> d11(ctx, Diligent::IID_DeviceContextD3D11);
        if (d11)
            d11->ForgetRenderTargets(); // ссылки Diligent на виды целей (задний буфер)
    }
    if (ID3D11DeviceContext* imm = g_ctx_list.empty() ? nullptr : native_context(g_ctx_list[0]))
    {
        imm->OMSetRenderTargets(0, nullptr, nullptr);
        (::xray::render::dg::state_foreign(), imm)->Flush();
    }
}

// net852: цепочка обмена Diligent своего API (главное окно и окна ImGui); со ссылкой, nullptr - не вышло
Diligent::ISwapChain* new_swapchain(void* hwnd, unsigned width, unsigned height, bool fullscreen)
{
    if (!g_device || !g_context || !hwnd)
        return nullptr;
    Diligent::SwapChainDesc sd;
    sd.Width = width;
    sd.Height = height;
    sd.ColorBufferFormat = Diligent::TEX_FORMAT_RGBA8_UNORM; // как у движка (CHW::CreateSwapChain2)
    sd.DepthBufferFormat = Diligent::TEX_FORMAT_UNKNOWN; // глубина - своя у движка
    sd.Usage = Diligent::SWAP_CHAIN_USAGE_RENDER_TARGET;
    sd.BufferCount = 2; // модель flip: не меньше двух; движок пишет всегда в буфер 0
    sd.IsPrimary = false; // FinishFrame - on_frame_end, ресурсы SRB движок отпускает сам
    Diligent::FullScreenModeDesc fs;
    fs.Fullscreen = fullscreen;
    Diligent::Win32NativeWindow wnd{hwnd};
    Diligent::ISwapChain* sc = nullptr;
    try
    {
        if (api_d3d11())
        {
            if (Diligent::IEngineFactoryD3D11* f = Diligent::GetEngineFactoryD3D11())
                f->CreateSwapChainD3D11(g_device, g_context, sd, fs, wnd, &sc);
        }
        else if (g_device->GetDeviceInfo().Type == Diligent::RENDER_DEVICE_TYPE_VULKAN) // net1125
        {
            if (Diligent::IEngineFactoryVk* f = Diligent::GetEngineFactoryVk())
                f->CreateSwapChainVk(g_device, g_context, sd, wnd, &sc);
        }
        else if (Diligent::IEngineFactoryD3D12* f = Diligent::GetEngineFactoryD3D12())
            f->CreateSwapChainD3D12(g_device, g_context, sd, fs, wnd, &sc);
    }
    catch (...)
    {
        sc = nullptr;
    }
    return sc;
}

bool create_swapchain(void* hwnd, unsigned width, unsigned height, bool windowed)
{
    if (!g_device || !g_context || !hwnd)
        return false;
    if (strstr(Core.Params, "-dg_native_swapchain")) // net847: задний буфер движка - ITexture цепочки Diligent
        Msg("! dg: -dg_native_swapchain is not supported since net847 - ignored");
    Diligent::RefCntAutoPtr<Diligent::ISwapChain> sc;
    sc.Attach(new_swapchain(hwnd, width, height, !windowed));
    IDXGISwapChain* native = nullptr;
    if (sc)
    {
        Diligent::RefCntAutoPtr<Diligent::ISwapChainD3D11> sc11(sc, Diligent::IID_SwapChainD3D11);
        Diligent::RefCntAutoPtr<Diligent::ISwapChainD3D12> sc12(sc, Diligent::IID_SwapChainD3D12);
        native = sc11 ? sc11->GetDXGISwapChain() : sc12 ? static_cast<IDXGISwapChain*>(sc12->GetDXGISwapChain()) : nullptr;
        g_swapchain11 = sc11;
    }
    const bool vk_chain = sc && g_device->GetDeviceInfo().Type == Diligent::RENDER_DEVICE_TYPE_VULKAN; // net1125
    if (!native && !vk_chain)
    {
        Msg("! dg: Diligent failed to create the swap chain");
        g_swapchain11.Release();
        return false;
    }
    g_swapchain = sc; // net861: родную цепочку движок не держит (режим, гамма, проверка показа - здесь)
    Msg("* dg: swap chain created by Diligent - %ux%u, %s, flip model, 2 buffers%s", width, height,
        windowed ? "windowed" : "fullscreen", api_d3d11() ? "" : ", engine target copied on present");
    return true;
}

bool swapchain_by_diligent() { return g_swapchain != nullptr; }

namespace
{
// net861: родная цепочка DXGI за цепочкой Diligent (D3D11/D3D12); без ссылки
IDXGISwapChain* dxgi_chain()
{
    if (!g_swapchain)
        return nullptr;
    if (g_swapchain11)
        return g_swapchain11->GetDXGISwapChain();
    Diligent::RefCntAutoPtr<Diligent::ISwapChainD3D12> sc12(g_swapchain, Diligent::IID_SwapChainD3D12);
    return sc12 ? static_cast<IDXGISwapChain*>(sc12->GetDXGISwapChain()) : nullptr;
}

PresentResult present_result(HRESULT hr)
{
    switch (hr)
    {
    case S_OK: return PresentResult::ok;
    case DXGI_STATUS_OCCLUDED: return PresentResult::occluded;
    case DXGI_ERROR_DEVICE_RESET: return PresentResult::device_reset;
    case DXGI_ERROR_DEVICE_REMOVED: return PresentResult::device_removed;
    default: return SUCCEEDED(hr) ? PresentResult::ok : PresentResult::failed;
    }
}
} // namespace

bool swapchain_info(SwapchainInfo& info)
{
    info = {};
    IDXGISwapChain* n = dxgi_chain();
    if (!n && g_swapchain) // net1126: Vulkan - цепочки DXGI нет, размер и формат - из описания цепочки Diligent
    {
        const Diligent::SwapChainDesc& sc = g_swapchain->GetDesc();
        info.width = sc.Width;
        info.height = sc.Height;
        info.format = int(DXGI_FORMAT_R8G8B8A8_UNORM); // RGBA8_UNORM цепочки (new_swapchain)
        info.windowed = true;
        return true;
    }
    DXGI_SWAP_CHAIN_DESC d{};
    if (!n || FAILED(n->GetDesc(&d)))
        return false;
    info.width = d.BufferDesc.Width;
    info.height = d.BufferDesc.Height;
    info.format = int(d.BufferDesc.Format);
    info.windowed = d.Windowed != FALSE;
    return true;
}

PresentResult present_test()
{
    IDXGISwapChain* n = dxgi_chain();
    if (!n && g_swapchain) // net1126: Vulkan - проверки показа нет, окно считаем доступным
        return PresentResult::ok;
    return n ? present_result(n->Present(0, DXGI_PRESENT_TEST)) : PresentResult::failed;
}

void set_fullscreen(bool fullscreen)
{
    if (IDXGISwapChain* n = dxgi_chain())
        n->SetFullscreenState(fullscreen ? TRUE : FALSE, nullptr);
}

void swapchain_mode(bool windowed, unsigned width, unsigned height)
{
    IDXGISwapChain* n = dxgi_chain();
    if (!n)
        return;
    DXGI_SWAP_CHAIN_DESC d{};
    n->GetDesc(&d);
    n->SetFullscreenState(windowed ? FALSE : TRUE, nullptr);
    DXGI_MODE_DESC mode = d.BufferDesc;
    mode.Width = width;
    mode.Height = height;
    if (FAILED(n->ResizeTarget(&mode)))
        Msg("! dg: ResizeTarget %ux%u failed", width, height);
    resize_swapchain(width, height);
}

bool set_output_gamma(const std::function<void(float, float*)>& curve)
{
    IDXGISwapChain* n = dxgi_chain();
    IDXGIOutput* out = nullptr;
    if (!n || FAILED(n->GetContainingOutput(&out)) || !out) // только в полноэкранном режиме
        return false;
    DXGI_GAMMA_CONTROL_CAPABILITIES gc{};
    HRESULT hr = out->GetGammaControlCapabilities(&gc);
    if (SUCCEEDED(hr))
    {
        DXGI_GAMMA_CONTROL g{};
        g.Scale = {1, 1, 1};
        g.Offset = {0, 0, 0};
        const float range = gc.MaxConvertedValue - gc.MinConvertedValue;
        const auto conv = [&](float v) {
            v = gc.MinConvertedValue + v * range;
            return v < gc.MinConvertedValue ? gc.MinConvertedValue : v > gc.MaxConvertedValue ? gc.MaxConvertedValue : v;
        };
        for (UINT i = 0; i < gc.NumGammaControlPoints && i < 1025; ++i)
        {
            float rgb[3]{};
            curve(gc.ControlPointPositions[i], rgb);
            g.GammaCurve[i].Red = conv(rgb[0]);
            g.GammaCurve[i].Green = conv(rgb[1]);
            g.GammaCurve[i].Blue = conv(rgb[2]);
        }
        hr = out->SetGammaControl(&g);
    }
    out->Release();
    return SUCCEEDED(hr);
}

bool adapter_info(AdapterInfo& info)
{
    info = {};
    if (!g_device)
        return false;
    const Diligent::GraphicsAdapterInfo& ai = g_device->GetAdapterInfo();
    info.vendor = ai.VendorId;
    info.device = ai.DeviceId;
    strncpy_s(info.name, ai.Description, _TRUNCATE);
    info.local_memory = ai.Memory.LocalMemory;
    return true;
}

unsigned probe_feature_level()
{
    // net861: бэкенд D3D11/D3D12 - родное устройство D3D11 на адаптере по умолчанию (как прежний r2_test_hw)
    constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0};
    ID3D11Device* dev = nullptr;
    D3D_FEATURE_LEVEL got{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, UINT(std::size(levels)),
        D3D11_SDK_VERSION, &dev, &got, nullptr);
    if (hr == E_INVALIDARG) // система без 11_1
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels + 1, UINT(std::size(levels) - 1),
            D3D11_SDK_VERSION, &dev, &got, nullptr);
    if (FAILED(hr) || !dev)
        return 0;
    dev->Release();
    return unsigned(got);
}

void report_live_objects(const char* when, Diligent::IRenderDevice* device)
{
    ID3D11Device* dev = native_device(device); // слой отладки D3D11 - только бэкенд D3D11
    if (!dev)
        return;
    ID3D11Debug* debug = nullptr;
    if (FAILED(dev->QueryInterface(__uuidof(ID3D11Debug), reinterpret_cast<void**>(&debug))) || !debug)
    {
        DiagMsg("~ live objects [%s]: the D3D11 debug layer is off - start with -d3d_debug", when);
        return;
    }
    ID3D11InfoQueue* queue = nullptr;
    dev->QueryInterface(__uuidof(ID3D11InfoQueue), reinterpret_cast<void**>(&queue));
    if (queue)
    {
        // предел очереди - UINT64_MAX, не ноль (ноль - не хранить ничего; см. прежний CHW::ReportLiveObjects)
        queue->SetMessageCountLimit(UINT64_MAX);
        queue->ClearStoredMessages();
    }
    debug->ReportLiveDeviceObjects(D3D11_RLDO_DETAIL | D3D11_RLDO_IGNORE_INTERNAL);
    if (queue)
    {
        constexpr u64 max_lines = 8192;
        u64 printed = 0; // GetNumStoredMessages здесь врёт (0xFFFFFFFE) - идём, пока GetMessage отдаёт
        for (u64 i = 0; i < max_lines; ++i)
        {
            SIZE_T length = 0;
            if (FAILED(queue->GetMessage(i, nullptr, &length)) || !length)
                break;
            auto* message = static_cast<D3D11_MESSAGE*>(xr_malloc(length));
            if (SUCCEEDED(queue->GetMessage(i, message, &length)) && message->pDescription)
            {
                DiagMsg("~   %s", message->pDescription);
                ++printed;
            }
            xr_free(message);
        }
        DiagMsg("~ live objects [%s]: %u line(s)%s", when, u32(printed), (printed == max_lines) ? " (truncated)" : "");
        queue->ClearStoredMessages();
        queue->Release();
    }
    else
        Msg("! live objects [%s]: no info queue - the report went to the debugger output", when);
    debug->Release();
}

PresentResult present(unsigned sync)
{
    if (!g_swapchain)
        return PresentResult::failed;
    if (g_swapchain11)
    {
        g_swapchain->Present(sync);
        return present_result(g_swapchain11->GetLastPresentResult());
    }
    // net852: не-D3D11 - цель движка в текущий задний буфер, затем показ (результата DXGI у Diligent нет)
    Diligent::ITextureView* rtv = g_swapchain->GetCurrentBackBufferRTV();
    if (g_offscreen && rtv)
    {
        Diligent::CopyTextureAttribs a;
        a.pSrcTexture = g_offscreen;
        a.pDstTexture = rtv->GetTexture();
        a.SrcTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        a.DstTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        (::xray::render::dg::state_foreign(), g_context)->CopyTexture(a);
    }
    g_swapchain->Present(sync);
    dred_check("present"); // net1048: потеря устройства - отчёт DRED сразу (дешёво: GetDeviceRemovedReason)
    return PresentResult::ok;
}

// net841 (A3.5.4.2): задний буфер - текстура цепочки обмена Diligent (её RTV), в реестре как текстура прохода; движку -
// со своей ссылкой. net852: не-D3D11 - своя цель размера цепочки (задний буфер Diligent меняется каждый кадр)
Diligent::ITexture* back_buffer(unsigned index)
{
    if (!g_swapchain || index != 0 || !g_textures)
        return nullptr;
    if (!g_swapchain11)
    {
        const Diligent::SwapChainDesc& sd = g_swapchain->GetDesc();
        if (g_offscreen && (g_offscreen->GetDesc().Width != sd.Width || g_offscreen->GetDesc().Height != sd.Height))
            g_offscreen.Release();
        if (!g_offscreen)
        {
            Diligent::TextureDesc td;
            td.Name = "dg: engine back buffer";
            td.Type = Diligent::RESOURCE_DIM_TEX_2D;
            td.Width = sd.Width;
            td.Height = sd.Height;
            td.Format = sd.ColorBufferFormat;
            td.BindFlags = Diligent::BIND_RENDER_TARGET | Diligent::BIND_SHADER_RESOURCE;
            g_device->CreateTexture(td, nullptr, &g_offscreen);
        }
        Diligent::ITexture* tex = g_offscreen ? g_textures->adopt(g_offscreen) : nullptr;
        if (tex)
            tex->AddRef();
        return tex;
    }
    Diligent::ITextureView* rtv = g_swapchain->GetCurrentBackBufferRTV();
    Diligent::ITexture* tex = rtv ? g_textures->adopt(rtv->GetTexture()) : nullptr;
    if (tex)
        tex->AddRef(); // net847: ссылка движка на ITexture цепочки
    return tex;
}

void resize_swapchain(unsigned width, unsigned height)
{
    if (!g_swapchain)
        return;
    release_bound_targets(); // ResizeBuffers - только без ссылок на буферы (виды в контекстах Diligent)
    g_swapchain->Resize(width, height, Diligent::SURFACE_TRANSFORM_OPTIMAL);
    g_offscreen.Release(); // net852: цель движка - заново по размеру (back_buffer)
}

// net829 (A3.5.3.3) ------------------------------------------------------------------------------------------------
Diligent::IQuery* create_query(int type)
{
    if (!g_device)
        return nullptr;
    const Diligent::DeviceFeatures& f = g_device->GetDeviceInfo().Features;
    Diligent::QueryDesc qd;
    if (type == rhi::QUERY_OCCLUSION && f.OcclusionQueries)
        qd.Type = Diligent::QUERY_TYPE_OCCLUSION;
    else if (type == rhi::QUERY_TIMESTAMP && f.TimestampQueries && !g_device->GetDeviceInfo().IsVulkanDevice()) // net1137: на Vulkan метки времени выключены
        qd.Type = Diligent::QUERY_TYPE_TIMESTAMP;
    else
    {
        ++g_query_native;
        return nullptr; // событие, непрерывность меток (DISJOINT) - родные
    }
    Diligent::RefCntAutoPtr<Diligent::IQuery> q;
    try
    {
        g_device->CreateQuery(qd, &q);
    }
    catch (...)
    {
        q.Release();
    }
    if (!q)
    {
        ++g_query_native;
        return nullptr;
    }
    ++g_query_made;
    return q.Detach(); // ссылка движка (ReleaseQuery -> release_query)
}

void* fence_create()
{
    if (!g_device) // net842: -dg_native_queries снят (rhi::Query - IQuery Diligent, родного запроса нет)
        return nullptr;
    Diligent::FenceDesc fd;
    fd.Name = "xr sync point";
    fd.Type = Diligent::FENCE_TYPE_CPU_WAIT_ONLY;
    // net1152: на Vulkan забор CPU_WAIT_ONLY (список SyncPoint по VkFence отправок) застревал на значении 2 и при простое
    // GPU (net1151); GENERAL - timeline-семафор (Vulkan 1.2+): значение подписывается самой отправкой, GetCompletedValue -
    // vkGetSemaphoreCounterValue, без SyncPoint
    if (g_device->GetDeviceInfo().IsVulkanDevice())
        fd.Type = Diligent::FENCE_TYPE_GENERAL;
    Diligent::RefCntAutoPtr<Diligent::IFence> f;
    try
    {
        g_device->CreateFence(fd, &f);
    }
    catch (...)
    {
        f.Release();
    }
    if (!f)
        return nullptr;
    std::lock_guard<std::mutex> guard(g_fences_lock);
    g_fences.push_back(f);
    return f.RawPtr();
}

unsigned long long fence_signal(void* fence)
{
    auto* f = static_cast<Diligent::IFence*>(fence);
    if (!f || !g_context)
        return 0;
    static std::atomic<unsigned long long> s_value{};
    const unsigned long long v = ++s_value;
    g_context->EnqueueSignal(f, v);
    return v;
}

bool fence_wait(void* fence, unsigned long long value, unsigned sleep_ms, unsigned long long timeout_ms)
{
    auto* f = static_cast<Diligent::IFence*>(fence);
    if (!f || !value)
        return true;
    CTimer t;
    t.Start();
    bool flushed = false;
    while (f->GetCompletedValue() < value)
    {
        if (!flushed && g_context) // как GetData без DONOTFLUSH у прежнего запроса-события
        {
            (::xray::render::dg::state_foreign(), g_context)->Flush();
            flushed = true;
        }
        if (!SwitchToThread())
            Sleep(sleep_ms);
        // net1151: на Vulkan забор не завершается, хотя GPU простаивает (rp_sync упирался в r2_wait_timeout каждый кадр):
        // через 20 мс - WaitForIdle и в лог (первые 10) значения забора; разбор - по этим строкам
        if (g_device && g_device->GetDeviceInfo().IsVulkanDevice() && t.GetElapsed_ms() > 20)
        {
            static std::atomic<unsigned> logged{0};
            const unsigned long long before = f->GetCompletedValue();
            (::xray::render::dg::state_foreign(), g_context)->WaitForIdle();
            const unsigned long long after = f->GetCompletedValue();
            if (logged.fetch_add(1) < 10)
                Msg("~ dg: fence wait (Vulkan): value %llu, completed %llu -> after WaitForIdle %llu, %.1f ms", value, before, after,
                    t.GetElapsed_ms());
            return after >= value;
        }
        if (t.GetElapsed_ms() > timeout_ms)
            return false;
    }
    return true;
}

bool fence_done(void* fence, unsigned long long value) // net926
{
    auto* f = static_cast<Diligent::IFence*>(fence);
    return !f || !value || f->GetCompletedValue() >= value;
}

void fence_release(void* fence)
{
    std::lock_guard<std::mutex> guard(g_fences_lock);
    for (auto it = g_fences.begin(); it != g_fences.end(); ++it)
        if (it->RawPtr() == fence)
        {
            g_fences.erase(it);
            return;
        }
}

std::atomic<unsigned> g_query_flushes{0}; // net874: сдач списка ради результата запроса (в отчёт при выходе)

bool query_begin(Diligent::IQuery* dq)
{
    if (!dq || !g_context)
        return false;
    g_context->BeginQuery(dq);
    return true;
}

// net874: запрос закончен в ещё не отданном списке немедленного контекста. D3D12/Vulkan: результат появится только
// после сдачи списка и исполнения - query_get сдаёт его сам (как GetData D3D11 без DONOTFLUSH). Без этого с -dg_st
// (окклюзия источников читается в том же кадре) occq_get крутился 500 мс до отказа - 1,5-2 fps
std::atomic<bool> g_query_unflushed{false};

bool query_end(Diligent::IQuery* dq)
{
    if (!dq || !g_context)
        return false;
    g_context->EndQuery(dq);
    g_query_unflushed.store(true, std::memory_order_relaxed);
    return true;
}

namespace
{
template <class T>
bool query_data(Diligent::IQuery* dq, T& d)
{
    if (dq->GetData(&d, sizeof(d), false))
        return true;
    if (g_context && g_query_unflushed.exchange(false, std::memory_order_relaxed))
    {
        (::xray::render::dg::state_foreign(), g_context)->Flush();
        ++g_query_flushes;
        return dq->GetData(&d, sizeof(d), false);
    }
    return false;
}
} // namespace

int query_get(Diligent::IQuery* dq, void* data, unsigned size, unsigned long long* frequency)
{
    if (!dq)
        return -1;
    if (dq->GetDesc().Type == Diligent::QUERY_TYPE_TIMESTAMP)
    {
        Diligent::QueryDataTimestamp d;
        if (!query_data(dq, d)) // net874
            return 0;
        if (data && size >= sizeof(u64))
            *static_cast<u64*>(data) = d.Counter;
        if (frequency)
            *frequency = d.Frequency; // 0 - частота менялась (DISJOINT)
        return 1;
    }
    Diligent::QueryDataOcclusion d;
    if (!query_data(dq, d)) // net874
        return 0;
    if (data && size >= sizeof(u64))
        *static_cast<u64*>(data) = d.NumSamples;
    else if (data && size >= sizeof(u32))
        *static_cast<u32*>(data) = u32(d.NumSamples > 0xFFFFFFFFull ? 0xFFFFFFFFull : d.NumSamples);
    return 1;
}

void release_query(Diligent::IQuery* q)
{
    if (!q)
        return;
    ++g_query_released;
    q->Release();
}

void log_creation_summary(); // net837

void on_device_destroy()
{
    if (!g_device)
        return;
    debug_queue_close(); // net854: остаток сообщений слоя отладки и итог
    log_creation_summary(); // net837: что создано мимо Diligent (родной откат dx11ResourceCreate.h)
    // net829; net842: живые = созданные - отпущенные (запросы держит движок)
    Msg("* dg: queries via Diligent %llu, not created (type not supported) %llu, alive at device destroy %llu",
        (unsigned long long)g_query_made.load(), (unsigned long long)g_query_native.load(),
        (unsigned long long)(g_query_made.load() - g_query_released.load()));
    Msg("* dg: query reads that flushed the immediate context %u", g_query_flushes.load()); // net874
    {
        std::lock_guard<std::mutex> guard(g_fences_lock); // net831
        g_fences.clear();
    }
    if (g_swapchain) // net861: родную цепочку движок не держит - выйти из полноэкранного режима до отпускания
    {
        if (IDXGISwapChain* n = dxgi_chain())
        {
            BOOL fs = FALSE;
            if (SUCCEEDED(n->GetFullscreenState(&fs, nullptr)) && fs)
                n->SetFullscreenState(FALSE, nullptr);
        }
        release_bound_targets();
        g_offscreen.Release(); // net852
        g_swapchain11.Release();
        g_swapchain.Release();
    }
    passes_release(); // net434: PSO и SRB проходов держат устройство
    bindless_release(); // net888
    pso_release(); // net805
    if (g_buffers)
    {
        const BufferStats st = g_buffers->stats();
        const std::vector<BufferGroup> groups = g_buffers->alive_groups(); // net423
        const std::vector<std::string> alive_names = g_buffers->alive_names(12); // net854: до clear
        const std::uint32_t alive = g_buffers->clear();
        // живые к концу устройства - кто-то отпускает буфер мимо release_buffer (родной буфер живёт, пока его держат)
        // net854 (F.2): живые при конце устройства - утечка, ждём ноль
        Msg("%s dg: buffers via Diligent - created %llu, released %llu, failed %llu, alive at device destroy %u (%llu KB)",
            alive ? "!" : "*", (unsigned long long)st.created, (unsigned long long)st.released,
            (unsigned long long)st.failed, alive, (unsigned long long)(st.alive_bytes >> 10));
        // net423: кто остался - вид, размер, сколько (первые 8 групп)
        static const char* kinds[] = {"vertex", "index", "constant"};
        for (std::size_t i = 0; i < groups.size() && i < 8; ++i)
            Msg("! dg: alive buffer %s %u B%s x%u", kinds[unsigned(groups[i].kind) % 3], groups[i].size,
                groups[i].dynamic ? " dynamic" : "", groups[i].count); // net854: и в релизе
        if (alive)
        {
            std::string names;
            for (const std::string& n : alive_names)
                names += (names.empty() ? "" : ", ") + n;
            Msg("! dg: alive buffers (names): %s", names.c_str());
        }
        g_buffers.reset();
    }
    if (g_textures)
    {
        // net847: текстуры и виды держит движок (ITexture/ITextureView) - у реестра только счётчики
        const TextureStats st = g_textures->stats();
        Msg("* dg: texture views created by Diligent %llu, not created %llu",
            (unsigned long long)st.views, (unsigned long long)st.views_native);
        Msg("* dg: textures created by Diligent %llu, natively (not supported) %llu",
            (unsigned long long)st.created, (unsigned long long)st.create_failed);
        Msg("* dg: file textures created by Diligent %llu, by DirectXTex (not supported) %llu",
            (unsigned long long)st.loaded, (unsigned long long)st.load_failed);
        g_textures.reset();
    }
    // контекст - первым: он держит устройство
    g_ctx_list.clear();
    g_deferred.clear(); // net813
    g_async.Release(); // net1110
    g_async_want = false;
    g_context.Release();
    g_device.Release();
    if (g_msg_invalidate || g_msg_readback) // net853
        Msg("* dg: Diligent warnings counted: InvalidateState with recorded commands %llu, readback without GPU wait %llu",
            (unsigned long long)g_msg_invalidate.load(), (unsigned long long)g_msg_readback.load());
    Msg("* dg: Diligent released (%llu frames)", (unsigned long long)g_frames);
}

void on_frame_end()
{
    if (!g_context)
        return;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    (::xray::render::dg::state_foreign(), g_context)->FinishFrame();
    debug_queue_drain(); // net854
    // net851 (A3.5.4.4b): на D3D12/Vulkan отложенным контекстам - свой конец кадра (их динамическая память и
    // отпущенные объекты); на D3D11 не нужно
    if (!api_d3d11())
        for (auto& dc : g_deferred)
            (::xray::render::dg::state_foreign(), dc)->FinishFrame();
    if (g_async) // net1110: у дополнительных immediate-контекстов FinishFrame вызывает приложение
        (::xray::render::dg::state_foreign(), g_async)->FinishFrame();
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
bool api_d3d11() // net851
{
    return !g_device || g_device->GetDeviceInfo().Type == Diligent::RENDER_DEVICE_TYPE_D3D11;
}

bool mt_record_allowed() // net855
{
    if (api_d3d11())
        return true;
    // net865 (H.3 шаг 5): по умолчанию - да (переходы общих целей и буферов отложенных списков ведёт немедленный
    // контекст, submit_deferred); -dg_st - только главный поток (все контексты движка -> немедленный, как net855)
    static const bool allowed = strstr(Core.Params, "-dg_st") == nullptr;
    static bool said = false;
    if (!said)
    {
        said = true;
        Msg("* dg: multithreaded command recording on %s",
            allowed ? "D3D12/Vulkan - on (-dg_st to disable)" : "D3D12/Vulkan - off (-dg_st: main thread only)");
    }
    return allowed;
}

int diligent_context_index(Diligent::IDeviceContext* ctx)
{
    for (std::size_t i = 0; i < g_ctx_list.size(); ++i)
        if (g_ctx_list[i] == ctx)
            return int(i);
    return -1;
}

TextureRegistry* texture_registry() { return g_textures.get(); }
BufferRegistry* buffer_registry() { return g_buffers.get(); }

Diligent::IBuffer* create_buffer(buffer_kind kind, unsigned size, bool dynamic, const void* data, const char* name)
{
    if (!g_buffers)
        return nullptr;
    Diligent::IBuffer* b = g_buffers->create_object(kind, size, dynamic, data, name); // net845/854
    if (!b && !g_buffer_fail_logged.exchange(true))
    {
        // дальше - только счётчик (в итоге при выходе)
        Msg("! dg: Diligent failed to create a buffer (kind %u, %u bytes, dynamic %d) - no buffer",
            unsigned(kind), size, int(dynamic)); // net845: родного пути нет - буфера не будет
    }
    return b;
}

void release_buffer(Diligent::IBuffer* buffer)
{
    if (!buffer)
        return;
    if (g_buffers)
        g_buffers->release_object(buffer); // и ссылку
    else
        buffer->Release();
}

void forget_texture(Diligent::ITexture*) {} // net847: движок отпускает ITexture сам

Diligent::ITexture* create_texture_immutable(const TextureInit& init, const char* name)
{
    if (!g_textures)
        return nullptr;
    return g_textures->create_immutable(init, name);
}

namespace
{
// net799: шейдеры и сэмплеры через Diligent - счётчики (dg_resources)
std::atomic<std::uint64_t> g_shaders_dg{}, g_shaders_native{}, g_samplers_dg{}, g_samplers_native{};
} // namespace

Diligent::IShader* create_shader(int stage, const void* code, size_t size, const char* name)
{
    using namespace Diligent;
    // net844: -dg_native_shaders снят (rhi::*Shader - IShader, родного пути нет)
    if (!g_device || !code || !size || stage < 0 || stage > 5)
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
    sci.LoadConstantBufferReflection = true; // net856: переменные буферов констант - для reflect_shader
    RefCntAutoPtr<IShader> shader;
    g_device->CreateShader(sci, &shader);
    if (!shader)
    {
        ++g_shaders_native;
        return nullptr;
    }
    ++g_shaders_dg;
    return shader.Detach(); // net844: ссылка движка (rhi::release -> pso_release_shader)
}

// net856 (G.3 b): отражение Diligent -> rhi::ShaderReflection. Регистры HLSL - у бэкендов D3D (IShaderD3D); у
// остальных точки привязки условные (по порядку в своём виде), registers_known = false
bool reflect_shader(Diligent::IShader* shader, rhi::ShaderReflection& out)
{
    using namespace Diligent;
    out = {};
    if (!shader)
        return false;
    RefCntAutoPtr<IShaderD3D> d3d(shader, IID_ShaderD3D);
    out.registers_known = d3d != nullptr;
    std::uint32_t seq[4]{}; // cbuffer, текстура, сэмплер, UAV
    const Uint32 n = shader->GetResourceCount();
    for (Uint32 i = 0; i < n; ++i)
    {
        ShaderResourceDesc rd;
        shader->GetResourceDesc(i, rd);
        std::uint32_t reg = 0;
        if (d3d)
        {
            HLSLShaderResourceDesc h;
            d3d->GetHLSLResource(i, h);
            reg = h.ShaderRegister;
        }
        const char* name = rd.Name ? rd.Name : "";
        if (rd.Type == SHADER_RESOURCE_TYPE_CONSTANT_BUFFER)
        {
            const ShaderCodeBufferDesc* bd = shader->GetConstantBufferDesc(i);
            if (!bd)
                return false; // отражение переменных не загружено
            rhi::SrConstantBuffer& cb = out.cbuffers.emplace_back();
            cb.name = name;
            cb.size = d3d ? bd->Size : ((bd->Size + 15u) & ~15u); // net1131: SPIRV-Cross - размер до конца последнего члена, у D3D - кратный 16
            cb.slot = d3d ? reg : seq[0]++;
            for (Uint32 k = 0; k < bd->NumVariables; ++k)
            {
                const ShaderCodeVariableDesc& vd = bd->pVariables[k];
                rhi::SrVariable& v = cb.vars.emplace_back();
                v.name = vd.Name ? vd.Name : "";
                v.type_name = vd.TypeName ? vd.TypeName : "";
                v.offset = vd.Offset;
                v.elements = vd.ArraySize;
                v.rows = vd.NumRows;
                v.cols = vd.NumColumns;
                switch (vd.BasicType)
                {
                case SHADER_CODE_BASIC_TYPE_FLOAT: v.type = rhi::SrType::Float; break;
                case SHADER_CODE_BASIC_TYPE_INT: v.type = rhi::SrType::Int; break;
                case SHADER_CODE_BASIC_TYPE_BOOL: v.type = rhi::SrType::Bool; break;
                default: v.type = rhi::SrType::Other; break;
                }
                switch (vd.Class)
                {
                case SHADER_CODE_VARIABLE_CLASS_SCALAR: v.cls = rhi::SrClass::Scalar; break;
                case SHADER_CODE_VARIABLE_CLASS_VECTOR: v.cls = rhi::SrClass::Vector; break;
                case SHADER_CODE_VARIABLE_CLASS_MATRIX_ROWS: v.cls = rhi::SrClass::MatrixRows; break;
                case SHADER_CODE_VARIABLE_CLASS_MATRIX_COLUMNS: v.cls = rhi::SrClass::MatrixColumns; break;
                case SHADER_CODE_VARIABLE_CLASS_STRUCT: v.cls = rhi::SrClass::Struct; break;
                default: v.cls = rhi::SrClass::Other; break;
                }
            }
            continue;
        }
        if (!strcmp(name, "g_tex") || !strcmp(name, "g_mat") || !strcmp(name, "g_tree")) // net889, net899 (GD2.3): таблицы bindless - не ресурсы прохода
            continue;
        rhi::SrResource& r = out.resources.emplace_back();
        r.name = name;
        r.bind_count = rd.ArraySize ? rd.ArraySize : 1;
        switch (rd.Type)
        {
        case SHADER_RESOURCE_TYPE_TEXTURE_SRV: r.type = rhi::SrResourceType::Texture; r.bind_point = d3d ? reg : seq[1]++; break;
        case SHADER_RESOURCE_TYPE_SAMPLER: r.type = rhi::SrResourceType::Sampler; r.bind_point = d3d ? reg : seq[2]++; break;
        case SHADER_RESOURCE_TYPE_TEXTURE_UAV: r.type = rhi::SrResourceType::UavTyped; r.bind_point = d3d ? reg : seq[3]++; break;
        case SHADER_RESOURCE_TYPE_BUFFER_SRV: r.type = rhi::SrResourceType::Other; r.bind_point = d3d ? reg : seq[1]++; break; // net1127
        case SHADER_RESOURCE_TYPE_BUFFER_UAV: r.type = rhi::SrResourceType::Other; r.bind_point = d3d ? reg : seq[3]++; break;
        default: r.type = rhi::SrResourceType::Other; r.bind_point = reg; break; // прочее
        }
    }
    return true;
}

// net856 (G.3 c): include шейдера - из источника движка (IncludeReader)
namespace
{
class IncludeFactory final : public Diligent::ObjectBase<Diligent::IShaderSourceInputStreamFactory>
{
public:
    IncludeFactory(Diligent::IReferenceCounters* rc, IncludeReader reader, void* user)
        : ObjectBase<Diligent::IShaderSourceInputStreamFactory>(rc), m_reader(reader), m_user(user)
    {
    }
    // макрос IMPLEMENT_QUERY_INTERFACE_IN_PLACE пишет имена без Diligent:: (а IID - ещё и тип Windows)
    void DILIGENT_CALL_TYPE QueryInterface(const Diligent::INTERFACE_ID& id, Diligent::IObject** out) override
    {
        if (!out)
            return;
        if (id == Diligent::IID_IShaderSourceInputStreamFactory)
        {
            *out = this;
            (*out)->AddRef();
        }
        else
            ObjectBase<Diligent::IShaderSourceInputStreamFactory>::QueryInterface(id, out);
    }
    void DILIGENT_CALL_TYPE CreateInputStream(const Diligent::Char* name, Diligent::IFileStream** stream) override
    {
        CreateInputStream2(name, Diligent::CREATE_SHADER_SOURCE_INPUT_STREAM_FLAG_NONE, stream);
    }
    void DILIGENT_CALL_TYPE CreateInputStream2(const Diligent::Char* name,
        Diligent::CREATE_SHADER_SOURCE_INPUT_STREAM_FLAGS, Diligent::IFileStream** stream) override
    {
        *stream = nullptr;
        std::vector<char> data;
        if (!m_reader || !name || !m_reader(name, data, m_user))
            return;
        auto blob = Diligent::DataBlobImpl::Create(data.size(), data.data());
        auto fs = Diligent::MemoryFileStream::Create(blob);
        fs->QueryInterface(Diligent::IID_FileStream, reinterpret_cast<Diligent::IObject**>(stream));
    }

private:
    IncludeReader m_reader;
    void* m_user;
};
} // namespace

bool dxc_probe(const char* source, size_t size, const char* entry, const char* profile,
    const std::vector<std::pair<std::string, std::string>>& macros, IncludeReader reader, void* user, std::string& errors)
{
    return compile_dxc(source, size, entry, profile, macros, reader, user, nullptr, errors);
}

// net859 (G.3 c): сборка исходника HLSL через DXC (SM 6.0) с байт-кодом (DXIL на D3D12) - путь шейдеров движка без fxc
bool compile_dxc(const char* source, size_t size, const char* entry, const char* profile,
    const std::vector<std::pair<std::string, std::string>>& macros, IncludeReader reader, void* user,
    std::vector<unsigned char>* bytecode, std::string& errors)
{
    using namespace Diligent;
    errors.clear();
    if (!g_device || (g_device->GetDeviceInfo().Type != RENDER_DEVICE_TYPE_D3D12 &&
                         g_device->GetDeviceInfo().Type != RENDER_DEVICE_TYPE_VULKAN) || !source || !entry || !profile)
    {
        errors = "DXC probe needs the D3D12 or Vulkan backend";
        return false;
    }
    SHADER_TYPE type = SHADER_TYPE_UNKNOWN;
    switch (profile[0])
    {
    case 'v': type = SHADER_TYPE_VERTEX; break;
    case 'p': type = SHADER_TYPE_PIXEL; break;
    case 'g': type = SHADER_TYPE_GEOMETRY; break;
    case 'h': type = SHADER_TYPE_HULL; break;
    case 'd': type = SHADER_TYPE_DOMAIN; break;
    case 'c': type = SHADER_TYPE_COMPUTE; break;
    default: errors = std::string("unknown profile ") + profile; return false;
    }
    std::vector<ShaderMacro> m;
    for (const auto& [name, value] : macros)
        m.push_back({name.c_str(), value.c_str()});
    for (const auto& [name, value] : g_tier_macros) // net867: ступень (DG_SM, DG_WAVE, ...)
        m.push_back({name.c_str(), value.c_str()});
    RefCntAutoPtr<IShaderSourceInputStreamFactory> factory(MakeNewRCObj<IncludeFactory>()(reader, user));
    ShaderCreateInfo sci;
    sci.Desc.ShaderType = type;
    sci.Desc.Name = entry;
    sci.Source = source;
    sci.SourceLength = size;
    sci.EntryPoint = entry;
    sci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    sci.ShaderCompiler = SHADER_COMPILER_DXC;
    // net867 (H.3 шаг 4): модель - ступень устройства (6.6 при 6.6+), не жёстко 6.0
    sci.HLSLVersion = g_tier.sm ? ShaderVersion{Uint8(g_tier.sm >> 4), Uint8(g_tier.sm & 0xF)} : ShaderVersion{6, 0};
    // net889 (GD2.3): bindless-вариант статики - номер материала из SV_StartInstanceLocation (SM 6.8)
    for (const auto& [name, value] : macros)
        if ((name == "DG_GD_BINDLESS" || name == "DG_GD_TREE") && g_sm_max >= 0x68) // net899: деревья GD5
            sci.HLSLVersion = ShaderVersion{6, 8};
    sci.CompileFlags = SHADER_COMPILE_FLAG_PACK_MATRIX_ROW_MAJOR;
    sci.Macros = {m.data(), Uint32(m.size())};
    sci.pShaderSourceStreamFactory = factory;
    RefCntAutoPtr<IShader> shader;
    RefCntAutoPtr<IDataBlob> output;
    ++tl_quiet;
    g_device->CreateShader(sci, &shader, &output);
    --tl_quiet;
    if (!GetModuleHandleA(g_device->GetDeviceInfo().Type == RENDER_DEVICE_TYPE_VULKAN ? "spv_dxcompiler.dll" : "dxcompiler.dll"))
    {
        errors = "DXC not loaded (Diligent fell back to fxc / no spv_dxcompiler.dll)";
        return false;
    }
    if (output && output->GetSize())
        errors.assign(static_cast<const char*>(output->GetConstDataPtr()), output->GetSize());
    if (shader && bytecode)
    {
        const void* code = nullptr;
        Uint64 n = 0;
        shader->GetBytecode(&code, n);
        if (!code || !n)
            return false;
        bytecode->assign(static_cast<const unsigned char*>(code), static_cast<const unsigned char*>(code) + n);
    }
    return shader != nullptr;
}

bool dxc_mode()
{
    // net859: шейдеры движка - DXC (DXIL), только D3D12; отражение - Diligent. net864 (H.3 шаг 1): на D3D12 - по
    // умолчанию; -dg_fxc - DXBC (fxc) для сравнения; -dg_dxc_check - fxc с пробой DXC; без dxcompiler.dll - fxc
    if (!g_device || (g_device->GetDeviceInfo().Type != Diligent::RENDER_DEVICE_TYPE_D3D12 &&
                         g_device->GetDeviceInfo().Type != Diligent::RENDER_DEVICE_TYPE_VULKAN))
        return false;
    if (g_device->GetDeviceInfo().Type == Diligent::RENDER_DEVICE_TYPE_VULKAN) // net1127: Vulkan - только DXC -> SPIR-V
        return true;
    static const bool on = [] {
        const char* why = nullptr;
        if (strstr(Core.Params, "-dg_fxc"))
            why = "-dg_fxc";
        else if (strstr(Core.Params, "-dg_dxc_check"))
            why = "-dg_dxc_check";
        else if (!GetModuleHandleA("dxcompiler.dll") && !LoadLibraryA("dxcompiler.dll"))
            why = "dxcompiler.dll not found";
        if (why)
            Msg("* dg: engine shaders - fxc (DXBC SM 5.0) on D3D12: %s", why);
        else
            Msg("* dg: engine shaders - DXC (DXIL SM %u.%u) on D3D12", g_tier.sm ? g_tier.sm >> 4 : 6,
                g_tier.sm ? g_tier.sm & 0xF : 0);
        return why == nullptr;
    }();
    return on;
}

Diligent::ISampler* create_sampler(const rhi::SamplerDesc& d) // net857: своё описание (значения D3D11)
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
    const auto addr = [](rhi::TextureAddressMode m) {
        switch (m)
        {
        case rhi::TEXTURE_ADDRESS_MIRROR: return TEXTURE_ADDRESS_MIRROR;
        case rhi::TEXTURE_ADDRESS_CLAMP: return TEXTURE_ADDRESS_CLAMP;
        case rhi::TEXTURE_ADDRESS_BORDER: return TEXTURE_ADDRESS_BORDER;
        case rhi::TEXTURE_ADDRESS_MIRROR_ONCE: return TEXTURE_ADDRESS_MIRROR_ONCE;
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
    if (!sampler)
    {
        ++g_samplers_native;
        return nullptr;
    }
    ++g_samplers_dg;
    return sampler.Detach(); // net843: ссылка движка (rhi::release)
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
            "DirectXTex %llu; views by Diligent %llu, not created %llu",
            (unsigned long long)st.created, (unsigned long long)st.create_failed, (unsigned long long)st.loaded,
            (unsigned long long)st.load_failed, (unsigned long long)st.views, (unsigned long long)st.views_native);
    }
    Msg("* dg_resources: shaders - created by Diligent %llu, natively %llu; samplers - by Diligent %llu, natively %llu",
        (unsigned long long)g_shaders_dg.load(), (unsigned long long)g_shaders_native.load(),
        (unsigned long long)g_samplers_dg.load(), (unsigned long long)g_samplers_native.load());
    pso_log(); // net805
    if (!g_buffers && !g_textures)
        Msg("* dg_resources: Diligent is not attached");
}

// net839 (A3.5.4.0): перепись остатка родного создания перед -r_api - первые случаи с причиной
namespace
{
std::atomic<std::uint32_t> g_native_census_logged{};
std::atomic<std::uint64_t> g_views_unmapped{};
constexpr std::uint32_t kNativeCensusMax = 24;

void describe_resource(Diligent::ITexture* r, char* out, size_t n)
{
    NativeTexInfo i{};
    if (!r || !g_textures || !g_textures->info(r, i))
    {
        snprintf(out, n, "null");
        return;
    }
    snprintf(out, n, "tex%dd %ux%ux%u x%u mips %u, format %u, samples %u, bind 0x%x, misc 0x%x", i.dim, i.width, i.height,
        i.depth, i.array, i.mips, i.format, i.samples, i.bind, i.misc);
}

bool census_slot() { return g_native_census_logged.fetch_add(1) < kNativeCensusMax; }
} // namespace

Diligent::ITextureView* create_view(Diligent::ITexture* texture, const ViewCreate& v)
{
    if (!g_textures)
        return nullptr;
    Diligent::ITextureView* view = g_textures->create_view(texture, v);
    if (!view && census_slot())
    {
        char d[256];
        describe_resource(texture, d, sizeof d);
        static const char* kinds[] = {"SRV", "RTV", "DSV", "UAV"};
        Msg("! dg: view %s not created (view dim %d, format %d, mips %u+%u, slices %u+%u) - %s", kinds[v.kind & 3], v.dimension,
            v.dxgi_format, v.first_mip, v.mips, v.first_slice, v.slices, d);
    }
    return view;
}

void note_view_unmapped(Diligent::ITexture* resource, int kind, int d3d_view_dimension, int dxgi_format)
{
    ++g_views_unmapped;
    if (!census_slot())
        return;
    char d[256];
    describe_resource(resource, d, sizeof d);
    static const char* kinds[] = {"SRV", "RTV", "DSV", "UAV"};
    Msg("! dg: view %s not created - description not translated (D3D11 view dimension %d, format %d) - %s",
        kinds[kind & 3], d3d_view_dimension, dxgi_format, d);
}

Diligent::ITexture* create_texture(const TextureCreate& c, const char* name)
{
    if (!g_textures)
        return nullptr;
    return g_textures->create(c, name);
}

Diligent::ITexture* create_texture2d(const rhi::Texture2DDesc& desc, const char* name) // net858
{
    if (!g_textures)
        return nullptr;
    return g_textures->create2d(desc, name);
}

// net835 (A3.5.3.5d/e)
bool texture_info(Diligent::ITexture* texture, NativeTexInfo& out) { return g_textures && texture && g_textures->info(texture, out); }
bool view_info(Diligent::ITextureView* view, NativeViewInfo& out) { return g_textures && view && g_textures->view_info(view, out); }
unsigned buffer_bytes(Diligent::IBuffer* buffer)
{
    if (!buffer)
        return 0u;
    if (const unsigned n = g_buffers ? g_buffers->object_bytes(buffer) : 0u)
        return n;
    return unsigned(buffer->GetDesc().Size); // net845
}
// net837 (A3.5.3.5): итог отката на D3D11 при создании (dx11ResourceCreate.h, буферы) - ждём нули
void log_creation_summary()
{
    const BufferStats bs = g_buffers ? g_buffers->stats() : BufferStats{};
    const TextureStats ts = g_textures ? g_textures->stats() : TextureStats{};
    Msg("* dg: pass textures given to the engine (registered) %llu", (unsigned long long)ts.adopted); // net841
    const bool clean = !bs.failed && !ts.create_failed && !ts.load_failed && !ts.views_native && !g_views_unmapped.load() &&
        !g_shaders_native.load() &&
        !g_samplers_native.load();
    Msg("%s dg: created natively (not via Diligent) - buffers %llu, textures %llu, file textures %llu, views %llu, "
        "shaders %llu, samplers %llu; views with untranslated description %llu",
        clean ? "*" : "~", (unsigned long long)bs.failed, (unsigned long long)ts.create_failed,
        (unsigned long long)ts.load_failed, (unsigned long long)ts.views_native,
        (unsigned long long)g_shaders_native.load(), (unsigned long long)g_samplers_native.load(),
        (unsigned long long)g_views_unmapped.load());
}
} // namespace xray::render::dg

// net843 (A3.5.4.3): ссылки объектов Diligent из кода движка (RhiTypes.h) - движку не нужны заголовки Diligent
namespace xray::render::rhi
{
void add_ref(Diligent::ISampler* s)
{
    if (s)
        s->AddRef();
}
void release(Diligent::ISampler* s)
{
    if (s)
        s->Release();
}
void add_ref(Diligent::IBuffer* b)
{
    if (b)
        b->AddRef();
}
void release(Diligent::IBuffer* b)
{
    if (b)
        b->Release(); // net845: чужая ссылка (таблица привязок и т.п.); владелец - dg::release_buffer (учёт)
}
unsigned long refs(Diligent::IBuffer* b)
{
    if (!b)
        return 0;
    b->AddRef();
    return static_cast<unsigned long>(b->Release());
}
void add_ref(Diligent::IShader* s)
{
    if (s)
        s->AddRef();
}
void release(Diligent::IShader* s)
{
    if (s)
        xray::render::dg::pso_release_shader(s); // net844: PSO с ним - в конце кадра
}
} // namespace xray::render::rhi

namespace xray::render::dg
{
// net1110 (O2): контекст очереди compute (-dg_async); nullptr, если очереди нет (D3D11, нет отдельной compute, выключено)
Diligent::IDeviceContext* async_context() { return g_async.RawPtr(); }

namespace
{
Diligent::RefCntAutoPtr<Diligent::IFence> g_fence_gc, g_fence_cg; // графика -> compute, compute -> графика
Diligent::Uint64 g_val_gc = 0, g_val_cg = 0;

bool fence_make(Diligent::RefCntAutoPtr<Diligent::IFence>& f, const char* name)
{
    if (f)
        return true;
    if (!g_device)
        return false;
    Diligent::FenceDesc fd;
    fd.Name = name;
    fd.Type = Diligent::FENCE_TYPE_GENERAL;
    g_device->CreateFence(fd, &f);
    return f != nullptr;
}
} // namespace

bool async_gfx_to_compute()
{
    if (!g_async || !g_context || !fence_make(g_fence_gc, "dg fence gfx->compute"))
        return false;
    const Diligent::Uint64 v = ++g_val_gc;
    (state_foreign(), g_context)->EnqueueSignal(g_fence_gc, v);
    (state_foreign(), g_context)->Flush();
    g_async->DeviceWaitForFence(g_fence_gc, v);
    invalidate_state(g_context); // net1115: Flush посреди кадра - состояние контекста и кэши DG заново, как после других сбросов GI
    return true;
}

bool async_compute_signal(unsigned long long* value)
{
    if (!g_async || !fence_make(g_fence_cg, "dg fence compute->gfx"))
        return false;
    const Diligent::Uint64 v = ++g_val_cg;
    g_async->EnqueueSignal(g_fence_cg, v);
    g_async->Flush();
    if (value)
        *value = v;
    return true;
}

bool async_gfx_wait(unsigned long long value)
{
    if (!g_async || !g_context || !g_fence_cg)
        return false;
    (state_foreign(), g_context)->DeviceWaitForFence(g_fence_cg, value);
    invalidate_state(g_context); // net1115: ожидание сбрасывает список - состояние заново
    return true;
}

bool async_compute_to_gfx()
{
    unsigned long long v = 0;
    return async_compute_signal(&v) && async_gfx_wait(v);
}
} // namespace xray::render::dg
