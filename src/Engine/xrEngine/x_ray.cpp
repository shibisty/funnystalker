//-----------------------------------------------------------------------------
// File: x_ray.cpp
//
// Programmers:
// Oles - Oles Shishkovtsov
// AlexMX - Alexander Maksimchuk
//-----------------------------------------------------------------------------
#include "stdafx.h"

#include "x_ray.h"

#include "embedded_resources_management.h"
#include "RenderDocCapture.h" // net332
#include "Engine/xrEngine/particles/psystem.h" // PAPI::g_soc_particle_format

#include "Core/xrCore/Threading/TaskManager.hpp"
#include "Core/xrCore/net/NET_AuthCheck.h"
#include "IUserInterface.h" // net990 (U7.0): интерфейс - в xrUICore, движок зовёт его через контракт

ENGINE_API IUserInterface* g_pUserInterface = nullptr; // net990: ставит модуль игры

#include "IGame_Persistent.h"
#include "IGame_Level.h"
#include "LightAnimLibrary.h"
#include "XR_IOConsole.h"

#if defined(XR_PLATFORM_WINDOWS)
#include "AccessibilityShortcuts.hpp"
#include "Text_Console.h"
#include "Stdio_Console.h" // net1172
#else
#define CTextConsole CConsole
#pragma todo("Implement text console or it's alternative")
#endif

#ifdef XR_PLATFORM_WINDOWS
#include <locale>

#include "DiscordGameSDK/discord.h"
#define USE_DISCORD_INTEGRATION

#include "Core/xrCore/Text/StringConversion.hpp"
#endif

// global variables
constexpr size_t MAX_WINDOW_EVENTS = 32;

#ifdef USE_DISCORD_INTEGRATION
constexpr discord::ClientId DISCORD_APP_ID = 421286728695939072;
#endif

ENGINE_API CInifile* pGameIni = nullptr;
ENGINE_API bool CallOfPripyatMode = false;
ENGINE_API bool ClearSkyMode = false;
ENGINE_API bool ShadowOfChernobylMode = false;
ENGINE_API bool SdkMode = false;

ENGINE_API string512 g_sLaunchOnExit_params{};
ENGINE_API string512 g_sLaunchOnExit_app{};
ENGINE_API string_path g_sLaunchWorkingFolder{};

namespace
{
struct PathIncludePred
{
private:
    const xr_auth_strings_t* ignored;

public:
    explicit PathIncludePred(const xr_auth_strings_t* ignoredPaths) : ignored(ignoredPaths) {}
    bool IsIncluded(pcstr path)
    {
        if (!ignored)
            return true;

        return allow_to_include_path(*ignored, path);
    }
};
}

template <typename T>
void InitConfig(T& config, pcstr name, bool fatal = true,
    bool readOnly = true, bool loadAtStart = true, bool saveAtEnd = true,
    u32 sectCount = 0, const CInifile::allow_include_func_t& allowIncludeFunc = nullptr)
{
    string_path fname;
    FS.update_path(fname, "$game_config$", name);
    config = xr_new<CInifile>(fname, readOnly, loadAtStart, saveAtEnd, sectCount, allowIncludeFunc);

    CHECK_OR_EXIT(config->section_count() || !fatal,
        make_string("Cannot find file %s.\nReinstalling application may fix this problem.", fname));
}

// XXX: make it more fancy
// некрасиво слишком
void set_shoc_mode()
{
    CallOfPripyatMode = false;
    ShadowOfChernobylMode = true;
    ClearSkyMode = false;
    PAPI::g_soc_particle_format = true;
}

void set_cs_mode()
{
    CallOfPripyatMode = false;
    ShadowOfChernobylMode = false;
    ClearSkyMode = true;
    PAPI::g_soc_particle_format = false;
}

void set_cop_mode()
{
    CallOfPripyatMode = true;
    ShadowOfChernobylMode = false;
    ClearSkyMode = false;
    PAPI::g_soc_particle_format = false;
}

void set_free_mode()
{
    CallOfPripyatMode = false;
    ShadowOfChernobylMode = false;
    ClearSkyMode = false;
    PAPI::g_soc_particle_format = false;
}

