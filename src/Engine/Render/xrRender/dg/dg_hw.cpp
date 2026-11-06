// net861 (G.3 e, doc/architecture_plan.md): CHW модуля DG. Устройство, контексты, цепочку обмена, адаптер, гамму
// выхода и проверки DXGI держит бэкенд (dg_diligent.cpp, Diligent); у движка объектов DXGI/D3D11 нет. Прежний общий
// с R4 dx11HW.cpp (ветки XR_RENDER_DG) - только модуль R4.
#include "stdafx.h"
#include "Engine/Render/xrRender/rhi/dx11BindTable.h" // net820

#include "Engine/Render/xrRender/rhi/dx11HW.h"

#include "Engine/Render/xrRender/rhi/StateManager/dx11SamplerStateCache.h"
#include "Engine/Render/xrRender/rhi/dx11TextureUtils.h"
#include "dg_diligent.h"
// net848: контексты движка - IDeviceContext Diligent (ссылки - _RELEASE)
#include "../../../Externals/DiligentCore/Graphics/GraphicsEngine/interface/DeviceContext.h"

#include <SDL_syswm.h>

namespace xray::render::RENDER_NAMESPACE
{
CHW HW;

CHW::CHW()
{
    if (!ThisInstanceIsGlobal())
        return;

    RHost().SeqAppActivate().Add(this);
    RHost().SeqAppDeactivate().Add(this);
}

CHW::~CHW()
{
    if (!ThisInstanceIsGlobal())
        return;

    RHost().SeqAppActivate().Remove(this);
    RHost().SeqAppDeactivate().Remove(this);
}

void CHW::OnAppActivate()
{
    if (dg::swapchain_by_diligent() && !m_windowed)
    {
        if (m_window)
            SDL_RestoreWindow(m_window);
        dg::set_fullscreen(ThisInstanceIsGlobal() ? RHost().DeviceModeInfo().WindowStyle == rsFullscreen : false);
    }
}

void CHW::OnAppDeactivate()
{
    if (dg::swapchain_by_diligent() && !m_windowed)
    {
        dg::set_fullscreen(false);
        if (m_window && (RHost().DeviceModeInfo().WindowStyle == rsFullscreen ||
                            RHost().DeviceModeInfo().WindowStyle == rsFullscreenBorderless))
            SDL_MinimizeWindow(m_window);
    }
}

// net861: фабрика и адаптер DXGI - у бэкенда (dg::create_device выбирает адаптер сам)
void CHW::CreateD3D() { Valid = true; }
void CHW::DestroyD3D() {}

void CHW::CreateDevice(SDL_Window* sdlWnd)
{
    ZoneScoped;

    // net848/861: проверка оборудования (r2_test_hw, не глобальный HW) - уровень родного устройства у бэкенда
    if (!ThisInstanceIsGlobal())
    {
        FeatureLevel = D3D_FEATURE_LEVEL(dg::probe_feature_level());
        Valid = FeatureLevel != D3D_FEATURE_LEVEL(0);
        return;
    }

    CreateD3D();

    // Слой отладки по требованию. net750: только Debug/Mixed (XR_DIAG); net854: D3D11 и D3D12
    const bool want_debug_layer = XR_DIAG && strstr(Core.Params, "-d3d_debug") != nullptr;
    if (want_debug_layer)
        DiagLog("~ debug layer requested (-d3d_debug)");

    // net826/848: устройство и контексты создаёт Diligent (фабрика бэкенда -r_api); отказ - устройства нет
    bool made = !DX10Only && dg::create_device(want_debug_layer, &pDevice, d3d_contexts_pool, R__NUM_PARALLEL_CONTEXTS);
    if (made)
    {
        // net855/865: D3D12/Vulkan с -dg_st - все контексты движка указывают на немедленный: порядок записи равен
        // порядку исполнения, состояния ресурсов в Diligent точные
        if (!dg::mt_record_allowed())
        {
            for (int id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
            {
                _RELEASE(d3d_contexts_pool[id]);
                d3d_contexts_pool[id] = d3d_contexts_pool[CHW::IMM_CTX_ID];
                if (d3d_contexts_pool[id])
                    d3d_contexts_pool[id]->AddRef();
            }
            Msg("* dg: engine contexts 0..%d -> immediate context (no deferred command lists)",
                R__NUM_PARALLEL_CONTEXTS - 1);
        }
        // net849 (A3.5.4.4a): возможности - от слоя DG (Diligent; на D3D11 - родные проверки внутри бэкенда)
        dg::DeviceCaps caps;
        made = dg::device_caps(caps);
        FeatureLevel = D3D_FEATURE_LEVEL(caps.feature_level); // net862: fxc - бэкенд (dg::compile_fxc)
        ComputeShadersSupported = caps.compute;
        DoublePrecisionFloatShaderOps = caps.doubles;
        SAD4ShaderInstructions = caps.sad4;
        ExtendedDoublesShaderInstructions = caps.ext_doubles;
    }
    if (!made)
    {
        Valid = false;
        // Fatal error! Cannot create rendering device AT STARTUP !!!
        Msg("Failed to initialize graphics hardware.\n"
            "Please try to restart the game.\n"
            "Diligent could not create the %s device", dg::render_api());
        xrDebug::DoExit("Failed to initialize graphics hardware.\nPlease try to restart the game.");
        return;
    }

    dg::AdapterInfo adapter;
    if (!dg::adapter_info(adapter))
        Msg("! [%s] failed to retrieve adapter description", __FUNCTION__);
    Msg("* GPU [vendor:%X]-[device:%X]: %s", adapter.vendor, adapter.device, adapter.name);
    Caps.id_vendor = adapter.vendor;
    Caps.id_device = adapter.device;

    _SHOW_REF("* CREATE: DeviceREF:", pDevice);

    // net848/862: профайлер GPU (Tracy D3D11 на родном немедленном контексте) - бэкенд; сразу, не задачей - немедленный
    // контекст D3D11 не потокобезопасен; на D3D12 - нет
    dg::gpu_profiler_create();

    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(sdlWnd, &info))
    {
        Msg("! Failed to retrieve SDL window handle: %s", SDL_GetError());
        Valid = false;
        return;
    }
    m_window = sdlWnd;

    // net827 (A3.5.3.2): цепочку обмена создаёт Diligent (модель flip, ожидание кадра - в его Present)
    if (!CreateSwapChainDG(info.info.win.window))
        Valid = false;

    // Select depth-stencil format
    constexpr DXGI_FORMAT formats[] =
    {
        DXGI_FORMAT_D24_UNORM_S8_UINT,
    };
    const DXGI_FORMAT selectedFormat = SelectFormat(D3D_FORMAT_SUPPORT_DEPTH_STENCIL, formats);
    if (selectedFormat == DXGI_FORMAT_UNKNOWN)
    {
        Valid = false;
        Log("Failed to initialize graphics hardware: "
            "failed to select depth-stencil format.\n"
            "Please try to restart the game.");
        xrDebug::DoExit("Failed to initialize graphics hardware.\nPlease try to restart the game.");
    }
    Caps.fDepth = dx11TextureUtils::ConvertTextureFormat(selectedFormat);

    Msg("*   Texture memory: %d M", int(adapter.local_memory / (1024 * 1024)));
}

void CHW::UpdateSwapchainInfo()
{
    dg::SwapchainInfo sc;
    if (!dg::swapchain_info(sc))
        return;
    m_windowed = sc.windowed;
    m_width = sc.width;
    m_height = sc.height;
}

bool CHW::CreateSwapChainDG(void* hwnd)
{
    constexpr DXGI_FORMAT formats[] = { DXGI_FORMAT_R8G8B8A8_UNORM };
    if (SelectFormat(D3D_FORMAT_SUPPORT_DISPLAY, formats) == DXGI_FORMAT_UNKNOWN)
        return false;
    const bool windowed = RHost().DeviceModeInfo().WindowStyle != rsFullscreen;
    if (!dg::create_swapchain(hwnd, RHost().Frame().dwWidth, RHost().Frame().dwHeight, windowed))
        return false;
    dg::SwapchainInfo sc;
    if (!dg::swapchain_info(sc))
        return false;
    m_windowed = sc.windowed;
    m_width = sc.width;
    m_height = sc.height;
    Caps.fTarget = dx11TextureUtils::ConvertTextureFormat(DXGI_FORMAT(sc.format));
    // модель flip: текущий задний буфер - всегда 0 (буферы вращает цепочка); движку - один rt_Base. Ожидание кадра
    // (waitable object) - внутри Present Diligent: движку не ждать второй раз (SetPresentationFinished нет)
    BackBufferCount = 1;
    return true;
}

bool CHW::ThisInstanceIsGlobal() const
{
    return this == &HW;
}

void CHW::ReportLiveObjects(pcstr when)
{
    dg::report_live_objects(when, pDevice); // net861: слой отладки D3D11 - только бэкенд D3D11
}

void CHW::DestroyDevice()
{
    if (ThisInstanceIsGlobal())
    {
        bind_tables_release(); // net820: ссылки таблицы привязок
        // net848: контексты движка - контексты Diligent: ссылки движка (и Tracy на родном контексте) - до Diligent
        dg::gpu_profiler_destroy(); // net862
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
            _RELEASE(d3d_contexts_pool[id]);
        // net855: кэши состояний движка (сэмплеры - ISampler Diligent) - до подсчёта живых объектов Diligent
        RSManager.ClearStateArray();
        DSSManager.ClearStateArray();
        BSManager.ClearStateArray();
        SSManager.ClearStateArray();
        // net421: Diligent держит устройство и контекст - отпустить первым; net861: цепочку (и выход из
        // полноэкранного режима) отпускает он же
        dg::on_device_destroy();
    }

    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        _SHOW_REF("refCount:pContext", d3d_contexts_pool[id]);
        _RELEASE(d3d_contexts_pool[id]);
    }

