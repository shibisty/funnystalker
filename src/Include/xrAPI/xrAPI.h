#pragma once

// net773 (A2, doc/architecture_plan.md): GEnv живёт в xrCore - отдельный проект и DLL xrAPI упразднены
// (xrCore, xrCDB, xrSound и др. ниже xrEngine им пользуются, поэтому не в xrEngine, а в самом нижнем модуле).
#ifdef XRAY_STATIC_BUILD
#   define XRAPI_API
#else
#   ifdef XRCORE_EXPORTS
#      define XRAPI_API XR_EXPORT
#   else
#      define XRAPI_API XR_IMPORT
#   endif
#endif

class IRender;
class IRenderFactory;
class IDebugRender;
class CDUInterface;
struct xr_token;
class IUIRender;
class CGameMtlLibrary;
class CRender;
class CScriptEngine;
class AISpaceBase;
class ISoundManager;
class UICore;
class IRenderHost;

class XRAPI_API EngineGlobalEnvironment
{
public:
    IRender* Render;
    IDebugRender* DRender;
    CDUInterface* DU;
    IUIRender* UIRender;
    IRenderFactory* RenderFactory;
    CScriptEngine* ScriptEngine;
    AISpaceBase* AISpace;
    ISoundManager* Sound;
    UICore* UI;

    bool isDedicatedServer;

    // Installed by the engine (CRenderDevice); read by the renderer via RHost().
    IRenderHost* RenderHost;
};

extern XRAPI_API EngineGlobalEnvironment GEnv;
