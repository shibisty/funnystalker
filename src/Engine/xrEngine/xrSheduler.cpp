#include "stdafx.h"
#include "Core/xrCore/frame_census.h" // net224
#include "xrSheduler.h"
#include <iterator> // std::size
#include "xr_object.h"
#include "GameFont.h"
#include "PerformanceAlert.hpp"

//#define DEBUG_SCHEDULER
//#define DEBUG_SCHEDULERMT

float psShedulerCurrent = 10.f;
float psShedulerTarget = 10.f;
const float psShedulerReaction = 0.1f;
bool isSheduleInProgress = false;

//-------------------------------------------------------------------------------------
void CSheduler::Initialize()
{
    m_current_step_obj = nullptr;
    m_processing_now = false;
}

void CSheduler::Destroy()
{
    internal_Registration();

    for (u32 it = 0; it < Items.size(); it++)
    {
        if (nullptr == Items[it].Object)
        {
            Items.erase(Items.begin() + it);
            it--;
        }
    }
#ifdef DEBUG
    if (!Items.empty())
    {
        Msg("! Sheduler work-list is not empty");
        for (const auto& item : Items)
            Log(item.Object->shedule_Name().c_str());
    }
#endif

    ItemsRT.clear();
    Items.clear();
    ItemsProcessed.clear();
    Registration.clear();
}

void CSheduler::SchedulerStatistics::NoteObject(const ISheduled* obj, float ms, float cpuMs, bool realtime)
{
    Note(obj, ms, realtime);
    if (ms <= PeakObjMs)
        return;
    PeakObjMs = ms;
    PeakObjCpuMs = cpuMs;
    PeakObj.name = obj->shedule_Name();
    PeakObj.ms = ms;
    PeakObj.realtime = realtime;
    PeakObjZoneCount = FrameProfile::Snapshot(PeakObjZones, std::size(PeakObjZones));
    PeakObjDetail = FrameProfile::WorstDetail();
}

void CSheduler::SchedulerStatistics::Note(const ISheduled* obj, float ms, bool realtime)
{
    if (ms <= Top[4].ms)
        return;
    int i = 4;
    while (i > 0 && Top[i - 1].ms < ms)
    {
        Top[i] = Top[i - 1];
        --i;
    }
    Top[i].name = obj->shedule_Name();
    Top[i].ms = ms;
    Top[i].realtime = realtime;
}

void CSheduler::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    stats.FrameEnd();
    const float percentage = 100.f * stats.Update.result / Device.GetStats().EngineTotal.result;
    font.OutNext("Object Scheduler:");
    font.OutNext("- update:     %2.2fms, %2.1f%%", stats.Update.result, percentage);
    font.OutNext("- load:       %2.2fms", stats.Load);
    font.OutNext("- objects:    %u rt / %u sheduled", stats.UpdatedRT, stats.UpdatedSheduled);
    for (const auto& t : stats.Top)
    {
        if (t.ms <= 0.f)
            break;
        font.OutNext("  %5.2fms %s%s", t.ms, t.realtime ? "[rt] " : "", t.name.c_str());
    }
    if (stats.PeakObjMs > 0.f)
    {
        if (stats.PeakObjCpuMs >= 0.f)
            font.OutNext("- worst object: %2.2fms (cpu %2.2fms) %s%s", stats.PeakObjMs, stats.PeakObjCpuMs,
                stats.PeakObj.realtime ? "[rt] " : "", stats.PeakObj.name.c_str());
        else
            font.OutNext("- worst object: %2.2fms %s%s", stats.PeakObjMs, stats.PeakObj.realtime ? "[rt] " : "", stats.PeakObj.name.c_str());
        for (u32 i = 0; i < stats.PeakObjZoneCount; ++i)
        {
            const auto& z = stats.PeakObjZones[i];
            if (z.ms < 0.01f)
                break;
            if (z.cpuMs >= 0.f)
                font.OutNext("  %5.2fms (cpu %5.2f) x%u %s", z.ms, z.cpuMs, z.count, z.id);
            else
                font.OutNext("  %5.2fms x%u %s", z.ms, z.count, z.id);
        }
        if (stats.PeakObjDetail.kind && stats.PeakObjDetail.ms > 0.f)
            font.OutNext("  worst %s: id %u, %5.2fms", stats.PeakObjDetail.kind,
                stats.PeakObjDetail.id, stats.PeakObjDetail.ms);
    }
    if (stats.PeakMs > 0.f)
    {
        if (stats.PeakCpuMs >= 0.f)
            font.OutNext("- peak:       %2.2fms (cpu %2.2fms) @%u (%u rt / %u sheduled)", stats.PeakMs,
                stats.PeakCpuMs, stats.PeakFrame, stats.PeakRT, stats.PeakSheduled);
        else
            font.OutNext("- peak:       %2.2fms @%u (%u rt / %u sheduled)", stats.PeakMs, stats.PeakFrame, stats.PeakRT, stats.PeakSheduled);
        for (const auto& t : stats.PeakTop)
        {
            if (t.ms <= 0.f)
                break;
            font.OutNext("  %5.2fms %s%s", t.ms, t.realtime ? "[rt] " : "", t.name.c_str());
        }
    }
    if (alert && stats.Update.result > 3.0f)
        alert->Print(font, "Update    > 3ms:  %3.1f", stats.Update.result);
    stats.FrameStart();
}

