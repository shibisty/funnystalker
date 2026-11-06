#pragma once
// net1175 (F3b): менеджер звука - реализация ISoundModule (бывший CSoundManager из Sound.h). Внутренний заголовок xrSound.
#include "Engine/xrEngine/api/sound/Sound.h"

class CSoundManager final : public ISoundModule
{
    xr_vector<xr_token> soundDevices;
    SoundEnvironment_LIB* soundEnvironment{};

public:
    void CreateDevicesList() override;
    xr_vector<xr_token>& GetDevicesList() override { return soundDevices; }
    void Create() override;
    void Destroy() override;
    // net201 (S4): snd_restart - пересоздать устройство и голоса бэкенда snd_backend (сменить бэкенд, если он
    // другой); сцены, источники и эмиттеры остаются, звуки продолжаются с того же места.
    void Restart() override;
    [[nodiscard]] bool IsSoundEnabled() const override;
    void env_load() override;
    void env_unload() override;
    void refresh_env_library() override;
    SoundEnvironment_LIB* get_env_library() const override;
    void RegisterConsole() override; // sound_console.cpp
};
