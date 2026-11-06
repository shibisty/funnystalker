#include "stdafx.h"
#include "IUserInterface.h" // net965 (U2), net990
#include "Core/xrCore/frame_census.h" // net224
#include "RenderDocCapture.h" // net332

#include "Render.h"

#include "Core/xrCore/FS_impl.h"
#include "Core/xrCore/Threading/TaskManager.hpp"
#include "Core/xrCore/Threading/Guards.h" // net770 (E5)

#include "XR_IOConsole.h"
#include "xr_input.h"

#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "Core/xrCore/resources/Resources.h" // net912: конец старта - первый кадр

#include "Engine/xrEngine/script/script_space.hpp"

#include <SDL.h>

ENGINE_API CRenderDevice Device;
ENGINE_API CLoadScreenRenderer load_screen_renderer;

ENGINE_API bool g_bRendering = false;

// net762: кто последним открыл и закрыл кадр рендера (RenderBegin / RenderEnd) - поток и его стадия из реестра
// потоков. VERIFY(g_bRendering) в UI (Debug, 11.10: клиент, экран загрузки из seq_early) - с этим описанием
// видно, не закрыл ли кадр другой поток посреди рисования.
namespace
{
struct RenderMark
{
    std::atomic<unsigned> thread{ 0 };
    std::atomic<const char*> work{ nullptr };
    std::atomic<u32> frame{ 0 };
    void set() noexcept
    {
#if defined(XR_PLATFORM_WINDOWS)
        thread.store(GetCurrentThreadId(), std::memory_order_relaxed);
#endif
        work.store(Threading::CurrentWork(), std::memory_order_relaxed);
        frame.store(Device.dwFrame, std::memory_order_relaxed);
    }
};
RenderMark s_render_begin, s_render_end;
} // namespace

ENGINE_API pcstr DescribeRenderingState()
{
    static thread_local string512 text;
    const pcstr wb = s_render_begin.work.load(std::memory_order_relaxed);
    const pcstr we = s_render_end.work.load(std::memory_order_relaxed);
    unsigned self = 0;
#if defined(XR_PLATFORM_WINDOWS)
    self = GetCurrentThreadId();
#endif
    const pcstr wself = Threading::CurrentWork();
    xr_sprintf(text, "g_bRendering=%d; this thread %u (%s, %s); last RenderBegin: thread %u (%s) frame %u; "
        "last RenderEnd: thread %u (%s) frame %u; now frame %u", g_bRendering ? 1 : 0, self,
        Threading::RoleName(Threading::CurrentThreadRole()), wself ? wself : "-",
        s_render_begin.thread.load(), wb ? wb : "-", s_render_begin.frame.load(),
        s_render_end.thread.load(), we ? we : "-", s_render_end.frame.load(), Device.dwFrame);
    return text;
}

ENGINE_API bool g_bBenchmark = false;
string512 g_sBenchmarkName;

int ps_fps_limit = 501;
// Диагностика SDK в лог («~ sdk ...»): зажим, колесо, подход НПС, руки, ImGui.
// Один выключатель на всё - консольная команда sdk_trace. Пока идёт отладка
// постановки, включена; в спокойной сборке её место - 0.
ENGINE_API int psSdkTrace = 0;  // SDK diagnostics off by default; enable with console 'sdk_trace 1'
int ps_fps_limit_in_menu = 60;

bool g_bLoaded = false;
ref_light precache_light = 0;

using namespace xray;

ENGINE_API bool g_headless = false; // net142
ENGINE_API bool g_hidden_window = false; // net1173 (F5.2): -hidden - окно не показывается, всё остальное как у клиента
ENGINE_API bool g_frame_census = false; // net194: -mp_diag frame

bool CRenderDevice::RenderBegin()
{
    if (GEnv.isDedicatedServer || g_headless) // net142
        return true;

    ZoneScoped;

    switch (GEnv.Render->GetDeviceState())
    {
    case DeviceState::Normal: break;
    case DeviceState::Lost:
        // If the device was lost, do not render until we get it back
        Sleep(33);
        return false;

    case DeviceState::NeedReset:
        // Check if the device is ready to be reset
        Reset();
        return false;

    default: R_ASSERT(0);
    }
    GEnv.Render->Begin();
    g_bRendering = true;
    s_render_begin.set(); // net762

    return true;
}

void CRenderDevice::Clear() { GEnv.Render->Clear(); }

// net923 (RS2): кадры прекэша (после загрузки уровня под загрузочным экраном: спавн, прогрев, первая отрисовка) -
// тоже загрузка для xrResources: текстуры грузятся сразу (не заглушкой - иначе после экрана загрузки видны серые
// подмены), подгрузки не считаются «в кадре»
static bool s_res_precache = false;
static void res_precache(bool on)
{
    if (on == s_res_precache)
        return;
    s_res_precache = on;
    if (on)
        xray::resources::loading_begin();
    else
        xray::resources::loading_end();
}

void CRenderDevice::RenderEnd(void)
{
    if (GEnv.isDedicatedServer || g_headless) // net142
        return;

    ZoneScoped;
    if (dwPrecacheFrame)
    {
        GEnv.Sound->set_master_volume(0.f);
        dwPrecacheFrame--;
        if (!dwPrecacheFrame)
        {
            res_precache(false); // net923
            GEnv.Render->updateGamma();
            if (precache_light)
            {
                precache_light->set_active(false);
                precache_light.destroy();
            }
            GEnv.Sound->set_master_volume(1.f);
            GEnv.Render->ResourcesDestroyNecessaryTextures();
            Memory.mem_compact();
            Msg("* MEMORY USAGE: %d K", Memory.mem_usage() / 1024);
            Msg("* End of synchronization A[%d] R[%d]", b_is_Active, b_is_Ready);
            FIND_CHUNK_COUNTER_FLUSH();
            if (g_pGamePersistent->GameType() == 1 && !psDeviceFlags.test(rsAlwaysActive)) // haCk
            {
                const Uint32 flags = SDL_GetWindowFlags(m_sdlWnd);
                if ((flags & SDL_WINDOW_INPUT_FOCUS) == 0)
                    Pause(true, true, true, "application start");
            }
        }
    }
    // end scene
    g_bRendering = false;
    s_render_end.set(); // net762
    GEnv.Render->End();

    vCameraPositionSaved = vCameraPosition;
    vCameraDirectionSaved = vCameraDirection;
    vCameraTopSaved = vCameraTop;
    vCameraRightSaved = vCameraRight;

    mFullTransformSaved = mFullTransform;
    mViewSaved = mView;
    mProjectSaved = mProject;
}

