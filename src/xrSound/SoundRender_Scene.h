#pragma once

#include "SoundRender_Environment.h"

class CSoundRender_Emitter;

class CSoundRender_Scene final : public ISoundScene
{
public:
    ~CSoundRender_Scene() override;

    void stop_emitters() const override;
    int pause_emitters(bool pauseState) override;

    void set_handler(sound_event* E) override;

    void set_geometry_env(IReader* I) override;
    void set_geometry_som(IReader* I) override;
    void set_geometry_occ(CDB::MODEL* M, const Fbox& aabb) override;
    void set_probe_transparent_materials(xr_vector<u8> transparent) override; // net394

    void set_user_env(CSound_environment* E) override;
    void set_environment(u32 id, CSound_environment** dst_env) override;
    void set_environment_size(CSound_environment* src_env, CSound_environment** dst_env) override;
    CSound_environment* get_environment(const Fvector& P) override;

    void play(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f) override;
    void play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f) override;
    void play_no_feedback(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr) override;

    float get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion = 0.2f) override;
    float get_occlusion(const Fvector& P, float R, Fvector* occ) override;

    void object_relcase(IGameObject* obj) override;

    // net203 (S5): лучи probe среды (SoundRender_Probe.h) из P по CFORM
    // уровня. distance - ray_count длин, промах - sound_probe::max_range.
    // false - геометрии нет.
    // net222: outward (если есть) - луч ушёл наружу: промах или над точкой
    // попадания небо (луч вверх оттуда не упёрся за 30 м) - проём.
    bool probe(const Fvector& P, float* distance, bool* outward = nullptr);
    // net210: луч из P по CFORM уровня; false - промах или нет геометрии.
    bool ray(const Fvector& P, const Fvector& dir, float range, float& distance);
    // Среда задана явно: level.snd_env или скрипт (set_user_env) - главнее probe.
    [[nodiscard]] bool has_env_source() const { return bUserEnvironment || geom_ENV; }
    // net207: номер геометрии - растёт при смене CFORM (кэш сред источников).
    [[nodiscard]] u32 geometry_generation() const { return m_geometry_generation; }

public:
    CSoundRender_Emitter* i_play(ref_sound& S, u32 flags, float delay);

    void update();

    auto  get_events_handler() const { return sound_event_handler; }
    auto& get_events() { return s_events; }
    auto& get_prev_events_count() { return s_events_prev_count; }

    auto& get_emitters() { return s_emitters; }

private:
    xr_vector<CSoundRender_Emitter*> s_emitters;

    using event = std::pair<ref_sound, float>;
    xr_vector<event> s_events;
    size_t s_events_prev_count{};

    sound_event* sound_event_handler{};

    // Collider
    CDB::COLLIDER geom_DB;
    CDB::MODEL* geom_SOM{};
    CDB::MODEL* geom_MODEL{};
    CDB::MODEL* geom_ENV{};

    bool bUserEnvironment{};
    CSoundRender_Environment s_user_environment;

    int m_iPauseCounter{ 1 };
    u32 m_geometry_generation{}; // net207
    xr_vector<u8> m_probe_transparent; // net394: по TRI::material, 1 - луч среды проходит насквозь

    // net394: ближайшее попадание луча, пропуская прозрачные для среды материалы; false - промах.
    bool nearest_solid(const Fvector& P, const Fvector& dir, float range, float& distance);
};
