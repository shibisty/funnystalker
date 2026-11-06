#pragma once

#include "Core/xrCore/common/xr_unordered_map.h"
#include <unordered_set> // net930
#include <atomic>

#include "SoundRender.h"
#include "SoundRender_Environment.h"
#include "SoundRender_Effects.h"
#include "SoundRender_Scene.h"
#include "Engine/xrEngine/api/sound/SoundProbe.h" // net206
#include "SoundRender_Air.h"   // net367

class CSoundRender_Core : public ISoundManager
{
protected:
    struct SoundStatistics
    {
        CStatTimer Update;
        CStatTimer Render;

        SoundStatistics() { FrameStart(); }
        void FrameStart() { Update.FrameStart(); Render.FrameStart(); }
        void FrameEnd() { Update.FrameEnd(); Render.FrameEnd(); }
    };

private:
    volatile bool isLocked;

public:
    struct SListener
    {
        Fvector position;
        Fvector orientation[3];

        [[nodiscard]]
        SListener ToRHS() const
        {
            return
            {
                { position.x, position.y, -position.z },
                {
                    { orientation[0].x, orientation[0].y, -orientation[0].z },
                    { orientation[1].x, orientation[1].y, -orientation[1].z },
                    { orientation[2].x, orientation[2].y, -orientation[2].z },
                },
            };
        }
    };

protected:
    SListener Listener;

    bool bListenerMoved{};

    CSoundRender_Environment e_current;
    CSoundRender_Environment e_target;
    // net203b: то, что уходит в эффекты: e_current с поправкой snd_env_gain.
    CSoundRender_Environment e_listener;

    // net203 (S5): среда слушателя - level.snd_env, скрипт или probe.
    Fvector m_probe_position{ flt_max, flt_max, flt_max };
    float m_probe_time{ -1.f };
    float m_env_report_time{};
    float m_top_report_time{}; // net213
    void report_top_sounds();  // net213: -snd_diag
    sound_probe::Acoustics m_acoustics{}; // net206: последний замер помещения (для лога)

    // net207: среда в точке по probe (слушатель и источники звука).
    struct ProbeReport
    {
        sound_probe::Estimate estimate{};
        sound_probe::Weights weights{};
        sound_probe::Acoustics acoustics{};
    };
    bool environment_at(CSoundRender_Scene& scene, const Fvector& P, CSoundRender_Environment& out,
        ProbeReport* report);
    xr_unordered_map<u64, CSoundRender_Environment> m_env_cache;
    u32 m_env_cache_generation{ u32(-1) };

public:
    // net207: среда источника (кэш по клеткам 2 м, budget новых probe за кадр).
    bool source_environment(const Fvector& P, CSoundRender_Environment& out, u32& budget);
    // Среда слушателя - куда стремится e_current (без snd_env_gain).
    [[nodiscard]] const CSoundRender_Environment& listener_environment_target() const { return e_target; }

protected:
    void update_environment(const Fvector& P);
    SoundStatistics Stats;

public:
    CSoundManager& Parent;

    bool bPresent;
    bool bReady;

    CTimer Timer;
    CTimer TimerPersistent; // time-factor is always 1.0f
    float fTimer_Value;
    float fTimer_Delta;
    float fTimerPersistent_Value;
    float fTimerPersistent_Delta;

protected:
    // Containers
    xr_vector<CSoundRender_Scene*> m_scenes;

    Lock s_sources_lock;
    xr_unordered_map<xr_string, CSoundRender_Source*> s_sources;

    u32 s_emitters_u; // emitter update marker
    xr_vector<CSoundRender_Target*> s_targets;

    CSoundRender_Effects* m_effects{};

public:
    bool supports_float_pcm{};
    // net200: какие числа каналов играет устройство: бит n - n каналов.
    // Моно и стерео - всегда; 4, 6, 8 - если есть AL_EXT_MCFORMATS.
    u32 channel_counts{ (1u << 1) | (1u << 2) };
    [[nodiscard]] bool plays_channels(u32 n) const { return n < 32 && ((channel_counts >> n) & 1u); }

public:
    CSoundRender_Core(CSoundManager& p);

    // General
    virtual void _initialize_devices_list() = 0;
    virtual void _initialize() = 0;
    virtual void _clear() = 0;

    ISoundScene* create_scene() override;
    void destroy_scene(ISoundScene*&) override;

    void _restart() override;

    // Sound interface
    CSound* create(pcstr fName, esound_type sound_type, u32 game_type) override;
    void prefetch(pcstr fName) override;
    void attach_tail(CSound& S, pcstr fName) override;

    void destroy(CSound& S) override;

    void stop_emitters() override;
    size_t scenes_count() const { return m_scenes.size(); } // for shutdown diagnostics
    int pause_emitters(bool pauseState) override;