void CRenderDevice::PreCacheAbort()
{
    if (!dwPrecacheFrame && !precache_light)
        return;
    dwPrecacheFrame = dwPrecacheTotal = 0;
    res_precache(false); // net923
    if (precache_light)
    {
        precache_light->set_active(false);
        precache_light.destroy();
    }
    if (GEnv.Sound)
        GEnv.Sound->set_master_volume(1.f);
}

void CRenderDevice::PreCache(u32 amount, bool wait_user_input)
{
    if (GEnv.isDedicatedServer || g_headless) // net142: прогревать нечего
        amount = 0;
    else if (GEnv.Render->GetForceGPU_REF())
        amount = 0;

    dwPrecacheFrame = dwPrecacheTotal = amount;
    res_precache(amount != 0); // net923
    if (amount && !precache_light && g_pGameLevel && g_loading_events.empty())
    {
        precache_light = GEnv.Render->light_create();
        precache_light->set_shadow(false);
        precache_light->set_position(vCameraPosition);
        precache_light->set_color(255, 255, 255);
        precache_light->set_range(5.0f);
        precache_light->set_active(true);
    }
    if (amount && !load_screen_renderer.IsActive())
    {
        load_screen_renderer.Start(wait_user_input);
    }
}

void CRenderDevice::CalcFrameStats()
{
    stats.RenderTotal.FrameEnd();
    do
    {
        // calc FPS & TPS
        if (fTimeDeltaReal <= EPS_S)
            break;
        const float fps = 1.f / fTimeDeltaReal;
        // if (Engine.External.tune_enabled) vtune.update (fps);
        constexpr float fOne = 0.3f;
        constexpr float fInv = 1.0f - fOne;
        stats.fFPS = fInv * stats.fFPS + fOne * fps;
        if (stats.RenderTotal.result > EPS_S)
        {
            const u32 renderedPolys = GEnv.Render->GetCacheStatPolys();
            stats.fTPS = fInv * stats.fTPS + fOne * float(renderedPolys) / (stats.RenderTotal.result * 1000.f);
            stats.fRFPS = fInv * stats.fRFPS + fOne * 1000.f / stats.RenderTotal.result;
        }
    } while (false);
    stats.RenderTotal.FrameStart();
}

int g_svDedicateServerUpdateReate = 100;

ENGINE_API xr_list<LOADING_EVENT> g_loading_events;

bool CRenderDevice::BeforeFrame()
{
    ZoneScoped;

    if (!b_is_Ready)
    {
        Sleep(100);
        return false;
    }

    g_bEnableStatGather = psDeviceFlags.test(rsStatistic) || (Statistic && Statistic->ExternalGather());

    if (!g_loading_events.empty())
    {
        if (g_loading_events.front()())
            g_loading_events.pop_front();
        g_pGamePersistent->LoadDraw();
        return false;
    }

    return true;
}

void CRenderDevice::OnCameraUpdated()
{
    // net79: раз за кадр - но только если камера с прошлого вызова не менялась.
    // Иначе ранний вызов с устаревшей камерой (см. CActor::UpdateCL) запирал
    // кэш рендера на весь кадр, и G-буфер рисовался не той камерой, что
    // последующие проходы.
    static u32 frame{ u32(-1) };
    static Fmatrix cached_view{}, cached_project{};
    if (frame == dwFrame && 0 == memcmp(&cached_view, &mView, sizeof(Fmatrix)) &&
        0 == memcmp(&cached_project, &mProject, sizeof(Fmatrix)))
        return;

    ZoneScoped;

    // Precache
    if (dwPrecacheFrame)
    {
        const float factor = float(dwPrecacheFrame) / float(dwPrecacheTotal);
        const float angle = PI_MUL_2 * factor;
        vCameraDirection.set(_sin(angle), 0, _cos(angle));
        vCameraDirection.normalize();
        vCameraTop.set(0, 1, 0);
        vCameraRight.crossproduct(vCameraTop, vCameraDirection);
        mView.build_camera_dir(vCameraPosition, vCameraDirection, vCameraTop);
    }
    cached_view = mView;
    cached_project = mProject;

    // Matrices
    mInvView.invert(mView);
    mFullTransform.mul(mProject, mView);
    mInvFullTransform.invert_44(mFullTransform);
    GEnv.Render->OnCameraUpdated();
    GEnv.Render->SetCacheXform(mView, mProject);

    frame = dwFrame;
}

static void UpdateViewports()
{
    // Update and Render additional Platform Windows
    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
    {
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
    }
}

// Раз в секунду под -sdk печатает, что именно ImGui успел нарисовать. Пустой
// экран при state != hidden имеет ровно три причины, и они здесь различимы:
// нет геометрии (окон не построено), нет размера вьюпорта, либо геометрия есть,
// но не доходит до бэкбуфера.
static void SdkImGuiProbe()
{
    if (!SdkMode)
        return;

    static u32 next = 0;
    if (Device.dwTimeGlobal < next)
        return;
    next = Device.dwTimeGlobal + 1000;

    const ImDrawData* data = ImGui::GetDrawData();
    const ImGuiIO& io = ImGui::GetIO();
    SdkTrace("~ sdk imgui: state=%d tools=%u lists=%d vtx=%d display=%.0fx%.0f io=%.0fx%.0f active=%d",
        int(Device.editor().GetState()), u32(Device.editor().GetToolsCount()),
        data ? data->CmdListsCount : -1, data ? data->TotalVtxCount : -1,
        data ? data->DisplaySize.x : 0.f, data ? data->DisplaySize.y : 0.f,
        io.DisplaySize.x, io.DisplaySize.y, Device.b_is_Active ? 1 : 0);
}

