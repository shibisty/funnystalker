#pragma once
// net201 (S4, doc/sound_plan.md): бэкенд miniaudio.
//
// Устройство и смешивание - sound_mixer (SoundRender_Mixer.h): ma_device,
// голоса-кольца, панорама и затухание как у OpenAL Soft, чтобы громкости
// при смене бэкенда совпадали. Эмиттеры, подкачка, приоритеты - общие
// (CSoundRender_Core); голос - CSoundRender_TargetM. Новых эффектов нет:
// реверб по средам и эхо - этапы S5-S6. EAX здесь нет.
#include "SoundRender_Core.h"
#include "SoundRender_Reverb.h" // net204
#include "SoundRender_Echo.h"   // net210

namespace sound_mixer
{
struct Mixer;
}
static constexpr unsigned sound_reverb_buses = 4; // net207: = sound_mixer::reverb_buses (проверка в .cpp)

class CSoundRender_CoreM final : public CSoundRender_Core
{
    using inherited = CSoundRender_Core;

    sound_mixer::Mixer* m_mixer{};
    CTimer m_stats_timer;
    sound_reverb::Params m_reverb{}; // net204: последние отданные микшеру
    bool m_reverb_sent{};

    // net207: шины реверба для источников в другой среде, чем слушатель.
    // Шина 0 - среда слушателя; 1..3 - по среде источника (ключ - грубые
    // классы затухания, уровня, первого отражения и «снаружи»). Шина без
    // голосов 4 с - свободна (хвост к тому времени угас). Задержка первого
    // отражения в ключ не входит: она меняется от места в той же комнате.
    struct EnvKey
    {
        s16 decay{}, level{};
        bool outside{};
        bool operator==(const EnvKey& o) const
        {
            return decay == o.decay && level == o.level && outside == o.outside;
        }
    };
    struct Bus
    {
        bool used{};
        EnvKey key{};
        CSoundRender_Environment env;
        float last_used{};
        float outdoor{}; // net209: доля «снаружи» у среды источника
        u32 voices{};
    };
    Bus m_buses[sound_reverb_buses];
    static EnvKey make_key(const CSoundRender_Environment& env);
    u8 acquire_bus(const EnvKey& key, const CSoundRender_Environment& env, float now);
    void assign_buses();
    float listener_deafness() override; // net221
    u32 m_occluded_max{}; // net209: -snd_diag, голосов за стеной
    float m_air_sent{ -1.f }; // net367: последний множитель поглощения воздухом
    Fvector m_wind{}; // net375: ветер у слушателя

    // net210 (S6): стены вокруг слушателя для эха громких звуков снаружи.
    void update_echo_field(const Fvector& P);
    sound_echo::Field m_echo{};
    bool m_echo_sent{};
    Fvector m_echo_position{};
    float m_echo_time{ -1.f };
    u32 m_echo_hits{};
    float m_echo_nearest{};

protected:
    void update_listener(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R, float dt) override;

public:
    explicit CSoundRender_CoreM(CSoundManager& p) : CSoundRender_Core(p) {}
    ~CSoundRender_CoreM() override;

    // net626: список snd_device - устройства вывода miniaudio (было - перечисление OpenAL); открытие - по имени
    void _initialize_devices_list() override;
    void _initialize() override;
    void _clear() override;
    void release_device() override;

    void set_master_volume(float f) override;
    void update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R) override;

    // net367: множитель расстояния для поглощения воздухом (snd_air_absorption x условия у слушателя).
    [[nodiscard]] float air_scale() const { return m_air_sent < 0.f ? 0.f : m_air_sent; }
    // net375: ветер у слушателя (м/с, куда дует) - «тень» ветра голосов (TargetM::fill_parameters)
    [[nodiscard]] const Fvector& listener_wind() const { return m_wind; }

    [[nodiscard]] pcstr backend_name() const override { return "miniaudio"; }
    [[nodiscard]] u32 backend_kind() const override { return snd_backend_miniaudio; }
};
