
// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "IGame_Persistent.h" // g_pGamePersistent (renderer_switch)

#include "EngineAPI.h"
#include "XR_IOConsole.h"
#include "device.h"
#include "IRenderResettable.h"

#include "xrCore/xr_token.h"

#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_space.hpp"

extern xr_vector<xr_token> VidQualityToken;

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEngineAPI::CEngineAPI()
{
    pCreate = [](CLASS_ID) -> IFactoryObject*
    {
        return nullptr;
    };

    pDestroy = [](IFactoryObject* p)
    {
        R_ASSERT2(p == nullptr, "Attempting to release an object that shouldn't be allocated");
    };
}

CEngineAPI::~CEngineAPI()
{
    VidQualityToken.clear();
}

bool is_enough_address_space_available()
{
#if defined(XR_PLATFORM_WINDOWS)
    SYSTEM_INFO system_info;
    GetSystemInfo(&system_info);
    return (*(u32*)&system_info.lpMaximumApplicationAddress) > 0x90000000;
#else
    return true; // In Linux allocated memory limited only by pointer size
#endif
}

void CEngineAPI::SelectRenderer()
{
    ZoneScoped;

    // User has some renderer selected, find it
    pcstr selected_mode = Console->GetString("renderer");
    const auto it = std::find_if(renderModes.begin(), renderModes.end(), [selected_mode](const auto& pair)
    {
        return xr_strcmp(selected_mode, pair.first) == 0;
    });

    // Check if we can use it
    if (it != renderModes.end())
    {
        if (it->second->CheckGameRequirements())
            selectedRenderer = it->second;
    }

    // Renderer is either fully unsupported (hardware)
    // or we don't comply with it's requirements (e.g. shaders missing)
    if (!selectedRenderer)
    {
        // Select any suitable
        for (const auto& [mode, renderer] : renderModes)
        {
            if (renderer->CheckGameRequirements())
            {
                selectedRenderer = renderer;
                selected_mode = mode;
                string64 buf;
                xr_sprintf(buf, "renderer %s", selected_mode);
                Console->Execute(buf);
                break;
            }
        }
    }

    R_ASSERT2(selectedRenderer, "Can't setup renderer");

    // Ask current renderer to setup GEnv
    selectedRenderer->SetupEnv(selected_mode);

    Log("Selected renderer:", selected_mode);
}

void CEngineAPI::Initialize(GameModule* game)
{
    ZoneScoped;

    SelectRenderer();

    if (game)
    {
        gameModule = game;
        gameModule->initialize(pCreate, pDestroy);
        R_ASSERT(pCreate);
        R_ASSERT(pDestroy);
    }
}

void CEngineAPI::Destroy()
{
    ZoneScoped;

    if (gameModule)
        gameModule->finalize();

    selectedRenderer = nullptr;

    pCreate = nullptr;
    pDestroy = nullptr;

    XRC.r_clear_compact();
}

extern ENGINE_API bool renderer_allow_override;

