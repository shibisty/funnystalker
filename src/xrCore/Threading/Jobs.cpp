#include "stdafx.h"

#include "Jobs.hpp"
#include "TaskManager.hpp"

#include <thread>

namespace xrJobs
{
namespace
{
// The thread that called Run(). Captured on every Run() rather than once at
// startup: the engine can be restarted on a different thread (the SDK does that
// on a renderer switch), and a stale id would turn every rail check into a
// false alarm.
std::thread::id s_main_thread{};

// Per-thread: which stage this thread is inside, and whether that stage may
// touch main-thread-only state.
thread_local pcstr s_current_stage = nullptr;
thread_local bool s_current_is_main = false;
} // namespace

bool OnMainThread()
{
    if (s_current_stage)
        return s_current_is_main;

    // Outside any stage. Before the first Run() there is no graph yet - startup,
    // config scripts, level load - and everything there is main-thread work by
    // definition. Answering "no" then would make every rail check fire on the
    // way up, long before a single stage has run.
    if (s_main_thread == std::thread::id{})
        return true;

    return std::this_thread::get_id() == s_main_thread;
}

pcstr CurrentStageName() { return s_current_stage; }

void AssertMainThreadStage(pcstr what)
{
    if (OnMainThread())
        return;

    pcstr stage = s_current_stage ? s_current_stage : "<no stage>";
    FATAL_F("xrJobs: %s is main-thread only, but was called from stage '%s'. "
            "Either mark that stage Affinity::MainThread, or move the call out of it.",
        what, stage);
}

// ---------------------------------------------------------------------------

StageId Graph::AddStage(pcstr name, Affinity affinity)
{
    R_ASSERT2(!m_compiled, "xrJobs: stages cannot be added after Compile()");
    R_ASSERT(name && name[0]);

    if (FindStage(name) != InvalidStage)
    {
        Msg("! xrJobs: duplicate stage name '%s' - ignored", name);
        return InvalidStage;
    }

    Stage stage;
    stage.name = name;
    stage.affinity = affinity;
    m_stages.emplace_back(std::move(stage));
    return StageId(m_stages.size() - 1);
}

void Graph::AddDependency(StageId stage, StageId dependsOn)
{
    R_ASSERT2(!m_compiled, "xrJobs: dependencies cannot be added after Compile()");
    R_ASSERT(stage < m_stages.size() && dependsOn < m_stages.size());
    R_ASSERT2(stage != dependsOn, "xrJobs: a stage cannot depend on itself");

    auto& deps = m_stages[stage].deps;
    if (std::find(deps.begin(), deps.end(), dependsOn) == deps.end())
        deps.emplace_back(dependsOn);
}

void Graph::SetWork(StageId stage, WorkFunc work, void* user)
{
    R_ASSERT(stage < m_stages.size());
    m_stages[stage].work = work;
    m_stages[stage].user = user;
}

pcstr Graph::StageName(StageId stage) const
{
    return stage < m_stages.size() ? m_stages[stage].name : "<invalid>";
}

StageId Graph::FindStage(pcstr name) const
{
    for (size_t i = 0; i < m_stages.size(); ++i)
        if (0 == xr_strcmp(m_stages[i].name, name))
            return StageId(i);
    return InvalidStage;
}

bool Graph::Compile()
{
    m_levels.clear();

    for (const auto& stage : m_stages)
    {
        if (!stage.work)
        {
            Msg("! xrJobs: stage '%s' has no work function", stage.name);
            return false;
        }
    }

    // Longest-path levelling: a stage sits one level below its deepest
    // dependency. Everything inside a level is independent by construction, so
    // a level is exactly one parallel region.
    xr_vector<u16> level(m_stages.size(), 0);
    xr_vector<bool> settled(m_stages.size(), false);

    size_t remaining = m_stages.size();
    while (remaining)
    {
        bool progress = false;
        for (size_t i = 0; i < m_stages.size(); ++i)
        {
            if (settled[i])
                continue;

            u16 deepest = 0;
            bool ready = true;
            for (const StageId dep : m_stages[i].deps)
            {
                if (!settled[dep])
                {
                    ready = false;
                    break;
                }
                deepest = std::max<u16>(deepest, u16(level[dep] + 1));
            }
            if (!ready)
                continue;

            level[i] = deepest;
            settled[i] = true;
            --remaining;
            progress = true;
        }

        if (!progress)
        {
            // Everything left is in, or behind, a cycle. Name them: a cycle is
            // a design mistake, and the list is what points at it.
            string4096 names{};
            for (size_t i = 0; i < m_stages.size(); ++i)
            {
                if (settled[i])
                    continue;
                if (names[0])
                    xr_strcat(names, ", ");
                xr_strcat(names, m_stages[i].name);
            }
            Msg("! xrJobs: dependency cycle among stages: %s", names);
            return false;
        }
    }

    u16 levels = 0;
    for (size_t i = 0; i < m_stages.size(); ++i)
    {
        m_stages[i].level = level[i];
        levels = std::max<u16>(levels, u16(level[i] + 1));
    }

    m_levels.resize(levels);
    for (size_t i = 0; i < m_stages.size(); ++i)
        m_levels[level[i]].emplace_back(StageId(i));

    m_compiled = true;

    for (const auto& stage : m_stages)
        Msg("* xrJobs: stage '%s' level %u work=%p user=%p hooks=%p/%p",
            stage.name, u32(stage.level), (void*)stage.work, stage.user,
            (void*)m_hooks.stage_begin, (void*)m_hooks.stage_end);

    return true;
}

void Graph::RunStage(Stage& stage)
{
    // Probe: an indirect call through a garbage pointer gives a jump to a tiny
    // address and a stack that names this function but not the culprit. Say
    // which of the three pointers is bad before calling any of them.
    if (!stage.work || !stage.name)
    {
        Msg("! xrJobs: bad stage record - this=%p name=%p work=%p user=%p",
            this, stage.name, (void*)stage.work, stage.user);
        return;
    }

    pcstr prev_name = s_current_stage;
    const bool prev_main = s_current_is_main;

    s_current_stage = stage.name;
    s_current_is_main = (stage.affinity == Affinity::MainThread);

    const auto begin = m_hooks.stage_begin;
    const auto end = m_hooks.stage_end;

    if (begin)
        begin(stage.name);

    {
        Threading::WorkScope work(stage.name); // net758: стадия - в реестр потоков (отчёт о падении, сторож)
        stage.work(stage.user);
    }

    if (end)
        end(stage.name);

    s_current_stage = prev_name;
    s_current_is_main = prev_main;
}

void Graph::Run()
{
    R_ASSERT2(m_compiled, "xrJobs: Run() before a successful Compile()");

    s_main_thread = std::this_thread::get_id();

    for (const auto& stagesAtLevel : m_levels)
    {
        // One parent per level: everything in a level is independent, so the
        // level is finished exactly when the parent's job count reaches zero.
        // Children are created first - Task's constructor increments the
        // parent's counter, and the parent must still be unfinished for that.
        Task& parent = TaskManager::CreateTask([] {});

        for (const StageId id : stagesAtLevel)
        {
            Stage& stage = m_stages[id];
            if (stage.affinity == Affinity::MainThread)
                continue; // runs below, on this thread

            TaskManager::AddTask(parent, [this, &stage] { RunStage(stage); });
        }

        // Main-thread stages run here rather than after the wait: this thread
        // would be stealing pool work anyway, and doing its own work first is
        // strictly better than helping and only then doing it.
        for (const StageId id : stagesAtLevel)
        {
            Stage& stage = m_stages[id];
            if (stage.affinity == Affinity::MainThread)
                RunStage(stage);
        }

        // Execute the (empty) parent inline to drop its own count, then help
        // with the children until the level is done.
        TaskManager::RunTask(parent);
        TaskScheduler->Wait(parent);
    }
}

void Graph::DumpSchedule() const
{
    if (!m_compiled)
    {
        Msg("~ xrJobs: schedule is not compiled");
        return;
    }

    Msg("* xrJobs: %u stages in %u levels", u32(m_stages.size()), u32(m_levels.size()));
    for (size_t lvl = 0; lvl < m_levels.size(); ++lvl)
    {
        string4096 line{};
        for (const StageId id : m_levels[lvl])
        {
            if (line[0])
                xr_strcat(line, ", ");
            xr_strcat(line, m_stages[id].name);
            if (m_stages[id].affinity == Affinity::MainThread)
                xr_strcat(line, " [main]");
        }
        Msg("*   %u: %s", u32(lvl), line);
    }
}

} // namespace xrJobs
