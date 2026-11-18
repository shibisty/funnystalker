// Engine.cpp: implementation of the CEngine class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "Engine.h"

#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"

struct SoundProcessor final : public pureFrame
{
    void OnFrame() override
    {
        GEnv.Sound->update(Device.vCameraPosition, Device.vCameraDirection, Device.vCameraTop, Device.vCameraRight);
    }
} g_sound_processor;

struct SoundRenderer final : public pureFrame
{
    void OnFrame() override
    {
        GEnv.Sound->render();
    }
} g_sound_renderer;

CEngine Engine;

CEngine::CEngine() {}
CEngine::~CEngine() {}

extern xr_vector<xr_token> VidQualityToken;

void CheckAndSetupRenderer()
{
    // net142: без показа рендер нужен только как загрузчик визуалов и
    // скелетов - берём самый дешёвый, как и dedicated.
    // net357: R1 в дереве нет - "renderer_r1" не находился, и SelectRenderer брал первый режим
    // по адресу строки (сейчас renderer_r2 модуля R4). Теперь явно - первый режим первого
    // модуля (CreateRendererList на сервере опрашивает только его). net359: с -rnull это
    // единственный опрошенный модуль - null-рендер (renderer_null). net366: так по умолчанию,
    // первый настоящий модуль - по -rgpu.
    if (GEnv.isDedicatedServer || g_headless)
    {
        if (!VidQualityToken.empty() && VidQualityToken.front().name)
        {
            string64 buf;
            xr_sprintf(buf, "renderer %s", VidQualityToken.front().name);
            Console->Execute(buf);
        }
        return;
    }

    if (strstr(Core.Params, "-rgl"))
        Console->Execute("renderer renderer_rgl");
    else if (strstr(Core.Params, "-rdg")) // net418 (B4): новый рендер DG
        Console->Execute("renderer renderer_dg");
    else if (strstr(Core.Params, "-rng")) // net1372 (NG0): рендер нового поколения
        Console->Execute("renderer renderer_ng");
    else if (strstr(Core.Params, "-r4"))
        Console->Execute("renderer renderer_r4");
    else if (strstr(Core.Params, "-r3"))
        Console->Execute("renderer renderer_r3");
    else if (strstr(Core.Params, "-r2.5"))
        Console->Execute("renderer renderer_r2.5");
    else if (strstr(Core.Params, "-r2a"))
        Console->Execute("renderer renderer_r2a");
    else if (strstr(Core.Params, "-r2"))
        Console->Execute("renderer renderer_r2");
    else if (strstr(Core.Params, "-r1"))
        Console->Execute("renderer renderer_r1");
    else
    {
        CCC_LoadCFG_custom cmd("renderer ");
        cmd.Execute(Console->ConfigFile);
        renderer_allow_override = true;
    }
}

extern void msCreate(pcstr name);

void CEngine::Initialize(GameModule* game, const RendererModuleList& modules)
{
    ZoneScoped;
#ifdef DEBUG
    msCreate("game");
#endif

    eQuit = Event.Handler_Attach("KERNEL:quit", this);

    Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 1000);

    Device.seqFrame.Add(&g_sound_processor, REG_PRIORITY_NORMAL - 1000); // Place it after Level update
    Device.seqFrameMT.Add(&g_sound_renderer);

    External.CreateRendererList(modules);
    CheckAndSetupRenderer();

    External.Initialize(game);
    Sheduler.Initialize();
}

void CEngine::Destroy()
{
    ZoneScoped;

    Sheduler.Destroy();
    External.Destroy();
    Event._destroy();

    Event.Handler_Detach(eQuit, this);

    Device.seqFrameMT.Remove(&g_sound_processor);
    Device.seqFrame.Remove(&g_sound_processor);
    Device.seqFrame.Remove(this);
}

void CEngine::OnEvent(EVENT E, u64 P1, u64 P2)
{
    if (E == eQuit)
    {
        if (pInput != nullptr)
            pInput->GrabInput(false);

        SDL_Event quit = { SDL_QUIT };
        SDL_PushEvent(&quit);
    }
}

void CEngine::OnFrame()
{
    Event.OnFrame();
}

// net1175 (F3b): сцена звука по умолчанию - у движка (ref_sound::play обращается напрямую),
// задаёт модуль звука через ISoundManager::set_default_scene.
ISoundScene* DefaultSoundScene{};
