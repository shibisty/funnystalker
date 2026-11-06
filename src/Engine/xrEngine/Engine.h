#pragma once

#include "engine_api.h" // net1167: ENGINE_API
#include "pure.h"
#include "EngineAPI.h"
#include "EventAPI.h"
#include "xrSheduler.h"
#include "Engine/xrEngine/api/sound/Sound.h"

#include "Engine/xrEngine/api/render/Render.h" // R__NUM_* render configuration, IRender

class ENGINE_API CEngine final : public pureFrame, public IEventReceiver
{
    EVENT eQuit;

public:
    // DLL api stuff
    CEngineAPI External;
    CEventAPI Event;
    CSheduler Sheduler;
    ISoundModule* Sound{}; // net1175 (F3b): модуль звука приложения (xrSound_Module()), движок его не линкует

    void Initialize(GameModule* game, const RendererModuleList& modules);
    void Destroy();

    void OnEvent(EVENT E, u64 P1, u64 P2) override;
    void OnFrame() override;

    CEngine();
    ~CEngine();
};

ENGINE_API extern CEngine Engine;
