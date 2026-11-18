#include "stdafx.h"

#include "xrSdk.h"

#include "Engine/xrEngine/x_ray.h"
#include "Engine/xrEngine/embed/embed.h" // net1172
#include "Engine/xrEngine/api/sound/Sound.h" // net1175: xrSound_Module()
#include "Engine/xrEngine/SdkCamera.h"
#include "Engine/xrEngine/Stats.h"
#include "Engine/xrEngine/Engine.h" // Engine.Sheduler
#include "Game/xrGame/xrGame.h"
#include "Engine/xrEngine/api/render/xrRender.h"

#include <SDL.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

#include "Core/xrCore/CrashReport.h" // net972: дамп перед выходом при смерти движка
#include "Core/xrCore/Debug/StackTrace.h" // BuildStackTrace(PCONTEXT) for the hang dump

// Always request high performance GPU - same contract as xr_3da/entry_point.cpp,
// and it must live in the module that the OS loads first for the process.
extern "C"
{
XR_EXPORT u32 NvOptimusEnablement = 0x00000001;            // NVIDIA Optimus
XR_EXPORT u32 AmdPowerXpressRequestHighPerformance = 0x00000001; // AMD PowerXpress
}

namespace
{
// net774 (A3.0): набор модулей рендера - XR_RENDERERS (xray_build.props); без него (CMake) - все.
// net1170 (F4a): остались два модуля - xrRender (DG: Diligent, d3d12/vulkan) и xrRenderNull; GL и старый R4 сняты
#ifndef XR_RENDERERS_SELECTED
#   ifdef XR_PLATFORM_WINDOWS
#       define XR_WITH_RENDER_DG
#   endif
#endif

RendererModuleList s_render_modules =
{
#if defined(XR_PLATFORM_WINDOWS) && defined(XR_WITH_RENDER_DG)
    xray::render::render_dg::GetRendererModule(), // net418 (B4)
#endif
#if defined(XR_PLATFORM_WINDOWS) && defined(XR_WITH_RENDER_NG)
    xray::render::render_ng::GetRendererModule(), // net1372 (NG0): рендер нового поколения, ключ -rng
#endif
};

CApplication* s_app = nullptr;
xr::Engine* s_engine = nullptr; // net1172 (F5.1): движок поднимает API встраивания, s_app = &s_engine->App()
std::atomic<bool> s_dead{false};

// --- поток движка -----------------------------------------------------------
//
// Движок живёт в СВОЁМ потоке, а не в кадре Qt. Пока кадры качались из
// QTimer(0) хоста, любая работа интерфейса - перерисовка превью, разбор
// скелета, сборка мусора Python - была пропущенными кадрами движка, и наоборот:
// кадр движка держал интерфейс. В диспетчере задач это один python.exe, но
// потоков в нём много - рабочие TaskManager, звук, физика; последовательным
// был только сам цикл кадра. Теперь и он отдельный.
//
// Всё, что трогает движок снаружи (xrsdk_npc_*, xrsdk_camera_* и прочее),
// проходит через SdkGate: один владелец за раз, поток движка держит ворота
// на время кадра, вызов из хоста ждёт конца кадра. Исключение - xrsdk_push_*:
// SDL_PushEvent потокобезопасен сам, а ждать кадр на каждое движение мыши -
// это задержка ввода.
//
// Ждём не WaitForSingleObject, а MsgWaitForMultipleObjectsEx с QS_SENDMESSAGE.
// Окно вьюпорта принадлежит потоку Qt, а DXGI из Present/ResizeBuffers умеет
// слать этому окну сообщения через SendMessage - и ждать ответа. Если поток
// Qt в этот момент стоит в воротах, ожидая конца кадра, - взаимная блокировка.
// QS_SENDMESSAGE будит ожидание на присланном сообщении, PeekMessage(PM_NOREMOVE)
// его обрабатывает, и ожидание продолжается.
#if defined(XR_PLATFORM_WINDOWS)
HANDLE s_gate = nullptr;   // mutex; рекурсивный для владельца, как и нужно

void GateAcquire()
{
    for (;;)
    {
        const DWORD wait = MsgWaitForMultipleObjectsEx(1, &s_gate, INFINITE, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED_0)
            return;
        MSG msg;
        PeekMessage(&msg, nullptr, 0, 0, PM_NOREMOVE);   // отдаёт присланные сообщения
    }
}
void GateRelease() { ReleaseMutex(s_gate); }
#else
std::recursive_mutex s_gate;
void GateAcquire() { s_gate.lock(); }
void GateRelease() { s_gate.unlock(); }
#endif

std::atomic<int> s_waiting{0};   // сколько вызовов хоста ждут ворота

// Когда хост отпустил ворота в последний раз, тики steady_clock. Панель зовёт
// движок сериями - список соседей, потом по строке на каждого, - и если между
// вызовами поток движка успевает взять ворота, каждый вызов серии ждёт целый
// кадр: десять вызовов - десять кадров задержки интерфейса. Поэтому после
// вызова хоста движок ещё чуть-чуть придерживает следующий кадр.
std::atomic<long long> s_host_released{0};
constexpr long long HOST_GRACE_US = 300;
std::thread::id s_engine_thread;   // чтобы свой же кадр за вызов хоста не считать

struct SdkGate
{
    SdkGate()
    {
        s_waiting.fetch_add(1, std::memory_order_acq_rel);
        GateAcquire();
        s_waiting.fetch_sub(1, std::memory_order_acq_rel);
    }
    ~SdkGate()
    {
        if (std::this_thread::get_id() != s_engine_thread)
            s_host_released.store(NowUs(), std::memory_order_release);
        GateRelease();
    }
    static long long NowUs()
    {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    SdkGate(const SdkGate&) = delete;
    SdkGate& operator=(const SdkGate&) = delete;
};

std::thread s_thread;
std::atomic<bool> s_stop_requested{false};
// net566: команды консоли SDK - сохранить user.ltx через 2 с после последней (настройки не терялись при закрытии
// SDK или падении); 0 - нечего сохранять
std::atomic<long long> s_cfg_save_at_us{0};
std::atomic<bool> s_running{false};      // поток движка крутит кадры
std::atomic<bool> s_exit_requested{false};
std::atomic<bool> s_cursor_visible{false};
// Состояние для хоста: 0 - не запущен, 1 - стартует, 2 - крутит кадры,
// -1 - упал. Старт асинхронный, и хост по нему решает, что показывать.
std::atomic<int> s_state{0};

// Снимок для телеметрии хоста: fps, уровень, готовность и позиция актёра.
// Пишется потоком движка после каждого кадра, читается хостом без ворот.
// Раньше телеметрия делала три вызова под воротами четыре раза в секунду, и
// каждый ждал конца кадра - по 25 мс потока интерфейса на каждый опрос.
struct SdkSnapshot
{
    float fps{};
    float actor[3]{};
    bool actor_ready{};
    char level[64]{};
};
std::mutex s_snapshot_lock;
SdkSnapshot s_snapshot;

// Frame profile, published the same way as the snapshot above and for the
// same reason. Reading it through the gate made the ENGINE wait for the host:
// if Windows preempted the Qt thread while it held the gate, the engine stood
// still for a scheduling quantum. Measured: 8-13 ms spikes that landed on
// whatever the game happened to be updating - and vanished entirely in a
// standalone run (worst object 4.1 ms over 300 frames).
std::mutex s_profile_lock;
std::string s_profile_text;
std::atomic<unsigned> s_profile_frame{0};
std::atomic<bool> s_profile_wanted{false};

void TakeProfileSnapshot()
{
    auto* stats = Device.Statistics();
    if (!stats)
        return;

    const bool wanted = s_profile_wanted.load(std::memory_order_acquire);
    if (stats->ExternalGather() != wanted)
        stats->RequestExternalGather(wanted);
    if (!wanted)
        return;

    std::string text;
    for (const auto& line : stats->Lines())
    {
        text += line.c_str();
        text += '\n';
    }

    std::lock_guard<std::mutex> lock(s_profile_lock);
    s_profile_text.swap(text);
    s_profile_frame.store(stats->LinesFrame(), std::memory_order_release);
}

void TakeSnapshot()
{
    SdkSnapshot snap;
    snap.fps = SdkFps();
    xr_strcpy(snap.level, SdkLevelName() ? SdkLevelName() : "");
    snap.actor_ready = xrGameActorReady();
    if (snap.actor_ready)
        xrGameActorGetPosition(snap.actor);
    std::lock_guard<std::mutex> lock(s_snapshot_lock);
    s_snapshot = snap;
}

// Сколько поток движка ждал ворота перед кадром и сколько шёл сам кадр -
// максимумы с последнего опроса, в микросекундах. Хост читает их своим
// сторожем фризов: «движок ждал хоста 23 мс» вместе со списком вызовов DLL за
// этот же такт называет виновника.
std::atomic<u32> s_stat_wait_us{0};
std::atomic<u32> s_stat_frame_us{0};
// steady_clock ticks (us) when the current engine frame began; 0 between frames.
std::atomic<long long> s_frame_begin_us{0};

void StatMax(std::atomic<u32>& stat, u32 value)
{
    u32 current = stat.load(std::memory_order_relaxed);
    while (value > current && !stat.compare_exchange_weak(current, value, std::memory_order_relaxed))
    {
    }
}

// Stamped into SDL_MouseMotionEvent::which (and the button/wheel equivalents)
// on everything this bridge injects. Real devices report their own instance id,
// starting at 0, so the value only has to be one no device will produce.
constexpr Uint32 SDK_HOST_MOUSE = 0x58525344u; // 'XRSD'

// The engine adopts the host's window, so SDL keeps subclassing its WndProc and
// keeps queueing the real pointer's events - including relative motion, which
// CInput::MouseUpdate() feeds straight into IR_OnMouseMove. The camera then
// turns whenever the pointer merely passes over the widget, and during capture
// it turns twice: once from the warp and once from the delta the host computed.
// The host is the only input source by contract (see the -i flag), so drop
// every pointer event that did not come from it. SDL's internal mouse state is
// updated before the filter runs, so SDL_GetMouseState() - and with it the
// in-game cursor in dialogs - keeps working.
int SDLCALL HostMouseFilter(void*, SDL_Event* event)
{
    switch (event->type)
    {
    case SDL_MOUSEMOTION: return event->motion.which == SDK_HOST_MOUSE;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: return event->button.which == SDK_HOST_MOUSE;
    case SDL_MOUSEWHEEL: return event->wheel.which == SDK_HOST_MOUSE;
    default: return 1;
    }
}

bool ExecuteConsole(const char* command)
{
    // ExecuteConsoleCommand() lives in xrEngine and does the Console null check.
    return s_app && ExecuteConsoleCommand(command);
}
} // namespace

#if defined(XR_PLATFORM_WINDOWS)
namespace
{
// Runs while the faulting frame is still on the stack, so BuildStackTrace() can
// walk it. Symbols come from the .pdb files sitting next to the DLLs.
int EngineExceptionFilter(EXCEPTION_POINTERS* ep, pcstr stage)
{
    // Latch here, in the FILTER, not in the handler below. Once the engine
    // faults hard enough its stack is unusable, and unwinding to the handler
    // can itself fault - which re-enters this filter and never reaches the
    // assignment. That is how one real fault turned into 330 identical lines
    // at address 0 and a log truncated mid-write.
    if (s_dead)
        return EXCEPTION_CONTINUE_SEARCH;
    s_dead = true;

    Msg("! xrSdk: unhandled exception 0x%08X at %p during %s",
        ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress, stage);

    // The filter runs before unwinding, so the faulting frames are still live
    // and the walk from here reaches them. BuildStackTrace() itself is not
    // exported from xrCore, but xrDebug::LogStackTrace() is.
    xrDebug::LogStackTrace("! xrSdk: stack of the faulting frame");

    FlushLog();

    // net972: движок мёртв (FATAL/R_ASSERT с «Отмена» или падение) - SDK закрывается сам, а не висит до снятия
    // процесса: дамп - помощником (как у сторожа зависаний, без остановки своего процесса), лог, выход процесса.
    // Восстановление на месте не пробуем: после падения в кадре половина движка в неизвестном состоянии, а
    // остановка (End) на нём падала второй раз или висла (замок xrDebug остаётся взятым - SEH не зовёт деструкторы).
    xray::crash::CaptureHang(stage);
    Msg("! xrSdk: the engine died during %s - the SDK process exits (log and dump above)", stage);
    FlushLog();
    // net1021: не молча - окно с причиной до выхода (без владельца: поток интерфейса может ждать движок у ворот).
    // Модуль и смещение места падения - по адресу исключения; полный стек - в логе
    {
        char module[MAX_PATH] = "?";
        HMODULE hm = nullptr;
        const void* addr = ep->ExceptionRecord->ExceptionAddress;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCSTR>(addr), &hm) && hm)
        {
            GetModuleFileNameA(hm, module, MAX_PATH);
            if (const char* slash = strrchr(module, '\\'))
                memmove(module, slash + 1, strlen(slash + 1) + 1);
        }
        char text[1024];
        sprintf_s(text, "The engine crashed during %s.\n\nException 0x%08X in %s + 0x%llX.\n\n"
            "The SDK will close. Full stack and dump - in the engine log (_appdata_\\logs, last openxray_*.log).",
            stage, unsigned(ep->ExceptionRecord->ExceptionCode), module,
            hm ? (unsigned long long)(static_cast<const char*>(addr) - reinterpret_cast<const char*>(hm)) : 0ull);
        MessageBoxA(nullptr, text, "X-Ray SDK - engine crash", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    }
    TerminateProcess(GetCurrentProcess(), 1);
    return EXCEPTION_EXECUTE_HANDLER;
}

// net663: вызовы правки из потока интерфейса (выбор, перетаскивание) - без защиты исключение уходило в ctypes
// («OSError: access violation writing 0x0» в xrsdk_drag_to), оттуда в обработчик событий Qt, и Qt ронял весь
// процесс (дамп python.exe 07.10 07:54) - без строки в логе движка. Теперь: стек места падения в лог (фильтр идёт
// до раскрутки), вызов возвращает неудачу, движок живёт. Движок не помечаем мёртвым - падение в одном объекте
std::atomic<int> s_host_faults{0};
int HostExceptionFilter(EXCEPTION_POINTERS* ep, pcstr call)
{
    if (s_host_faults.fetch_add(1, std::memory_order_relaxed) < 8)
    {
        const EXCEPTION_RECORD* r = ep->ExceptionRecord;
        Msg("! xrSdk: exception 0x%08X at %p in %s (%s 0x%p)", r->ExceptionCode, r->ExceptionAddress, call,
            r->NumberParameters > 0 && r->ExceptionInformation[0] ? "writing" : "reading",
            r->NumberParameters > 1 ? reinterpret_cast<void*>(r->ExceptionInformation[1]) : nullptr);
        xrDebug::LogStackTrace("! xrSdk: stack of the faulting host call");
        FlushLog();
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

bool GuardedPick(float nx, float ny, u32* id, float* pos3)
{
    __try { return xrGamePick(nx, ny, id, pos3); }
    __except (HostExceptionFilter(GetExceptionInformation(), "xrsdk_pick")) { return false; }
}
bool GuardedSelect(u32 id)
{
    __try { return xrGameSelect(id); }
    __except (HostExceptionFilter(GetExceptionInformation(), "xrsdk_select")) { return false; }
}
bool GuardedDragBegin(float nx, float ny, int mode, int axis)
{
    __try { return xrGameDragBegin(nx, ny, mode, axis); }
    __except (HostExceptionFilter(GetExceptionInformation(), "xrsdk_drag_begin")) { return false; }
}
bool GuardedDragTo(float nx, float ny, float* out9)
{
    __try { return xrGameDragTo(nx, ny, out9); }
    __except (HostExceptionFilter(GetExceptionInformation(), "xrsdk_drag_to")) { return false; }
}
void GuardedDragEnd()
{
    __try { xrGameDragEnd(); }
    __except (HostExceptionFilter(GetExceptionInformation(), "xrsdk_drag_end")) {}
}
u32 GuardedNpcInfo(u32 id, char* buffer, u32 size)
{
    __try { return xrGameNpcInfo(id, buffer, size); }
    __except (HostExceptionFilter(GetExceptionInformation(), "xrsdk_npc_info")) { return 0; }
}
} // namespace
#else
namespace
{
bool GuardedPick(float nx, float ny, u32* id, float* pos3) { return xrGamePick(nx, ny, id, pos3); }
bool GuardedSelect(u32 id) { return xrGameSelect(id); }
bool GuardedDragBegin(float nx, float ny, int mode, int axis) { return xrGameDragBegin(nx, ny, mode, axis); }
bool GuardedDragTo(float nx, float ny, float* out9) { return xrGameDragTo(nx, ny, out9); }
void GuardedDragEnd() { xrGameDragEnd(); }
u32 GuardedNpcInfo(u32 id, char* buffer, u32 size) { return xrGameNpcInfo(id, buffer, size); }
} // namespace
#endif

namespace
{
// Старт, кадр и остановка - тела прежних xrsdk_start/frame/stop, теперь
// зовутся из потока движка. __try не уживается в одной функции с объектами,
// у которых есть деструкторы (C2712), поэтому каждое - отдельной функцией
// без таких объектов.
// Публикация - под воротами: хост берёт их перед каждым вызовом, и после
// этого видит s_app целиком. Отдельной функцией, потому что в StartHere
// стоит __try, а SdkGate - объект с деструктором (C2712).
void PublishApp(CApplication* app)
{
    SdkGate gate;
    s_app = app;
}

int StartHere(void* hostWindow, const char* commandLine)
{
    if (!commandLine)
        commandLine = "";

    // Must happen before CApplication is constructed: its constructor runs all
    // the way through CRenderDevice::Initialize(), which is where the window is
    // adopted, and it reads Device.IsEmbedded() to decide about the splash
    // screen and the process-wide crash handlers.
    // net1172 (F5.1): окно хоста и ключи - через xr::EngineDesc (Engine/xrEngine/embed); SetHostWindowHandle зовёт
    // Engine::Create
    auto* game = strstr(commandLine, "-nogame") ? nullptr : &xrGame;
    xr::EngineDesc desc;
    desc.command_line = commandLine;
    desc.host_window = hostWindow;

    // Guarded exactly like the frame below, and for the same reason. Everything
    // heavy happens in here - the render device, the render target, every
    // blender and shader the set declares - and until now a fault in any of it
    // came back to the host as a bare access violation: no dialog, no stack, an
    // engine log cut off mid-word. "A silent crash with no errors" is not a
    // property of the bug, it is a property of the missing handler.
    // В s_app - только готовое приложение, в самом конце. Пока идёт старт,
    // ворота свободны, а хост по своим таймерам уже зовёт xrsdk_*; каждый из
    // них первым делом смотрит на s_app и при нуле выходит - так старт не
    // держит поток интерфейса, и окно хоста рисуется, пока движок поднимается.
    CApplication* app = nullptr;
#if defined(XR_PLATFORM_WINDOWS)
    __try
    {
        s_engine = xr::Engine::Create(desc, game, s_render_modules, xrSound_Module());
        app = &s_engine->App();
        s_engine->Begin();
    }
    __except (EngineExceptionFilter(GetExceptionInformation(), "engine start"))
    {
        s_dead = true;
        return 0;
    }
#else
    s_engine = xr::Engine::Create(desc, game, s_render_modules, xrSound_Module());
    app = &s_engine->App();
    s_engine->Begin();
#endif

    // After Begin(): SDL is initialised by then, and nothing in the engine
    // installs a filter of its own to displace.
    SDL_SetEventFilter(HostMouseFilter, nullptr);

    // Начальное состояние редактора. Именно здесь, а не в конструкторе `ide`:
    // тот отрабатывает при статической инициализации `Device`, задолго до того,
    // как InitSettings() увидит "-sdk" в командной строке. Панель создаётся
    // тоже здесь, а не глобально: ide_tool в конструкторе трогает Device, и
    // порядок статической инициализации между модулями не определён.
    // Панель живёт в xrGame: ImGui слинкован туда (там же CHudTuner), а в
    // xrSdk - нет, и тянуть его сюда только ради одного окна незачем. Заодно
    // панель стоит рядом с выделением, которое она показывает.
    if (SdkMode)
    {
        xrGameSdkPanel(true);
        Device.editor().SetState(xray::editor::ide::visible_state::light);
    }

    // The host restarts the engine by unloading this DLL and loading it again,
    // which is only safe if the unload really happens: every engine singleton
    // is a static inside these modules. If this ever prints anything but #1,
    // the DLL stayed resident and the second engine inherited the first one's
    // globals - which is exactly the shape of "the second resource set crashes
    // where a cold start of the same set does not".
    static int s_starts = 0;
    Msg("* xrSdk: engine start #%d in this process, on its own thread", ++s_starts);

    PublishApp(app);
    return 1;
}

void FrameHere()
{
#if defined(XR_PLATFORM_WINDOWS)
    __try
    {
        // Before the frame: the light rides the camera the frame is about to
        // render, so setting it here costs nothing and never lags a frame.
        SdkLightFrame();
        s_app->Frame();
    }
    __except (EngineExceptionFilter(GetExceptionInformation(), "the engine frame"))
    {
        s_dead = true;
    }
#else
    SdkLightFrame();
    s_app->Frame();
#endif
}

#if defined(XR_PLATFORM_WINDOWS)
// Остановка после падения: движок уже сломан, и End() на нём может упасть
// второй раз. Первый фильтр такое не ловит (s_dead уже взведён), а
// пропустить исключение из потока - убить процесс без лога.
int StopExceptionFilter(EXCEPTION_POINTERS* ep)
{
    Msg("! xrSdk: unhandled exception 0x%08X at %p during engine stop",
        ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
    xrDebug::LogStackTrace("! xrSdk: stack of the faulting frame");
    FlushLog();
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

void StopHere()
{
    if (!s_app)
        return;

    SDL_SetEventFilter(nullptr, nullptr);
    SdkLightShutdown();
    // До End(): деструктор ide_tool снимает себя с учёта в Device.editor().
    xrGameSdkPanel(false);
    // До End(): дальше звук разбирается, а очередь задач его ещё доигрывает.
    xrGameSdkShutdown();
    s_app = nullptr;
    delete s_engine; // End() + CApplication
    s_engine = nullptr;
}

void StopHereGuarded()
{
#if defined(XR_PLATFORM_WINDOWS)
    __try
    {
        StopHere();
    }
    __except (StopExceptionFilter(GetExceptionInformation()))
    {
        s_app = nullptr;
        s_engine = nullptr;
    }
#else
    StopHere();
#endif
}

struct StartRequest
{
    void* window;
    std::string commandLine;
};

// Поток движка: старт, кадры до остановки, остановка. Всё на одном потоке -
// TaskManager регистрирует создавший его поток рабочим, и звать кадры с
// другого нельзя.
void EngineThread(StartRequest* request)
{
    s_engine_thread = std::this_thread::get_id();
    // Старт - без ворот, см. StartHere: хост в это время не должен стоять.
    const bool started = StartHere(request->window, request->commandLine.c_str()) != 0;
    delete request;
    if (!started)
    {
        s_state = -1;
        return;
    }

    s_running = true;
    s_state = 2;
    while (!s_stop_requested && !s_dead)
    {
        {
            const auto before = std::chrono::steady_clock::now();
            SdkGate gate;
            const auto begin = std::chrono::steady_clock::now();
            s_frame_begin_us.store(std::chrono::duration_cast<std::chrono::microseconds>(begin.time_since_epoch()).count(), std::memory_order_release);
            FrameHere();
            s_frame_begin_us.store(0, std::memory_order_release);
            const auto end = std::chrono::steady_clock::now();
            StatMax(s_stat_wait_us, u32(std::chrono::duration_cast<std::chrono::microseconds>(begin - before).count()));
            StatMax(s_stat_frame_us, u32(std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count()));
            // Перепись ворот раз в секунду: сколько поток движка ждал хоста
            // (интерфейс SDK держит SdkGate) и сколько шёл сам кадр. Если при
            // втором игроке кадры редкие, а wait большой - движок стоит в
            // воротах, а не в рендере.
            {
                static long long s_report_us = 0;
                static u32 s_frames = 0;
                static long long s_wait_us = 0, s_frame_us = 0;
                const long long now_us = SdkGate::NowUs();
                ++s_frames;
                s_wait_us += std::chrono::duration_cast<std::chrono::microseconds>(begin - before).count();
                s_frame_us += std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count();
                if (now_us - s_report_us >= 1000000)
                {
                    if (s_report_us)
                        DiagMsg("~ sdk gate census: frames=%u in %u ms, wait=%u ms, frame=%u ms", s_frames,
                            u32((now_us - s_report_us) / 1000), u32(s_wait_us / 1000), u32(s_frame_us / 1000));
                    s_report_us = now_us;
                    s_frames = 0;
                    s_wait_us = s_frame_us = 0;
                }
            }
            if (s_app && s_app->ExitRequested())
                s_exit_requested = true;
            if (const long long at = s_cfg_save_at_us.load(std::memory_order_acquire); at && SdkGate::NowUs() >= at && !s_dead)
            {
                s_cfg_save_at_us = 0;
                ExecuteConsoleCommand("cfg_save");
            }
            // Снимок для хоста: он спрашивает про курсор каждый такт, а
            // ждать ради этого конец кадра - держать поток интерфейса в
            // воротах большую часть времени.
            s_cursor_visible = !s_dead && xrGameUICursorVisible();
            if (!s_dead)
                TakeSnapshot();
                TakeProfileSnapshot();
        }
        // Передача хода. Мьютекс не справедлив: отпустив его, этот поток
        // тут же взял бы его снова, и вызов хоста ждал бы не конец кадра, а
        // удачу. Пока кто-то ждёт - уступаем; после вызова хоста ещё
        // придерживаем кадр на HOST_GRACE_US, чтобы серия вызовов прошла
        // одним махом. Всё это - доли миллисекунды: кадр важнее.
        const long long deadline = SdkGate::NowUs() + 1000;   // не дольше миллисекунды
        while (SdkGate::NowUs() < deadline)
        {
            const bool waiting = s_waiting.load(std::memory_order_acquire) > 0;
            const bool grace = SdkGate::NowUs() - s_host_released.load(std::memory_order_acquire) < HOST_GRACE_US;
            if (!waiting && !grace)
                break;
            std::this_thread::yield();
        }
    }
    s_running = false;
    s_state = s_dead ? -1 : 0;

    // И после падения тоже: End() гасит рабочие потоки TaskManager и звук.
    // Без него выгрузка DLL ждала их вечно - окно закрылось, процесс остался.
    // Второе падение внутри End() ловит свой фильтр.
    // net594: этапы остановки - в лог сразу на диск (зависание при закрытии SDK: видно, на каком встали)
    Msg("* xrSdk: engine loop left (%s)", s_dead ? "dead" : "stop requested");
    FlushLog();
    SdkGate gate;
    if (!s_dead) // net566: настройки - при выходе тоже
        ExecuteConsoleCommand("cfg_save");
    Msg("* xrSdk: config saved, stopping engine");
    FlushLog();
    StopHereGuarded();
    Msg("* xrSdk: engine stopped");
    FlushLog();
}

// Ждать событие из потока хоста, отдавая присланные сообщения окну: старт и
// остановка движка на своём потоке трогают окно вьюпорта через SDL и DXGI.
template <typename Ready>
void WaitPumping(Ready ready)
{
    while (!ready())
    {
#if defined(XR_PLATFORM_WINDOWS)
        MsgWaitForMultipleObjectsEx(0, nullptr, 5, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE);
        MSG msg;
        PeekMessage(&msg, nullptr, 0, 0, PM_NOREMOVE);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
#endif
    }
}
} // namespace

int xrsdk_start(void* hostWindow, const char* commandLine)
{
    // s_dead too: once a start has faulted, the half-built CApplication is
    // still hanging off s_app and must not be touched again.
    if (s_app || s_dead || s_thread.joinable())
        return 0;

#if defined(XR_PLATFORM_WINDOWS)
    if (!s_gate)
        s_gate = CreateMutexW(nullptr, FALSE, nullptr);
#endif
    s_stop_requested = false;
    s_exit_requested = false;

    // Не ждём. Старт движка - секунды (рендер, шейдеры, звук), и всё это
    // время окно хоста должно жить: рисовать заставку, отвечать на события.
    // Готовность хост читает через xrsdk_start_state.
    s_state = 1;
    auto* request = new StartRequest{ hostWindow, commandLine ? commandLine : "" };
    s_thread = std::thread(EngineThread, request);
    return 1;
}

int xrsdk_start_state(void)
{
    return s_state.load(std::memory_order_acquire);
}

void xrsdk_frame(void)
{
    // Кадры качает поток движка. Вызов остался ради хоста: ему по-прежнему
    // есть что делать в своём такте (полёт камеры, захват ввода), и это
    // подходящее место проверить, жив ли движок.
}

int xrsdk_snapshot(float* out4, char* level, int size)
{
    // Без ворот: снимок с последнего кадра.
    std::lock_guard<std::mutex> lock(s_snapshot_lock);
    if (out4)
    {
        out4[0] = s_snapshot.fps;
        out4[1] = s_snapshot.actor[0];
        out4[2] = s_snapshot.actor[1];
        out4[3] = s_snapshot.actor[2];
    }
    if (level && size > 0)
    {
        xr_strcpy(level, size_t(size), s_snapshot.level);
    }
    return (s_running && s_snapshot.actor_ready) ? 1 : 0;
}

int xrsdk_frame_stats(float* out2)
{
    if (!out2)
        return 0;
    out2[0] = float(s_stat_wait_us.exchange(0)) / 1000.f;
    out2[1] = float(s_stat_frame_us.exchange(0)) / 1000.f;
    return s_running ? 1 : 0;
}

void xrsdk_profile_enable(int on)
{
    // No gate: the engine thread picks this up at the end of its next frame.
    s_profile_wanted.store(on != 0, std::memory_order_release);
}

unsigned xrsdk_frame_profile(char* out, int size)
{
    if (!out || size <= 0)
        return 0;
    out[0] = 0;
    if (!s_app || s_dead)
        return 0;

    // No gate: read the copy the engine thread published after its last frame.
    unsigned frame;
    {
        std::lock_guard<std::mutex> lock(s_profile_lock);
        const int len = int(std::min(s_profile_text.size(), size_t(size - 1)));
        memcpy(out, s_profile_text.data(), size_t(len));
        out[len] = 0;
        frame = s_profile_frame.load(std::memory_order_acquire);
    }

    // The reader has seen this window's worst frame - start a new one. Racy by
    // design: at worst one peak is attributed to the neighbouring window.
    Engine.Sheduler.ResetPeakStatistics();
    return frame;
}

int xrsdk_frame_running_ms(void)
{
    const long long begin = s_frame_begin_us.load(std::memory_order_acquire);
    if (!begin)
        return 0;
    const long long now = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    return int((now - begin) / 1000);
}

int xrsdk_dump_engine_stack(const char* reason)
{
#if defined(XR_PLATFORM_WINDOWS)
    if (!s_thread.joinable() || std::this_thread::get_id() == s_engine_thread)
        return 0;
    HANDLE thread = static_cast<HANDLE>(s_thread.native_handle());
    // Capture the context while suspended, but walk and log after resuming:
    // the walk allocates and logs, and the engine thread may be parked inside
    // the allocator or the log lock. For a hung thread the stack is stable.
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(thread) == DWORD(-1))
        return 0;
    const BOOL got = GetThreadContext(thread, &ctx);
    ResumeThread(thread);
    if (!got)
        return 0;
    xr_vector<xr_string> frames = BuildStackTrace(&ctx, 256);
    Msg("! xrSdk: engine thread stack (%s), frame running for %d ms:", reason ? reason : "", xrsdk_frame_running_ms());
    for (const auto& f : frames)
        Msg("%s", f.c_str());
    FlushLog();
    return int(frames.size());
#else
    (void)reason;
    return 0;
#endif
}

int xrsdk_alive(void)
{
    return (s_app && !s_dead) ? 1 : 0;
}

int xrsdk_exit_requested(void)
{
    if (s_dead)
        return 1;
    return s_exit_requested ? 1 : 0;
}

void xrsdk_stop(void)
{
    if (!s_thread.joinable())
        return;

    s_stop_requested = true;
    Msg("* xrSdk: stop requested");
    FlushLog();
    // Поток движка завершает кадр, останавливает движок и выходит. Ждём его,
    // отдавая окну присланные сообщения - End() разбирает окно через SDL.
    // net594: SDK иногда не закрывался (процесс снимали вручную) - лог без хвоста. Ждём с отметками: каждые 10 с -
    // стек потока движка в лог; через 60 с - выход процесса (стек уже записан, user.ltx сохраняется до остановки)
    std::atomic<bool> joined{false};
    std::thread joiner([&] { s_thread.join(); joined = true; });
    const auto t0 = std::chrono::steady_clock::now();
    int dumps = 0;
    WaitPumping([&] {
        if (joined.load())
            return true;
        const auto waited = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t0).count();
        if (waited >= 10 * (dumps + 1) && dumps < 6)
        {
            ++dumps;
            Msg("! xrSdk: engine stop takes %d s (running %d, dead %d)", int(waited), int(s_running.load()), int(s_dead));
            xrsdk_dump_engine_stack("stop");
            FlushLog();
        }
#if defined(XR_PLATFORM_WINDOWS)
        if (waited >= 60)
        {
            Msg("! xrSdk: engine did not stop in 60 s - terminating the process");
            FlushLog();
            TerminateProcess(GetCurrentProcess(), 3);
        }
#endif
        return false;
    });
    joiner.join();
#if defined(XR_PLATFORM_WINDOWS)
    if (s_gate)
    {
        CloseHandle(s_gate);
        s_gate = nullptr;
    }
#endif
}

int xrsdk_console(const char* command)
{
    SdkGate gate;
    const bool ok = ExecuteConsole(command);
    // net566: изменённая настройка - в user.ltx (отложенно, пачка команд - одно сохранение)
    if (ok && command && strncmp(command, "cfg_", 4) != 0 && strchr(command, ' '))
        s_cfg_save_at_us = SdkGate::NowUs() + 2000000;
    return ok ? 1 : 0;
}

int xrsdk_lua(const char* chunk)
{
    SdkGate gate;
    if (!chunk || !*chunk)
        return 0;

    // 'run_string' is registered by xrGame (console_commands.cpp) and keeps the
    // argument's case, unlike most console commands.
    string4096 line;
    xr_sprintf(line, "run_string %s", chunk);
    return ExecuteConsole(line) ? 1 : 0;
}

// --- input bridge ---------------------------------------------------------

namespace
{
Uint32 HostWindowID()
{
    return Device.m_sdlWnd ? SDL_GetWindowID(Device.m_sdlWnd) : 0;
}
} // namespace

void xrsdk_push_key(int scancode, int down)
{
    if (!s_app || scancode <= 0 || scancode >= SDL_NUM_SCANCODES)
        return;

    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.timestamp = SDL_GetTicks();
    event.key.windowID = HostWindowID();
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.repeat = 0;
    event.key.keysym.scancode = static_cast<SDL_Scancode>(scancode);
    event.key.keysym.sym = SDL_GetKeyFromScancode(event.key.keysym.scancode);
    SDL_PushEvent(&event);
}

void xrsdk_push_text(const char* utf8)
{
    if (!s_app || !utf8 || !*utf8)
        return;

    SDL_Event event{};
    event.type = SDL_TEXTINPUT;
    event.text.timestamp = SDL_GetTicks();
    event.text.windowID = HostWindowID();
    SDL_strlcpy(event.text.text, utf8, sizeof(event.text.text));
    SDL_PushEvent(&event);
}

void xrsdk_push_mouse_motion(int x, int y, int dx, int dy)
{
    if (!s_app)
        return;

    SDL_Event event{};
    event.type = SDL_MOUSEMOTION;
    event.motion.timestamp = SDL_GetTicks();
    event.motion.windowID = HostWindowID();
    event.motion.which = SDK_HOST_MOUSE;
    event.motion.x = x;
    event.motion.y = y;
    event.motion.xrel = dx;
    event.motion.yrel = dy;
    SDL_PushEvent(&event);
}

void xrsdk_push_mouse_button(int button, int down, int x, int y)
{
    if (!s_app || button < 1)
        return;

    SDL_Event event{};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.timestamp = SDL_GetTicks();
    event.button.windowID = HostWindowID();
    event.button.which = SDK_HOST_MOUSE;
    event.button.button = static_cast<Uint8>(button);
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.button.clicks = 1;
    event.button.x = x;
    event.button.y = y;
    SDL_PushEvent(&event);
}

void xrsdk_push_mouse_wheel(int dx, int dy)
{
    static int s_wheel_log = 0; // net733: разбор «колесо не меняет оружие» - дошло ли от SDK
    if (s_wheel_log++ < 20)
        DiagMsg("~ wheel: sdk push dx=%d dy=%d app=%d", dx, dy, s_app ? 1 : 0);
    if (!s_app)
        return;

    SDL_Event event{};
    event.type = SDL_MOUSEWHEEL;
    event.wheel.timestamp = SDL_GetTicks();
    event.wheel.windowID = HostWindowID();
    event.wheel.which = SDK_HOST_MOUSE;
    event.wheel.x = dx;
    event.wheel.y = dy;
    // CInput::MouseUpdate() accumulates preciseX/preciseY for IR_OnMouseWheel
    // and only uses x/y for the raw axis state - leaving these at zero would
    // swallow every scroll.
    event.wheel.preciseX = static_cast<float>(dx);
    event.wheel.preciseY = static_cast<float>(dy);
    event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    SDL_PushEvent(&event);
}

int xrsdk_ui_cursor_visible(void)
{
    // Без ворот: снимок с последнего кадра, см. EngineThread.
    return (s_app && !s_dead && s_cursor_visible) ? 1 : 0;
}

void xrsdk_resize(int width, int height)
{
    SdkGate gate;
    if (!s_app || width <= 0 || height <= 0)
        return;

    // CRenderDevice::ProcessEvent() already handles SIZE_CHANGED and resizes
    // the swapchain, so there is nothing engine-side to add here.
    SDL_Event event{};
    event.type = SDL_WINDOWEVENT;
    event.window.timestamp = SDL_GetTicks();
    event.window.windowID = HostWindowID();
    event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    event.window.data1 = width;
    event.window.data2 = height;
    SDL_PushEvent(&event);
}

// --- camera & capture -----------------------------------------------------

int xrsdk_camera_attach(void)
{
    SdkGate gate;
    return (s_app && SdkCameraAttach()) ? 1 : 0;
}

void xrsdk_camera_detach(void)
{
    SdkGate gate;
    if (s_app)
        SdkCameraDetach();
}

int xrsdk_camera_attached(void)
{
    SdkGate gate;
    return (s_app && SdkCameraAttached()) ? 1 : 0;
}

int xrsdk_camera_set(float x, float y, float z, float h, float p, float b, float fov)
{
    SdkGate gate;
    if (!s_app)
        return 0;

    return SdkCameraSet(Fvector().set(x, y, z), Fvector().set(h, p, b), fov) ? 1 : 0;
}

int xrsdk_camera_get(float* out7)
{
    SdkGate gate;
    if (!s_app || !out7)
        return 0;

    Fvector position, hpb;
    float fov = 0.0f;
    if (!SdkCameraGet(position, hpb, fov))
        return 0;

    out7[0] = position.x; out7[1] = position.y; out7[2] = position.z;
    out7[3] = hpb.x;      out7[4] = hpb.y;      out7[5] = hpb.z;
    out7[6] = fov;
    return 1;
}

void xrsdk_screenshot(int mode, const char* name)
{
    SdkGate gate;
    if (s_app)
        SdkScreenshot(static_cast<u32>(mode), name);
}

// --- actor ----------------------------------------------------------------

int xrsdk_actor_ready(void)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorReady()) ? 1 : 0;
}

