
// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "IGame_Persistent.h" // g_pGamePersistent (renderer_switch)
#include "IGame_Level.h"      // g_pGameLevel      (renderer_switch)

#include "EngineAPI.h"
#include "RenderDocCapture.h" // net332: захват кадра после свопа
#include "XR_IOConsole.h"
#include "device.h"
#include "IRenderResettable.h"

#include "Core/xrCore/xr_token.h"

#include "Engine/xrEngine/script/ScriptExporter.hpp"
#include "Engine/xrEngine/script/script_space.hpp"
#include "Core/xrCore/CrashReport.h" // net755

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
    xray::crash::SetTag("renderer", selected_mode); // net755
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
extern ENGINE_API bool renderer_switch_applying;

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

    // net427: своп между модулями рендера (R4 <-> DG, R4 <-> GL) при загруженном уровне не поддержан. Обёртки
    // renderer_rebuildable (шейдеры интерфейса, шрифты, следы, свет) живут в реестре своего модуля: после свопа
    // объекты старого модуля остаются у игры и зовут его уже снесённый менеджер ресурсов - вылет 02.10 в
    // UILoadingScreen::SetBackdrop -> render_dg::dxUIShader::create -> CResourceManager (свой DG -> R4). Из главного
    // меню слой игры пересоздаётся целиком - там своп между модулями работает.
    // net782 (A3.3): тот же модуль и он умеет менять режим на лету (DG: renderer_r4 <-> renderer_dg) - без
    // пересоздания устройства и уровня
    if (selectedRenderer && target == selectedRenderer && target->SwitchModeInPlace(target_mode))
    {
        const bool prev = renderer_allow_override;
        renderer_allow_override = true;
        renderer_switch_applying = true;
        string64 buf;
        xr_sprintf(buf, "renderer %s", target_mode);
        Console->Execute(buf);
        renderer_switch_applying = false;
        renderer_allow_override = prev;
        Msg("~ renderer_switch: %s in place", target_mode);
        return;
    }

    if (g_pGameLevel && selectedRenderer && target != selectedRenderer)
    {
        Msg("! renderer_switch: %s -> %s changes the renderer module - not supported with a level loaded yet "
            "(renderer_rebuildable objects stay in the old module); switch in the main menu",
            Console->GetString("renderer"), target_mode);
        return;
    }

    // Подложка на время свопа: имя текстуры и имя файла под ним.
    constexpr pcstr backdrop_texture = "renderer_switch_backdrop";
    constexpr pcstr backdrop_file = "renderer_switch_backdrop.dds";

    Msg("~ renderer_switch: %s -> %s", Console->GetString("renderer"), target_mode);
    const u32 t0 = Device.TimerAsync();

    // Память до и после - чтобы «растёт при каждом свопе» стало числом.
    //
    // Разделяет две разные беды: рост кучи (объекты игры и рендера, которые
    // никто не удалил) и удержание устройства D3D (объекты живы, но кучу почти
    // не занимают). Лечатся они в разных местах, а на глаз выглядят одинаково.
    const size_t mem_before = Memory.mem_usage();

    // Экран загрузки на время свопа - в минимальный режим: остаётся строка
    // стадии, заставка с логотипом уровня и советами не рисуется. Смысл горячей
    // смены рендера в том, чтобы видеть, как меняется картинка, а не в том,
    // чтобы закрыть её на две секунды заставкой.
    const bool minimal_loading_screen = (g_pGameLevel != nullptr);
    if (g_pGamePersistent && minimal_loading_screen)
    {
        // Подложка: снимок последнего кадра ДО сноса устройства.
        //
        // Иначе минимальный экран чистит буфер в чёрный, и полторы секунды
        // свопа зритель смотрит в темноту - ровно то, чего мы избегали, убирая
        // заставку. Снимок кладём в $game_saves$: загрузчик текстур ищет и там,
        // так что подложка потом создаётся обычным InitTexture по имени, без
        // отдельного пути для сырых пикселей.
        //
        // Снимаем ДО всего остального: дальше по коду устройство умрёт, и цели
        // кадра уже не будет.
        string_path backdrop_path;
        FS.update_path(backdrop_path, "$game_saves$", backdrop_file);
        GEnv.Render->Screenshot(IRender::SM_FOR_BACKDROP, backdrop_path);

        g_pGamePersistent->SetLoadingScreenBackdrop(backdrop_texture);
        g_pGamePersistent->SetLoadingScreenMinimal(true);
    }

    // Остановить игровое время на время свопа.
    //
    // Своп идёт полторы-три секунды, и всё это время часы шли. Планировщик
    // потом догонял пропуск одним огромным шагом, монстры успевали подумать
    // раньше, чем пересчитано их положение на ИИ-сетке, и в сетку уходил
    // u32(-1). Пять падений подряд - разные функции, одна причина: дог в
    // CControlPathBuilder, CRestrictedObject::accessible, CControlDirection,
    // CBaseLevelPathManager, CControlPathBuilderBase.
    //
    // Заслоны в этих пяти местах остаются страховкой, но настоящий ответ здесь:
    // обычная загрузка уровня время тоже не пускает, и своп ничем от неё не
    // отличается. bTimer - да, bSound - нет: звук за две секунды тишины никто
    // не поблагодарит, а его пауза тянет за собой отдельную механику эмиттеров.
    const bool pause_time = (g_pGameLevel != nullptr);
    if (pause_time)
        Device.Pause(true, true, false, "renderer_switch");

    // 0. The game-persistent layer (UI, fonts, environment, main menu) owns
    //    every renderer object that lives outside a level. From the main menu
    //    it is the *only* holder, so taking it down the way app shutdown does
    //    and bringing it back after the swap is the whole job.
    //
    //    With a level loaded that is not an option. OnAppEnd() is application
    //    shutdown, not a renderer step: besides the UI it runs
    //    clean_game_globals() and GMLib.Unload(), and the live level holds
    //    references into both. It also deletes GEnv.UI, which the in-game UI
    //    rebuild (CHUDManager::OnUIReset) dereferences - that is exactly how
    //    the forced attempt died, in CUIFocusSystem::UnregisterFocusable on a
    //    null UI core.
    //
    //    So with a level loaded the layer stays, and the reset notifiers at
    //    the end do the re-materialising instead.
    const bool levelLoaded = g_pGameLevel != nullptr;
    const bool cyclePersistent = (g_pGamePersistent != nullptr) && !levelLoaded;
    if (levelLoaded)
        DiagMsg("~ renderer_switch: level is loaded - keeping the game-persistent layer");
    if (cyclePersistent)
    {
        DiagMsg("~ renderer_switch: shutting down the game-persistent layer");
        FlushLog();
        g_pGamePersistent->OnAppEnd();
        gameModule->destroy_persistent(g_pGamePersistent);
        g_pGamePersistent = nullptr;
    }

    // 1. Release every renderer-created object held across engine/game. The
    //    holders live in the game module (CRendererSwitchHolder): object
    //    visuals, particles, the player HUD, the environment. Everything they
    //    hold was minted by the old model pool and resource manager, both of
    //    which die two steps below - that is why the first *completed* swap
    //    died at address 0 on the very next frame.
    FlushLog();
    GEnv.Render->log_device_refs_named("before holders detach");
    RenderReset_DetachAll();
    GEnv.Render->log_device_refs_named("after holders detach");

    // 1b. The renderer's own level state - sectors, portals, static visuals,
    //     HOM, details, level shaders - which the new renderer has never seen.
    //     After the holders, because model_Delete has to reach a live pool.
    if (levelLoaded)
    {
        GEnv.Render->log_device_refs_named("before level_Unload");
        GEnv.Render->level_Unload();
        GEnv.Render->log_device_refs_named("after level_Unload");
        DiagMsg("~ renderer_switch: renderer-side level state unloaded");
        FlushLog();
    }

    // 1c. Renderer-side wrappers that hold a ref_shader of their own: UI
    //     shaders, fonts, wallmark arrays, textured lights. Until this ran, the
    //     old device kept 2462 live references at HW.DestroyDevice() - it was
    //     never destroyed at all, and a second full device next to it made the
    //     driver reset the GPU in the middle of loading the new level.
    GEnv.Render->log_device_refs_named("before renderer_detach");
    GEnv.Render->renderer_detach();
    GEnv.Render->log_device_refs_named("after renderer_detach");
    FlushLog();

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
        renderer_switch_applying = true; // иначе запись заказала бы ещё один своп
        string64 buf;
        xr_sprintf(buf, "renderer %s", target_mode);
        Console->Execute(buf);
        renderer_switch_applying = false;
        renderer_allow_override = prev;
    }

    // 6. Bring the new renderer up (new HW device, shaders, RTs, ImGui).
    FlushLog();
    Device.RendererBringup();
    FlushLog();

    // 6b. Mirror of 1c, and it has to come FIRST: level_Load() drives the
    //     loading screen, the loading screen draws text, and text needs the
    //     font shader that 1c released. Doing this after level_Load faulted in
    //     dxFontRender::OnRender on a null shader. Nothing here depends on
    //     level state - UI shaders, fonts, wallmarks and light accumulators are
    //     all global blenders, available as soon as the device is up.
    GEnv.Render->renderer_attach();
    FlushLog();

    // 6b'. Подложку - заново, ДО загрузки уровня.
    //
    //      level_Load() гоняет экран загрузки со сменой стадий, то есть рисует
    //      кадры, а текстура подложки к этому моменту принадлежала мёртвому
    //      ресурсному менеджеру. Шейдер себя пересобирает сам (dxUIShader -
    //      renderer_rebuildable), но объект текстуры надо завести заново на
    //      новом менеджере, иначе всю загрузку зритель смотрит в чёрное - это и
    //      были те самые «часть времени».
    if (g_pGamePersistent && minimal_loading_screen)
        g_pGamePersistent->SetLoadingScreenBackdrop(backdrop_texture);

    // 6c. Mirror of 1b. The level files stay mounted under $level$ for the whole
    //     session, so re-opening the stream is all it takes.
    if (levelLoaded)
    {
        IReader* levelStream = FS.r_open("$level$", "level");
        R_ASSERT2(levelStream, "renderer_switch: cannot reopen the level file");
        GEnv.Render->level_Load(levelStream);
        FS.r_close(levelStream);
        DiagMsg("~ renderer_switch: renderer-side level state loaded");
        FlushLog();
    }

    // 7. Re-create what the holders released, now against the new renderer and
    //    on top of the level it has just loaded.
    RenderReset_AttachAll();

    // 8. Bring the game-persistent layer back on top of the new renderer.
    if (cyclePersistent && gameModule)
    {
        DiagMsg("~ renderer_switch: restarting the game-persistent layer");
        FlushLog();
        g_pGamePersistent = gameModule->create_persistent();
        R_ASSERT(g_pGamePersistent);
        g_pGamePersistent->OnAppStart();
    }

    // 9. Only now nudge the reset-aware subsystems. Order matters: with a level
    //    loaded CHUDManager::OnUIReset() rebuilds the whole in-game UI, and a
    //    rebuild needs GEnv.UI to exist. Doing this before step 8 worked only
    //    because the main menu has no CHUDManager to notify.
    Device.seqDeviceReset.Process();
    Device.seqUIReset.Process();

    // 10. Загрузить текстуры. Это не прогрев, а обязательный шаг.
    //
    //     Текстура, созданная ресурсным менеджером, поднимается с диска ЛЕНИВО -
    //     на первой привязке (CTexture::apply_load зовёт Load()). Пока её никто
    //     не привязал, surface у неё нулевой, а surface_get() ничего не грузит и
    //     молча отдаёт ноль.
    //
    //     Почти всем текстурам это безразлично: их привязывает шейдер в первом
    //     же кадре. Но есть те, чью поверхность только ЧИТАЮТ и перекладывают в
    //     чужой $user$-объект. Такова `sky_texture_env` - куб окружения: его
    //     поверхность копируется в $user$env_s0/s1, и привязывают уже их. Сам он
    //     не привязывается никогда.
    //
    //     При обычной загрузке уровня всё это грузит DeferredUpload() внутри
    //     PreCache ("Loading textures..."). Своп на загруженном уровне PreCache
    //     не заказывает - и куб окружения оставался пустым НАВСЕГДА. В кадре это
    //     выглядело так: прямое солнце и тени от него идеальны, а всё затенённое
    //     - ровная чернота, потому что затенённые пиксели берут `env_color`,
    //     помноженный на выборку из пустого куба. Замер назвал это одной
    //     строкой: `env cubes: e0=NULL e1=NULL`.
    //
    //     Поэтому загрузку текстур зовём всегда, а прогревом кадров по-прежнему
    //     не пользуемся - он поднимает load_screen_renderer и показывает экран
    //     загрузки поверх картинки всё время прогрева.
    GEnv.Render->ResourcesDeferredUpload();

    if (!levelLoaded)
        Device.PreCache(20, false);

    if (g_pGamePersistent && minimal_loading_screen)
    {
        g_pGamePersistent->SetLoadingScreenBackdrop(nullptr);
        g_pGamePersistent->SetLoadingScreenMinimal(false);
        g_pGamePersistent->ShowLoadingScreen(false);
    }

    if (pause_time)
        Device.Pause(false, true, false, "renderer_switch");

    const size_t mem_after = Memory.mem_usage();
    DiagMsg("~ renderer_switch: heap %u Kb -> %u Kb (%+d Kb)",
        u32(mem_before / 1024), u32(mem_after / 1024),
        int(s64(mem_after) - s64(mem_before)) / 1024);

    Msg("~ renderer_switch: done [%s] in %u ms", target_mode, Device.TimerAsync() - t0);
    xray::crash::SetTag("renderer", target_mode); // net755
    xray::crash::Breadcrumb("renderer", target_mode);
    rdoc::OnRendererSwitched(target_mode); // net332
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