    _SHOW_REF("refCount:pDevice:", pDevice);
    // net854 (F.2): устройство Diligent держит каждый его объект - к отпусканию движком должна остаться одна ссылка
    if (pDevice && ThisInstanceIsGlobal())
    {
        pDevice->AddRef();
        const u32 refs = u32(pDevice->Release());
        Msg("%s dg: device references at release %u (Diligent objects still alive %u, expected 0)", refs > 1 ? "!" : "*",
            refs, refs > 1 ? refs - 1 : 0);
    }

    // Последний момент, когда ещё можно спросить устройство, кто его держит.
    ReportLiveObjects("before the last release");

    _RELEASE(pDevice);
    DestroyD3D();
}

void CHW::Reset()
{
    ZoneScoped;
    const bool windowed = ThisInstanceIsGlobal() ? RHost().DeviceModeInfo().WindowStyle != rsFullscreen : true;
    // net827/861: режим, размер и буферы меняет бэкенд (виды заднего буфера в контекстах Diligent - отпустить)
    dg::swapchain_mode(windowed, RHost().Frame().dwWidth, RHost().Frame().dwHeight);
    UpdateSwapchainInfo();
}

void CHW::SetPrimaryAttributes(u32& /*windowFlags*/)
{
}

bool CHW::CheckFormatSupport(const DXGI_FORMAT format, const u32 feature) const
{
    // net836 (A3.5.3.5f): по сведениям Diligent о формате; net849: ответ целиком у слоя DG (DISPLAY и прочее - родная
    // проверка бэкенда)
    return dg::format_supported(int(format), feature);
}