// net141: стадия render хоста проваливается до 400-650 мс на кадр, когда
// клиент смотрит на группу монстров (лог 22.09 15:18, frame census:
// render=1085/571 при parallel_seq=1/1). Стадия - это три разные вещи:
// сцена (seqRender: Calculate + Render, процессор), оверлей ImGui/SDK и
// Present (ожидание GPU и второго окна на том же адаптере). Считаем каждую
// отдельно, сумму и худший кадр за секунду; печатает frame census.
namespace render_split
{
static CTimer s_timer;
static bool s_started = false;
static u64 s_sum[3] = {}, s_max[3] = {};
static pcstr s_name[3] = {"scene", "overlay", "present"};
static IC u64 now_us()
{
    if (!s_started)
    {
        s_timer.Start();
        s_started = true;
    }
    return s_timer.GetElapsed_ns() / 1000;
}
static IC void account(u32 i, u64 us)
{
    s_sum[i] += us;
    s_max[i] = std::max(s_max[i], us);
}
} // namespace render_split

void CRenderDevice::DoRender()
{
    if (GEnv.isDedicatedServer || g_headless) // net142
        return;

    ZoneScoped;

    CStatTimer renderTotalReal;
    renderTotalReal.FrameStart();
    renderTotalReal.Begin();
    if (b_is_Active && RenderBegin())
    {
        const u64 t0 = render_split::now_us();
        {
            ZoneScopedN("Render process");
            // net333: подписчики seqRender - сцена (scene/scene_post/ui размечены внутри),
            // меню, курсор, статистика, демо-запись
            RenderMarkerScope marker(GEnv.Render, "seq_render");
            seqRender.Process(); // all rendering is done here
        }
        const u64 t1 = render_split::now_us();

        {
            RenderMarkerScope marker(GEnv.Render, "overlay"); // net333: статистика, ImGui, SDK
            {
                RenderMarkerScope rml(GEnv.Render, "rml"); // net965 (U2): новый интерфейс (RmlUi) - до ImGui
                const u64 r0 = render_split::now_us();
                if (g_pUserInterface)
                    g_pUserInterface->OnFrame(int(dwWidth), int(dwHeight));
                if (frame_census::enabled())
                    frame_census::add_time("render", "rml", (render_split::now_us() - r0) * 1000);
            }
            CalcFrameStats();
            Statistic->Show();

            ImGui::Render();
            m_imgui_render->Render(ImGui::GetDrawData());
            SdkImGuiProbe();
            UpdateViewports();
        }
        const u64 t2 = render_split::now_us();

        RenderEnd(); // Present goes here
        const u64 t3 = render_split::now_us();
        render_split::account(0, t1 - t0);
        render_split::account(1, t2 - t1);
        render_split::account(2, t3 - t2);
        if (frame_census::enabled()) // net875: стадия render по частям - сцена (seqRender), оверлей, Present
        {
            frame_census::add_time("render", "scene", (t1 - t0) * 1000);
            frame_census::add_time("render", "overlay", (t2 - t1) * 1000);
            frame_census::add_time("render", "present", (t3 - t2) * 1000);
        }
        ++dwRenderedFrames;
    }
    else
    {
        ++dwSkippedFrames;
        // Кадр без рендера (окно ещё не показано, устройство потеряно), но
        // окна ImGui за пределами вьюпорта живут своими swap chain'ами и
        // рисуются здесь. Им нужны данные ЭТОГО кадра: NewFrame() обнуляет
        // viewport->DrawData, и RenderPlatformWindowsDefault безEnder()
        // падал на нём в ImGui_ImplDX11_RenderDrawData (лог: 0xC0000005 в
        // первых кадрах после старта, пока Qt не показал вьюпорт). Render()
        // без бэкбуфера - это только сборка списков, ему рендер не нужен.
        ImGui::Render();
        UpdateViewports();
    }
    renderTotalReal.End();
    renderTotalReal.FrameEnd();
    stats.RenderTotal.accum = renderTotalReal.accum;
}

namespace
{
// Stage timing. Stages are few and their names are string literals, so the
// table is fixed and keyed by insertion order - no hashing, no allocation.
constexpr size_t MAX_JOB_STAGES = 16;

CRenderDevice::JobStageTime s_stage_times[MAX_JOB_STAGES];
size_t s_stage_count = 0;

// A stage runs once per frame on one thread, but different stages run on
// different threads at the same time - hence thread_local rather than a member.
thread_local CTimer s_stage_timer;
thread_local size_t s_stage_slot = size_t(-1);

size_t StageSlot(pcstr name)
{
    for (size_t i = 0; i < s_stage_count; ++i)
        if (s_stage_times[i].name == name) // literal identity, not strcmp
            return i;
    return size_t(-1);
}

void JobsStageBegin(pcstr name)
{
    s_stage_slot = StageSlot(name);
    if (s_stage_slot != size_t(-1))
        s_stage_timer.Start();
}

void JobsStageEnd(pcstr /*name*/)
{
    if (s_stage_slot == size_t(-1))
        return;
    s_stage_times[s_stage_slot].ms = s_stage_timer.GetElapsed_sec() * 1000.f;
    s_stage_slot = size_t(-1);
}
} // namespace

const CRenderDevice::JobStageTime* CRenderDevice::JobStageTimes(size_t& count) const
{
    count = s_stage_count;
    return s_stage_times;
}

void CRenderDevice::StageParallelSequence(void* self)
{
    ZoneScopedN("ProcessParallelSequence");
    auto& device = *static_cast<CRenderDevice*>(self);
    {
        frame_census::Scope census_scope("mt", "seqParallel"); // net224: все делегаты вместе
        for (u32 pit = 0; pit < device.seqParallel.size(); pit++)
            device.seqParallel[pit]();
    }
    device.seqParallel.clear();
    if (device.m_frame_held) // net428: кадр-повтор - логики в потоках нет (зрение сталкеров и т.п.)
        return;
    if (frame_census::enabled()) // net224: каждый подписчик seqFrameMT отдельно
        device.seqFrameMT.ProcessWith([](pureFrame* object) {
            frame_census::Scope census_scope("mt", typeid(*object).name());
            object->OnFrame();
        });
    else
        device.seqFrameMT.Process();
}