int xrsdk_actor_get_position(float* out3)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorGetPosition(out3)) ? 1 : 0;
}

int xrsdk_actor_set_position(float x, float y, float z)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorSetPosition(x, y, z)) ? 1 : 0;
}

int xrsdk_actor_get_direction(float* outHeading)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorGetDirection(outHeading)) ? 1 : 0;
}

int xrsdk_actor_set_visual(const char* visual)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorSetVisual(visual)) ? 1 : 0;
}

int xrsdk_level_list(char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(xrGameLevelList(buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

int xrsdk_actor_third_person(int on)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorThirdPerson(on != 0)) ? 1 : 0;
}

int xrsdk_actor_get_health(float* current, float* maximum)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorGetHealth(current, maximum)) ? 1 : 0;
}

int xrsdk_actor_set_health(float current, float maximum)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorSetHealth(current, maximum)) ? 1 : 0;
}

void xrsdk_hud_enable(int on)
{
    SdkGate gate;
    if (s_app && !s_dead)
        SdkHudEnable(on != 0);
}

int xrsdk_hud_enabled(void)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkHudEnabled()) ? 1 : 0;
}

int xrsdk_light_add(void)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkLightAdd() : -1;
}

int xrsdk_light_remove(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkLightRemove(id)) ? 1 : 0;
}

