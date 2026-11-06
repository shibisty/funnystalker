// RenderHost.h: the renderer's view of its host (the engine).
//
// Contract only (architecture step 2b.1). The renderer must not include
// xrEngine headers or import xrEngine symbols; everything it needs from the
// engine per frame comes through IRenderHost, reached as RHost().
//
// RenderView / RenderFrame mirror the historical CRenderDevice members 1:1 by
// name: CRenderDevice inherits both, so engine code keeps using Device.mView
// etc. unchanged, while the renderer reads the same live data through
// RHost().View() / RHost().Frame(). No copies, identical semantics - the
// snapshot/copy step that enables a separate render thread comes later.
#pragma once

#include "Core/xrCore/FTimer.h"                 // CStatTimer
#include "Engine/xrEngine/api/engine/pure.h"         // MessageRegistry, pure* messages
#include "Core/xrCore/xrAPI.h"           // GEnv
#include "Core/xrCore/cdb/ISpatial.h"                // ISpatial_DB, IRender_Sector::sector_id_t
#include "Engine/xrEngine/api/render/EnvironmentState.h" // IEnvironmentState
#include "Engine/xrEngine/api/engine/ShadersExternalData.h" // ShaderConstants() (plain data)
#include "Engine/xrEngine/api/engine/HUDRender.h"           // IHUDRenderable
#include "Engine/xrEngine/api/engine/IGameFont.hpp"          // IGameFont (CreateFont)
#include "Engine/xrEngine/api/render/RenderConsole.h"       // RenderCVar (BindConsoleVars)
#include "Engine/xrEngine/api/engine/DeviceFlags.h"          // DeviceMode, rs* flags

struct SDL_Window;

// Engine types handed through the host. They are the engine's concrete classes
// for now (step 2b.2 removes the g_pGamePersistent/g_pGameLevel globals from
// the renderer); step 2b.3 replaces each with an interface so the includes go
// away too. Forward declarations only - the contract names them, never
// defines them.
class CObjectSpace;
class IGameObject;
class IRenderable;
class IObjectPhysicsCollision;

// Camera & projection state for the frame being built.
struct RenderView
{
    Fvector vCameraPosition{};
    Fvector vCameraDirection{};
    Fvector vCameraTop{};
    Fvector vCameraRight{};

    Fmatrix mView{};
    Fmatrix mInvView{};
    Fmatrix mProject{};
    Fmatrix mFullTransform{};
    Fmatrix mInvFullTransform{};

    // Copies of corresponding members. Used for synchronization.
    Fvector vCameraPositionSaved{};
    Fvector vCameraDirectionSaved{};
    Fvector vCameraTopSaved{};
    Fvector vCameraRightSaved{};

    Fmatrix mViewSaved{};
    Fmatrix mProjectSaved{};
    Fmatrix mFullTransformSaved{};

    float fFOV{};
    float fASPECT{};
};

// Frame flow, timing and target resolution.
struct RenderFrame
{
    // Engine flow-control
    u32 dwFrame{};
    u32 dwPrecacheFrame{};
    u32 dwPrecacheTotal{};

    // Rendering resolution
    u32 dwWidth{};
    u32 dwHeight{};
    float fWidth_2{};
    float fHeight_2{};

    bool b_is_Ready{};
    bool b_is_Active{};
    bool b_is_InFocus{};

    float fTimeDelta{};
    float fTimeDeltaReal{};
    float fTimeGlobal{};
    u32 dwTimeDelta{};
    u32 dwTimeGlobal{};
    u32 dwTimeContinual{};
};

struct RenderDeviceStatistics
{
    CStatTimer RenderTotal; // pureRender
    CStatTimer EngineTotal; // pureFrame
    float fFPS, fRFPS, fTPS; // FPS, RenderFPS, TPS

    RenderDeviceStatistics()
    {
        fFPS = 30.f;
        fRFPS = 30.f;
        fTPS = 0;
    }
};

// net375 (W3): ветер мира (xrEngine/world) для картинки - трава и листва. Тот же ветер, что
// толкает лёгкие тела (net373) и слышит звук; у сервера и клиента одинаковый.
struct RenderWind
{
    Fvector dir{ 0.f, 0.f, 1.f }; // куда дует, горизонтально, единичный
    float speed{};                // м/с, с порывом
    float mean{};                 // м/с, без порыва
    bool valid{};                 // уровень есть, мир посчитан

    // net376: частота качания травы и листвы от силы ветра: 2 м/с - x0.84, 10 - x1.8, 20 - x3 (предел)
    [[nodiscard]] float tempo() const { return std::clamp(0.6f + 0.12f * speed, 0.6f, 3.f); }
    // net376: размах листвы - как сила ветра на крону, ~ скорость²: 2 м/с - x0.78, 5 - x1.65,
    // 10 - x3.9, 20 - x11.4 (предел 12)
    [[nodiscard]] float sway() const { return std::min(0.4f + 0.15f * speed + 0.02f * speed * speed, 12.f); }
};

class XR_NOVTABLE IRenderHost
{
public:
    virtual ~IRenderHost() = default;