void CEngineAPI::SwitchRenderer(pcstr mode)
{
    ZoneScoped;

    if (!mode || !mode[0])
    {
        Msg("! renderer_switch: no mode given");
        return;
    }

    // renderModes is keyed by pointer, so match the mode by content (mirrors
    // SelectRenderer()). The matched key string is owned by the module and is
    // what SetupEnv() expects back.
    RendererModule* target = nullptr;
    pcstr target_mode = nullptr;
    for (const auto& [m, mod] : renderModes)
    {
        if (xr_strcmp(m, mode) == 0)
        {
            target = mod;
            target_mode = m;
            break;
        }
    }

    if (!target)
    {
        Msg("! renderer_switch: unknown mode [%s]", mode);
        return;
    }

    if (!target->CheckGameRequirements())
    {
        Msg("! renderer_switch: mode [%s] is not supported on this hardware", mode);
        return;
    }

    Msg("~ renderer_switch: %s -> %s", Console->GetString("renderer"), target_mode);
    const u32 t0 = Device.TimerAsync();

    // 0. The game-persistent layer (UI, fonts, environment, main menu) owns
    //    every renderer object that lives outside a level. Rather than teach
    //    each holder to re-materialise, take it down the same way app
    //    shutdown does and bring it back after the swap (approach A: the
    //    level itself is reloaded by the caller). The main-menu guard in
    //    CCC_RendererSwitch guarantees no level is loaded here.
    const bool hadPersistent = g_pGamePersistent != nullptr;
    if (hadPersistent)
    {
        Msg("~ renderer_switch: shutting down the game-persistent layer");
        FlushLog();
        g_pGamePersistent->OnAppEnd();
        gameModule->destroy_persistent(g_pGamePersistent);
        g_pGamePersistent = nullptr;
    }

    // 1. Release every renderer-created object held across engine/game.
    FlushLog();
    RenderReset_DetachAll();

    // 2. Renderer-scoped teardown -- keeps the window, seq* lists and game.
    Device.RendererDrop();

    // 3. Unwire the old renderer from GEnv.
    if (selectedRenderer)
        selectedRenderer->ClearEnv();

    // 4. Wire the new renderer into GEnv (sets Render/RenderFactory/DU/UI...).
    target->SetupEnv(target_mode);
    selectedRenderer = target;

    // 5. Persist the console token so GetString("renderer") reflects the swap.
    //    CCC_renderer refuses changes while command-line-locked, so lift the
    //    lock for this one write.
    {
        const bool prev = renderer_allow_override;
        renderer_allow_override = true;
        string64 buf;
        xr_sprintf(buf, "renderer %s", target_mode);
        Console->Execute(buf);
        renderer_allow_override = prev;
    }

    // 6. Bring the new renderer up (new HW device, shaders, RTs, ImGui).
    FlushLog();
    Device.RendererBringup();
    FlushLog();

    // 7. Re-create renderer-held objects against the new renderer.
    RenderReset_AttachAll();

    // 8. Nudge reset-aware subsystems to rebuild swap-chain/UI state.
    Device.seqDeviceReset.Process();
    Device.seqUIReset.Process();

    // 9. Bring the game-persistent layer back on top of the new renderer.
    if (hadPersistent && gameModule)
    {
        Msg("~ renderer_switch: restarting the game-persistent layer");
        FlushLog();
        g_pGamePersistent = gameModule->create_persistent();
        R_ASSERT(g_pGamePersistent);
        g_pGamePersistent->OnAppStart();
    }

    // 10. Warm caches so the first visible frame isn't a hitch.
    Device.PreCache(20, false);

    Msg("~ renderer_switch: done [%s] in %u ms", target_mode, Device.TimerAsync() - t0);
    FlushLog();
}

void CEngineAPI::RequestRendererSwitch(pcstr mode)
{
    if (!mode || !mode[0])
        return;

    xr_strcpy(m_pendingRendererMode, mode);
    m_hasPendingRenderer = true;
}

void CEngineAPI::ApplyPendingRendererSwitch()
{
    if (!m_hasPendingRenderer)
        return;

    m_hasPendingRenderer = false;
    SwitchRenderer(m_pendingRendererMode);
}

void CEngineAPI::CreateRendererList(const std::array<RendererModule*, 2>& modules)
{
    if (!VidQualityToken.empty())
        return;

    ZoneScoped;

    const auto loadRenderer = [this](RendererModule* module) -> bool
    {
        if (!module)
            return false;

        const auto& modes = module->ObtainSupportedModes(); // Performs HW tests, may take time
        if (modes.empty())
            return false;

        for (const auto [mode, modeIndex] : modes)
        {
            const auto it = renderModes.find(mode);
            if (it != renderModes.end())
            {
                VERIFY3(false, "Renderer mode duplicate. Skipping.", mode);
                continue;
            }
            renderModes[mode] = module;
            VidQualityToken.emplace_back(mode, modeIndex);
        }

        return true;
    };

    if (GEnv.isDedicatedServer)
    {
        R_ASSERT2(loadRenderer(modules[0]), "Dedicated server needs xrRender to work");
    }
    else
    {
        for (const auto& module : modules)
            loadRenderer(module);
    }

    auto& modes = VidQualityToken;
    Msg("Available render modes[%d]:", modes.size());
    for (const auto& mode : modes)
    {
        if (mode.name)
            Log(mode.name);
    }
    modes.emplace_back(nullptr, -1);
}

struct CEngineAPIExport
{
    // Not in CEngineAPI directly due to linking problems with xrCDB
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void CEngineAPIExport::script_register(lua_State* luaState)
{
    using namespace luabind;
    module(luaState)
    [
        def("is_enough_address_space_available", &is_enough_address_space_available),
        def("xrRender_test_r2_hw", +[](){ return true; })
    ];
}