void xrsdk_light_clear(void)
{
    SdkGate gate;
    if (s_app && !s_dead)
        SdkLightClear();
}

int xrsdk_light_count(void)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkLightCount() : 0;
}

int xrsdk_light_exists(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkLightExists(id)) ? 1 : 0;
}

int xrsdk_light_configure(int id, int type, float r, float g, float b, float brightness,
    float range, float cone_degrees, int shadow)
{
    return (s_app && !s_dead &&
               SdkLightConfigure(id, type, r, g, b, brightness, range, cone_degrees, shadow != 0))
        ? 1
        : 0;
}

int xrsdk_light_place(int id, float x, float y, float z, float dx, float dy, float dz)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;

    Fvector position;
    position.set(x, y, z);
    Fvector direction;
    direction.set(dx, dy, dz);
    return SdkLightPlace(id, position, direction) ? 1 : 0;
}

int xrsdk_light_follow_camera(int id, int follow)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkLightFollowCamera(id, follow != 0)) ? 1 : 0;
}

int xrsdk_light_activate(int id, int on)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkLightActivate(id, on != 0)) ? 1 : 0;
}

int xrsdk_light_is_active(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkLightIsActive(id)) ? 1 : 0;
}

int xrsdk_light_get(int id, float* out6)
{
    SdkGate gate;
    if (!s_app || s_dead || !out6)
        return 0;

    Fvector position, direction;
    if (!SdkLightGetPosition(id, position, direction))
        return 0;

    out6[0] = position.x;
    out6[1] = position.y;
    out6[2] = position.z;
    out6[3] = direction.x;
    out6[4] = direction.y;
    out6[5] = direction.z;
    return 1;
}

