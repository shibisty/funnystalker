#include "stdafx.h"

#include "SoundRender_TargetM.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"
#include "SoundRender_Mixer.h"
#include "Engine/xrEngine/api/engine/ai_sounds.h" // net209: громкие типы звука
#include "SoundRender_CoreM.h" // net367
#include "SoundRender_Pan.h"   // net367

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

// net367: -snd_diag - громкий звук далеко: что доходит до слушателя. Строка
// на запуск голоса (после задержки распространения), до 12 за 5 с.
static void report_far_sound(const CSoundRender_Emitter& E)
{
    const auto& owner = E.owner_data;
    if (!sound_census_enabled() || E.b2D || !owner ||
        !(u32(owner->g_type) & (SOUND_TYPE_SHOOTING | SOUND_TYPE_OBJECT_EXPLODING)))
        return;
    const Fvector& L = SoundRender->listener_position();
    const float d = E.p_source.position.distance_to(L);
    if (d < 25.f)
        return;
    static float s_window = -1.f;
    static u32 s_lines = 0;
    const float now = SoundRender->fTimerPersistent_Value;
    if (now - s_window >= 5.f)
    {
        s_window = now;
        s_lines = 0;
    }
    if (++s_lines > 12)
        return;

    const float dist = sound_pan::distance_gain(d, E.p_source.min_distance, E.p_source.max_distance, psSoundRolloff);
    const float level = dist * std::max(E.p_source.volume, 1e-6f);
    const float delay = psSoundPropagation ? std::min(d / 343.3f, 1.5f) : 0.f;
    const auto* core = static_cast<const CSoundRender_CoreM*>(SoundRender);
    const float air_d = d * core->air_scale();
    const float blocked = 1.f - psSoundOcclusionScale;
    const float occlusion = blocked > 0.f ? (1.f - E.occluder_volume) / blocked : 0.f;
    if (air_d > sound_air::min_distance)
    {
        const float fc = sound_air::cutoff_hz(air_d);
        DiagMsg("~ snd.far: %s d=%.0fm delay=%.0fms level=%.1fdB (vol %.2f, min %.0f max %.0f) air x%.2f: 1k %.1f 2k %.1f "
            "4k %.1f 8k %.1f dB occ=%.2f",
            E.source()->file_name(), d, delay * 1000.f, 20.f * std::log10(level), E.p_source.volume,
            E.p_source.min_distance, E.p_source.max_distance, core->air_scale(),
            sound_air::filter_db(fc, 1000.f, 48000.f), sound_air::filter_db(fc, 2000.f, 48000.f),
            sound_air::filter_db(fc, 4000.f, 48000.f), sound_air::filter_db(fc, 8000.f, 48000.f), occlusion);
    }
    else
        DiagMsg("~ snd.far: %s d=%.0fm delay=%.0fms level=%.1fdB (vol %.2f, min %.0f max %.0f) air off occ=%.2f",
            E.source()->file_name(), d, delay * 1000.f, 20.f * std::log10(level), E.p_source.volume,
            E.p_source.min_distance, E.p_source.max_distance, occlusion);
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
    report_far_sound(*m_pEmitter); // net367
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
    // net375 (W3): «тень» ветра - против ветра дальний звук глуше, по ветру - чуть громче
    // (sound_air::wind_gain_db; ветер - у слушателя, из мира)
    if (!m_pEmitter->b2D && psSoundWindShadow > 0.f)
    {
        const Fvector& wind = static_cast<const CSoundRender_CoreM*>(SoundRender)->listener_wind();
        const float speed = wind.magnitude();
        Fvector to = Fvector().sub(SoundRender->listener_position(), src.position);
        const float d = to.magnitude();
        if (speed > 0.1f && d > 1.f)
        {
            const float c = to.dotproduct(wind) / (d * speed);
            gain *= std::pow(10.f, psSoundWindShadow * sound_air::wind_gain_db(speed, c, d) / 20.f);
        }
    }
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