// net401 (T1, doc/threads_plan.md): FrameMove - стадиями графа кадра на главном потоке, цепочкой. Один проход
// seqFrame разрезан по диапазонам приоритета подписчиков; порядок вызовов прежний (MessageRegistry::PassRange):
//   seq_early  [HIGH ..]               захват (Ansel), CEngine, GamePersistent (планировщик, ИИ), ввод
//   game       [NORMAL-999 .. HIGH-1]  уровень (объекты, сеть, скрипты), консоль, прочие NORMAL
//   sound      [LOW+1 .. NORMAL-1000]  звук - после уровня
//   physics    [LOW]                   шаг физики (CPHWorld, AddSeqFrame)
//   move_late  [.. LOW-1]              сетевой процессор, интерфейс, подсказки, экран загрузки, редактор;
//                                      добавленные за проход; конец FrameMove, OnCameraUpdated
// Дальше, как раньше, parallel_seq и render.
// net428 (RT3): кадр-повтор (m_frame_held) - стадии логики пропускают работу; начало и конец прохода seqFrame,
// ImGui и камера - как обычно (PassEnd зовёт только добавленных за проход - их нет)
void CRenderDevice::StageFrameBegin(void* self)
{
    auto& device = *static_cast<CRenderDevice*>(self);
    device.m_frame_held = device.m_hold_request;
    device.m_hold_request = false;
    device.FrameMoveBegin();
}
void CRenderDevice::StageSeqEarly(void* self)
{
    if (!static_cast<CRenderDevice*>(self)->m_frame_held)
        static_cast<CRenderDevice*>(self)->ProcessSeqFrameRange(REG_PRIORITY_HIGH, std::numeric_limits<int>::max());
}
void CRenderDevice::StageGame(void* self)
{
    if (!static_cast<CRenderDevice*>(self)->m_frame_held)
        static_cast<CRenderDevice*>(self)->ProcessSeqFrameRange(REG_PRIORITY_NORMAL - 999, REG_PRIORITY_HIGH - 1);
}
void CRenderDevice::StageSound(void* self)
{
    if (!static_cast<CRenderDevice*>(self)->m_frame_held)
        static_cast<CRenderDevice*>(self)->ProcessSeqFrameRange(REG_PRIORITY_LOW + 1, REG_PRIORITY_NORMAL - 1000);
}
void CRenderDevice::StagePhysics(void* self)
{
    if (!static_cast<CRenderDevice*>(self)->m_frame_held)
        static_cast<CRenderDevice*>(self)->ProcessSeqFrameRange(REG_PRIORITY_LOW, REG_PRIORITY_LOW);
}
void CRenderDevice::StageMoveLate(void* self)
{
    auto& device = *static_cast<CRenderDevice*>(self);
    if (!device.m_frame_held)
        device.ProcessSeqFrameRange(REG_PRIORITY_INVALID + 1, REG_PRIORITY_LOW - 1);
    device.FrameMoveEnd();
    device.OnCameraUpdated();
    device.m_move_end_us = device.TimerMM.GetElapsed_ns() / 1000;
}

// net406 (T3, doc/threads_plan.md): позы, которые просили в прошлом кадре, - до рендера, на главном потоке
void CRenderDevice::StagePoses(void* self)
{
    if (!GEnv.Render || static_cast<CRenderDevice*>(self)->m_frame_held)
        return;
    frame_census::set_section("poses");
    GEnv.Render->CalculatePoses();
    frame_census::set_section("other");
}

// net408 (F1 = T3b, doc/fx_plan.md): симуляция частиц, которые рисовали в прошлом кадре, - до рендера
void CRenderDevice::StageParticles(void* self)
{
    if (!g_pGamePersistent || static_cast<CRenderDevice*>(self)->m_frame_held)
        return;
    frame_census::set_section("particles");
    g_pGamePersistent->OnParticlesStage();
    frame_census::set_section("other");
}

void CRenderDevice::StageRender(void* self)
{
    frame_census::set_section("render"); // net400 (T0): что рендер читает из игры и пишет сам
    Threading::RenderPhaseScope render_phase; // net770 (E5): мир в эту стадию не пишут (XR_ASSERT_NOT_DURING_RENDER)
    static_cast<CRenderDevice*>(self)->DoRender();
    frame_census::set_section("other");
}

void CRenderDevice::BuildFrameGraph()
{
    // net401 (T1): логика кадра - цепочка стадий на главном потоке (порядок подписчиков прежний)
    using xrJobs::Affinity;
    const auto frame_begin = m_frame_graph.AddStage("frame_begin", Affinity::MainThread);
    const auto seq_early = m_frame_graph.AddStage("seq_early", Affinity::MainThread);
    const auto game = m_frame_graph.AddStage("game", Affinity::MainThread);
    const auto sound = m_frame_graph.AddStage("sound", Affinity::MainThread);
    const auto physics = m_frame_graph.AddStage("physics", Affinity::MainThread);
    const auto move_late = m_frame_graph.AddStage("move_late", Affinity::MainThread);
    const auto poses = m_frame_graph.AddStage("poses", Affinity::MainThread); // net406 (T3)
    const auto particles = m_frame_graph.AddStage("particles", Affinity::MainThread); // net408 (F1)
    const auto parallel = m_frame_graph.AddStage("parallel_seq");
    const auto render = m_frame_graph.AddStage("render", Affinity::MainThread);

    m_frame_graph.AddDependency(seq_early, frame_begin);
    m_frame_graph.AddDependency(game, seq_early);
    m_frame_graph.AddDependency(sound, game);
    m_frame_graph.AddDependency(physics, sound);
    m_frame_graph.AddDependency(move_late, physics);
    m_frame_graph.AddDependency(parallel, move_late);
    m_frame_graph.AddDependency(poses, move_late);
    m_frame_graph.AddDependency(particles, poses); // net408: частицы на костях - после поз
    m_frame_graph.AddDependency(render, particles); // net406, net408: рендер находит позы и частицы посчитанными

    m_frame_graph.SetWork(frame_begin, &CRenderDevice::StageFrameBegin, this);
    m_frame_graph.SetWork(seq_early, &CRenderDevice::StageSeqEarly, this);
    m_frame_graph.SetWork(game, &CRenderDevice::StageGame, this);
    m_frame_graph.SetWork(sound, &CRenderDevice::StageSound, this);
    m_frame_graph.SetWork(physics, &CRenderDevice::StagePhysics, this);
    m_frame_graph.SetWork(move_late, &CRenderDevice::StageMoveLate, this);
    m_frame_graph.SetWork(parallel, &CRenderDevice::StageParallelSequence, this);
    m_frame_graph.SetWork(poses, &CRenderDevice::StagePoses, this);
    m_frame_graph.SetWork(particles, &CRenderDevice::StageParticles, this);
    m_frame_graph.SetWork(render, &CRenderDevice::StageRender, this);

    R_ASSERT2(m_frame_graph.Compile(), "xrJobs: the frame graph did not compile");
    m_frame_graph.DumpSchedule();

    // Register the stages for timing in the order the schedule lists them, then
    // let the graph call us around each one. Without this the graph works but is
    // invisible, and every later split of a stage would have to be judged by the
    // total - the same aggregate number that has misled us before.
    s_stage_count = 0;
    for (xrJobs::StageId id = 0; id < xrJobs::StageId(m_frame_graph.StageCount()) && s_stage_count < MAX_JOB_STAGES; ++id)
    {
        s_stage_times[s_stage_count].name = m_frame_graph.StageName(id);
        s_stage_times[s_stage_count].ms = 0.f;
        s_stage_times[s_stage_count].main_thread = (id != parallel); // net401: все, кроме parallel_seq
        ++s_stage_count;
    }

    m_frame_graph.SetHooks({ &JobsStageBegin, &JobsStageEnd });
}

