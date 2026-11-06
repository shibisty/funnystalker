#include "stdafx.h"

#include "SoundManager.h" // net1175
#include "SoundRender_CoreM.h"    // net201
#include "SoundRender_CoreNull.h" // net197

#include <atomic>
#include <thread>

XRSOUND_API u32 snd_device_id = u32(-1);

static bool s_no_sound = false; // -nosound: только null


namespace
{
// net201: бэкенд по номеру snd_backend (Sound.h).
CSoundRender_Core* make_backend(CSoundManager& manager, u32 kind)
{
    switch (kind)
    {
    case snd_backend_null: return xr_new<CSoundRender_CoreNull>(manager);
    default: return xr_new<CSoundRender_CoreM>(manager); // net626: OpenAL убран - всё прочее = miniaudio
    }
}

pcstr backend_name(u32 kind)
{
    switch (kind)
    {
    case snd_backend_null: return "null";
    default: return "miniaudio";
    }
}

// Не открылся - следующий: miniaudio -> null (net626: OpenAL убран).
u32 fallback_of(u32 /*kind*/) { return snd_backend_null; }

u32 wanted_backend()
{
    if (s_no_sound)
        return snd_backend_null;
    // net626: openal (0, старые user.ltx) - miniaudio
    return psSoundBackend == snd_backend_null ? snd_backend_null : snd_backend_miniaudio;
}

void install(CSoundRender_Core* core)
{
    SoundRender = core;
    GEnv.Sound = core;
}

// Открыть kind, при отказе - по цепочке. reuse - уже созданный бэкенд того же
// рода со списком устройств (CoreM из CreateDevicesList), или nullptr.
CSoundRender_Core* open_chain(CSoundManager& manager, u32 kind, CSoundRender_Core* reuse)
{
    for (;;)
    {
        CSoundRender_Core* core = reuse && reuse->backend_kind() == kind ? reuse : nullptr;
        if (reuse && core != reuse)
        {
            reuse->release_device();
            xr_delete(reuse);
        }
        reuse = nullptr;
        if (!core)
        {
            core = make_backend(manager, kind);
            install(core); // перечисление устройств смотрит в SoundRender
            core->_initialize_devices_list();
        }
        install(core);
        if (core->bPresent)
            core->_initialize();
        if (core->bPresent)
            return core;
        R_ASSERT2(kind != snd_backend_null, "sound: null backend can't fail");
        const u32 next = fallback_of(kind);
        Msg("! SOUND: backend %s failed - trying %s", backend_name(kind), backend_name(next));
        core->release_device();
        xr_delete(core);
        kind = next;
    }
}
} // namespace

void CSoundManager::CreateDevicesList()
{
    ZoneScoped;

    static bool noSound = strstr(Core.Params, "-nosound");

    // net197 (S1): без устройства - null-бэкенд, а не отсутствие звука:
    // эмиттеры симулируются, события для ИИ идут (сервер -nosound/-headless).
    // Выбор snd_backend из user.ltx - позже, в Create(): список устройств
    // (snd_device; net626: перечисление miniaudio, OpenAL убран) строится
    // параллельно со стартом, до чтения настроек.
    s_no_sound = noSound;
    if (noSound)
        SoundRender = xr_new<CSoundRender_CoreNull>(*this);
    else
        SoundRender = xr_new<CSoundRender_CoreM>(*this);

    SoundRender->_initialize_devices_list();

    if (noSound || !SoundRender->bPresent)
        soundDevices.emplace_back(nullptr, -1);

    GEnv.Sound = SoundRender;
}

void CSoundManager::Create()
{
    ZoneScoped;

    // net198: бэкенд - snd_backend (user.ltx прочитан к этому моменту);
    // нет устройства или оно не открылось - null, а не тишина без событий.
    // net201: miniaudio -> null (net626: OpenAL убран).
    env_load();
    const u32 kind = wanted_backend();
    CSoundRender_Core* core = open_chain(*this, kind, SoundRender);
    if (core->backend_kind() != kind)
        Msg("* SOUND: backend %s (wanted %s)", core->backend_name(), backend_name(kind));
    else
        Msg("* SOUND: backend %s", core->backend_name());
}

