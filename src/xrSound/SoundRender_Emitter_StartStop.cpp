#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"
#include "SoundRender_Target.h"

void CSoundRender_Emitter::start(const ref_sound& _owner, u32 flags, float delay)
{
    const bool _loop = flags & sm_Looped;
    bIgnoringTimeFactor = flags & sm_IgnoreTimeFactor;
    starting_delay = delay;
    m_propagated = false; // net211

    VERIFY(_owner);
    owner_data = _owner;
    VERIFY(owner_data);
    p_source.position.set(0, 0, 0);

    // net199: параметры файла (спутник, комментарий) поверх умолчаний типа
    // звука; вызывающий потом может задать своё (set_range, set_volume).
    const sound_params::Resolved params = sound_params::resolve(source()->params(), owner_data->g_type);
    p_source.min_distance = params.min_dist;
    p_source.max_distance = params.max_dist;
    p_source.base_volume = params.volume;
    p_source.volume = 1.f;
    p_source.freq = 1.f;
    p_source.max_ai_distance = params.max_ai_dist;

    if (fis_zero(delay, EPS_L))
    {
        m_current_state = _loop ? stStartingLooped : stStarting;
    }
    else
    {
        m_current_state = _loop ? stStartingLoopedDelayed : stStartingDelayed;
        fTimeToPropagade = bIgnoringTimeFactor ? SoundRender->TimerPersistent.GetElapsed_sec() : SoundRender->Timer.GetElapsed_sec();
    }
    bStopping = FALSE;
    bRewind = FALSE;

    // net197: без голосов (null-бэкенд) звук только симулируется - ни
    // буферов подкачки, ни открытого потока декодера не нужно.
    if (!SoundRender->has_voices())
        return;

    // Calc storage
    for (auto& buf : temp_buf)
        buf.resize(source()->data_info().bytesPerBuffer);

    stream = source()->open();
    m_stream_generation = m_source_generation;
}

void CSoundRender_Emitter::i_stop()
{
    bRewind = FALSE;
    if (target)
        stop_target();

    wait_prefill();
    if (owner_data)
    {
        source()->close(stream);
        Event_ReleaseOwner();
        VERIFY(this == owner_data->feedback);
        owner_data->feedback = NULL;
        owner_data = NULL;
    }
    m_current_state = stStopped;
}

void CSoundRender_Emitter::stop(bool isDeffered)
{
    if (isDeffered)
        bStopping = TRUE;
    else
        i_stop();
}

void CSoundRender_Emitter::rewind()
{
    bStopping = FALSE;
    bRewind = TRUE;
}

void CSoundRender_Emitter::pause(bool bVal, int id)
{
    if (bVal)
    {
        if (0 == iPaused)
            iPaused = id;
    }
    else
    {
        if (id == iPaused)
            iPaused = 0;
    }
}

void CSoundRender_Emitter::cancel()
{
    // Msg		("- %10s : %3d[%1.4f] : %s","cancel",dbg_ID,priority(),source->fname);
    switch (m_current_state)
    {
    case stPlaying:
        stop_target();
        m_current_state = stSimulating;
        break;
    case stPlayingLooped:
        stop_target();
        m_current_state = stSimulatingLooped;
        break;
    default: VERIFY2(false, "Non playing ref_sound forced out of render queue"); break;
    }
}

void CSoundRender_Emitter::detach_target()
{
    if (!target)
        return;
    switch (m_current_state)
    {
    case stPlaying:
    case stPlayingLooped: cancel(); break;
    default: stop_target(); break; // голос без игры - не бывает, но и тогда отдать
    }
}

void CSoundRender_Emitter::ensure_buffers()
{
    const u32 size = source()->data_info().bytesPerBuffer;
    if (temp_buf[0].size() == size)
        return;
    wait_prefill();
    for (auto& buf : temp_buf)
        if (buf.size() != size)
            buf.resize(size);
}

void CSoundRender_Emitter::stop_target()
{
    wait_prefill();
    R_ASSERT1_CURE(target, { return; });
    target->stop();
    target = nullptr;
    source()->close(stream);
}
