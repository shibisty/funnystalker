// EngineAPI.h: interface for the CEngineAPI class.
//
//****************************************************************************
// Support for extension DLLs
//****************************************************************************
#pragma once

#include <array>

#include "Core/xrCore/clsid.h"
#include "Engine/xrEngine/Engine.h"

// The module contracts (IFactoryObject, GameModule, RendererModule) live in
// Include/xrEngine/EngineModules.h so modules can implement them without
// depending on xrEngine. This header keeps the engine-side implementation.
#include "Engine/xrEngine/api/engine/EngineModules.h"

class ENGINE_API XR_NOVTABLE FactoryObjectBase : public virtual IFactoryObject
{
public:
    CLASS_ID CLS_ID;

    FactoryObjectBase(void* params) { CLS_ID = 0; }
    FactoryObjectBase() { CLS_ID = 0; }
    virtual CLASS_ID& GetClassId() override { return CLS_ID; }
    virtual IFactoryObject* _construct() override { return IFactoryObject::_construct(); }
};

// net366 (B2.5, итог): сервер (-headless/-dedicated) по умолчанию на null-рендере - без устройства и
// окна; настоящий рендер (первый модуль, как до net359) - по ключу -rgpu, для сравнения. -rnull
// больше не нужен, но принимается (ничего не меняет). Решение одно на SDL_Init (драйвер видео) и
// CreateRendererList (какой модуль опрашивать) - поэтому здесь.
inline bool IsNullRenderServer(bool server, pcstr params)
{
    return server && !strstr(params, "-rgpu");
}

class ENGINE_API CEngineAPI
{
    xr_map<cpcstr, RendererModule*> renderModes;

    GameModule* gameModule{};
    RendererModule* selectedRenderer{};

    void SelectRenderer();

public:
    Factory_Create*  pCreate;
    Factory_Destroy* pDestroy;

public:
    CEngineAPI();
    ~CEngineAPI();

    // Call it in the main thread
    void CreateRendererList(const RendererModuleList& modules);
    void Initialize(GameModule* game);
    void Destroy();

    // Runtime renderer switching. SwitchRenderer performs the full teardown/
    // bringup transaction and MUST run on the main thread between frames; use
    // RequestRendererSwitch to latch it and let the frame loop apply it.
    void SwitchRenderer(pcstr mode);
    void RequestRendererSwitch(pcstr mode);
    bool HasPendingRendererSwitch() const { return m_hasPendingRenderer; }
    void ApplyPendingRendererSwitch();

private:
    // Placed last so adding them does not shift the offsets of pCreate/pDestroy
    // or any other member the game module accesses across the DLL boundary.
    string64 m_pendingRendererMode{};
    bool m_hasPendingRenderer{ false };
};

ENGINE_API bool is_enough_address_space_available();

#define NEW_INSTANCE(a) Engine.External.pCreate(a)
#define DEL_INSTANCE(a)\
    {\
        Engine.External.pDestroy(a);\
        a = NULL;\
    }
