#include "stdafx.h"

#include "Engine/xrEngine/api/engine/IGameFont.hpp"
#include "Engine/xrEngine/api/engine/IPerformanceAlert.hpp"
#include "Core/xrCore/cdb/Intersect.hpp"
#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Target.h"
#include "SoundRender_Source.h"

void CSoundRender_Core::update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R)
{
    ZoneScoped;

    if (0 == bReady)
        return;
    async_pump(); // net930: отложенные play - до блокировки (play под isLocked нельзя)
    Stats.Update.Begin();
    isLocked = true;
    CTimer census_timer; // net195: время обновления для переписи
    census_timer.Start();

    Timer.time_factor(psSoundTimeFactor); //--#SM+#--
    {
        const float new_tm = Timer.GetElapsed_sec();
        fTimer_Delta = new_tm - fTimer_Value;
        fTimer_Value = new_tm;

        const float new_tm_p = TimerPersistent.GetElapsed_sec();
        fTimerPersistent_Delta = new_tm_p - fTimerPersistent_Value;
        fTimerPersistent_Value = new_tm_p;
    }
    s_emitters_u++;

    const auto update_emitter = [this](CSoundRender_Emitter* emitter)
    {
        const bool ignore = emitter->bIgnoringTimeFactor;
        const float time = ignore ? fTimerPersistent_Value : fTimer_Value;
        const float delta = ignore ? fTimerPersistent_Delta : fTimer_Delta;
        emitter->update(time, delta);
        emitter->marker = s_emitters_u;
    };

    // Firstly update emitters, which are now being rendered
    for (CSoundRender_Target* T : s_targets)
    {
        if (CSoundRender_Emitter* E = T->get_emitter())
        {
            update_emitter(E);
        }
    }

    // Update emitters
    for (CSoundRender_Scene* scene : m_scenes)
    {
        auto& emitters = scene->get_emitters();
        for (u32 it = 0; it < emitters.size(); it++)
        {
            CSoundRender_Emitter* pEmitter = emitters[it];
            if (pEmitter->marker != s_emitters_u)
            {
                update_emitter(pEmitter);
            }
            if (!pEmitter->isPlaying())
            {
                // Stopped
                xr_delete(pEmitter);
                emitters.erase(emitters.begin() + it);
                it--;
            }
        }
    }

    // update listener
    update_listener(P, D, N, R, fTimer_Delta);

    // Events
    for (CSoundRender_Scene* scene : m_scenes)
        scene->update();

    // net195: перепись - голоса, эмиттеры, время обновления.
    {
        SoundCensus& census = sound_census();
        u32 busy = 0;
        for (const CSoundRender_Target* T : s_targets)
            if (T->get_emitter())
                ++busy;
        size_t emitters = 0;
        for (CSoundRender_Scene* scene : m_scenes)
            emitters += scene->get_emitters().size();
        const u64 us = census_timer.GetElapsed_ns() / 1000;
        census.targets = u32(s_targets.size());
        census.targets_busy_max = std::max(census.targets_busy_max, busy);
        census.emitters_max = std::max(census.emitters_max, u32(emitters));
        ++census.updates;
        census.update_us += us;
        census.update_us_max = std::max(census.update_us_max, us);
    }

    report_top_sounds(); // net213

    isLocked = false;
    Stats.Update.End();
}

