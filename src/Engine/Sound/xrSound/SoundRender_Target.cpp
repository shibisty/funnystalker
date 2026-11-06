#include "stdafx.h"

#include "SoundRender_Target.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"
#include "SoundRender_Formats.h" // net202

void CSoundRender_Target::start(CSoundRender_Emitter* E)
{
    R_ASSERT1_CURE(E, { return; });

    // *** Initial buffer startup ***
    // 1. Fill parameters
    // 4. Load 2 blocks of data (as much as possible)
    // 5. Deferred-play-signal (emitter-exist, rendering-false)
    m_pEmitter = E;
    priority = E->priority();
    rendering = false;

    const auto& info = E->source()->data_info();
    m_downmix = E->bDownmix && info.channels > 1; // net202
    m_channels = m_downmix ? 1 : info.channels;
}

std::pair<u8*, size_t> CSoundRender_Target::next_block()
{
    const auto block = m_pEmitter->obtain_block();
    if (!m_downmix)
        return block;
    const auto& info = m_pEmitter->source()->data_info();
    const size_t frames = info.blockAlign ? block.second / info.blockAlign : 0;
    if (info.format == SoundFormat::Float32)
    {
        m_mono.resize(frames * sizeof(float));
        sound_formats::downmix_to_mono(reinterpret_cast<const float*>(block.first),
            reinterpret_cast<float*>(m_mono.data()), frames, info.channels);
    }
    else
    {
        m_mono.resize(frames * sizeof(s16));
        sound_formats::downmix_to_mono(reinterpret_cast<const s16*>(block.first),
            reinterpret_cast<s16*>(m_mono.data()), frames, info.channels);
    }
    return { m_mono.data(), m_mono.size() };
}

void CSoundRender_Target::render()
{
    VERIFY(!rendering);
    rendering = true;
}

void CSoundRender_Target::stop()
{
    m_pEmitter = nullptr;
    rendering = false;
    priority = -1;
}

void CSoundRender_Target::rewind()
{
    VERIFY(rendering);
}

void CSoundRender_Target::update()
{
    R_ASSERT1_CURE(m_pEmitter, { return; });
}

void CSoundRender_Target::fill_parameters()
{
    VERIFY(m_pEmitter);
    //if (pEmitter->b2D)
    //    pEmitter->set_position(SoundRender->listener_position());
}
