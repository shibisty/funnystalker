// net443: см. dg_dlss.h. Файл без предкомпилированного заголовка: свои заголовки NGX (Externals/DLSS/include)
#include "Core/xrCore/common/Common.hpp" // платформа (XR_PLATFORM_*) - до xrCore, как в dg_passes.cpp
#include "Core/xrCore/xrCore.h"

#include <d3d11.h>
#include <d3d12.h> // net868: NGX D3D12
#include <windows.h>

#include "nvsdk_ngx.h"
#include "nvsdk_ngx_helpers.h"

#include "dg_dlss.h"

#include <string>
#include <type_traits> // net868

namespace xray::render::dg::ngx
{
namespace
{
// идентификатор проекта NGX (произвольный GUID, тип движка - свой)
constexpr char kProjectId[] = "6f1b7d1e-4c2a-4b6e-9a51-2c7e0d8b3a17";

struct State
{
    bool tried{};
    bool ok{};
    bool d3d12{}; // net868
    void* device{}; // ID3D11Device* / ID3D12Device*
    NVSDK_NGX_Parameter* params{};
    NVSDK_NGX_Handle* feature{};
    unsigned width{};
    unsigned height{};
    unsigned out_width{};
    unsigned out_height{};
    int mode{-1};
    int preset{-1};
    bool failed_eval_logged{};
};
State g;

std::wstring module_dir()
{
    // свой модуль (xrRender_DG.dll) - по адресу своей переменной; рядом с ним кладёт nvngx_dlss.dll сборка
    static const int marker = 0;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&marker), &self);
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring dir(path);
    const auto slash = dir.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring(L".") : dir.substr(0, slash);
}

std::wstring logs_dir()
{
    string_path logs{};
    FS.update_path(logs, "$logs$", "");
    wchar_t w[MAX_PATH]{};
    MultiByteToWideChar(CP_ACP, 0, logs, -1, w, MAX_PATH);
    return w;
}

const char* result_text(NVSDK_NGX_Result r)
{
    switch (r)
    {
    case NVSDK_NGX_Result_Success: return "ok";
    case NVSDK_NGX_Result_FAIL_FeatureNotSupported: return "feature not supported";
    case NVSDK_NGX_Result_FAIL_PlatformError: return "platform error";
    case NVSDK_NGX_Result_FAIL_FeatureNotFound: return "feature dll not found (nvngx_dlss.dll)";
    case NVSDK_NGX_Result_FAIL_OutOfDate: return "driver out of date";
    case NVSDK_NGX_Result_FAIL_InvalidParameter: return "invalid parameter";
    case NVSDK_NGX_Result_FAIL_NotInitialized: return "not initialized";
    default: return "failure";
    }
}

void release_feature()
{
    if (g.feature)
    {
        g.d3d12 ? NVSDK_NGX_D3D12_ReleaseFeature(g.feature) : NVSDK_NGX_D3D11_ReleaseFeature(g.feature);
        g.feature = nullptr;
    }
    g.width = g.height = g.out_width = g.out_height = 0;
}

NVSDK_NGX_PerfQuality_Value perf_quality(int mode)
{
    switch (mode)
    {
    case 1: return NVSDK_NGX_PerfQuality_Value_MaxQuality;
    case 2: return NVSDK_NGX_PerfQuality_Value_Balanced;
    case 3: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
    case 4: return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
    default: return NVSDK_NGX_PerfQuality_Value_DLAA;
    }
}

const char* mode_name(int mode)
{
    static const char* names[] = {"DLAA", "quality", "balanced", "performance", "ultra performance"};
    return mode >= 0 && mode <= 4 ? names[mode] : "?";
}