void CSheduler::internal_Registration()
{
    for (u32 it = 0; it < Registration.size(); it++)
    {
        ItemReg& R = Registration[it];
        if (R.OP)
        {
            // register
            // search for paired "unregister"
            bool foundAndErased = false;
            for (u32 pair = it + 1; pair < Registration.size(); pair++)
            {
                ItemReg& R_pair = Registration[pair];
                if (!R_pair.OP && R_pair.Object == R.Object)
                {
                    foundAndErased = true;
                    Registration.erase(Registration.begin() + pair);
                    break;
                }
            }

            // register if non-paired
            if (!foundAndErased)
            {
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal register [%s][%x][%s]", R.Object->shedule_Name().c_str(), R.Object,
                    R.RT ? "true" : "false");
#endif
                internal_Register(R.Object, R.RT);
            }
#ifdef DEBUG_SCHEDULER
            else
                Msg("SCHEDULER: internal register skipped, because unregister found [%s][%x][%s]", "unknown", R.Object,
                    R.RT ? "true" : "false");
#endif
        }
        else
        {
            // unregister
            internal_Unregister(R.Object, R.RT);
        }
    }
    Registration.clear();
}

void CSheduler::internal_Register(ISheduled* object, bool realTime)
{
    VERIFY(!object->GetSchedulerData().b_locked);

    // Fill item structure
    Item item;
    item.dwTimeForExecute = Device.dwTimeGlobal;
    item.dwTimeOfLastExecute = Device.dwTimeGlobal;
    item.scheduled_name = object->shedule_Name();
    item.Object = object;

    if (realTime)
    {
        object->GetSchedulerData().b_RT = true;
        ItemsRT.emplace_back(std::move(item));
    }
    else
    {
        object->GetSchedulerData().b_RT = false;

        // Insert into priority Queue
        Push(item);
    }
}

bool CSheduler::internal_Unregister(ISheduled* object, bool realTime, bool warn_on_not_found)
{
    // the object may be already dead
    // VERIFY (!O->shedule.b_locked);
    if (realTime)
    {
        for (u32 i = 0; i < ItemsRT.size(); i++)
        {
            if (ItemsRT[i].Object == object)
            {
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal unregister [%s][%x][%s]", "unknown", object, "true");
#endif
                ItemsRT.erase(ItemsRT.begin() + i);
                return true;
            }
        }
    }
    else
    {
        for (auto& item : Items)
        {
            if (item.Object == object)
            {
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal unregister [%s][%x][%s]", item.scheduled_name.c_str(), object, "false");
#endif
                item.Object = nullptr;
                return true;
            }
        }
    }
    if (m_current_step_obj == object)
    {
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: internal unregister (self unregistering) [%x][%s]", object, "false");
#endif

        m_current_step_obj = nullptr;
        return true;
    }

#ifdef DEBUG
    if (warn_on_not_found)
        Msg("! scheduled object %s tries to unregister but is not registered", object->shedule_Name().c_str());
#endif

    return false;
}

#ifndef MASTER_GOLD
bool CSheduler::Registered(ISheduled* object) const
{
    u32 count = 0;

    for (const auto& it : ItemsRT)
    {
        if (it.Object == object)
        {
            // Msg ("0x%8x found in RT",object);
            count = 1;
            break;
        }
    }

    for (const auto& it : Items)
    {
        if (it.Object == object)
        {
            // Msg ("0x%8x found in non-RT",object);
            VERIFY(!count);
            count = 1;
            break;
        }
    }

    for (const auto& it : ItemsProcessed)
    {
        if (it.Object == object)
        {
            // Msg ("0x%8x found in process items",object);
            VERIFY(!count);
            count = 1;
            break;
        }
    }

    for (const auto& it : Registration)
    {
        if (it.Object == object)
        {
            if (it.OP)
            {
                // Msg ("0x%8x found in registration on register",object);
                VERIFY(!count);
                ++count;
            }
            else
            {
                // Msg ("0x%8x found in registration on UNregister",object);
                VERIFY(count == 1);
                --count;
            }
        }
    }

    if (!count && m_current_step_obj == object)
    {
        VERIFY2(m_processing_now, "trying to unregister self unregistering object while not processing now");
        count = 1;
    }
    VERIFY(!count || count == 1);
    return count == 1;
}
#endif // !MASTER_GOLD