// net201 (S4): snd_restart. Пересоздаются только устройство и голоса; сцены,
// источники и эмиттеры переходят новому бэкенду (adopt), игравшие звуки на
// один кадр уходят в симуляцию и получают голос с того же места.
void CSoundManager::Restart()
{
    ZoneScoped;

    if (!SoundRender || !SoundRender->bReady)
        return;

    // Подкачка звуков на воркерах держит GEnv.Sound - дождаться её.
    if (!sound_prefetch_drain(5.f))
    {
        Msg("! SOUND: snd_restart skipped - sound prefetch is still running");
        return;
    }

    CTimer timer;
    timer.Start();
    CSoundRender_Core* old = SoundRender;
    const u32 was = old->backend_kind();
    const bool old_float = old->supports_float_pcm;
    const u32 old_channels = old->channel_counts;

    old->release_voices();
    old->release_device();

    CSoundRender_Core* core = open_chain(*this, wanted_backend(), nullptr);
    core->adopt(*old);
    xr_delete(old);

    // Источники загружены под формат прежнего бэкенда. Другой формат или
    // каналы, которых новый не играет, - перечитать (звуки прервутся).
    const bool reload = core->supports_float_pcm != old_float || (old_channels & ~core->channel_counts) != 0;
    if (reload)
        core->refresh_sources();
    core->env_apply();
    Msg("* SOUND: snd_restart: %s -> %s%s, %.1f ms", backend_name(was), core->backend_name(),
        reload ? " (sources reloaded)" : "", timer.GetElapsed_sec() * 1000.f);
}

std::atomic<int> g_sound_prefetch_pending{ 0 };

SoundCensus& sound_census() // net195
{
    static SoundCensus census;
    return census;
}

#if XR_DIAG
bool sound_census_enabled() // net195
{
    static const bool enabled = strstr(Core.Params, "-snd_diag") != nullptr;
    return enabled;
}
#endif

void sound_prefetch_begin() { g_sound_prefetch_pending.fetch_add(1, std::memory_order_relaxed); }
void sound_prefetch_end() { g_sound_prefetch_pending.fetch_sub(1, std::memory_order_release); }

bool sound_prefetch_drain(float timeout_sec) // net157, см. Sound.h
{
    if (g_sound_prefetch_pending.load(std::memory_order_acquire) <= 0)
        return true;
    CTimer timer;
    timer.Start();
    while (g_sound_prefetch_pending.load(std::memory_order_acquire) > 0)
    {
        if (timer.GetElapsed_sec() > timeout_sec)
            return false;
        std::this_thread::yield();
    }
    return true;
}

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

    // Стоп-кран подкачки: ни одна задача prefill после этой строки не тронет
    // эмиттер и источник, даже если доживёт до ~TaskManager. Остановка
    // эмиттеров дожидается уже идущих задач; счётчик сцен - диагностика: сцены
    // должен был разобрать ~IGame_Persistent, и живая сцена здесь - утечка.
    extern std::atomic<bool> g_sound_prefill_enabled;
    g_sound_prefill_enabled.store(false, std::memory_order_release);
    // Живая сцена здесь - уровень, переживший выход (закрытие окна крестиком,
    // остановка из SDK). Её эмиттеры трогать нельзя: их ref_sound живут в
    // объектах уровня, и i_stop() падал в resptr_base<CSound>::_dec. Только
    // сообщение; задачи подкачки уже остановлены флагом выше.
    if (SoundRender->scenes_count())
        Msg("! sound: %u scene(s) still alive at shutdown", u32(SoundRender->scenes_count()));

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

// net1175 (F3b): фабрика модуля для приложения (xr::Engine::Create). Один на процесс.
ISoundModule* xrSound_Module()
{
    static CSoundManager s_manager;
    return &s_manager;
}