bool create_feature(void* ctx, const Eval& e)
{
    release_feature();
    // пресет - подсказка для всех режимов (0 - выбор SDK/драйвера)
    const unsigned preset = e.preset > 0 ? unsigned(e.preset) : 0u;
    NVSDK_NGX_Parameter_SetUI(g.params, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, preset);
    NVSDK_NGX_Parameter_SetUI(g.params, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, preset);
    NVSDK_NGX_Parameter_SetUI(g.params, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, preset);
    NVSDK_NGX_Parameter_SetUI(g.params, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, preset);
    NVSDK_NGX_Parameter_SetUI(g.params, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance, preset);
    const unsigned w = e.width, h = e.height;
    const unsigned ow = e.out_width ? e.out_width : w, oh = e.out_height ? e.out_height : h;
    // net448: сцена ниже экрана по dg_render_scale (dg_dlss_mode 0) - режим по доле (было: DLAA с растяжкой)
    int mode = e.mode;
    if (mode == 0 && (ow != w || oh != h))
    {
        const float r = float(w) / float(ow);
        mode = r >= 0.66f ? 1 : r >= 0.57f ? 2 : r >= 0.49f ? 3 : 4;
    }
    NVSDK_NGX_DLSS_Create_Params cp{};
    cp.Feature.InWidth = w;
    cp.Feature.InHeight = h;
    cp.Feature.InTargetWidth = ow; // net445: выход - экран (DLAA - как вход)
    cp.Feature.InTargetHeight = oh;
    cp.Feature.InPerfQualityValue = (ow == w && oh == h) ? NVSDK_NGX_PerfQuality_Value_DLAA : perf_quality(mode);
    // векторы - в разрешении входа, без дрожания; глубина прямая; LDR (без HDR и автоэкспозиции)
    cp.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
    const NVSDK_NGX_Result r = g.d3d12 ?
        NGX_D3D12_CREATE_DLSS_EXT(static_cast<ID3D12GraphicsCommandList*>(ctx), 1, 1, &g.feature, g.params, &cp) :
        NGX_D3D11_CREATE_DLSS_EXT(static_cast<ID3D11DeviceContext*>(ctx), &g.feature, g.params, &cp);
    if (NVSDK_NGX_FAILED(r) || !g.feature)
    {
        Msg("! dg: dlss - create feature %ux%u failed: %s (0x%08x)", w, h, result_text(r), unsigned(r));
        g.feature = nullptr;
        return false;
    }
    g.width = w;
    g.height = h;
    g.out_width = ow;
    g.out_height = oh;
    g.mode = e.mode;
    g.preset = e.preset;
    Msg("* dg: dlss feature %ux%u -> %ux%u (%s, preset %d)", w, h, ow, oh,
        (ow == w && oh == h) ? "DLAA" : mode_name(mode), e.preset);
    return true;
}
} // namespace

bool available(void* device, bool d3d12)
{
    if (g.tried)
        return g.ok && g.device == device && g.d3d12 == d3d12;
    g.tried = true;
    g.device = device;
    g.d3d12 = d3d12;
    const std::wstring dir = module_dir();
    const std::wstring logs = logs_dir();
    const wchar_t* paths[] = {dir.c_str()};
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo.Path = paths;
    info.PathListInfo.Length = 1;
    NVSDK_NGX_Result r = d3d12 ?
        NVSDK_NGX_D3D12_Init_with_ProjectID(kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "xray-1.7", logs.c_str(),
            static_cast<ID3D12Device*>(device), &info) :
        NVSDK_NGX_D3D11_Init_with_ProjectID(kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "xray-1.7", logs.c_str(),
            static_cast<ID3D11Device*>(device), &info);
    if (NVSDK_NGX_FAILED(r))
    {
        Msg("! dg: dlss - NGX init failed: %s (0x%08x)", result_text(r), unsigned(r));
        return false;
    }
    r = d3d12 ? NVSDK_NGX_D3D12_GetCapabilityParameters(&g.params) : NVSDK_NGX_D3D11_GetCapabilityParameters(&g.params);
    if (NVSDK_NGX_FAILED(r) || !g.params)
    {
        Msg("! dg: dlss - NGX parameters failed: %s", result_text(r));
        d3d12 ? NVSDK_NGX_D3D12_Shutdown1(static_cast<ID3D12Device*>(device)) :
                NVSDK_NGX_D3D11_Shutdown1(static_cast<ID3D11Device*>(device));
        return false;
    }
    int supported = 0, needs_driver = 0;
    unsigned min_major = 0, min_minor = 0;
    NVSDK_NGX_Parameter_GetI(g.params, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver);
    NVSDK_NGX_Parameter_GetUI(g.params, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &min_major);
    NVSDK_NGX_Parameter_GetUI(g.params, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &min_minor);
    r = NVSDK_NGX_Parameter_GetI(g.params, NVSDK_NGX_Parameter_SuperSampling_Available, &supported);
    if (needs_driver)
        Msg("! dg: dlss - driver update needed (min %u.%u)", min_major, min_minor);
    if (NVSDK_NGX_FAILED(r) || !supported)
    {
        Msg("! dg: dlss - not available on this GPU/driver");
        if (d3d12)
        {
            NVSDK_NGX_D3D12_DestroyParameters(g.params);
            NVSDK_NGX_D3D12_Shutdown1(static_cast<ID3D12Device*>(device));
        }
        else
        {
            NVSDK_NGX_D3D11_DestroyParameters(g.params);
            NVSDK_NGX_D3D11_Shutdown1(static_cast<ID3D11Device*>(device));
        }
        g.params = nullptr;
        return false;
    }
    g.ok = true;
    Msg("* dg: dlss available (NGX %s, DLSS SDK %s)", d3d12 ? "D3D12" : "D3D11", "310.9.1");
    return true;
}