// --- staging ---------------------------------------------------------------

int xrsdk_npc_spawn(const char* section, float x, float y, float z)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return -1;
    const u32 id = xrGameSpawnNpc(section, x, y, z);
    return (id == u32(-1)) ? -1 : static_cast<int>(id);
}

int xrsdk_npc_alive(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 && xrGameNpcAlive(static_cast<u32>(id))) ? 1 : 0;
}

int xrsdk_npc_position(int id, float* out3)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 && xrGameNpcGetPosition(static_cast<u32>(id), out3)) ? 1 : 0;
}

int xrsdk_npc_script(int id, int on)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 && xrGameNpcScriptControl(static_cast<u32>(id), on != 0)) ? 1 : 0;
}

int xrsdk_npc_has_animation(int id, const char* animation)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 && xrGameNpcHasAnimation(static_cast<u32>(id), animation)) ? 1 : 0;
}

int xrsdk_npc_action(int id, const char* animation, const float* move_to, const float* look_at)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 &&
               xrGameNpcAction(static_cast<u32>(id), animation, move_to, look_at))
        ? 1
        : 0;
}

int xrsdk_npc_clear(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 && xrGameNpcClearActions(static_cast<u32>(id))) ? 1 : 0;
}

int xrsdk_npc_info(int id, char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead || id < 0)
        return 0;
    return static_cast<int>(GuardedNpcInfo(static_cast<u32>(id), buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

int xrsdk_npc_animations(int id, char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead || id < 0)
        return 0;
    return static_cast<int>(xrGameNpcAnimations(static_cast<u32>(id), buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

// --- editor ---------------------------------------------------------------

int xrsdk_sdk_mode(void)
{
    SdkGate gate;
    return SdkMode ? 1 : 0;
}

int xrsdk_ide_state(void)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return -1;
    return static_cast<int>(Device.editor().GetState());
}

int xrsdk_ide_set_state(int state)
{
    SdkGate gate;
    if (!s_app || s_dead || state < 0 || state > 2)
        return 0;
    Device.editor().SetState(static_cast<xray::editor::ide::visible_state>(state));
    return 1;
}

int xrsdk_pick(float nx, float ny, int* out_id, float* out_pos3)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;

    u32 id = u32(-1);
    if (!GuardedPick(nx, ny, &id, out_pos3))
        return 0;
    if (out_id)
        *out_id = (id == u32(-1)) ? -1 : static_cast<int>(id);
    return 1;
}

int xrsdk_select(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && GuardedSelect(id < 0 ? u32(-1) : static_cast<u32>(id))) ? 1 : 0;
}

int xrsdk_selected(void)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return -1;
    const u32 id = xrGameSelected();
    return (id == u32(-1)) ? -1 : static_cast<int>(id);
}