    virtual RenderView& View() = 0;
    virtual RenderFrame& Frame() = 0;
    virtual bool IsReady() const = 0;
    virtual SDL_Window* Window() const = 0;
    virtual const RenderDeviceStatistics& GetStats() const = 0;

    // Frame operations owned by the host.
    virtual void SetNearer(bool enabled) = 0;
    virtual bool RenderBegin() = 0;
    virtual void RenderEnd() = 0;
    virtual void Clear() = 0;
    virtual void SetPresentationFinished(void* waitable) = 0;

    // Host-side message registries the renderer subscribes to.
    virtual MessageRegistry<pureRender>& SeqRender() = 0;
    virtual MessageRegistry<pureFrame>& SeqFrame() = 0;
    virtual MessageRegistry<pureAppActivate>& SeqAppActivate() = 0;
    virtual MessageRegistry<pureAppDeactivate>& SeqAppDeactivate() = 0;
    virtual MessageRegistry<pureDeviceReset>& SeqDeviceReset() = 0;
    virtual MessageRegistry<pureUIReset>& SeqUIReset() = 0;

    // -- Game & level queries (were g_pGamePersistent / g_pGameLevel) --------
    // The host is null-safe: with no persistent game or no level loaded the
    // queries answer false / nullptr / no-op, so callers need no guards.
    virtual bool HasLevel() const = 0;
    virtual float VisDistance() const = 0;   // psVisDistance
    virtual bool HUDLeftHanded() const = 0;  // psHUD_Flags & HUD_LEFT_HANDED
    virtual IGameFont* CreateFont(pcstr section) = 0; // engine-owned font object
    virtual void DestroyFont(IGameFont*& font) = 0;
    virtual IEnvironmentState& Environment() = 0;
    virtual ISpatial_DB& SpatialSpace() = 0;
    virtual ShadersExternalData& ShaderConstants() = 0;
    virtual bool OnRenderPPUI_query() = 0;
    virtual void OnRenderPPUI_main() = 0;
    virtual void OnRenderPPUI_PP() = 0;
    virtual void GetCurrentDof(Fvector3& dof) = 0;
    virtual void SetBaseDof(const Fvector3& dof) = 0;
    virtual bool MainMenuActiveOrLevelNotExist() = 0;
    virtual bool MainMenuCanSkipSceneRendering() = 0;
    virtual void OnSectorChanged(IRender_Sector::sector_id_t sector) = 0;
    virtual pcstr GameType() const = 0;
    virtual void LoadBegin() = 0;
    virtual void LoadEnd() = 0;
    virtual void LoadTitle(pcstr title) = 0;
    virtual CObjectSpace& ObjectSpace() = 0;   // valid only while HasLevel()
    virtual IHUDRenderable* HUD() = 0;
    virtual shared_str LevelName() = 0;
    // Current view entity (actor / camera owner) seen through its contracts.
    virtual IRenderable* ViewEntityRenderable() = 0;
    virtual ISpatial* ViewEntitySpatial() = 0;
    // Physics collision of a game object (3D fluid obstacles); nullptr if none.
    virtual const IObjectPhysicsCollision* PhysicsCollision(IGameObject* obj) = 0;
    // Console: the renderer publishes a variable table, the engine binds it.
    // Re-binding a name replaces the previous binding (renderer hot-swap).
    virtual void BindConsoleVars(const RenderCVar* vars, size_t count) = 0;
    virtual void ConsoleExecute(pcstr cmd) = 0;
    // Engine-owned settings / state the renderer reads (were globals).
    virtual const Flags32& DeviceFlags() = 0;     // rs* flags
    virtual const DeviceMode& DeviceModeInfo() = 0;
    virtual bool IsRendering() = 0;               // inside Device frame render
    virtual bool DebugEnabled() = 0;              // engine bDebug (always false in release)
    virtual float HUDFov() = 0;
    virtual const Fvector2& FontScale() = 0;
    virtual pcstr PlayerHudSection() = 0;         // diagnostics only
    virtual int TextureLOD() = 0;
    virtual bool IsShadowOfChernobylMode() = 0;
    virtual bool IsClearSkyMode() = 0;
    virtual bool IsEnoughAddressSpaceAvailable() = 0;
    // Key binding text of a game action id (font escape GAME_ACTION_MARK); "" if none.
    virtual pcstr ActionBinding(u32 actionId) = 0;
    // net375 (W3): ветер мира; нет уровня - valid = false.
    virtual RenderWind WorldWind() = 0;
    // net375: кто приминает траву (живые актёр, НПС, мутанты) - ближайшие к eye в пределах range:
    // xyz - ноги, w - радиус. Возвращает число записанных (не больше max).
    virtual u32 GrassBenders(const Fvector& eye, float range, Fvector4* out, u32 max) = 0;
    // net521: доля «снаружи» у камеры, 0..1 (проба мира net371; сглажено по времени), нет уровня - 1.
    // Только основной поток
    virtual float WorldOutdoorAtEye() = 0;
};

// The host is installed by the engine into GEnv before any renderer module is
// set up; the renderer never owns or creates it.
inline IRenderHost& RHost() { return *GEnv.RenderHost; }
