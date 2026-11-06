#pragma once
// net370 (W1, doc/world_plan.md): мир - условия в точке без рендера.
//
// Считается каждый кадр после погоды (IGame_Persistent::OnFrame) из входов,
// одинаковых у сервера и клиента: время суток и множитель, смесь ключей погоды
// (дождь, туман, солнце, ветер ключа), зерно из имени уровня. Климат - [world]
// в openxray-ltx (умолчания - world::Climate).
//
// net371 (W2): «внутри / снаружи» в точке - проба по статике уровня (25
// лучей, как у звука: SoundRender_Probe.h), кэш по клеткам 2 м; освещённость
// объекта без рендера (net191) - здесь же.
#include "Core/xrCore/_vector3d.h"
#include "Core/xrCore/common/xr_unordered_map.h"
#include "Core/xrCore/cdb/xrCDB.h"
#include "WorldModel.h"

class IGameObject;

namespace world
{
struct Conditions
{
    float temperature_c{ 20.f };
    float humidity{ 50.f };        // %
    float pressure_kpa{ 101.325f };
    Fvector wind{};                // м/с, куда дует (с порывом)
    float gust{};                  // -1..1
    float rain{};                  // 0..1
    float fog{};
    float outdoor{ 1.f };          // 0..1: доля «снаружи» (net371); неизвестно - 1
    float daylight{};              // 0..1
};

class ENGINE_API World
{
public:
    // После погоды, каждый кадр (и на сервере, и на клиенте).
    void update();

    [[nodiscard]] const State& state() const { return m_state; }
    [[nodiscard]] const Climate& climate() const { return m_climate; }
    [[nodiscard]] std::uint32_t seed() const { return m_seed; }
    [[nodiscard]] bool valid() const { return m_valid; }
    // net640: условия у камеры этого кадра (считаются в update, главный поток) - для SDK (вкладка «Мир»)
    [[nodiscard]] const Conditions& eye() const { return m_eye; }

    // net372 (W3): ветер вручную (консоль world_wind). У сервера - по команде, у
    // клиента - из пакета времени (сервер шлёт своё); у listen-хоста мир общий.
    void set_wind_override(const WindOverride& ov) { m_override = ov; }
    [[nodiscard]] const WindOverride& wind_override() const { return m_override; }

    // Условия в точке P (мировые координаты). Только главный поток (кэш пробы).
    [[nodiscard]] Conditions conditions_at(const Fvector& P);

    // net371: доля «снаружи» в точке P, 0..1 (крыша, стены, проёмы - как у
    // звука). -1 - неизвестно: нет уровня или исчерпан бюджет новых проб кадра
    // (probe_budget); в кэше точка есть - ответ сразу. Только главный поток.
    [[nodiscard]] float outdoor_at(const Fvector& P);
    // net371: освещённость объекта в точке P без рендера, 0..1: окружение +
    // небо + солнце, небо и солнце - если луч к солнцу из P не упирается в
    // статику (ignore - сам объект). Поток любой (луч через ObjectSpace).
    [[nodiscard]] float light_at(const Fvector& P, IGameObject* ignore) const;

    // net375 (W3): кто приминает траву - живые актёр, НПС, мутанты (игра сообщает каждый кадр
    // из UpdateCL; не сообщал 2 кадра - забыт). Только картинка клиента, по сети не идёт.
    void add_bender(u16 id, const Fvector& feet, float radius);
    // Ближайшие к eye в пределах range: xyz - ноги, w - радиус; возвращает число записанных.
    u32 benders(const Fvector& eye, float range, Fvector4* out, u32 max);

    static constexpr u32 probe_budget = 8;     // новых проб за кадр
    static constexpr float probe_cell = 2.f;   // м
    static constexpr size_t probe_cache_max = 8192;

private:
    void load_climate();
    void report();
    [[nodiscard]] float probe(const Fvector& P);

    Climate m_climate{};
    bool m_climate_loaded{};
    State m_state{};
    Conditions m_eye{}; // net640
    WindOverride m_override{}; // net372
    std::uint32_t m_seed{};
    const void* m_level{}; // уровень, для которого взято зерно
    bool m_valid{};
    float m_report_time{ -1.f };

    // net371: проба «внутри / снаружи».
    CDB::COLLIDER m_collider;
    xr_unordered_map<u64, float> m_outdoor;
    u32 m_probes_frame{};  // новых проб в этом кадре
    u32 m_probes_window{}; // за окно -world_diag
    u32 m_probe_misses{};  // отказано по бюджету за окно

    // net375: примятие травы
    struct Bender
    {
        u16 id{};
        Fvector feet{};
        float radius{};
        u32 frame{};
    };
    xr_vector<Bender> m_benders;
};

ENGINE_API World& instance();
} // namespace world
