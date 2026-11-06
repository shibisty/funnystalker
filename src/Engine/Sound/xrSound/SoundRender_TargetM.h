#pragma once
// net201 (S4): голос бэкенда miniaudio - голос sound_mixer (SoundRender_Mixer.h).
// Как у TargetA: кольцо на sdef_target_count_submit блоков подкачки эмиттера;
// главный поток дописывает блоки по мере того, как голос их играет.
#include "SoundRender_Target.h"

namespace sound_mixer
{
struct Mixer;
}

class CSoundRender_TargetM final : public CSoundRender_Target
{
    using inherited = CSoundRender_Target;

    sound_mixer::Mixer* m_mixer;
    unsigned m_voice;
    u32 m_frame_bytes{};
    u32 m_block_frames{};

    void begin();  // голос с пустым кольцом, полным набором блоков - и играть
    void submit(); // дописать блоки, пока есть место

public:
    CSoundRender_TargetM(sound_mixer::Mixer* mixer, unsigned voice) : m_mixer(mixer), m_voice(voice) {}

    bool _initialize() override { return true; }
    void _destroy() override;
    void _restart() override {}

    void start(CSoundRender_Emitter* E) override;
    void render() override;
    void rewind() override;
    void stop() override;
    void update() override;
    void fill_parameters() override;
};
