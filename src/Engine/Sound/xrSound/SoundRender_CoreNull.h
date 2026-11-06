#pragma once
// net197 (S1, doc/sound_plan.md): бэкенд без устройства.
//
// Звук «есть», но никуда не выводится: источники открываются (длина и
// параметры из заголовка файла), эмиттеры живут и симулируются (голосов нет,
// i_allow_play всегда false), события для ИИ идут как обычно. Это штатный
// бэкенд сервера (-nosound, -headless): раньше без устройства звук не
// создавался вовсе, и ИИ на сервере ничего не слышал (замер S0, net195).
// Звуки, созданные логикой сервера, клиенты получают отдельно
// (xrGame/mp/server/world_sound.h).
#include "SoundRender_Core.h"

class CSoundRender_CoreNull final : public CSoundRender_Core
{
    using inherited = CSoundRender_Core;

public:
    explicit CSoundRender_CoreNull(CSoundManager& p) : CSoundRender_Core(p) {}

    void _initialize_devices_list() override { bPresent = true; }
    void _initialize() override;
    void _clear() override { inherited::_clear(); }
    void set_master_volume(float) override {}
    [[nodiscard]] pcstr backend_name() const override { return "null"; }
    [[nodiscard]] u32 backend_kind() const override { return snd_backend_null; }
};
