#pragma once
#ifndef xr_device
#define xr_device

// Note:
// ZNear - always 0.0f
// ZFar  - always 1.0f

#include "pure.h"

#include "Core/xrCore/FTimer.h"
#include "Engine/xrEngine/api/render/RenderHost.h" // IRenderHost, RenderView, RenderFrame
#include "Stats.h"
#include "Core/xrCore/common/xr_list.h"
#include "Core/xrCore/Threading/Event.hpp"
#include "Core/xrCore/Threading/Jobs.hpp"
#include "Core/xrCore/fastdelegate.h"
#include "Core/xrCore/ModuleLookup.hpp"

#define DEVICE_RESET_PRECACHE_FRAME_COUNT 10

#include "editor_base.h"
#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Render.h"

#include "Engine/xrEngine/script/ScriptExporter.hpp"

#include <SDL.h>

// refs
class Task;

#include "Engine/xrEngine/api/render/RenderConfig.h" // VIEWPORT_NEAR, HUD_VIEWPORT_NEAR, R__NUM_*

class ENGINE_API CRenderDevice
    : public IWindowHandler
    , public IRenderHost   // the renderer's contract with its host
    , public RenderView    // camera/projection: same member names as before
    , public RenderFrame   // frame flow/timing/resolution: same member names
{
public:
    // Main objects used for creating and rendering the 3D scene
    // Real application window resolution
    SDL_Rect m_rcWindowBounds{};

    // Real game window resolution
    SDL_Rect m_rcWindowClient{};

private:
    u32 Timer_MM_Delta{};
    CTimer_paused Timer;
    CTimer_paused TimerGlobal;
    CTimer TimerMM;

    void SetupStates();

public:
    // Main window
    SDL_Window* m_sdlWnd{};

    // Embedding: when set before Initialize(), the engine adopts this native
    // window (HWND on Windows) via SDL_CreateWindowFrom instead of creating
    // its own top-level window. Set it from the host (Qt/PyQt) with
    // SetHostWindowHandle() before CApplication is constructed.
    void* m_hostWindowHandle{};

    void SetHostWindowHandle(void* handle) { m_hostWindowHandle = handle; }
    bool IsEmbedded() const { return m_hostWindowHandle != nullptr; }

    // dwFrame/dwPrecache*, dwWidth/dwHeight, fWidth_2/fHeight_2, b_is_* now
    // live in the RenderFrame base (Include/xrRender/RenderHost.h).

    bool m_bNearer{};

public:
    void SetNearer(bool enabled) override
    {
        if (enabled && !m_bNearer)
        {
            m_bNearer = true;
            mProject._43 -= EPS_L;
        }
        else if (!enabled && m_bNearer)
        {
            m_bNearer = false;
            mProject._43 += EPS_L;
        }
        GEnv.Render->SetCacheXform(mView, mProject);
        // R_ASSERT(0);
        // TODO: re-implement set projection
        // RCache.set_xform_project (mProject);
    }

public:
    // Registrators
    MessageRegistry<pureRender> seqRender;
    MessageRegistry<pureAppActivate> seqAppActivate;
    MessageRegistry<pureAppDeactivate> seqAppDeactivate;
    MessageRegistry<pureAppEnd> seqAppEnd;
    MessageRegistry<pureFrame> seqFrame;
    MessageRegistry<pureFrame> seqFrameMT;
    MessageRegistry<pureDeviceReset> seqDeviceReset;
    MessageRegistry<pureUIReset> seqUIReset;
    xr_vector<fastdelegate::FastDelegate0<>> seqParallel;

private:
    RenderDeviceStatistics stats; // type defined in Include/xrRender/RenderHost.h
    CStats* Statistic{};

    // The shape of one frame: which stages exist, what they depend on, and
    // which of them are only allowed to run on this thread. Built once, run
    // every frame. See xrCore/Threading/Jobs.hpp.
    xrJobs::Graph m_frame_graph;
    void BuildFrameGraph();

    static void StageParallelSequence(void* self);
    static void StageRender(void* self);
    // net401 (T1): FrameMove - стадиями графа на главном потоке
    static void StageFrameBegin(void* self);
    static void StageSeqEarly(void* self);
    static void StageGame(void* self);
    static void StageSound(void* self);
    static void StagePhysics(void* self);
    static void StageMoveLate(void* self);
    static void StagePoses(void* self); // net406 (T3)
    static void StageParticles(void* self); // net408 (F1 = T3b)
    void ProcessSeqFrameRange(int prio_min, int prio_max);
    u64 m_move_end_us{}; // конец логики кадра (TimerMM, мкс) - для переписи move / graph
    // net428 (RT3): кадр-повтор - время стоит, логика (seqFrame, позы, частицы, параллельные) не идёт, рендер -
    // тот же мир ещё раз. Заказ - HoldNextFrame() (консоль frame_hold, r__step_pair)
    bool m_hold_request{};
    bool m_frame_held{};

public:
    // One entry per stage of the last frame. Written by whichever thread ran
    // the stage and read by the stats overlay: a torn float is the worst that
    // can happen, and this is diagnostics, not accounting.
    struct JobStageTime
    {
        pcstr name{};
        float ms{};
        bool main_thread{};
    };
    // Returns the table and its length; the order matches the compiled schedule.
    const JobStageTime* JobStageTimes(size_t& count) const;

private:

public:
    // Per-frame statistics collector (text lines for external consumers such
    // as the SDK host; the rs_stats overlay draws the same lines).
    CStats* Statistics() { return Statistic; }

    // Timing (fTime*/dwTime*) and camera/projection (vCamera*, m*, fFOV,
    // fASPECT) now live in the RenderFrame / RenderView bases.

    bool m_allowWindowDrag{}; // For windowed mode
    bool IsAnselActive{};

    CRenderDevice()
    {
        Timer.Start();
        GEnv.RenderHost = this; // the renderer reaches the engine only through this
    }

    // -- IRenderHost -------------------------------------------------------
    RenderView& View() override { return *this; }
    RenderFrame& Frame() override { return *this; }
    bool IsReady() const override { return b_is_Ready; }
    SDL_Window* Window() const override { return m_sdlWnd; }
    const RenderDeviceStatistics& GetStats() const override { return stats; }
    void SetPresentationFinished(void* waitable) override { PresentationFinished = (Event)waitable; }
    MessageRegistry<pureRender>& SeqRender() override { return seqRender; }
    MessageRegistry<pureFrame>& SeqFrame() override { return seqFrame; }
    MessageRegistry<pureAppActivate>& SeqAppActivate() override { return seqAppActivate; }
    MessageRegistry<pureAppDeactivate>& SeqAppDeactivate() override { return seqAppDeactivate; }
    MessageRegistry<pureDeviceReset>& SeqDeviceReset() override { return seqDeviceReset; }
    MessageRegistry<pureUIReset>& SeqUIReset() override { return seqUIReset; }
    // game/level queries - Device_renderhost.cpp
    bool HasLevel() const override;
    float VisDistance() const override;
    bool HUDLeftHanded() const override;
    IGameFont* CreateFont(pcstr section) override;
    void DestroyFont(IGameFont*& font) override;
    IEnvironmentState& Environment() override;
    ISpatial_DB& SpatialSpace() override;
    ShadersExternalData& ShaderConstants() override;
    bool OnRenderPPUI_query() override;
    void OnRenderPPUI_main() override;
    void OnRenderPPUI_PP() override;
    void GetCurrentDof(Fvector3& dof) override;
    void SetBaseDof(const Fvector3& dof) override;
    bool MainMenuActiveOrLevelNotExist() override;
    bool MainMenuCanSkipSceneRendering() override;
    void OnSectorChanged(IRender_Sector::sector_id_t sector) override;
    pcstr GameType() const override;
    void LoadBegin() override;
    void LoadEnd() override;
    void LoadTitle(pcstr title) override;
    CObjectSpace& ObjectSpace() override;
    IHUDRenderable* HUD() override;
    shared_str LevelName() override;
    IRenderable* ViewEntityRenderable() override;
    ISpatial* ViewEntitySpatial() override;
    const IObjectPhysicsCollision* PhysicsCollision(IGameObject* obj) override;
    void BindConsoleVars(const RenderCVar* vars, size_t count) override;
    void ConsoleExecute(pcstr cmd) override;
    const Flags32& DeviceFlags() override;
    const DeviceMode& DeviceModeInfo() override;
    bool IsRendering() override;
    bool DebugEnabled() override;
    float HUDFov() override;
    const Fvector2& FontScale() override;
    pcstr PlayerHudSection() override;
    int TextureLOD() override;
    bool IsShadowOfChernobylMode() override;
    bool IsClearSkyMode() override;
    bool IsEnoughAddressSpaceAvailable() override;
    pcstr ActionBinding(u32 actionId) override;
    RenderWind WorldWind() override; // net375
    float WorldOutdoorAtEye() override; // net521
    u32 GrassBenders(const Fvector& eye, float range, Fvector4* out, u32 max) override; // net375

    void Pause(bool bOn, bool bTimer, bool bSound, pcstr reason);
    bool Paused();

public:
    // Scene control
    void ProcessFrame();

    // Отменить прогрев: снести свет прогрева, пока живо дерево, в котором он
    // сидит. Зовётся при загрузке уровня поверх недоигранного прогрева.
    void PreCacheAbort();
    void PreCache(u32 amount, bool wait_user_input);

    bool BeforeFrame();
    void FrameMoveBegin(); // net401: было FrameMove - теперь начало и конец, между ними стадии seqFrame
    // net428: следующий кадр - повтор (см. m_frame_held); true - этот кадр как раз такой
    void HoldNextFrame() { m_hold_request = true; }
    [[nodiscard]] bool FrameHeld() const { return m_frame_held; }
    void FrameMoveEnd();

    void OnCameraUpdated();
    void DoRender();
    bool RenderBegin() override;
    void Clear() override;
    void RenderEnd() override;

    void overdrawBegin();
    void overdrawEnd();

    // Mode control
    IC CTimer_paused* GetTimerGlobal() { return &TimerGlobal; }
    u32 TimerAsync() { return TimerGlobal.GetElapsed_ms(); }
    u32 TimerAsync_MMT() { return TimerMM.GetElapsed_ms() + Timer_MM_Delta; }

public:
    // Creation & Destroying
    void Create();
    void Destroy();

    void Reset(bool precache = true);

    // Renderer hot-swap: renderer-scoped teardown / bringup. Unlike
    // Destroy()/Create() these keep the SDL window and every seq* registration
    // intact -- they only drop and re-create the renderer's device, GPU
    // resources and ImGui backend. Driven by CEngineAPI::SwitchRenderer.
    void RendererDrop();
    void RendererBringup();

    void Run();
    void Shutdown();

    void ProcessEvent(const SDL_Event& event);
    void OnWindowActivate(SDL_Window* window, bool activated);

    void UpdateWindowProps();
    void UpdateWindowRects();
    void SelectResolution(bool windowed);

    void Initialize();

    void InitializeImGui();
    void DestroyImGui();
    // Attach our SDL window to ImGui's main viewport. Called at start-up and
    // again after a renderer swap: the render backend's Shutdown() runs
    // ImGui::DestroyPlatformWindows(), which clears the main viewport too.
    void ImGuiRegisterMainViewport();

    void FillVideoModes();
    void CleanupVideoModes();

    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

    void SetWindowDraggable(bool draggable);
    bool IsWindowDraggable() const { return m_allowWindowDrag; }

    void* GetApplicationWindowHandle() const override;
    SDL_Window* GetApplicationWindow() override;
    void OnErrorDialog(bool beforeDialog) override;
    void OnFatalError() override;

    void time_factor(const float time_factor);

    IC float time_factor() const
    {
        VERIFY(Timer.time_factor() == TimerGlobal.time_factor());
        return (Timer.time_factor());
    }

public:
    // Multi-threading
    Event PresentationFinished = nullptr;

    static constexpr u32 MaximalWaitTime = 16; // ms

    // Usable only when called from thread, that initialized SDL
    // Calls SDL_PumpEvents() at least twice.
    static void WaitEvent(Event& event)
    {
        // Once at the beginning:
        SDL_PumpEvents();

        while (!event.Wait(MaximalWaitTime))
            SDL_PumpEvents();

        // And once in the end:
        SDL_PumpEvents();
    }

    void AddSeqFrame(pureFrame* f, bool mt);
    void RemoveSeqFrame(pureFrame* f);

    ICF void remove_from_seq_parallel(const fastdelegate::FastDelegate0<>& delegate)
    {
        xr_vector<fastdelegate::FastDelegate0<>>::iterator I =
            std::find(seqParallel.begin(), seqParallel.end(), delegate);
        if (I != seqParallel.end())
            seqParallel.erase(I);
    }

private:
    void CalcFrameStats();

public:
    [[nodiscard]]
    auto& editor() { return m_editor; }

    [[nodiscard]]
    auto editor_mode() const { return m_editor.is_shown(); }

    [[nodiscard]]
    auto GetImGuiContext() const { return m_imgui_context; }

public:
    struct ImGuiViewportData
    {
        SDL_Window* Window;
        bool        WindowOwned;

        ImGuiViewportData(SDL_Window* window) : Window(window), WindowOwned(false) {}

        ImGuiViewportData(ImVec2 pos, ImVec2 size, Uint32 flags)
        {
            Window = SDL_CreateWindow("ImGui Viewport (no title yet)",
                (int)pos.x, (int)pos.y, (int)size.x, (int)size.y, flags);
            WindowOwned = true;
        }

        ~ImGuiViewportData()
        {
            if (Window && WindowOwned)
            {
                SDL_DestroyWindow(Window);
            }
        }
    };

private:
    xray::editor::ide m_editor;

    ImGuiContext* m_imgui_context{};
    IImGuiRender* m_imgui_render{};

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();

public:
    // Сколько кадров реально дошло до Present и сколько пропущено (устройство
    // не готово). Диагностика SDK: «объект двигается, а картинка стоит» - это
    // либо кадры без рендера, либо кадры, которых нет.
    //
    // В КОНЦЕ класса намеренно. Device живёт в xrEngine.dll, а читают его все
    // модули, и поле, вставленное в середину, сдвигает всё, что после него:
    // не пересобранный xrRender_R4 читал dwWidth по старому смещению и падал
    // на R_ASSERT(w && h) в _CreateRT. Новые поля - только сюда, и всё равно
    // после правки этого файла пересобирать все модули.
    u32 dwRenderedFrames{};
    u32 dwSkippedFrames{};
};