void InitSettings()
{
    ZoneScoped;

    xr_auth_strings_t ignoredPaths, checkedPaths;
    fill_auth_check_params(ignoredPaths, checkedPaths); //TODO port xrNetServer to Linux
    PathIncludePred includePred(&ignoredPaths);
    CInifile::allow_include_func_t includeFilter;
    includeFilter.bind(&includePred, &PathIncludePred::IsIncluded);

    InitConfig(pSettings, "system.ltx");
    InitConfig(pSettingsAuth, "system.ltx", true, true, true, false, 0, includeFilter);
    InitConfig(pSettingsOpenXRay, "openxray.ltx", false, true, true, false);
    InitConfig(pGameIni, "game.ltx");

    // Ортогонально режиму игры: -sdk сочетается с любым из -shoc/-cs/-cop.
    SdkMode = strstr(Core.Params, "-sdk") != nullptr;

    if (strstr(Core.Params, "-shoc") || strstr(Core.Params, "-soc"))
        set_shoc_mode();
    else if (strstr(Core.Params, "-cs"))
        set_cs_mode();
    else if (strstr(Core.Params, "-cop"))
        set_cop_mode();
    else if (strstr(Core.Params, "-unlock_game_mode"))
        set_free_mode();
    else
    {
        pcstr gameMode = READ_IF_EXISTS(pSettingsOpenXRay, r_string, "compatibility", "game_mode", "cop");
        if (xr_strcmpi("cop", gameMode) == 0)
            set_cop_mode();
        else if (xr_strcmpi("cs", gameMode) == 0)
            set_cs_mode();
        else if (xr_strcmpi("shoc", gameMode) == 0 || xr_strcmpi("soc", gameMode) == 0)
            set_shoc_mode();
        else if (xr_strcmpi("unlock", gameMode) == 0)
            set_free_mode();
    }
}

void InitConsole()
{
    ZoneScoped;

    if (strstr(Core.Params, "-console_stdio")) // net1172 (F5.1): консольное приложение - stdout/stdin
        Console = xr_new<CStdioConsole>();
    else if (GEnv.isDedicatedServer || g_headless) // net142: рисовать консоль негде
        Console = xr_new<CTextConsole>();
    else
        Console = xr_new<CConsole>();

    Console->Initialize();
    xr_strcpy(Console->ConfigFile, "user.ltx");
    if (strstr(Core.Params, "-ltx "))
    {
        string64 c_name;
        sscanf(strstr(Core.Params, "-ltx ") + strlen("-ltx "), "%[^ ] ", c_name);
        xr_strcpy(Console->ConfigFile, c_name);
    }
}

void destroySettings()
{
    ZoneScoped;
    auto s = const_cast<CInifile**>(&pSettings);
    xr_delete(*s);

    auto sa = const_cast<CInifile**>(&pSettingsAuth);
    xr_delete(*sa);

    auto so = const_cast<CInifile**>(&pSettingsOpenXRay);
    xr_delete(*so);

    xr_delete(pGameIni);
}

void destroyConsole()
{
    ZoneScoped;
    Console->Execute("cfg_save");
    Console->Destroy();
    xr_delete(Console);
}

void execUserScript()
{
    ZoneScoped;
    Console->Execute("default_controls");
    Console->ExecuteScript(Console->ConfigFile);
    Console->TakeCfgSnapshot(); // net1086: user.ltx - единственный источник: правка рукой не затирается
}

constexpr pcstr FRAME_MARK_APPLICATION_STARTUP = "Application startup";
constexpr pcstr FRAME_MARK_APPLICATION_SHUTDOWN = "Application shutdown";
constexpr pcstr FRAME_MARK_APPLICATION_RUN = "Application run";