int xrsdk_drag_begin(float nx, float ny, int mode, int axis)
{
    SdkGate gate;
    return (s_app && !s_dead && GuardedDragBegin(nx, ny, mode, axis)) ? 1 : 0;
}

int xrsdk_drag_to(float nx, float ny, float* out9)
{
    SdkGate gate;
    return (s_app && !s_dead && GuardedDragTo(nx, ny, out9)) ? 1 : 0;
}

void xrsdk_drag_end(void)
{
    SdkGate gate;
    if (s_app && !s_dead)
        GuardedDragEnd();
}

void xrsdk_drag_mode(int mode)
{
    SdkGate gate;
    if (s_app && !s_dead)
        xrGameSetDragMode(mode);
}

int xrsdk_object_transform(int id, float* out9)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameObjectTransform(static_cast<u32>(id), out9)) ? 1 : 0;
}

// --- постановка -----------------------------------------------------------

int xrsdk_npc_inventory(int id, char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead || id < 0)
        return 0;
    return static_cast<int>(xrGameNpcInventory(static_cast<u32>(id), buffer,
        size < 0 ? 0 : static_cast<u32>(size)));
}

int xrsdk_npc_set_health(int id, float health)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcSetHealth(static_cast<u32>(id), health)) ? 1 : 0;
}