extern ENGINE_API CRenderDevice Device;

extern ENGINE_API bool g_bBenchmark;

// net142: безголовый процесс - ключ "-headless". Это НЕ isDedicatedServer:
// тот в xrGame выключает мозги (ai_location, память актёра, биндеры
// скриптов, CAI_Space, скрипты уровня и игры - см. GameObject.cpp:78,
// ai_space.cpp:44, Level_load.cpp:163), потому что рассчитан на MP. Нам
// нужно обратное: полный одиночный сервер с A-Life и ИИ, у которого просто
// нет показа - кадр не рисуется, окно не показывается, консоль текстовая.
// Звук и ввод гасятся штатными "-nosound" и "-i". xrGame ключ не видит: для
// него это обычный listen-хост.
extern ENGINE_API bool g_headless;
extern ENGINE_API bool g_hidden_window; // net1173
// net194 (R6): перепись кадра ("~ diag.frame: ..." раз в секунду). Включает
// xrGame по ключу -mp_diag frame (mp/diag/diag.h); по умолчанию выключена.
extern ENGINE_API bool g_frame_census;
extern ENGINE_API int psSdkTrace;
// Диагностическая строка SDK в лог - только под sdk_trace.
#define SdkTrace(...) do { if (psSdkTrace) Msg(__VA_ARGS__); } while (0)

typedef fastdelegate::FastDelegate0<bool> LOADING_EVENT;
extern ENGINE_API xr_list<LOADING_EVENT> g_loading_events;

class ENGINE_API CLoadScreenRenderer : public pureFrame, public pureRender
{
public:
    void OnFrame() override;
    void OnRender() override;

    void Start(bool b_user_input);
    void Stop();

    bool IsActive() const { return m_registered; }
    bool NeedsUserInput() const { return m_need_user_input; }

private:
    bool m_registered{};
    bool m_need_user_input{};
};
extern ENGINE_API CLoadScreenRenderer load_screen_renderer;

class CDeviceResetNotifier : public pureDeviceReset
{
public:
    CDeviceResetNotifier(const int prio = REG_PRIORITY_NORMAL) { Device.seqDeviceReset.Add(this, prio); }
    virtual ~CDeviceResetNotifier() { Device.seqDeviceReset.Remove(this); }
};

class CUIResetNotifier : public pureUIReset
{
public:
    CUIResetNotifier(const int uiResetPrio = REG_PRIORITY_NORMAL)
    {
        Device.seqUIReset.Add(this, uiResetPrio);
    }

    virtual ~CUIResetNotifier()
    {
        Device.seqUIReset.Remove(this);
    }
};

#endif