CApplication::CApplication(pcstr commandLine, GameModule* game, const RendererModuleList& modules, ISoundModule* sound)
{
    // net1175 (F3b): модуль звука - от приложения, до консоли (snd_* регистрирует он) и списка устройств
    R_ASSERT2(sound, "sound module is required (xrSound_Module())");
    Engine.Sound = sound;
    TracySetProgramName("OpenXRay");
    Threading::SetCurrentThreadName("Primary thread");
    Threading::SetCurrentThreadRole(Threading::ThreadRole::primary); // net758
    FrameMarkStart(FRAME_MARK_APPLICATION_STARTUP);

    if (strstr(commandLine, "-dedicated"))
        GEnv.isDedicatedServer = true;

    if (strstr(commandLine, "-headless")) // net142
        g_headless = true;
    if (strstr(commandLine, "-hidden")) // net1173 (F5.2)
        g_hidden_window = true;

    // Embedded is decided by the host calling Device.SetHostWindowHandle()
    // before constructing us, so it cannot get out of sync with a flag.
    const bool embedded = Device.IsEmbedded();

    // Hosted inside another runtime (Python/Qt): leave BugTrap's SEH filter and
    // the unhandled-exception filter alone, they would swallow the host's own faults.
    xrDebug::Initialize(commandLine, !embedded);
    {
        ZoneScopedN("SDL_Init");
        // net363 (B2.5, шаг 4): сервер на null-рендере - без окна. Видео SDL поднимается на
        // драйвере "dummy": окно движка создаётся как обычно (устройство, ImGui, ввод получают
        // своё SDL_Window), но на экране его нет и оконная система в нём не участвует; родного
        // HWND у него нет - GetApplicationWindowHandle отдаёт nullptr (иконка окна - net364,
        // текстовая консоль - net365).
        // Геймпад серверу не нужен. net366: null-рендер у сервера по умолчанию, -rgpu - настоящий.
        const bool server = GEnv.isDedicatedServer || g_headless;
        const bool null_server = IsNullRenderServer(server, commandLine);
        if (null_server)
            SDL_SetHint(SDL_HINT_VIDEODRIVER, "dummy");
        u32 flags = SDL_INIT_VIDEO;
        if (!server && !strstr(commandLine, "-no_gamepad"))
            flags |= SDL_INIT_GAMECONTROLLER;
        R_ASSERT3(SDL_Init(flags) == 0, "Unable to initialize SDL", SDL_GetError());
    }

#ifdef XR_PLATFORM_WINDOWS
    AccessibilityShortcuts shortcuts;
    if (!GEnv.isDedicatedServer && !embedded)
        shortcuts.Disable(); // process-wide; not ours to touch when hosted
#endif

    if (!embedded && !strstr(commandLine, "-nosplash"))
    {
        const bool topmost = !strstr(commandLine, "-splashnotop");
        ShowSplash(topmost);
    }

    SDL_StopTextInput(); // It's enabled by default for some reason, we don't want it
    const auto& inputTask = TaskManager::AddTask([]
    {
        const bool captureInput = !strstr(Core.Params, "-i");
        pInput = xr_new<CInput>(captureInput);
    });

    const auto& createSoundDevicesList = TaskManager::AddTask([]
    {
        Engine.Sound->CreateDevicesList();
    });

    pcstr fsltx = "-fsltx ";
    string_path fsgame = "";
    if (strstr(commandLine, fsltx))
    {
        const size_t sz = xr_strlen(fsltx);
        sscanf(strstr(commandLine, fsltx) + sz, "%[^ ] ", fsgame);
    }

    Core.Initialize("OpenXRay", commandLine, true, *fsgame ? fsgame : nullptr);
    Msg("* SDL video driver: %s", SDL_GetCurrentVideoDriver()); // net363: dummy - сервер без окна

    // net332: RenderDoc - сразу после ядра (нужна FS для папки захватов) и до списка рендеров:
    // проверка железа (xrRender_test_hw, контекст GL) создаёт устройства, а CHW кэширует
    // адрес D3D11CreateDevice в static - загруженный позже RenderDoc их уже не видит (API: None)
    rdoc::Initialize();

    InitSettings();
    // Adjust player & computer name for Asian
    if (pSettings->line_exist("string_table", "no_native_input"))
    {
        xr_strcpy(Core.UserName, sizeof(Core.UserName), "Player");
        xr_strcpy(Core.CompName, sizeof(Core.CompName), "Computer");
    }

    Device.InitializeImGui();
    Device.FillVideoModes();
    TaskScheduler->Wait(inputTask);
    InitConsole();

    Engine.Initialize(game, modules);
    Device.Initialize();

    Console->OnDeviceInitialize();

    execUserScript();
    InitializeDiscord();

    TaskScheduler->Wait(createSoundDevicesList);
    Engine.Sound->Create();

    // net747 (U1, doc/ui_plan.md): новый интерфейс (RmlUi + QuickJS-ng) - только у клиента;
    // сервер (-headless) его не поднимает, -noui_rml выключает. Пока без отрисовки (U2).
    if (!GEnv.isDedicatedServer && !g_headless && g_pUserInterface)
        g_pUserInterface->Initialize(); // net990: xrUICore (модуль игры поставил указатель в Engine.Initialize)

    // ...command line for auto start
    pcstr startArgs = strstr(Core.Params, "-start ");
    if (startArgs)
        Console->Execute(startArgs + 1);
    pcstr loadArgs = strstr(Core.Params, "-load ");
    if (loadArgs)
        Console->Execute(loadArgs + 1);

    // Initialize APP
    const auto& createLightAnim = TaskScheduler->AddTask([]
    {
        LALib.OnCreate();
    });

    Device.Create();
    TaskScheduler->Wait(createLightAnim);

    if (game)
    {
        m_game_module = game;
        g_pGamePersistent = game->create_persistent();
        R_ASSERT(g_pGamePersistent);
    }
    if (g_pGamePersistent)
        g_pGamePersistent->OnAppStart();
    else
        Console->Show();

    FrameMarkEnd(FRAME_MARK_APPLICATION_STARTUP);
}