    void set_master_volume(float f) override = 0;

    void update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R) override;
    void render() override;
    void statistic(CSound_stats* dest, CSound_stats_ext* ext) override;
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;

    // listener
    const auto& listener_params() const { return Listener; }
    const Fvector& listener_position() override { return Listener.position; }
    virtual void update_listener(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R, float dt);

    void refresh_sources() override;

    // net221 (S6): см. ISoundManager.
    float outdoor_at(const Fvector& P) override;
    void set_hearing_protection(float protection) override { m_hearing_protection = std::clamp(protection, 0.f, 0.95f); }
    float listener_deafness() override { return 0.f; }
    // net1175 (F3b): через интерфейс - движок больше не трогает экспорт модуля
    void set_time_factor(float factor) override;
    void set_default_scene(ISoundScene* scene) override;
    void set_air_provider(SoundAirProvider provider) override;
    void set_wind_provider(SoundWindProvider provider) override;
    bool env_force(pcstr name) override;
    bool census_enabled() override;
    const SoundCensus* census() override;
    float m_hearing_protection{};

public:
    CSoundRender_Source* i_create_source(pcstr name);

    // net930 (RS2): разовые звуки без подгрузки в кадре. create() на потоке кадра вне загрузки: источник - заготовка
    // (имя есть, данных нет), файл читается на фоне xrResources; play до готовности запоминается (async_play_pending)
    // и звучит, когда источник готов (разовый - если опоздал не больше snd_async_late мс, петля - всегда).
    // s_pending_sources - под s_sources_lock; заготовка не в нём - готова.
    CSoundRender_Source* i_create_source_async(pcstr name);
    [[nodiscard]] bool source_ready(const CSound_source* src);
    void async_pump(); // главный поток: проиграть отложенные (CSoundRender_Core::update)
    void async_wait_all(bool leak_pending = false); // до сноса и перезагрузки источников; leak - при сносе звука
    void async_drop_scene(ISoundScene* scene); // net935: отложенные play сцены - до её удаления
    enum class PendingKind : u8 { play, at_pos, no_feedback };
    struct PendingPlay
    {
        ref_sound sound;
        ISoundScene* scene{};
        PendingKind kind{};
        u32 flags{};
        float delay{};
        Fvector pos{};
        bool has_pos{};
        float vol{}, freq{};
        bool has_vol{}, has_freq{};
        u64 when_ms{};
    };
    void async_play_pending(PendingPlay&& p);
    // CSound, созданный для заготовки: длина, байты и тип - когда готова
    static void async_refresh(CSound& S);

private:
    std::unordered_set<CSoundRender_Source*> s_pending_sources;
    std::atomic<int> s_async_jobs{0};
    xr_vector<PendingPlay> s_pending_plays;

public:

    void i_destroy_source(CSoundRender_Source* S);
    void i_start(CSoundRender_Emitter* E) const;
    bool i_allow_play(const CSoundRender_Emitter* E);
    bool i_locked() override { return isLocked; }
    // net197: есть ли голоса (у null-бэкенда нет - звук только симулируется).
    [[nodiscard]] bool has_voices() const { return !s_targets.empty(); }

    // net201 (S4): смена бэкенда на лету (CSoundManager::Restart, snd_restart).
    // Прежний бэкенд: release_voices - эмиттеры с голосом уходят в симуляцию
    // (у нового получат голос с того же места), release_device - голоса и
    // устройство закрыть. Новый: adopt - забрать сцены, источники, таймеры и
    // слушателя; у прежнего остаётся пустая оболочка.
    void release_voices();
    virtual void release_device() {}
    void adopt(CSoundRender_Core& old);
    [[nodiscard]] virtual pcstr backend_name() const = 0;
    [[nodiscard]] virtual u32 backend_kind() const = 0;

    void env_apply();

    // net367: условия воздуха в точке (температура, влажность, давление) - для
    // поглощения звука. net370: от мира (sound_set_air_provider), без него -
    // 20 °C и 50 %.
    [[nodiscard]] sound_air::Conditions air_conditions(const Fvector& P) const;
    [[nodiscard]] Fvector wind_at(const Fvector& P) const; // net375
};

extern CSoundRender_Core* SoundRender;

// net203b/net207: громче реверб среды на db дБ (Room до 0 мБ, остаток - в
// отражения и хвост); identity не трогается.
void sound_env_add_gain(CSoundRender_Environment& env, float db);
// net213: запуски звуков за окно (-snd_diag), со сбросом.
void sound_play_top(xr_vector<std::pair<const CSound_source*, std::pair<u32, u32>>>& out);
// net215: отброшено предохранителем частоты запусков (со сбросом).
u32 sound_play_dropped();