bool evaluate(const Eval& e)
{
    if (!g.ok || !e.ctx || !e.color || !e.output || !e.depth || !e.motion)
        return false;
    const unsigned ow = e.out_width ? e.out_width : e.width, oh = e.out_height ? e.out_height : e.height;
    if (!g.feature || g.width != e.width || g.height != e.height || g.out_width != ow || g.out_height != oh ||
        g.preset != e.preset || g.mode != e.mode)
    {
        if (!create_feature(e.ctx, e))
        {
            g.ok = false; // не создаётся - не мучить каждый кадр
            return false;
        }
    }
    const auto fill = [&e](auto& ep, auto* res) {
        using R = std::remove_pointer_t<decltype(res)>;
        ep.Feature.pInColor = static_cast<R*>(e.color);
        ep.Feature.pInOutput = static_cast<R*>(e.output);
        ep.pInDepth = static_cast<R*>(e.depth);
        ep.pInMotionVectors = static_cast<R*>(e.motion);
        ep.pInBiasCurrentColorMask = static_cast<R*>(e.bias);
        ep.InJitterOffsetX = e.jitter_x;
        ep.InJitterOffsetY = e.jitter_y;
        ep.InRenderSubrectDimensions.Width = e.width;
        ep.InRenderSubrectDimensions.Height = e.height;
        ep.InReset = e.reset ? 1 : 0;
        ep.InMVScaleX = 1.f;
        ep.InMVScaleY = 1.f;
    };
    NVSDK_NGX_Result r;
    if (g.d3d12)
    {
        NVSDK_NGX_D3D12_DLSS_Eval_Params ep{};
        fill(ep, static_cast<ID3D12Resource*>(nullptr));
        r = NGX_D3D12_EVALUATE_DLSS_EXT(static_cast<ID3D12GraphicsCommandList*>(e.ctx), g.feature, g.params, &ep);
    }
    else
    {
        NVSDK_NGX_D3D11_DLSS_Eval_Params ep{};
        fill(ep, static_cast<ID3D11Resource*>(nullptr));
        r = NGX_D3D11_EVALUATE_DLSS_EXT(static_cast<ID3D11DeviceContext*>(e.ctx), g.feature, g.params, &ep);
    }
    if (NVSDK_NGX_FAILED(r))
    {
        if (!g.failed_eval_logged)
        {
            g.failed_eval_logged = true;
            Msg("! dg: dlss - evaluate failed: %s (0x%08x)", result_text(r), unsigned(r));
        }
        return false;
    }
    return true;
}

void shutdown()
{
    release_feature();
    if (g.params)
    {
        g.d3d12 ? NVSDK_NGX_D3D12_DestroyParameters(g.params) : NVSDK_NGX_D3D11_DestroyParameters(g.params);
        g.params = nullptr;
    }
    if (g.ok && g.device)
        g.d3d12 ? NVSDK_NGX_D3D12_Shutdown1(static_cast<ID3D12Device*>(g.device)) :
                  NVSDK_NGX_D3D11_Shutdown1(static_cast<ID3D11Device*>(g.device));
    g = State{};
}
} // namespace xray::render::dg::ngx