int xrsdk_npc_get_health(int id, float* out)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcGetHealth(static_cast<u32>(id), out)) ? 1 : 0;
}

int xrsdk_npc_set_visual(int id, const char* visual)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcSetVisual(static_cast<u32>(id), visual)) ? 1 : 0;
}

int xrsdk_npc_give_item(int id, const char* section)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcGiveItem(static_cast<u32>(id), section)) ? 1 : 0;
}

int xrsdk_npc_drop_item(int item_id)
{
    SdkGate gate;
    return (s_app && !s_dead && item_id >= 0
        && xrGameNpcDropItem(static_cast<u32>(item_id))) ? 1 : 0;
}

int xrsdk_npc_active_item(int id, int item_id)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0 && item_id >= 0
        && xrGameNpcActiveItem(static_cast<u32>(id), static_cast<u32>(item_id))) ? 1 : 0;
}

int xrsdk_npc_freeze(int id, int on)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcFreeze(static_cast<u32>(id), on != 0)) ? 1 : 0;
}

int xrsdk_npc_frozen(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcFrozen(static_cast<u32>(id))) ? 1 : 0;
}

int xrsdk_npc_say(int id, const char* sound)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcSay(static_cast<u32>(id), sound)) ? 1 : 0;
}

int xrsdk_npc_say_stop(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameNpcSayStop(static_cast<u32>(id))) ? 1 : 0;
}