void CRenderDevice::ProcessFrame()
{
    ZoneScoped;
    Threading::SetFrame(dwFrame); // net758: номер кадра - в реестр потоков (отчёт о падении)
    xray::resources::startup_done(); // net912: загрузки до первого кадра - не «в кадре»

    // Apply a pending runtime renderer switch at the frame boundary, before any
    // rendering for this frame starts (the swap tears down and rebuilds the
    // renderer's device).
    // net332: RenderDoc - отложенный захват и новые файлы в лог; при rdoc_capture_on_switch
    // своп ждёт кадр, чтобы снять кадр прежнего рендера
    rdoc::OnFrame();
    if (Engine.External.HasPendingRendererSwitch() && !rdoc::HoldRendererSwitch())
        Engine.External.ApplyPendingRendererSwitch();

    // net145: время вне замера. Безголовый сервер даёт 22 кадра в секунду при
    // move+graph = 18 мс на кадр: ~29 мс на кадр уходят где-то между концом
    // одного ProcessFrame и началом секции move следующего - в BeforeFrame,
    // в SDL_PumpEvents (туда же приходят WM_PAINT текстовой консоли) или в
    // UpdateDiscordStatus. Считаем отдельно "до move" и "между кадрами".
    const u64 enterUs = TimerMM.GetElapsed_ns() / 1000;
    static u64 s_prev_end_us = 0;
    static u64 s_outside_us = 0, s_outside_max_us = 0, s_before_us = 0, s_before_max_us = 0;
    if (s_prev_end_us)
    {
        s_outside_us += enterUs - s_prev_end_us;
        s_outside_max_us = std::max(s_outside_max_us, enterUs - s_prev_end_us);
    }

    if (!BeforeFrame())
    {
        s_prev_end_us = TimerMM.GetElapsed_ns() / 1000;
        return;
    }

    const u64 frameStartTime = TimerGlobal.GetElapsed_ms();
    const u64 moveStartUs = TimerMM.GetElapsed_ns() / 1000;
    s_before_us += moveStartUs - enterUs;
    s_before_max_us = std::max(s_before_max_us, moveStartUs - enterUs);

    // net401 (T1): логика кадра (бывший FrameMove + OnCameraUpdated) - стадии графа ниже; конец логики
    // отмечает StageMoveLate (m_move_end_us)
    m_move_end_us = moveStartUs;

    // The frame's parallel section, declared instead of implied. Two stages on
    // one level: they have no dependency on each other, which is exactly what
    // the hand-written version did by starting one as a task and running the
    // other here. The difference is that 'render' now says out loud that it
    // owns the main thread, so anything reaching for main-thread-only state
    // from a worker fails at the call site (xrJobs::AssertMainThreadStage).
    if (!m_frame_graph.IsCompiled())
        BuildFrameGraph();

    m_frame_graph.Run();
    const u64 moveEndUs = m_move_end_us; // net401

    const u64 frameEndTime = TimerGlobal.GetElapsed_ms();
    const u64 frameTime = frameEndTime - frameStartTime;

    u32 updateDelta = 1000 / ps_fps_limit;

    // net142: безголовый сервер шагает с частотой sv_dedicated_server_update_rate
    // (по умолчанию 100 Гц), а не rs_fps_limit (501): иначе кадр без рендера
    // занимает 3-5 мс, и сервер молотит 200-300 раундов рассылки в секунду.
    if (GEnv.isDedicatedServer || g_headless)
        updateDelta = 1000 / g_svDedicateServerUpdateReate;

    else if (Paused() || g_pGameLevel == nullptr)
        updateDelta = 1000 / ps_fps_limit_in_menu;

    const u64 graphEndUs = TimerMM.GetElapsed_ns() / 1000;

    if (frameTime < updateDelta)
        Sleep(updateDelta - frameTime);

    if (!b_is_Active)
        Sleep(1);

    // Перепись кадра по стенным часам (TimerMM не знает пауз и time_factor):
    // сколько кадров за секунду и куда ушло время - в логику (FrameMove с
    // pureFrame: сервер, уровень, планировщик), в граф кадра (рендер и
    // параллельные стадии) или в сон под ограничителем fps. Нужна, когда
    // кадры хоста проваливаются при втором игроке: 2 fps по счётчику кадров
    // при 24 раундах рассылки в секунду друг другу противоречат. Печать -
    // только с g_frame_census (-mp_diag frame).
    {
        const u64 endUs = TimerMM.GetElapsed_ns() / 1000;
#if XR_DIAG // net750: сводка кадра (-mp_diag frame) и перепись кадра - только Debug/Mixed
        static u64 s_report_us = 0;
        static u32 s_frames = 0;
        static u64 s_move_us = 0, s_graph_us = 0, s_sleep_us = 0, s_max_us = 0;
        // net140: граф кадра - это две стадии, render (главный поток) и
        // parallel_seq (seqParallel + seqFrameMT: сетевой процессор, зрение
        // сталкеров). Хост при бое клиента с монстрами проваливается до 2-5
        // кадров в секунду, и весь провал в "graph" (1100 мс из 1200) - но
        // это сумма двух разных вещей. Считаем каждую стадию отдельно: сумму
        // и худший кадр. JobsStageEnd пишет ms в s_stage_times после каждой
        // стадии, здесь они уже готовы - граф отработал выше.
        static float s_stage_sum[MAX_JOB_STAGES] = {};
        static float s_stage_max[MAX_JOB_STAGES] = {};
        ++s_frames;
        s_move_us += moveEndUs - moveStartUs;
        s_graph_us += graphEndUs - moveEndUs;
        s_sleep_us += endUs - graphEndUs;
        s_max_us = std::max(s_max_us, endUs - moveStartUs);
        for (size_t i = 0; i < s_stage_count; ++i)
        {
            s_stage_sum[i] += s_stage_times[i].ms;
            s_stage_max[i] = std::max(s_stage_max[i], s_stage_times[i].ms);
        }
        if (frame_census::enabled()) // net224: кадр целиком - в перепись
        {
            frame_census::FrameTimes census_times;
            census_times.move_ns = (moveEndUs - moveStartUs) * 1000;
            census_times.graph_ns = (graphEndUs - moveEndUs) * 1000;
            census_times.sleep_ns = (endUs - graphEndUs) * 1000;
            for (size_t i = 0; i < s_stage_count; ++i)
            {
                const u64 ns = u64(double(s_stage_times[i].ms) * 1e6);
                if (s_stage_times[i].name && 0 == xr_strcmp(s_stage_times[i].name, "render"))
                    census_times.render_ns = ns;
                else if (s_stage_times[i].name && 0 == xr_strcmp(s_stage_times[i].name, "parallel_seq"))
                    census_times.parallel_ns = ns;
            }
            frame_census::end_frame(census_times);
        }
        if (endUs - s_report_us >= 1000000)
        {
            if (s_report_us)
            {
                string512 stages = ""; // net401: стадий стало 8
                for (size_t i = 0; i < s_stage_count; ++i)
                {
                    string64 one;
                    xr_sprintf(one, " %s=%u/%u", s_stage_times[i].name, u32(s_stage_sum[i]), u32(s_stage_max[i]));
                    xr_strcat(stages, one);
                }
                for (u32 i = 0; i < 3; ++i) // net141: чем занят render
                {
                    string64 one;
                    xr_sprintf(one, " %s=%u/%u", render_split::s_name[i], u32(render_split::s_sum[i] / 1000),
                        u32(render_split::s_max[i] / 1000));
                    xr_strcat(stages, one);
                    render_split::s_sum[i] = render_split::s_max[i] = 0;
                }
                {
                    string64 one; // net145
                    xr_sprintf(one, " before=%u/%u outside=%u/%u", u32(s_before_us / 1000), u32(s_before_max_us / 1000),
                        u32(s_outside_us / 1000), u32(s_outside_max_us / 1000));
                    xr_strcat(stages, one);
                    s_before_us = s_before_max_us = s_outside_us = s_outside_max_us = 0;
                }
                if (g_frame_census)
                    Msg("~ diag.frame: frames=%u in %u ms, move=%u ms, graph=%u ms, sleep=%u ms, longest=%u ms, "
                        "tglobal=%u | stages sum/max ms:%s",
                        s_frames, u32((endUs - s_report_us) / 1000), u32(s_move_us / 1000), u32(s_graph_us / 1000),
                        u32(s_sleep_us / 1000), u32(s_max_us / 1000), dwTimeGlobal, stages);
            }
            s_report_us = endUs;
            s_frames = 0;
            s_move_us = s_graph_us = s_sleep_us = s_max_us = 0;
            for (size_t i = 0; i < s_stage_count; ++i)
                s_stage_sum[i] = s_stage_max[i] = 0.f;
        }
#endif // XR_DIAG
        s_prev_end_us = endUs; // net145
    }
}

