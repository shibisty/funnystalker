#include "stdafx.h"

#include "SoundRender_CoreA.h"

#include <atomic>
#include <thread>

XRSOUND_API u32 snd_device_id = u32(-1);

ISoundScene* DefaultSoundScene{};

void CSoundManager::CreateDevicesList()
{
    ZoneScoped;

    static bool noSound = strstr(Core.Params, "-nosound");

    SoundRender = xr_new<CSoundRender_CoreA>(*this);

    if (!noSound)
        SoundRender->_initialize_devices_list();

    if (!SoundRender->bPresent)
        soundDevices.emplace_back(nullptr, -1);

    GEnv.Sound = SoundRender;
}

void CSoundManager::Create()
{
    ZoneScoped;

    if (SoundRender->bPresent)
    {
        env_load();
        SoundRender->_initialize();
    }
}

std::atomic<int> g_sound_prefetch_pending{ 0 };

void sound_prefetch_begin() { g_sound_prefetch_pending.fetch_add(1, std::memory_order_relaxed); }
void sound_prefetch_end() { g_sound_prefetch_pending.fetch_sub(1, std::memory_order_release); }

void CSoundManager::Destroy()
{
    ZoneScoped;

    // Дождаться фоновых предзагрузок, прежде чем сносить то, что они зовут.
    // TaskScheduler гасится в xrCore::_destroy(), то есть позже нас, поэтому
    // воркеры здесь ещё живы и ожидание завершится.
    //
    // Ограничено по времени намеренно: если задача почему-то не отработает,
    // зависший выход хуже вылета. Строка в логе тогда скажет, что случилось -
    // это ровно тот случай, когда молчание дороже всего.
    if (g_sound_prefetch_pending.load(std::memory_order_acquire) > 0)
    {
        CTimer timer;
        timer.Start();
        while (g_sound_prefetch_pending.load(std::memory_order_acquire) > 0)
        {
            if (timer.GetElapsed_sec() > 5.f)
            {
                Msg("! sound: %d prefetch task(s) still running after 5s, tearing down anyway",
                    g_sound_prefetch_pending.load(std::memory_order_relaxed));
                break;
            }
            std::this_thread::yield();
        }
    }

    GEnv.Sound = nullptr;

    SoundRender->_clear();
    xr_delete(SoundRender);

    env_unload();

    for (auto& token : soundDevices)
    {
        pstr tokenName = const_cast<pstr>(token.name);
        xr_free(tokenName);
    }
    soundDevices.clear();
}

bool CSoundManager::IsSoundEnabled() const
{
    return SoundRender && SoundRender->bPresent;
}

void CSoundManager::env_load()
{
    string_path fn;
    if (FS.exist(fn, "$game_data$", SNDENV_FILENAME))
    {
        soundEnvironment = xr_new<SoundEnvironment_LIB>();
        soundEnvironment->Load(fn);
    }
}

void CSoundManager::env_unload()
{
    if (soundEnvironment)
        soundEnvironment->Unload();
    xr_delete(soundEnvironment);
}

SoundEnvironment_LIB* CSoundManager::get_env_library() const
{
    return soundEnvironment;
}

void CSoundManager::refresh_env_library()
{
    env_unload();
    env_load();
    SoundRender->env_apply();
}
