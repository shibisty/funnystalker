#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)
#include "step_manager_defs.h"

class CEntityAlive;
class CBlend;
struct SGameMtlPair;
class XRGAMEPLAY_API CStepManager
{
    u8 m_legs_count;

    STEPS_MAP m_steps_map;
    SStepInfo m_step_info;

    CEntityAlive* m_object;

    u16 m_foot_bones[MAX_LEGS_COUNT];
    CBlend* m_blend;
    struct material_sound
    {
        u8 m_last_step_sound_played;
        SGameMtlPair* last_mtl_pair;
        material_sound() : m_last_step_sound_played(u8(-1)), last_mtl_pair(0) {}
        void play_next(SGameMtlPair* mtl_pair, CEntityAlive* object, float volume, bool b_hud_mode);
    } m_step_sound;

    u32 m_time_anim_started;
    // net214: не чаще одного шага в 60 мс; пропущенные шаги - для лога.
    u32 m_last_step_time{};
    u32 m_steps_skipped{};
    bool m_storm_reported{};
    // net215: та же анимация, запущенная заново раньше конца цикла, - фаза
    // шагов не сбрасывается (иначе шаг с временем 0 - на каждый перезапуск).
    MotionID m_motion{};
    u32 m_restarts{};

public:
    CStepManager();
    virtual ~CStepManager();

    // init on construction
    virtual IFactoryObject* _construct();
    virtual void reload(LPCSTR section);

    // call on set animation
    void on_animation_start(MotionID motion_id, CBlend* blend);
    // call on updateCL
    void update(bool b_hud_view);

    // process event
    virtual void event_on_step() {}
protected:
    Fvector get_foot_position(ELegType leg_type);
    virtual bool is_on_ground() { return true; }
private:
    void reload_foot_bones();
    void load_foot_bones(CInifile::Sect& data);

    float get_blend_time();

public:
    // net461: фаза шага по анимации ног (та же шкала, что звук шагов): u - доля пути от прошлого шага до
    // следующего (0 - нога только что встала), leg - нога прошлого шага, period - время между шагами, с.
    // false - шагов нет (стоит, анимация без параметров шагов)
    bool step_phase(float& u, u32& leg, float& period);
};
