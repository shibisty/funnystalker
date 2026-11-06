#include "stdafx.h"
#include "Engine/xrEngine/api/render/DrawUtils.h"
#include "Render.h"
#include "IUserInterface.h" // net965 (U2), net990
#include "Engine/xrEngine/xrXRC.h"

void CRenderDevice::SetupStates()
{
    // General Render States
    mView.identity();
    mProject.identity();
    mFullTransform.identity();
    vCameraPosition.set(0, 0, 0);
    vCameraDirection.set(0, 0, 1);
    vCameraTop.set(0, 1, 0);
    vCameraRight.set(1, 0, 0);
    GEnv.Render->SetupStates();
}

void CRenderDevice::Create()
{
    if (b_is_Ready)
        return; // prevent double call

    ZoneScoped;

    Statistic = xr_new<CStats>();
    Log("Starting RENDER device...");
#ifdef _EDITOR
    psDeviceMode.Width = dwWidth;
    psDeviceMode.Height = dwHeight;
#endif
    fFOV = 90.f;
    fASPECT = 1.f;

    if (GEnv.isDedicatedServer || g_headless) // net142
        psDeviceMode.WindowStyle = rsWindowed;

    UpdateWindowProps();
    GEnv.Render->Create(m_sdlWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);

    // net145: без показа текстуры на видеокарте не нужны. Отложенная загрузка
    // остаётся включённой навсегда: CResourceManager::_CreateTexture тогда
    // только читает заголовок, а выгрузку (ResourcesDeferredUpload) на этом
    // пути никто не зовёт - в Level_network_start_client она закрыта net143,
    // прогрев (Prefetch) отключается ключом -noprefetch. В прогоне 23.09 без
    // этого у безголового сервера было textures[339995 K].
    if (g_headless)
        GEnv.Render->DeferredLoad(TRUE);

    Memory.mem_compact();
    b_is_Ready = true;

    SetupStates();
    string_path fname;
    FS.update_path(fname, "$game_data$", "shaders.xr");
    GEnv.Render->OnDeviceCreate(fname);
    m_imgui_render = GEnv.RenderFactory->CreateImGuiRender();
    m_imgui_render->OnDeviceCreate(GetImGuiContext());
    if (g_pUserInterface)
        g_pUserInterface->OnDeviceCreate(); // net965 (U2)
    Statistic->OnDeviceCreate();
    dwFrame = 0;
}

// ---------------------------------------------------------------------------
// Renderer hot-swap helpers.
//
// RendererDrop() / RendererBringup() are the renderer-scoped halves of
// Destroy() / Create(). They deliberately do NOT touch the SDL window, the
// seq* message registries or the game module, so the whole engine stays alive
// while only the renderer implementation underneath GEnv is swapped out.
// CEngineAPI::SwitchRenderer drives them around ClearEnv()/SetupEnv().
// ---------------------------------------------------------------------------
void CRenderDevice::RendererDrop()
{
    if (!b_is_Ready)
        return;

    DiagLog("~ Renderer: dropping current device...");

    // The ImGui render backend was minted by the current renderer's factory;
    // release it before GEnv.RenderFactory is cleared. The ImGui *context*
    // (m_imgui_context) is intentionally kept alive across the swap.
    if (m_imgui_render)
    {
        m_imgui_render->OnDeviceDestroy();
        GEnv.RenderFactory->DestroyImGuiRender(m_imgui_render);
        m_imgui_render = nullptr;
    }
    if (g_pUserInterface)
        g_pUserInterface->OnDeviceDestroy(); // net965 (U2): фабрика текущего рендера

    Statistic->OnDeviceDestroy();
    GEnv.Render->OnDeviceDestroy(false);
    Memory.mem_compact();
    GEnv.Render->Destroy();

    b_is_Ready = false;
}

void CRenderDevice::RendererBringup()
{
    if (b_is_Ready)
        return; // already up

    // GEnv is expected to already point at the new renderer (SetupEnv done).
    DiagLog("~ Renderer: bringing up new device...");

    UpdateWindowProps();
    GEnv.Render->Create(m_sdlWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);
    b_is_Ready = true;

    SetupStates();

    string_path fname;
    FS.update_path(fname, "$game_data$", "shaders.xr");
    GEnv.Render->OnDeviceCreate(fname);

    m_imgui_render = GEnv.RenderFactory->CreateImGuiRender();
    m_imgui_render->OnDeviceCreate(GetImGuiContext());
    // The old backend's Shutdown() ran ImGui::DestroyPlatformWindows(), which
    // dropped the main viewport's platform data; without it the first
    // NewFrame() dereferences null in Platform_GetWindowMinimized.
    ImGuiRegisterMainViewport();
    if (g_pUserInterface)
        g_pUserInterface->OnDeviceCreate(); // net965 (U2): xrUI пересоздаст сетки и картинки у нового рендера

    Statistic->OnDeviceCreate();
}
