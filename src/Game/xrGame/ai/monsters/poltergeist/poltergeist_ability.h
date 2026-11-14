#pragma once
// net1354 (G5.8): способности полтергейста (огонь / телекинез) - работают с видом poltergeist класса CGenericMonster
#include "ai/monsters/telekinesis.h"
#include "ai/monsters/telekinetic_object.h"

class CGenericMonster;
class CParticlesObject;

//////////////////////////////////////////////////////////////////////////
// Interface
//////////////////////////////////////////////////////////////////////////

class CPolterSpecialAbility
{
    CParticlesObject* m_particles_object;
    CParticlesObject* m_particles_object_electro;

    LPCSTR m_particles_hidden;
    LPCSTR m_particles_damage;
    LPCSTR m_particles_death;
    LPCSTR m_particles_idle;

    ref_sound m_sound_base;
    u32 m_last_hit_frame;

protected:
    CGenericMonster* m_object;

public:
    CPolterSpecialAbility(CGenericMonster* polter);
    virtual ~CPolterSpecialAbility();

    virtual void load(LPCSTR section);
    virtual void update_schedule();
    virtual void update_frame();
    virtual void on_hide();
    virtual void on_show();
    virtual void on_destroy() {}
    virtual void on_die();
    virtual void on_hit(SHit* pHDS);
};

//////////////////////////////////////////////////////////////////////////
// Flame
//////////////////////////////////////////////////////////////////////////
class CPolterFlame : public CPolterSpecialAbility
{
    typedef CPolterSpecialAbility inherited;

    ref_sound m_sound;
    LPCSTR m_particles_prepare;
    LPCSTR m_particles_fire;
    LPCSTR m_particles_stop;
    u32 m_time_fire_delay;
    u32 m_time_fire_play;

    float m_length;
    float m_hit_value;
    u32 m_hit_delay;

    u32 m_count;
    u32 m_delay; // between 2 flames

    u32 m_time_flame_started;

    float m_min_flame_dist;
    float m_max_flame_dist;
    float m_min_flame_height;
    float m_max_flame_height;

    float m_pmt_aura_radius;

    // Scanner
    float m_scan_radius;
    u32 m_scan_delay_min;
    u32 m_scan_delay_max;

    SPPInfo m_scan_effector_info;
    float m_scan_effector_time;
    float m_scan_effector_time_attack;
    float m_scan_effector_time_release;
    ref_sound m_scan_sound;

    bool m_state_scanning;
    u32 m_scan_next_time;

    enum EFlameState
    {
        ePrepare,
        eFire,
        eStop
    };

public:
    struct SFlameElement
    {
        const IGameObject* target_object;
        Fvector position;
        Fvector target_dir;
        u32 time_started;
        ref_sound sound;
        CParticlesObject* particles_object;
        EFlameState state;
        u32 time_last_hit;
    };

private:
    using FLAME_ELEMS_VEC = xr_vector<SFlameElement*>;
    FLAME_ELEMS_VEC m_flames;

public:
    CPolterFlame(CGenericMonster* polter);
    virtual ~CPolterFlame();

    virtual void load(LPCSTR section);
    virtual void update_schedule();
    virtual void on_destroy();
    virtual void on_die();

private:
    void select_state(SFlameElement* elem, EFlameState state);
    bool get_valid_flame_position(const IGameObject* target_object, Fvector& res_pos);
    void create_flame(const IGameObject* target_object);
};

//////////////////////////////////////////////////////////////////////////
// TELE
//////////////////////////////////////////////////////////////////////////
class CPolterTele : public CPolterSpecialAbility
{
    typedef CPolterSpecialAbility inherited;

    xr_vector<IGameObject*> m_nearest;

    // external params
    float m_pmt_radius;
    float m_pmt_object_min_mass;
    float m_pmt_object_max_mass;
    u32 m_pmt_object_count;
    u32 m_pmt_time_to_hold;
    u32 m_pmt_time_to_wait;
    u32 m_pmt_time_to_wait_in_objects;
    u32 m_pmt_raise_time_to_wait_in_objects;
    float m_pmt_distance;
    float m_pmt_object_height;
    u32 m_pmt_time_object_keep;
    float m_pmt_raise_speed;
    float m_pmt_fly_velocity;

    float m_pmt_object_collision_damage;

    ref_sound m_sound_tele_hold;
    ref_sound m_sound_tele_throw;

    enum ETeleState
    {
        eStartRaiseObjects,
        eRaisingObjects,
        eFireObjects,
        eWait
    } m_state;

    u32 m_time;
    u32 m_time_next;

public:
    CPolterTele(CGenericMonster* polter);
    virtual ~CPolterTele();

    virtual void load(LPCSTR section);
    virtual void update_schedule();
    virtual void update_frame();

private:
    void tele_find_objects(xr_vector<IGameObject*>& objects, const Fvector& pos);
    bool tele_raise_objects();
    void tele_fire_objects();

    bool trace_object(IGameObject* obj, const Fvector& target);
};