int xrsdk_object_pin(int id, int on)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameObjectPin(static_cast<u32>(id), on != 0)) ? 1 : 0;
}

int xrsdk_object_pinned(int id)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameObjectPinned(static_cast<u32>(id))) ? 1 : 0;
}

int xrsdk_object_set_transform(int id, const float* in9)
{
    SdkGate gate;
    return (s_app && !s_dead && id >= 0
        && xrGameObjectSetTransform(static_cast<u32>(id), in9)) ? 1 : 0;
}

int xrsdk_community_list(char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(xrGameCommunityList(buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

int xrsdk_community_relation_get(const char* from, const char* to, int* out)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameCommunityRelationGet(from, to, out)) ? 1 : 0;
}

int xrsdk_community_relation_set(const char* from, const char* to, int value)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameCommunityRelationSet(from, to, value)) ? 1 : 0;
}

int xrsdk_npc_nearby(float radius, char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(xrGameNpcNearby(radius, buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

int xrsdk_view_get(float* out6)
{
    SdkGate gate;
    if (!s_app || s_dead || !out6)
        return 0;

    Fvector position, direction;
    if (!SdkViewGet(position, direction))
        return 0;

    out6[0] = position.x;
    out6[1] = position.y;
    out6[2] = position.z;
    out6[3] = direction.x;
    out6[4] = direction.y;
    out6[5] = direction.z;
    return 1;
}

int xrsdk_actor_inventory(char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(xrGameActorInventory(buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

float xrsdk_fps(void)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkFps() : 0.0f;
}

int xrsdk_actor_set_direction(float heading)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorSetDirection(heading)) ? 1 : 0;
}

int xrsdk_actor_inspect(void)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameActorInspect()) ? 1 : 0;
}

void xrsdk_fun_mode(int on)
{
    SdkGate gate;
    if (s_app && !s_dead)
        xrGameSetFunMode(on != 0);
}

int xrsdk_fun_mode_get(void)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameFunMode()) ? 1 : 0;
}