void CRenderDevice::ProcessEvent(const SDL_Event& event)
{
    ZoneScoped;

    switch (event.type)
    {
    case SDL_DISPLAYEVENT:
    {
        switch (event.display.type)
        {
        case SDL_DISPLAYEVENT_ORIENTATION:
        case SDL_DISPLAYEVENT_CONNECTED:
        case SDL_DISPLAYEVENT_DISCONNECTED:
            CleanupVideoModes();
            FillVideoModes();
            if (event.display.display == psDeviceMode.Monitor && event.display.type != SDL_DISPLAYEVENT_CONNECTED)
                Reset();
            else
                UpdateWindowProps();
            break;
        } // switch (event.display.type)
        break;
    }
    case SDL_WINDOWEVENT:
    {
        const auto window = SDL_GetWindowFromID(event.window.windowID);
        if (!window)
            break;
        ImGuiViewport* viewport = ImGui::FindViewportByPlatformHandle(window);
        if (!viewport)
            break;

        switch (event.window.event)
        {
        case SDL_WINDOWEVENT_MOVED:
        {
            if (window == m_sdlWnd)
            {
                UpdateWindowRects();
            }
            if (viewport)
                viewport->PlatformRequestMove = true;
            break;
        }

        case SDL_WINDOWEVENT_DISPLAY_CHANGED:
            psDeviceMode.Monitor = event.window.data1;
            break;

        case SDL_WINDOWEVENT_RESIZED:
            if (window == m_sdlWnd)
                UpdateWindowRects();
            break;

        case SDL_WINDOWEVENT_SIZE_CHANGED:
        {
            if (window == m_sdlWnd)
            {
                UpdateWindowRects();

                if (static_cast<int>(psDeviceMode.Width) == event.window.data1 &&
                    static_cast<int>(psDeviceMode.Height) == event.window.data2)
                    break; // we don't need to reset device if resolution wasn't really changed

                psDeviceMode.Width = event.window.data1;
                psDeviceMode.Height = event.window.data2;

                Reset();
            }
            if (viewport)
                viewport->PlatformRequestResize = true;

            break;
        }

        case SDL_WINDOWEVENT_CLOSE:
        {
            if (viewport)
                viewport->PlatformRequestClose = true;

            if (window == m_sdlWnd)
            {
                Engine.Event.Defer("KERNEL:disconnect");
                Engine.Event.Defer("KERNEL:quit");
            }
            break;
        }
        } // switch (event.window.event)
    }
    } // switch (event.type)

    editor().ProcessEvent(event);
}