CApplication::~CApplication()
{
    FrameMarkStart(FRAME_MARK_APPLICATION_SHUTDOWN);

    // Закрытие окна крестиком: SDL_WINDOWEVENT_CLOSE откладывает
    // KERNEL:disconnect и KERNEL:quit, но SDL_QuitRequested() истинно уже в
    // этом кадре, и цикл Run() выходит раньше, чем очередь событий дошла бы до
    // disconnect. Уровень доживал до этого деструктора: его сцена звука не
    // разбиралась ("! sound: 1 scene(s) still alive at shutdown"), эмиттеры с
    // задачами подкачки доживали до ~TaskManager и падали в fill_block.
    // Гасим уровень тем же обработчиком, что и штатный disconnect, только
    // синхронно.
    if (g_pGameLevel)
    {
        Msg("! application shutdown with a live level - disconnecting now");
        Engine.Event.Signal("KERNEL:disconnect");
    }

    if (g_pGamePersistent)
        g_pGamePersistent->OnAppEnd();

    if (m_game_module)
        m_game_module->destroy_persistent(g_pGamePersistent);

    Engine.Event.Dump();

    xr_delete(pInput);
    destroySettings();

    LALib.OnDestroy();

    destroyConsole();

    Device.CleanupVideoModes();
    Device.DestroyImGui();
    if (g_pUserInterface)
        g_pUserInterface->Shutdown(); // net747 (U1), net990
    Engine.Sound->Destroy();

    Device.Destroy();
    Engine.Destroy();

#ifdef USE_DISCORD_INTEGRATION
    discord::Core::Destroy(&m_discord_core);
#endif

    // check for need to execute something external
    if (/*xr_strlen(g_sLaunchOnExit_params) && */ xr_strlen(g_sLaunchOnExit_app))
    {
#if defined(XR_PLATFORM_WINDOWS)
        // CreateProcess need to return results to next two structures
        STARTUPINFO si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        // We use CreateProcess to setup working folder
        pcstr tempDir = xr_strlen(g_sLaunchWorkingFolder) ? g_sLaunchWorkingFolder : nullptr;
        CreateProcess(g_sLaunchOnExit_app, g_sLaunchOnExit_params, nullptr, nullptr, FALSE, 0, nullptr, tempDir, &si, &pi);
#endif
    }

    Core._destroy();
    {
        ZoneScopedN("SDL_Quit");
        SDL_Quit();
    }

    xrDebug::Finalize();
    FrameMarkEnd(FRAME_MARK_APPLICATION_SHUTDOWN);
}

bool ExecuteConsoleCommand(pcstr command)
{
    if (!Console || !command || !*command)
        return false;

    Console->Execute(command);
    return true;
}

void CApplication::Begin()
{
    HideSplash();
    Device.Run();
}

void CApplication::End()
{
    Device.Shutdown();
}

bool CApplication::ExitRequested() const
{
    return SDL_QuitRequested() == SDL_TRUE;
}

int CApplication::Run()
{
    Begin();

    while (!SDL_QuitRequested()) // SDL_PumpEvents is here
        Frame();

    End();

    return 0;
}