int xrsdk_grabbing(void)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameSdkGrabbing()) ? 1 : 0;
}

void xrsdk_highlight(int id)
{
    SdkGate gate;
    if (s_app && !s_dead)
        xrGameHighlight(id < 0 ? u32(-1) : u32(id));
}

void xrsdk_npc_hold(int id, int on)
{
    SdkGate gate;
    if (s_app && !s_dead && id >= 0)
        xrGameSdkHold(u32(id), on != 0);
}

// --- world ----------------------------------------------------------------

void xrsdk_pause(int on)
{
    SdkGate gate;
    if (s_app && !s_dead)
        SdkPause(on != 0);
}

int xrsdk_paused(void)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkPaused()) ? 1 : 0;
}

int xrsdk_weather_list(char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(SdkWeatherList(buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

// Строки наружу - через свою копию. Указатель в память движка после выхода
// из ворот читает уже другой поток, а движок в это время идёт дальше.
static char s_weather_out[256];
static char s_level_out[256];

const char* xrsdk_weather_current(void)
{
    SdkGate gate;
    xr_strcpy(s_weather_out, (s_app && !s_dead) ? SdkWeatherCurrent() : "");
    return s_weather_out;
}

int xrsdk_weather_set(const char* name, int forced)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkWeatherSet(name, forced != 0)) ? 1 : 0;
}

float xrsdk_rain_factor(void)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkRainFactor() : 0.0f;
}

// Live fine-weather parameters (24 floats; see Environment.h for layout).
int xrsdk_env_get(float* out, int count)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkEnvGet(out, count) : 0;
}

int xrsdk_env_set(const float* in, int count)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkEnvSet(in, count) : 0;
}

int xrsdk_env_override(int on)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    SdkEnvOverride(on != 0);
    return 1;
}

int xrsdk_env_override_get(void)
{
    SdkGate gate;
    return (s_app && !s_dead && SdkEnvOverrideGet()) ? 1 : 0;
}

// net640: состояние мира для вкладки «Мир» (20 значений, раскладка - SdkCamera.cpp)
int xrsdk_world_get(float* out, int count)
{
    SdkGate gate;
    return (s_app && !s_dead) ? SdkWorldGet(out, count) : 0;
}

int xrsdk_time_get(unsigned* days, unsigned* hours, unsigned* mins)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameTimeGet(days, hours, mins)) ? 1 : 0;
}

int xrsdk_time_add(unsigned days, unsigned hours, unsigned mins)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameTimeAdd(days, hours, mins)) ? 1 : 0;
}

int xrsdk_date_get(unsigned* year, unsigned* month, unsigned* day, unsigned* hours, unsigned* mins)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameDateGet(year, month, day, hours, mins)) ? 1 : 0;
}

int xrsdk_date_set(unsigned year, unsigned month, unsigned day, unsigned hours, unsigned mins)
{
    SdkGate gate;
    return (s_app && !s_dead && xrGameDateSet(year, month, day, hours, mins)) ? 1 : 0;
}

const char* xrsdk_level_name(void)
{
    SdkGate gate;
    xr_strcpy(s_level_out, (s_app && !s_dead) ? SdkLevelName() : "");
    return s_level_out;
}

int xrsdk_settings_dump(char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(SdkDumpSettings(buffer, size < 0 ? 0 : static_cast<u32>(size)));
}

int xrsdk_console_list(char* buffer, int size)
{
    SdkGate gate;
    if (!s_app || s_dead)
        return 0;
    return static_cast<int>(SdkConsoleList(buffer, size < 0 ? 0 : static_cast<u32>(size)));
}