void CRenderDevice::Run()
{
    ZoneScoped;

    g_bLoaded = false;
    Log("Starting engine...");

    // Startup timers and calculate timer delta
    dwTimeGlobal = 0;
    Timer_MM_Delta = 0;
    {
        const u32 time_mm = CPU::GetTicks();
        while (CPU::GetTicks() == time_mm)
            ; // wait for next tick
        const u32 time_system = CPU::GetTicks();
        const u32 time_local = TimerAsync();
        Timer_MM_Delta = time_system - time_local;
    }

    if (IsEmbedded())
    {
        // The host decides when its widget is shown, sized and raised.
        // Touching the adopted window here fights with Qt's layout.
        UpdateWindowProps();

        // SDL does not report activation for a window it did not create, so
        // OnWindowActivate() never fires and b_is_Active stays false - which
        // makes DoRender() skip every frame and leaves the viewport blank.
        // The host owns focus and visibility, so the viewport is simply always
        // active; rsAlwaysActive additionally keeps it rendering while the user
        // works in other panels of the SDK.
        // Deliberately NOT calling OnWindowActivate(): it would GrabInput(),
        // which hides the cursor and clips it to the viewport.
        psDeviceFlags.set(rsAlwaysActive, TRUE);
        b_is_Active = true;
        if (!b_is_InFocus)
        {
            b_is_InFocus = true;
            TaskScheduler->Pause(false);
            seqAppActivate.Process();
        }
    }
    else if (g_hidden_window)
    {
        // net1173 (F5.2): кадр без экрана (xrFrame, Preview): окно остаётся скрытым, активации от SDL не будет -
        // как у встроенного окна: всегда активны, иначе DoRender() пропускает кадры
        UpdateWindowProps();
        psDeviceFlags.set(rsAlwaysActive, TRUE);
        b_is_Active = true;
        if (!b_is_InFocus)
        {
            b_is_InFocus = true;
            TaskScheduler->Pause(false);
            seqAppActivate.Process();
        }
        Log("* Window stays hidden (-hidden)");
    }
    else
    {
        SDL_HideWindow(m_sdlWnd); // workaround for SDL bug
        UpdateWindowProps();
        SDL_ShowWindow(m_sdlWnd);
        SDL_RaiseWindow(m_sdlWnd);
    }
}

void CRenderDevice::Shutdown()
{
    ZoneScoped;
    seqAppEnd.Process();
}

u32 app_inactive_time = 0;
u32 app_inactive_time_start = 0;

void CRenderDevice::FrameMoveBegin()
{
    ZoneScoped;

    dwFrame++;
    Core.dwFrame = dwFrame;
    const u32 prev_time_continual = dwTimeContinual; // net430: кадр-повтор держит и его
    dwTimeContinual = TimerMM.GetElapsed_ms() - app_inactive_time;

    fTimeDeltaReal = Timer.GetElapsed_sec();
    if (!_valid(fTimeDeltaReal))
        fTimeDeltaReal = EPS_S + EPS_S;
    Timer.Start(); // previous frame

    if (psDeviceFlags.test(rsConstantFPS))
    {
        // 20ms = 50fps
        // fTimeDelta = 0.020f;
        // fTimeGlobal += 0.020f;
        // dwTimeDelta = 20;
        // dwTimeGlobal += 20;
        // 33ms = 30fps
        fTimeDelta = 0.033f;
        fTimeGlobal += 0.033f;
        dwTimeDelta = 33;
        dwTimeGlobal += 33;
    }
    else if (m_frame_held)
    {
        // net428: кадр-повтор - время стоит (fTimeGlobal/dwTimeGlobal прежние, шаг 0); следующий обычный кадр
        // возьмёт время с TimerGlobal, как после любого кадра
        fTimeDelta = 0.0f;
        dwTimeDelta = 0;
        // net430: и непрерывное время - по нему идут кадры анимированных текстур (dx11SH_Texture, seq)
        dwTimeContinual = prev_time_continual;
    }
    else
    {
        if (Paused())
            fTimeDelta = 0.0f;
        else
        {
            fTimeDelta = 0.1f * fTimeDelta + 0.9f * fTimeDeltaReal; // smooth random system activity - worst case ~7% error
            clamp(fTimeDelta, EPS_S + EPS_S, .1f); // limit to 10fps minimum
        }
        fTimeGlobal = TimerGlobal.GetElapsed_sec();
        const u32 _old_global = dwTimeGlobal;
        dwTimeGlobal = TimerGlobal.GetElapsed_ms();
        dwTimeDelta = dwTimeGlobal - _old_global;
    }
    ImGui::GetIO().DeltaTime = fTimeDeltaReal;

    m_imgui_render->Frame();
    ImGui::NewFrame();

    // Frame move
    stats.EngineTotal.FrameStart();
    stats.EngineTotal.Begin();
    // TODO: HACK to test loading screen.
    // if(!g_bLoaded)

    // net401 (T1): проход seqFrame - стадиями графа (StageSeqEarly ... StageMoveLate)
    frame_census::set_section("move"); // net400 (T0): кто пишет состояние мира в логике
    seqFrame.PassBegin();
}

// net224: -frame_diag - время каждого подписчика seqFrame отдельно
// (уровень, GamePersistent с планировщиком, физика, звук, ввод, ...).
void CRenderDevice::ProcessSeqFrameRange(int prio_min, int prio_max)
{
    if (frame_census::enabled())
        seqFrame.PassRange(prio_min, prio_max, [](pureFrame* object) {
            frame_census::Scope census_scope("seq", typeid(*object).name());
            object->OnFrame();
        });
    else
        seqFrame.PassRange(prio_min, prio_max, [](pureFrame* object) { object->OnFrame(); });
}

void CRenderDevice::FrameMoveEnd()
{
    if (frame_census::enabled())
        seqFrame.PassEnd([](pureFrame* object) {
            frame_census::Scope census_scope("seq", typeid(*object).name());
            object->OnFrame();
        });
    else
        seqFrame.PassEnd([](pureFrame* object) { object->OnFrame(); });
    frame_census::set_section("other"); // net400

    g_bLoaded = true;
    // else
    // seqFrame.Process(rp_Frame);
    stats.EngineTotal.End();
    stats.EngineTotal.FrameEnd();

    ImGui::EndFrame();
}

ENGINE_API bool bShowPauseString = true;

