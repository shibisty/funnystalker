#pragma once

#include "Core/xrCore/xrstring.h"
#include "Core/xrCore/FTimer.h"
#include "FrameProfile.h"

class ISheduled;

class ENGINE_API CSheduler
{
private:
    struct Item
    {
        u32 dwTimeForExecute;
        u32 dwTimeOfLastExecute;
        shared_str scheduled_name;
        ISheduled* Object;
        u32 dwPadding; // for align-issues

        ICF bool operator<(const Item& I) const { return dwTimeForExecute > I.dwTimeForExecute; }
    };
    struct ItemReg
    {
        BOOL OP;
        BOOL RT;
        ISheduled* Object;
    };

    // Most expensive shedule_Update() calls of the frame (statistics only).
    struct TopItem
    {
        shared_str name;
        float ms{};
        bool realtime{};
    };

    struct SchedulerStatistics
    {
        float Load;
        CStatTimer Update;
        u32 UpdatedRT{};      // realtime objects updated this frame
        u32 UpdatedSheduled{}; // scheduled objects updated this frame
        TopItem Top[5];

        // Worst single object update since the last ResetPeak(), with the
        // breakdown of its START_PROFILE zones - that is what says whether a
        // 9 ms NPC spent it thinking, path-finding or in a script.
        float PeakObjMs{};
        float PeakObjCpuMs{}; // thread cycles turned into ms: << wall means the thread was descheduled
        TopItem PeakObj;
        FrameProfile::Zone PeakObjZones[12];
        u32 PeakObjZoneCount{};
        FrameProfile::Detail PeakObjDetail;

        void NoteObject(const ISheduled* obj, float ms, float cpuMs, bool realtime); // xrSheduler.cpp

        // Worst frame since the last ResetPeak(): an external reader that
        // samples a few times a second still sees the spike and who caused it.
        float PeakMs{};
        float PeakCpuMs{};
        u32 PeakFrame{};
        u32 PeakRT{};
        u32 PeakSheduled{};
        TopItem PeakTop[5];

        void EndFrame(float frameMs, float cpuMs, u32 frame)
        {
            if (frameMs <= PeakMs)
                return;
            PeakMs = frameMs;
            PeakCpuMs = cpuMs;
            PeakFrame = frame;
            PeakRT = UpdatedRT;
            PeakSheduled = UpdatedSheduled;
            for (int i = 0; i < 5; ++i)
                PeakTop[i] = Top[i];
        }
        void ResetPeak()
        {
            PeakMs = 0.f;
            PeakCpuMs = 0.f;
            PeakFrame = 0;
            for (auto& t : PeakTop)
                t = {};
            PeakObjMs = 0.f;
            PeakObjCpuMs = 0.f;
            PeakObj = {};
            PeakObjZoneCount = 0;
        }

        SchedulerStatistics() { FrameStart(); }
        void FrameStart()
        {
            Load = 0.0f;
            Update.FrameStart();
            UpdatedRT = UpdatedSheduled = 0;
            for (auto& t : Top)
                t = {};
        }

        // insertion into a tiny sorted array; called once per updated object
        void Note(const ISheduled* obj, float ms, bool realtime); // xrSheduler.cpp (needs ISheduled)

        void FrameEnd() { Update.FrameEnd(); }
    };

private:
    xr_vector<Item> ItemsRT;
    xr_vector<Item> Items;
    xr_vector<Item> ItemsProcessed;
    xr_vector<ItemReg> Registration;
    ISheduled* m_current_step_obj;
    bool m_processing_now;
    SchedulerStatistics stats;

    IC void Push(Item& I);
    IC void Pop();
    IC Item& Top() { return Items.front(); }
    void internal_Register(ISheduled* A, bool RT = false);
    bool internal_Unregister(ISheduled* A, bool RT, bool warn_on_not_found = true);
    void internal_Registration();

public:
    u64 cycles_start;
    u64 cycles_limit;

public:
    void ProcessStep();
    void Process();
    void Update();

#ifndef MASTER_GOLD
    bool Registered(ISheduled* object) const;
#endif
    void Register(ISheduled* A, bool RT = false);
    void Unregister(ISheduled* A);
    void EnsureOrder(ISheduled* Before, ISheduled* After);

    void Initialize();
    void Destroy();
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);
    void ResetPeakStatistics() { stats.ResetPeak(); }

    const CStatTimer& GetUpdateTime()
    {
        stats.FrameEnd();
        return stats.Update;
    }
};