void CSheduler::Register(ISheduled* A, bool RT)
{
#ifndef MASTER_GOLD
    VERIFY(!Registered(A));
#endif

    ItemReg R;
    R.OP = true;
    R.RT = RT;
    R.Object = A;
    R.Object->GetSchedulerData().b_RT = RT;

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: register [%s][%x]", A->shedule_Name().c_str(), A);
#endif

    Registration.push_back(R);
}

void CSheduler::Unregister(ISheduled* A)
{
#ifndef MASTER_GOLD
    VERIFY(Registered(A));
#endif

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: unregister [%s][%x]", A->shedule_Name().c_str(), A);
#endif

    if (m_processing_now)
    {
        if (internal_Unregister(A, A->GetSchedulerData().b_RT, false))
            return;
    }

    ItemReg R;
    R.OP = false;
    R.RT = A->GetSchedulerData().b_RT;
    R.Object = A;

    Registration.push_back(R);
}

void CSheduler::EnsureOrder(ISheduled* Before, ISheduled* After)
{
    VERIFY(Before->GetSchedulerData().b_RT && After->GetSchedulerData().b_RT);

    for (u32 i = 0; i < ItemsRT.size(); i++)
    {
        if (ItemsRT[i].Object == After)
        {
            Item A = ItemsRT[i];
            ItemsRT.erase(ItemsRT.begin() + i);
            ItemsRT.push_back(A);
            return;
        }
    }
}

void CSheduler::Push(Item& item)
{
    Items.emplace_back(std::move(item));
    std::push_heap(Items.begin(), Items.end());
}

void CSheduler::Pop()
{
    std::pop_heap(Items.begin(), Items.end());
    Items.pop_back();
}

void CSheduler::ProcessStep()
{
    ZoneScoped;

    // Normal priority
    const u32 dwTime = Device.dwTimeGlobal;

#ifdef DEBUG
    CTimer eTimer;
#endif

    for (int i = 0; !Items.empty() && Top().dwTimeForExecute < dwTime; ++i)
    {
        // Update
        Item item = Top();

        if (!item.Object || !item.Object->shedule_Needed())
        {
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister [%s][%x][%s]", item.scheduled_name.c_str(), item.Object, "false");
#endif
            // Erase element
            Pop();
            continue;
        }

        auto& schedulerData = item.Object->GetSchedulerData();

#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: process step [%s][%x][false]", item.scheduled_name.c_str(), item.Object);
#endif

        // Insert into priority Queue
        Pop();

        u32 Elapsed = dwTime - item.dwTimeOfLastExecute;

        // Real update call
        // Msg("------- %d:", Device.dwFrame);
#ifdef DEBUG
        schedulerData.dbg_startframe = Device.dwFrame;
        eTimer.Start();
#endif

        // Calc next update interval
        const u32 dwMin = _max(u32(30), schedulerData.t_min);
        u32 dwMax = (1000 + schedulerData.t_max) / 2;
        const float scale = item.Object->shedule_Scale();
        u32 dwUpdate = dwMin + iFloor(float(dwMax - dwMin) * scale);
        clamp(dwUpdate, u32(_max(dwMin, u32(20))), dwMax);

        m_current_step_obj = item.Object;

        const u32 dtClamped = clampr(Elapsed, u32(1), u32(_max(u32(schedulerData.t_max), u32(1000))));
        // net224: shedule_Update по классу объекта (имя берётся до вызова - объект может уйти);
        // net225: дольше 15 мс - строкой с именем объекта
        frame_census::SlowScope census_scope("shed", typeid(*item.Object).name(),
            [name = frame_census::enabled() ? item.Object->shedule_Name() : shared_str()] {
                return xr_string(name.c_str() ? name.c_str() : "?");
            });
        if (g_bEnableStatGather)
        {
            CTimer t;
            FrameProfile::Reset();
            const u64 c0 = FrameProfile::ThreadCycles();
            t.Start();
            item.Object->shedule_Update(dtClamped);
            const float ms = t.GetElapsed_sec() * 1000.f;
            const u64 cycles = FrameProfile::ThreadCycles() - c0;
            FrameProfile::CalibrateCycles(cycles, ms);
            if (m_current_step_obj)
                stats.NoteObject(m_current_step_obj, ms, FrameProfile::CyclesToMs(cycles), false);
            ++stats.UpdatedSheduled;
        }
        else
            item.Object->shedule_Update(dtClamped);
        if (!m_current_step_obj)
        {
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister (self unregistering) [%s][%x][%s]", item.scheduled_name.c_str(), item.Object,
                "false");
#endif
            continue;
        }

        m_current_step_obj = nullptr;

        // Fill item structure
        item.dwTimeForExecute = dwTime + dwUpdate;
        item.dwTimeOfLastExecute = dwTime;
        ItemsProcessed.emplace_back(std::move(item));

#if 0 //def DEBUG
        auto itemName = item.Object->shedule_Name().c_str();
        const u32 delta_ms = dwTime - item.dwTimeForExecute;
        const u32 execTime = eTimer.GetElapsed_ms();
        VERIFY3(item.Object->dbg_update_shedule == item.Object->dbg_startframe,
            "Broken sequence of calls to 'shedule_Update'", itemName);

        if (delta_ms > 3 * dwUpdate)
            Msg("! xrSheduler: failed to shedule object [%s] (%dms)", itemName, delta_ms);

        if (execTime > 15)
            Msg("* xrSheduler: too much time consumed by object [%s] (%dms)", itemName, execTime);
#endif

        if (i % 3 != 3 - 1)
            continue;

        if (Device.dwPrecacheFrame == 0 && CPU::QPC() > cycles_limit)
        {
            // we have maxed out the load - increase heap
            psShedulerTarget += psShedulerReaction * 3;
            break;
        }
    }

    // Push "processed" back
    while (ItemsProcessed.size())
    {
        Push(ItemsProcessed.back());
        ItemsProcessed.pop_back();
    }

    // always try to decrease target
    psShedulerTarget -= psShedulerReaction;
}