void CRenderDevice::Pause(bool bOn, bool bTimer, bool bSound, [[maybe_unused]] pcstr reason)
{
    static int snd_emitters_ = -1;
    if (g_bBenchmark || GEnv.isDedicatedServer || g_headless) // net142: сервер не ставится на паузу
        return;

    if (bOn)
    {
        if (!Paused())
        {
            if (editor_mode())
                bShowPauseString = false;
#ifdef DEBUG
            else if (xr_strcmp(reason, "li_pause_key_no_clip") == 0)
                bShowPauseString = false;
#endif
            else
                bShowPauseString = true;
        }
        if (bTimer && (!g_pGamePersistent || g_pGamePersistent->CanBePaused()))
        {
            g_pauseMngr().Pause(true);
#ifdef DEBUG
            if (xr_strcmp(reason, "li_pause_key_no_clip") == 0)
                TimerGlobal.Pause(false);
#endif
        }
        if (bSound && GEnv.Sound)
            snd_emitters_ = GEnv.Sound->pause_emitters(true);
    }
    else
    {
        if (bTimer && g_pauseMngr().Paused())
        {
            fTimeDelta = EPS_S + EPS_S;
            g_pauseMngr().Pause(false);
        }
        if (bSound)
        {
            if (snd_emitters_ > 0) // avoid crash
                snd_emitters_ = GEnv.Sound->pause_emitters(false);
            else
            {
#ifdef DEBUG
                Log("GEnv.Sound->pause_emitters underflow");
#endif
            }
        }
    }
}

bool CRenderDevice::Paused() { return g_pauseMngr().Paused(); }

void CRenderDevice::OnWindowActivate(SDL_Window* window, bool activated)
{
    ZoneScoped;

    if (editor().GetState() == editor::ide::visible_state::full)
    {
        if (window != m_sdlWnd)
        {
            if (activated)
                editor().OnAppActivate();
            else
                editor().OnAppDeactivate();
        }
        return;
    }

    if (!GEnv.isDedicatedServer && !g_headless && activated) // net142
        pInput->GrabInput(true);
    else
        pInput->GrabInput(false);

    b_is_Active = activated || psDeviceFlags.test(rsAlwaysActive);

    if (activated != b_is_InFocus)
    {
        b_is_InFocus = activated;
        if (b_is_InFocus)
        {
            TaskScheduler->Pause(false);
            seqAppActivate.Process();
            app_inactive_time += TimerMM.GetElapsed_ms() - app_inactive_time_start;
        }
        else
        {
            app_inactive_time_start = TimerMM.GetElapsed_ms();
            seqAppDeactivate.Process();
            // rs_always_active обещает, что окно без фокуса продолжает жить,
            // и игра (CGamePersistent::OnAppDeactivate) его чтит - а планировщик
            // задач здесь останавливался безусловно. Кадр при этом не ставился
            // на паузу, но граф кадра ждал рабочие потоки, которые спят до
            // возврата фокуса: клиент замирал целиком, стоило переключиться в
            // окно хоста. Рабочих усыпляем только вместе с игрой.
            if (!psDeviceFlags.test(rsAlwaysActive))
                TaskScheduler->Pause(true);
        }
    }
}

void CRenderDevice::time_factor(const float time_factor)
{
    Timer.time_factor(time_factor);
    TimerGlobal.time_factor(time_factor);
    if (!strstr(Core.Params, "-sound_constant_speed"))
        GEnv.Sound->set_time_factor(time_factor); // net1175: через интерфейс
}

void CRenderDevice::AddSeqFrame(pureFrame* f, bool mt)
{
    if (mt)
        seqFrameMT.Add(f, REG_PRIORITY_HIGH);
    else
        seqFrame.Add(f, REG_PRIORITY_LOW);
}

void CRenderDevice::RemoveSeqFrame(pureFrame* f)
{
    seqFrameMT.Remove(f);
    seqFrame.Remove(f);
}

void CRenderDevice::script_register(lua_State* luaState)
{
    using namespace luabind;
    module(luaState)
    [
        class_<CRenderDevice>("render_device")
            .def_readonly("width", &CRenderDevice::dwWidth)
            .def_readonly("height", &CRenderDevice::dwHeight)
            .def_readonly("time_delta", &CRenderDevice::dwTimeDelta)
            .def_readonly("f_time_delta", &CRenderDevice::fTimeDelta)
            .def_readonly("cam_pos", &CRenderDevice::vCameraPosition)
            .def_readonly("cam_dir", &CRenderDevice::vCameraDirection)
            .def_readonly("cam_top", &CRenderDevice::vCameraTop)
            .def_readonly("cam_right", &CRenderDevice::vCameraRight)
            //			.def_readonly("view",					&CRenderDevice::mView)
            //			.def_readonly("projection",				&CRenderDevice::mProject)
            //			.def_readonly("full_transform",			&CRenderDevice::mFullTransform)
            .def_readonly("fov", &CRenderDevice::fFOV)
            .def_readonly("aspect_ratio", &CRenderDevice::fASPECT)
            .def_readonly("precache_frame", &CRenderDevice::dwPrecacheFrame)
            .def_readonly("frame", &CRenderDevice::dwFrame)
            .def("time_global", +[](const CRenderDevice* self)
            {
                return (self->dwTimeGlobal);
            })
            .def("is_paused", +[](CRenderDevice* device)
            {
                return device->Paused();
            })
            .def("pause", +[](CRenderDevice* device, bool b)
            {
                device->Pause(b, TRUE, FALSE, "set_device_paused_script");
            }),

        def("app_ready", +[]()
        {
            return g_pGamePersistent->IsLoaded();
        }),
        def("device", +[]()
        {
            return &Device;
        }),
        def("time_global", +[]()
        {
            return Device.dwTimeGlobal;
        }),
        def("time_global_async", +[]()
        {
            return Device.TimerAsync_MMT();
        })
    ];
};

void CLoadScreenRenderer::Start(bool b_user_input)
{
    Device.seqFrame.Add(this, 0);
    Device.seqRender.Add(this, 0);
    m_registered = true;
    m_need_user_input = b_user_input;

    g_pGamePersistent->ShowLoadingScreen(true);
    g_pGamePersistent->LoadBegin();
}

void CLoadScreenRenderer::Stop()
{
    if (!m_registered)
        return;
    Device.seqFrame.Remove(this);
    Device.seqRender.Remove(this);

    m_registered = false;
    m_need_user_input = false;

    g_pGamePersistent->ShowLoadingScreen(false);
    g_pGamePersistent->LoadEnd();
}

void CLoadScreenRenderer::OnFrame()
{
    g_pGamePersistent->LoadStage(false);
}

void CLoadScreenRenderer::OnRender()
{
    g_pGamePersistent->load_draw_internal();
}