void CEngineAPI::CreateRendererList(const RendererModuleList& modules)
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
                // net782 (A3.3): DG тоже даёт renderer_r4 (конвейер «классика»); собран и старый модуль R4 - режим
                // остаётся за первым в списке (R4), это не ошибка
                Msg("* renderer mode [%s] is provided by an earlier module - skipped", mode);
                continue;
            }
            renderModes[mode] = module;
            VidQualityToken.emplace_back(mode, modeIndex);
        }

        return true;
    };

    // net357: и бесголовому серверу - только первый модуль: проверка железа второго (GL - ещё
    // одно окно SDL и контекст) ему ни к чему.
    // net359 (B2.5): null-рендер (без устройства) - только серверу; клиенту в список режимов не
    // попадает (рисовать ему нечем, а выбор "любого подходящего" мог бы его взять).
    // net366: серверу - по умолчанию, настоящий рендер - по -rgpu (IsNullRenderServer).
    const bool server = GEnv.isDedicatedServer || g_headless;
    RendererModule* null_module = nullptr;
    RendererModule* first_module = nullptr;
    for (RendererModule* module : modules)
    {
        if (!module)
            continue;
        if (module->IsNull())
            null_module = null_module ? null_module : module;
        else
            first_module = first_module ? first_module : module;
    }
    if (IsNullRenderServer(server, Core.Params))
    {
        R_ASSERT2(null_module && loadRenderer(null_module),
            "Server null renderer (xrRender_Null) is not available; use -rgpu for a real renderer");
    }
    else if (server)
    {
        R_ASSERT2(loadRenderer(first_module), "Dedicated server needs xrRender to work");
    }
    else
    {
        for (RendererModule* module : modules)
        {
            if (module && !module->IsNull())
                loadRenderer(module);
        }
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
