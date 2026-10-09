#pragma once
// net204 (S5, шаг 2): реверб бэкенда miniaudio. Без движка и без miniaudio -
// проверяется в xrTests (test_sound_reverb.cpp).
//
// Параметры - поля среды EAX (CSoundRender_Environment, библиотека
// senvironment.xr), переведённые в линейные величины: общий уровень (Room),
// уровень на 5 кГц (RoomHF), время затухания и его доля на 5 кГц, уровни и
// задержки отражений и хвоста, диффузия.
//
// Устройство: вход (моно - сумма посылов голосов) -> полка ВЧ -> линия
// задержки: ранние отражения - 6 отводов через L/R на задержке отражений;
// хвост - 2 диффузора (всепропускающие) и сеть задержек из 8 линий с
// ортогональной обратной связью (Адамар), затухание на линии - по времени
// затухания, фильтр на линии - по доле затухания на 5 кГц.
// Громкость откалибрована по OpenAL Soft (EFX EAXREVERB, замер 25.09 в
// doc/sound_plan.md §5.1): энергия хвоста при единичных усилениях как у
// OpenAL Soft на тех же временах затухания, отражения - как у него.
#include <array>
#include <cstdint>
#include <vector>

namespace sound_reverb
{
struct Params
{
    float gain{};                  // общий уровень (Room), линейно; 0 - реверба нет
    float gain_hf{ 1.f };          // уровень на 5 кГц к НЧ (RoomHF)
    float decay{ 1.49f };          // с
    float decay_hf_ratio{ 0.83f }; // доля времени затухания на 5 кГц
    float reflections{ 0.f };      // уровень отражений, линейно
    float reflections_delay{ 0.007f };
    float late{ 1.f };             // уровень хвоста, линейно
    float late_delay{ 0.011f };    // задержка хвоста после отражений
    float size{ 7.5f };            // м
    float diffusion{ 1.f };
    float room_rolloff{ 0.f };     // net205: затухание посыла с расстоянием (0 - нет, как в комнате)
    // net209: доля «снаружи» (0..1). Снаружи реверб - эхо от далёких стен и
    // опушек; его слышно у громких звуков (выстрел, взрыв), у голоса и шагов
    // оно ниже порога и маскируется - посыл тихих звуков там -20 дБ.
    float outdoor{ 0.f };
};

// Из полей EAX (мБ - миллибелы, 1/100 дБ).
[[nodiscard]] Params from_eax(float room_mb, float room_hf_mb, float decay, float decay_hf_ratio,
    float reflections_mb, float reflections_delay, float reverb_mb, float reverb_delay, float size, float diffusion,
    float room_rolloff = 0.f);

// Энергия хвоста OpenAL Soft при единичных усилениях, дБ к энергии импульса,
// по времени затухания (замер: 0.5 с -17.6, 1 с -7.8, 2 с -2.35, 4 с +0.63).
[[nodiscard]] float late_energy_db(float decay);

class Reverb
{
public:
    // Буферы - под частоту; зовётся не из потока звука.
    void init(unsigned sample_rate);
    // Новые параметры; коэффициенты пересчитываются здесь (дёшево), громкости
    // меняются плавно за следующий process.
    void set(const Params& params);
    // Добавить стерео-выход реверба к out (frames кадров L R) по моно-входу in.
    void process(const float* in, float* out, std::uint32_t frames);
    void reset();

    [[nodiscard]] bool silent() const { return m_gain_now == 0.f && m_gain == 0.f && m_energy < 1e-12f; }

private:
    static constexpr unsigned lines = 8;
    static constexpr unsigned taps = 6;

    unsigned m_rate{};
    Params m_params{};

    // Вход: полка ВЧ (однополюсный ФНЧ + прямой сигнал).
    float m_hf_state{};
    float m_hf_coeff{};
    float m_hf_mix{ 1.f };

    // Предзадержка на вход (отражения и начало хвоста).
    std::vector<float> m_pre;
    std::uint32_t m_pre_pos{};
    std::array<std::uint32_t, taps> m_tap_delay{};
    std::array<float, taps> m_tap_gain{};
    std::uint32_t m_late_delay{};

    // Диффузоры.
    std::array<std::vector<float>, 2> m_ap;
    std::array<std::uint32_t, 2> m_ap_pos{};
    float m_ap_coeff{};

    // Сеть задержек.
    std::array<std::vector<float>, lines> m_line;
    std::array<std::uint32_t, lines> m_line_pos{};
    // net212: медленное «плавание» длины линий (до 0.8 мс, 0.3-1.1 Гц) -
    // собственные частоты сети не стоят на месте и не звенят под очередью.
    std::array<float, lines> m_mod_phase{};
    std::array<float, lines> m_mod_step{};
    float m_mod_depth{};
    std::array<float, lines> m_mod_y{}; // всепропускающая интерполяция (Тиран 1-го порядка)
    std::array<float, lines> m_line_gain{};
    std::array<float, lines> m_damp_ratio{}; // доля ВЧ за проход линии
    std::array<float, lines> m_damp_state{};  // ФНЧ полки в петле (2 звена)
    std::array<float, lines> m_damp_state2{};
    std::array<float, lines> m_line_out{};   // выход линии на этом отсчёте
    float m_damp_lp{};

    float m_late_norm{ 1.f };  // калибровка хвоста к OpenAL Soft
    float m_early_norm{ 1.f }; // калибровка отражений
    float m_unit_energy{};     // энергия хвоста сети при T=1 с, без калибровки

    // Громкости - плавно.
    float m_gain{}, m_gain_now{};
    float m_late{}, m_late_now{};
    float m_refl{}, m_refl_now{};
    float m_energy{}; // грубая оценка остатка хвоста - чтобы не считать тишину

    void configure_lines(float decay, float hf_ratio);
    float run_line_network(float input);
};
} // namespace sound_reverb