void CSheduler::Update()
{
    ZoneScoped;

    // Initialize
    stats.Update.Begin();
    CTimer frameTimer;
    const u64 frameCycles0 = FrameProfile::ThreadCycles();
    frameTimer.Start();
    cycles_start = CPU::QPC();
    cycles_limit = CPU::qpc_freq * u64(iCeil(psShedulerCurrent)) / 1000ul + cycles_start;
    internal_Registration();
    isSheduleInProgress = true;

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: PROCESS STEP %d", Device.dwFrame);
#endif
    // Realtime priority
    m_processing_now = true;
    const u32 dwTime = Device.dwTimeGlobal;
    for (auto& item : ItemsRT)
    {
        R_ASSERT(item.Object);
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: process step [%s][%x][true]", item.Object->shedule_Name().c_str(), item.Object);
#endif
        if (!item.Object->shedule_Needed())
        {
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister [%s][%x][%s]", item.Object->shedule_Name().c_str(), item.Object, "false");
#endif
            item.dwTimeOfLastExecute = dwTime;
            continue;
        }

        const u32 Elapsed = dwTime - item.dwTimeOfLastExecute;
        // net224: по классу; net225: дольше 15 мс - строкой с именем объекта
        frame_census::SlowScope census_scope("shed", typeid(*item.Object).name(),
            [name = frame_census::enabled() ? item.Object->shedule_Name() : shared_str()] {
                return xr_string(name.c_str() ? name.c_str() : "?");
            });
#ifdef DEBUG
        VERIFY(item.Object->GetSchedulerData().dbg_startframe != Device.dwFrame);
        item.Object->GetSchedulerData().dbg_startframe = Device.dwFrame;
#endif
        if (g_bEnableStatGather)
        {
            CTimer t;
            FrameProfile::Reset();
            const u64 c0 = FrameProfile::ThreadCycles();
            t.Start();
            item.Object->shedule_Update(Elapsed);
            const float ms = t.GetElapsed_sec() * 1000.f;
            const u64 cycles = FrameProfile::ThreadCycles() - c0;
            FrameProfile::CalibrateCycles(cycles, ms);
            stats.NoteObject(item.Object, ms, FrameProfile::CyclesToMs(cycles), true);
            ++stats.UpdatedRT;
        }
        else
            item.Object->shedule_Update(Elapsed);
        item.dwTimeOfLastExecute = dwTime;
    }

    // Normal (sheduled)
    ProcessStep();
    m_processing_now = false;
#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: PROCESS STEP FINISHED %d", Device.dwFrame);
#endif
    clamp(psShedulerTarget, 3.f, 66.f);
    psShedulerCurrent = 0.9f * psShedulerCurrent + 0.1f * psShedulerTarget;
    stats.Load = psShedulerCurrent;

    // Finalize
    isSheduleInProgress = false;
    internal_Registration();
    stats.Update.End();
    if (g_bEnableStatGather)
    {
        const float frameMs = frameTimer.GetElapsed_sec() * 1000.f;
        const u64 frameCycles = FrameProfile::ThreadCycles() - frameCycles0;
        FrameProfile::CalibrateCycles(frameCycles, frameMs);
        stats.EndFrame(frameMs, FrameProfile::CyclesToMs(frameCycles), Device.dwFrame);
    }
}