DXGI_FORMAT CHW::SelectFormat(D3D_FORMAT_SUPPORT feature, const DXGI_FORMAT formats[], size_t count) const
{
    for (size_t i = 0; i < count; ++i)
        if (CheckFormatSupport(formats[i], feature))
            return formats[i];

    return DXGI_FORMAT_UNKNOWN;
}

// net827: цепочка Diligent - всегда модель flip
bool CHW::UsingFlipPresentationModel() const { return dg::swapchain_by_diligent(); }

std::pair<u32, u32> CHW::GetSurfaceSize() const
{
    return { m_width, m_height };
}

void CHW::BeginScene() {}
void CHW::EndScene() {}

void CHW::Present()
{
    const bool bUseVSync = RHost().DeviceModeInfo().WindowStyle == rsFullscreen &&
        RHost().DeviceFlags().test(rsVSync); // xxx: weird tearing glitches when VSync turned on for windowed mode in DX11

    switch (dg::present(bUseVSync ? 1 : 0)) // net827
    {
    case dg::PresentResult::occluded:
    case dg::PresentResult::device_removed:
        doPresentTest = true;
        break;
    default:
        break;
    }

    CurrentBackBuffer = (CurrentBackBuffer + 1) % BackBufferCount;
    dg::on_frame_end(); // net421

    dg::gpu_profiler_collect(); // net854/862: на D3D12 профайлера GPU нет
}

DeviceState CHW::GetDeviceState()
{
    if (doPresentTest)
    {
        switch (dg::present_test())
        {
        case dg::PresentResult::ok:
            doPresentTest = false;
            break;

        case dg::PresentResult::occluded:
            // Do not render until we become visible again
            return DeviceState::Lost;

        case dg::PresentResult::device_reset:
            return DeviceState::NeedReset;

        case dg::PresentResult::device_removed:
            FATAL("Graphics driver was updated or GPU was physically removed from computer.\n"
                  "Please, restart the game.");
            break;

        default:
            break;
        }
    }

    return DeviceState::Normal;
}
} // namespace xray::render::RENDER_NAMESPACE
