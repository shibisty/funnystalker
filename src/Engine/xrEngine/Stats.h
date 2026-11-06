// Stats.h: interface for the CStats class.
//
//////////////////////////////////////////////////////////////////////

#pragma once
#include "Core/xrCore/_flags.h"
#include "Core/xrCore/xrstring.h"
#include "Core/xrCore/common/xr_vector.h"
#include "Engine/xrEngine/StatGraph.h"

class ENGINE_API CGameFont;

DECLARE_MESSAGE(Stats);

class ENGINE_API CStats : public pureRender
{
private:
    CGameFont* statsFont;
    CGameFont* fpsFont;
    xr_unique_ptr<CStatGraph> fpsGraph;
    xr_vector<shared_str> errors;

public:
    CStats();
    ~CStats();

    void Show(void);
    virtual void OnRender();
    void OnDeviceCreate(void);
    void OnDeviceDestroy(void);

    // External consumers (the SDK host) can ask for the per-frame statistics
    // as text without turning the on-screen overlay on. While requested, the
    // stat timers gather every frame and Collect() runs the same Dump*()
    // chain the overlay uses - exactly once per frame, so the timers'
    // FrameStart/FrameEnd pairing stays intact whether or not the overlay is
    // also visible.
    void RequestExternalGather(bool on) { m_externalGather = on; }
    // Write the per-frame statistics into the engine log for the next N
    // frames ("stat_dump"). The SDK host reads them over its own channel;
    // this is how a standalone run gets the same numbers.
    void RequestDump(u32 frames);
    bool ExternalGather() const { return m_externalGather; }
    const xr_vector<xr_string>& Lines() const { return m_lines; }
    u32 LinesFrame() const { return m_linesFrame; }

private:
    void FilteredLog(const char* s);
    void DumpAll(class IGameFont& font, class IPerformanceAlert* alert);
    void Collect();

    bool m_externalGather{};
    bool m_gatherWasExternal{};
    u32 m_dumpFrames{};
    xr_vector<xr_string> m_lines;
    u32 m_linesFrame{};
};

enum
{
    st_sound = (1 << 0),
    st_sound_min_dist = (1 << 1),
    st_sound_max_dist = (1 << 2),
    st_sound_ai_dist = (1 << 3),
    st_sound_info_name = (1 << 4),
    st_sound_info_object = (1 << 5),
};

extern ENGINE_API CStatTimer gTestTimer0; // debug counter
extern ENGINE_API CStatTimer gTestTimer1; // debug counter
extern ENGINE_API CStatTimer gTestTimer2; // debug counter
extern ENGINE_API CStatTimer gTestTimer3; // debug counter

extern Flags32 g_stats_flags;
