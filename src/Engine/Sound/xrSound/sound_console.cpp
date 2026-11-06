#include "stdafx.h"
// net1175 (F3b): команды консоли звука - в модуле звука (были в xrEngine/xr_ioc_cmd.cpp). Регистрирует
// CSoundManager::RegisterConsole из CCC_Register движка - до чтения user.ltx, значения не теряются.
#include "SoundManager.h"
#include "Engine/xrEngine/Engine.h" // ENGINE_API, pureFrame, Engine.Sound
#include "Engine/xrEngine/IInputReceiver.h" // база CConsole
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"

// net198: бэкенд звука
const xr_token snd_backend_token[] = {{"miniaudio", snd_backend_miniaudio}, {"null", snd_backend_null}, // net201
    {"openal", snd_backend_openal}, {0, 0}};

namespace
{
// net203b (S5): принудительная среда слушателя - проверить реверб на слух.
class CCC_SND_EnvForce : public IConsole_Command
{
public:
    CCC_SND_EnvForce(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override { sound_env_force(args); }
    void Info(TInfo& I) override { xr_strcpy(I, "environment preset name (room, plant, bathroom...) or off"); }
};

class CCC_SND_Restart : public IConsole_Command
{
public:
    CCC_SND_Restart(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        // net201 (S4): пересоздать устройство и голоса бэкенда snd_backend -
        // на загруженном уровне тоже, звуки продолжаются.
        xrSound_Module()->Restart();
    }
};

class CCC_soundDevice : public CCC_Token
{
    typedef CCC_Token inherited;

public:
    CCC_soundDevice(pcstr N) : inherited(N, &snd_device_id, NULL){};
    virtual ~CCC_soundDevice() {}
    virtual void Execute(pcstr args)
    {
        GetToken();
        if (!tokens)
            return;
        inherited::Execute(args);
    }

    void GetStatus(TStatus& S) override
    {
        GetToken();
        if (!tokens)
            return;
        inherited::GetStatus(S);
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = xrSound_Module()->GetDevicesList().data();
        return tokens;
    }

    virtual void Save(IWriter* F)
    {
        GetToken();
        if (!tokens)
            return;
        inherited::Save(F);
    }
};
} // namespace

void CSoundManager::RegisterConsole()
{
    CMD1(CCC_SND_Restart, "snd_restart");
    CMD2(CCC_Float, "snd_volume_eff", &psSoundVEffects);
    CMD2(CCC_Float, "snd_volume_music", &psSoundVMusic);
    CMD3(CCC_Mask, "snd_efx", &psSoundFlags, ss_EFX);
    CMD3(CCC_Mask, "snd_use_float32", &psSoundFlags, ss_UseFloat32);
    // net198: snd_targets (32) заменён на snd_voices: 0 - сколько даст
    // устройство (до 128), иначе 4..512. net201: snd_backend openal|miniaudio|null -
    // применяется snd_restart (на уровне тоже) или при следующем старте.
    CMD4(CCC_Integer, "snd_voices", &psSoundVoices, 0, 512);
    CMD3(CCC_Token, "snd_backend", &psSoundBackend, snd_backend_token);
    // net203 (S5): среда слушателя по геометрии уровня, где нет level.snd_env.
    CMD4(CCC_Integer, "snd_env_probe", &psSoundEnvProbe, 0, 1);
    CMD4(CCC_Integer, "snd_async_load", &psSoundAsyncLoad, 0, 1); // net930
    CMD4(CCC_Integer, "snd_async_late", &psSoundAsyncLate, 0, 5000); // net930, мс
    CMD4(CCC_Float, "snd_env_gain", &psSoundEnvGain, -20.f, 20.f); // net203b, дБ
    CMD4(CCC_Float, "snd_echo_gain", &psSoundEchoGain, -40.f, 20.f); // net210, дБ; -40 - эха нет
    CMD4(CCC_Float, "snd_deafness", &psSoundDeafness, 0.f, 3.f); // net211: оглушение, 0 - выкл
    CMD4(CCC_Integer, "snd_propagation", &psSoundPropagation, 0, 1); // net211: задержка d/343 с
    CMD4(CCC_Float, "snd_air_absorption", &psSoundAirAbsorption, 0.f, 4.f); // net367: 0 - выкл, 1 - ISO 9613-1
    CMD4(CCC_Float, "snd_wind_shadow", &psSoundWindShadow, 0.f, 2.f); // net375: «тень» ветра, 0 - выкл
    CMD4(CCC_Integer, "snd_channels", &psSoundOutputChannels, 0, 8); // net219: 0 - как у устройства, 2/4/6/8
    CMD1(CCC_SND_EnvForce, "snd_env_force");
    // net223 (S7): snd_acceleration и snd_cache_size убраны - ни на что не влияли
    // (строки в старом user.ltx дадут "! Unknown command" один раз, до сохранения).

    CMD1(CCC_soundDevice, "snd_device");
    // было в xr_ioc_cmd.cpp после регистрации: настройка из system.ltx
    psSoundOcclusionScale = pSettings->r_float("sound", "occlusion_scale");
    clamp(psSoundOcclusionScale, 0.1f, .5f);
}
