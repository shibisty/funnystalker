#include "stdafx.h"

#include "SoundRender_TargetM.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"
#include "SoundRender_Mixer.h"
#include "Include/xrEngine/ai_sounds.h" // net209: громкие типы звука

// net201 (S4): голос бэкенда miniaudio. Громкость и pitch - как у TargetA.
static constexpr float s_max_gain = 4.f; // net199: громкость звука бывает > 1

void CSoundRender_TargetM::_destroy() { sound_mixer::voice_stop(m_mixer, m_voice); }

void CSoundRender_TargetM::start(CSoundRender_Emitter* E)
{
    inherited::start(E);
    const auto& info = m_pEmitter->source()->data_info();
    m_block_frames = info.blockAlign ? info.bytesPerBuffer / info.blockAlign : 0;
    m_frame_bytes = u32(info.bitsPerSample / 8) * m_channels; // net202: сведённый в моно - кадр моно
}

void CSoundRender_TargetM::begin()
{
    const auto& info = m_pEmitter->source()->data_info();
    const bool ok = m_block_frames &&
        sound_mixer::voice_start(m_mixer, m_voice, m_channels, info.samplesPerSec,
            info.format == SoundFormat::Float32, m_block_frames * sdef_target_count_submit);
    if (!ok)
    {
        Msg("! sound: miniaudio: voice %u can't play [%s] (%u ch, %u Hz)", m_voice, m_pEmitter->source()->file_name(),
            u32(info.channels), info.samplesPerSec);
        return;
    }
    submit();
    sound_mixer::voice_play(m_mixer, m_voice);
}

void CSoundRender_TargetM::submit()
{
    while (m_block_frames && sound_mixer::voice_writable(m_mixer, m_voice) >= m_block_frames)
    {
        const auto [data, size] = next_block();
        const u32 frames = u32(size) / m_frame_bytes;
        if (!frames)
            break;
        sound_mixer::voice_write(m_mixer, m_voice, data, frames);
    }
}

void CSoundRender_TargetM::render()
{
    inherited::render();
    begin();
}

void CSoundRender_TargetM::rewind()
{
    inherited::rewind();
    begin(); // кольцо заново: блоки эмиттер уже перезаполнил с начала
}

void CSoundRender_TargetM::stop()
{
    if (rendering)
        sound_mixer::voice_stop(m_mixer, m_voice);
    inherited::stop();
}

void CSoundRender_TargetM::update()
{
    inherited::update();
    submit();
}

void CSoundRender_TargetM::fill_parameters()
{
    R_ASSERT1_CURE(m_pEmitter, { return; });
    inherited::fill_parameters();

    const auto& src = m_pEmitter->p_source;
    sound_mixer::VoiceParams p;
    p.position[0] = src.position.x;
    p.position[1] = src.position.y;
    p.position[2] = -src.position.z; // оси OpenAL, как у TargetA
    p.relative = m_pEmitter->b2D;
    p.min_distance = src.min_distance;
    p.max_distance = src.max_distance;
    p.rolloff = psSoundRolloff;

    float gain = m_pEmitter->smooth_volume;
    clamp(gain, EPS_S, s_max_gain);
    p.gain = gain;

    float pitch = src.freq;
    if (!m_pEmitter->bIgnoringTimeFactor)
        pitch *= psSoundTimeFactor;
    clamp(pitch, EPS_L, 100.f);
    p.pitch = pitch;

    // net204: музыка в реверб среды не идёт.
    const auto& owner = m_pEmitter->owner_data;
    p.send = owner && owner->s_type == st_Music ? 0.f : 1.f;
    p.bus = m_pEmitter->reverb_bus; // net207: среда источника (CSoundRender_CoreM::assign_buses)

    // net209: окклюзия - доля пути через стену: occluder_volume 1 - открыт,
    // occlusion_scale (0.1..0.5, system.ltx) - за стеной, меньше - SOM.
    const float blocked = 1.f - psSoundOcclusionScale;
    p.occlusion = m_pEmitter->b2D || blocked <= 0.f ? 0.f : (1.f - m_pEmitter->occluder_volume) / blocked;
    // net209: громкий - выстрел или взрыв (тип из комментария ogg: у
    // выстрелов ЗП 0x80200000, у взрывов 0x08000100).
    p.loud = owner && (u32(owner->g_type) & (SOUND_TYPE_SHOOTING | SOUND_TYPE_OBJECT_EXPLODING)) != 0;
    // net211: попадание пули и рикошет (у ЗП 0x80080000) - удар.
    p.impact = owner && !p.loud && (u32(owner->g_type) & SOUND_TYPE_BULLET_HIT) != 0;

    sound_mixer::voice_set(m_mixer, m_voice, p);
}