// One iteration of the loop above. Kept as a separate entry point so that an
// external host (Qt/PyQt) can drive the engine frame by frame instead of
// handing control to Run().
void CApplication::Frame()
{
    SDL_PumpEvents(); // Run()'s loop condition pumps too; doing it twice is harmless
    FrameMarkStart(FRAME_MARK_APPLICATION_RUN);
    bool canCallActivate = false;
    bool shouldActivate = false;

    SDL_Event events[MAX_WINDOW_EVENTS];
    const int count = SDL_PeepEvents(events, MAX_WINDOW_EVENTS,
        SDL_GETEVENT, SDL_WINDOWEVENT, SDL_WINDOWEVENT);

    for (int i = 0; i < count; ++i)
    {
        const SDL_Event event = events[i];

        switch (event.type)
        {
        case SDL_WINDOWEVENT:
        {
            const auto window = SDL_GetWindowFromID(event.window.windowID);

            switch (event.window.event)
            {
            case SDL_WINDOWEVENT_SHOWN:
            case SDL_WINDOWEVENT_FOCUS_GAINED:
            case SDL_WINDOWEVENT_RESTORED:
            case SDL_WINDOWEVENT_MAXIMIZED:
                if (window != Device.m_sdlWnd)
                    Device.OnWindowActivate(window, true);
                else
                {
                    canCallActivate = true;
                    shouldActivate = true;
                }
                continue;

            case SDL_WINDOWEVENT_HIDDEN:
            case SDL_WINDOWEVENT_FOCUS_LOST:
            case SDL_WINDOWEVENT_MINIMIZED:
                if (window != Device.m_sdlWnd)
                    Device.OnWindowActivate(window, false);
                else
                {
                    canCallActivate = true;
                    shouldActivate = false;
                }
                continue;
            } // switch (event.window.event)
        }
        } // switch (event.type)

        // Only process event in Device
        // if it wasn't processed in the switch above
        Device.ProcessEvent(event);
    } // for (int i = 0; i < count; ++i)

    // Workaround for screen blinking when there's too much timeouts
    if (canCallActivate)
    {
        Device.OnWindowActivate(Device.m_sdlWnd, shouldActivate);
    }

    Device.ProcessFrame();

    UpdateDiscordStatus();
    FrameMarkEnd(FRAME_MARK_APPLICATION_RUN);
}

void CApplication::ShowSplash(bool topmost)
{
    if (m_window)
        return;

    ZoneScoped;

    m_surface = std::move(ExtractSplashScreen());
    if (!m_surface)
    {
        Log("~ Couldn't create surface from image:", SDL_GetError());
        return;
    }

    Uint32 flags = SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN;

    if (topmost)
        flags |= SDL_WINDOW_ALWAYS_ON_TOP;

    m_window = SDL_CreateWindow("OpenXRay", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, m_surface->w, m_surface->h, flags);
    SDL_ShowWindow(m_window);

    m_splash_thread = Threading::RunThread("Splash Thread", &CApplication::SplashProc, this);
    SDL_PumpEvents();
}

constexpr u32 SPLASH_FRAMERATE = 30;

void CApplication::SplashProc()
{
    {
        ZoneScopedN("Update splash image");
        const auto current = SDL_GetWindowSurface(m_window);
        SDL_BlitSurface(m_surface, nullptr, current, nullptr);
        SDL_UpdateWindowSurface(m_window);
    }
    while (!m_should_exit.load(std::memory_order_acquire))
    {
        UpdateDiscordStatus();
        Sleep(SPLASH_FRAMERATE);
    }
}

void CApplication::HideSplash()
{
    if (!m_window)
        return;

    ZoneScoped;

    m_should_exit.store(true, std::memory_order_release);
    m_splash_thread.join();

    SDL_DestroyWindow(m_window);
    m_window = nullptr;

    SDL_FreeSurface(m_surface);
}

void CApplication::InitializeDiscord()
{
#ifdef USE_DISCORD_INTEGRATION
    // net773 (A2): статус в Discord - только по ключу -discord (решение 12.10: оставить, но выключено по умолчанию)
    if (!strstr(Core.Params, "-discord"))
        return;
    ZoneScoped;
    discord::Core* core;
    discord::Core::Create(DISCORD_APP_ID, discord::CreateFlags::NoRequireDiscord, &core);

#   ifndef MASTER_GOLD
    if (core)
    {
        const auto level = xrDebug::DebuggerIsPresent() ? discord::LogLevel::Debug : discord::LogLevel::Info;
        core->SetLogHook(level, [](discord::LogLevel level, pcstr message)
        {
            switch (level)
            {
            case discord::LogLevel::Error: Log("!", message); break;
            case discord::LogLevel::Warn:  Log("~", message); break;
            case discord::LogLevel::Info:  Log("*", message); break;
            case discord::LogLevel::Debug: Log("#", message); break;
            }
        });
    }
#   endif

    if (core)
    {
        const std::locale locale("");

        discord::Activity activity{};
        activity.SetType(discord::ActivityType::Playing);
        activity.SetApplicationId(DISCORD_APP_ID);
        activity.SetState(StringToUTF8(Core.ApplicationTitle, locale).c_str());
        activity.GetAssets().SetLargeImage("logo");
        core->ActivityManager().UpdateActivity(activity, nullptr);

        std::lock_guard guard{ m_discord_lock };
        m_discord_core = core;
    }
#endif
}

void CApplication::UpdateDiscordStatus()
{
#ifdef USE_DISCORD_INTEGRATION
    if (!m_discord_core)
        return;

    ZoneScoped;
    std::lock_guard guard{ m_discord_lock };
    m_discord_core->RunCallbacks();
#endif
}