// net213: -snd_diag, раз в 5 с: чаще всего запускаемые звуки и звуки, у
// которых больше всего живых эмиттеров (голос / ждут / за стеной).
void CSoundRender_Core::report_top_sounds()
{
    if (!sound_census_enabled() || fTimerPersistent_Value - m_top_report_time < 5.f)
        return;
    m_top_report_time = fTimerPersistent_Value;

    xr_vector<std::pair<const CSound_source*, std::pair<u32, u32>>> plays;
    sound_play_top(plays);
    std::sort(plays.begin(), plays.end(),
        [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    string1024 line = "";
    for (size_t i = 0; i < plays.size() && i < 6; ++i)
    {
        string128 one;
        xr_sprintf(one, " %s=%u(rw%u)", plays[i].first->file_name(), plays[i].second.first, plays[i].second.second);
        xr_strcat(line, one);
    }
    const u32 dropped = sound_play_dropped(); // net215
    if (!plays.empty() || dropped)
        DiagMsg("~ snd.top plays/5s:%s | dropped(>40/s per file)=%u", line, dropped);

    struct Live
    {
        u32 count{}, voiced{}, waiting{}, occluded{};
        float distance{};
    };
    xr_unordered_map<const CSoundRender_Source*, Live> live;
    for (CSoundRender_Scene* scene : m_scenes)
        for (CSoundRender_Emitter* E : scene->get_emitters())
        {
            if (!E->owner_data)
                continue;
            Live& l = live[E->source()];
            ++l.count;
            l.voiced += E->target ? 1u : 0u;
            l.waiting += E->m_current_state == CSoundRender_Emitter::stStartingDelayed ? 1u : 0u;
            l.occluded += !E->b2D && E->occluder_volume < 0.99f ? 1u : 0u;
            l.distance += E->b2D ? 0.f : listener_position().distance_to(E->p_source.position);
        }
    xr_vector<std::pair<const CSoundRender_Source*, Live>> list(live.begin(), live.end());
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second.count > b.second.count; });
    line[0] = 0;
    for (size_t i = 0; i < list.size() && i < 6; ++i)
    {
        const Live& l = list[i].second;
        string256 one;
        xr_sprintf(one, " %s=%u(voice%u wait%u occ%u %.0fm)", list[i].first->file_name(), l.count, l.voiced,
            l.waiting, l.occluded, l.distance / float(l.count));
        xr_strcat(line, one);
    }
    if (!list.empty())
        DiagMsg("~ snd.top live:%s", line);
}

void CSoundRender_Core::render()
{
    ZoneScoped;

    isLocked = true;
    Stats.Render.Begin();

    for (CSoundRender_Target* T : s_targets)
    {
        if (CSoundRender_Emitter* emitter = T->get_emitter())
        {
            emitter->render();
        }
    }

    Stats.Render.End();
    isLocked = false;
}

void CSoundRender_Core::statistic(CSound_stats* dest, CSound_stats_ext* ext)
{
    if (dest)
    {
        dest->_rendered = 0;
        dest->_simulated = 0;
        dest->_events = 0;

        for (auto T : s_targets)
        {
            if (T->get_emitter() && T->get_Rendering())
                dest->_rendered++;
        }

        for (CSoundRender_Scene* scene : m_scenes)
        {
            dest->_simulated += scene->get_emitters().size();
            dest->_events += scene->get_prev_events_count();
        }
    }
    if (ext)
    {
        for (CSoundRender_Scene* scene : m_scenes)
        {
            auto& emitters = scene->get_emitters();
            for (const auto emitter : emitters)
            {
                CSound_stats_ext::SItem item;
                item._3D = !emitter->b2D;
                item._rendered = !!emitter->target;
                item.params = emitter->p_source;
                item.volume = emitter->smooth_volume;
                if (emitter->owner_data)
                {
                    item.name = emitter->source()->file_name();
                    item.game_object = emitter->owner_data->g_object;
                    item.game_type = emitter->owner_data->g_type;
                    item.type = emitter->owner_data->s_type;
                }
                else
                {
                    item.game_object = nullptr;
                    item.game_type = 0;
                    item.type = st_Effect;
                }
                ext->append(item);
            }
        }
    }
}

void CSoundRender_Core::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    Stats.FrameEnd();
    CSound_stats sndStat;
    statistic(&sndStat, nullptr);
    font.OutNext("*** SOUND:    %2.2fms", Stats.Update.result);
    font.OutNext("    RENDER:   %2.2fms", Stats.Render.result);
    font.OutNext("Rendered:     %d", sndStat._rendered);
    font.OutNext("Simulated:    %d", sndStat._simulated);
    font.OutNext("Events:       %d", sndStat._events);
    Stats.FrameStart();
}
