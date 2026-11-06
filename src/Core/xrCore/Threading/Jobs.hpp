#pragma once

// xrJobs: the frame graph.
//
// TaskManager already gives fork/join with a parent counter, Wait() that helps
// instead of idling, and ParallelFor. What it does not give is a *shape* for the
// frame: which stages exist, what depends on what, and which of them are only
// allowed to run on the game thread. Without that, every parallel region is an
// ad-hoc AddTask() whose ordering lives in the call order of some function, and
// nothing can be profiled or checked.
//
// A Graph is built ONCE (stages and dependencies are static for a frame layout)
// and executed every frame. Compile() validates it and sorts the stages into
// levels; Run() executes one level at a time, in parallel inside a level.
//
// Layering: this lives in xrCore, the bottom layer, so it cannot know about the
// engine's profiler. The engine installs Hooks instead - see SetHooks().

#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/common/xr_vector.h"

namespace xrJobs
{
using StageId = u16;
inline constexpr StageId InvalidStage = StageId(-1);

enum class Affinity : u8
{
    Any,        // any worker
    MainThread, // must run on the thread that calls Run(): D3D immediate context,
                // Lua, shared_str interning - anything holding state the game
                // thread owns.
};

// Plain function pointer plus user data rather than std::function: no allocation
// and no type erasure, matching how Task stores its callable.
using WorkFunc = void (*)(void* user);

class XRCORE_API Graph final
{
public:
    struct Hooks
    {
        void (*stage_begin)(pcstr name){};
        void (*stage_end)(pcstr name){};
    };

    Graph() = default;
    ~Graph() = default;

    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    // ---- build (once, before Compile) --------------------------------------

    // Returns InvalidStage if the name is taken: stage names are the identity
    // used in the profiler, so duplicates would make the output unreadable.
    StageId AddStage(pcstr name, Affinity affinity = Affinity::Any);

    // 'stage' will not start until 'dependsOn' has finished.
    void AddDependency(StageId stage, StageId dependsOn);

    void SetWork(StageId stage, WorkFunc work, void* user = nullptr);

    // Validates the graph and sorts stages into levels. Returns false and names
    // the offending stages on a cycle or a missing work function.
    bool Compile();

    [[nodiscard]] bool IsCompiled() const { return m_compiled; }

    // ---- run (every frame) -------------------------------------------------

    // Runs the whole graph. The calling thread is the main thread for the
    // duration: MainThread stages run on it, the rest go to the pool, and the
    // caller helps with pool work while waiting instead of idling.
    void Run();

    void SetHooks(const Hooks& hooks) { m_hooks = hooks; }

    // ---- introspection -----------------------------------------------------

    [[nodiscard]] size_t StageCount() const { return m_stages.size(); }
    [[nodiscard]] size_t LevelCount() const { return m_levels.size(); }
    [[nodiscard]] pcstr StageName(StageId stage) const;
    [[nodiscard]] StageId FindStage(pcstr name) const;

    // Writes the compiled schedule into the log, one line per level. For seeing
    // what the schedule actually is instead of inferring it from call order.
    void DumpSchedule() const;

private:
    struct Stage
    {
        pcstr name{};
        WorkFunc work{};
        void* user{};
        Affinity affinity{ Affinity::Any };
        u16 level{};
        xr_vector<StageId> deps;
    };

    void RunStage(Stage& stage);

    xr_vector<Stage> m_stages;
    xr_vector<xr_vector<StageId>> m_levels; // m_levels[i] = stages runnable at level i
    Hooks m_hooks;
    bool m_compiled{};
};

// ---- rails -----------------------------------------------------------------
//
// The point of declaring affinity is that it can be checked. Main-thread-only
// APIs call AssertMainThreadStage() on entry; a stage declared Any that reaches
// them fails loudly at the call site instead of corrupting state under a global
// lock an hour into a session. (The str_container lock we hit while moving the
// sound warm-up onto workers is exactly this class of bug.)

// True while this thread is executing a MainThread stage, or is the thread that
// called Run() and is outside any stage.
XRCORE_API bool OnMainThread();

// Name of the stage this thread is executing, or nullptr.
XRCORE_API pcstr CurrentStageName();

// Fails unless called on the main thread. 'what' names the API for the message.
XRCORE_API void AssertMainThreadStage(pcstr what);

} // namespace xrJobs
