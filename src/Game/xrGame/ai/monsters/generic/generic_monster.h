#pragma once
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/controlled_entity.h"
#include "ai/monsters/controlled_actor.h"
#include "ai/monsters/anim_triple.h"
#include "ai/monsters/bloodsucker/bloodsucker_alien.h"

// net1344 (G5.1): монстр-вид. Простые монстры (свой класс = таблица анимаций + менеджер состояний из общих
// состояний) - один класс CGenericMonster, вид - данные: ключ `monster_kind` секции, по умолчанию - класс конфига.
// Таблица анимаций, менеджер состояний и особые реакции вида - generic_monster.cpp. «Контролируемость» (контролёр
// берёт монстра под контроль) - составная часть (m_controlled), а не база класса: у вида она есть или нет.
// Виды: tushkano (бывший CTushkano), fracture (бывший CFracture);
// net1346 (G5.2): flesh (CAI_Flesh), boar (CAI_Boar), cat (CCat); net1347 (G5.3): zombie (CZombie); net1348 (G5.4): dog (CAI_Dog, собака-«красная»), snork (CSnork); net1349 (G5.5): chimera (CChimera), giant (CPseudoGigant);
// net1353 (G5.7): bloodsucker (CAI_Bloodsucker).
// net1354 (G5.8): poltergeist (CPoltergeist); net1355 (G5.9): burer (CBurer); net1356 (G5.10): controller (CController).
// net1352 (G5.6): pseudodog (CAI_PseudoDog), psydog (CPsyDog), phantom (CPsyDogPhantom).
class CControllerAnimation;
class CControllerDirection;
class CControllerPsyHit;
class SndShockEffector;

class CGenericMonster : public CBaseMonster
{
    typedef CBaseMonster inherited;

public:
    enum class kind : u8
    {
        tushkano,
        fracture,
        flesh,
        boar,
        cat,
        zombie,
        dog,
        snork,
        chimera,
        giant,
        pseudodog,
        psydog,
        phantom,
        bloodsucker,
        poltergeist,
        burer,
        controller,
    };

    CGenericMonster();
    virtual ~CGenericMonster();

    virtual void Load(LPCSTR section);
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void reinit();
    virtual void UpdateCL();
    virtual void CheckSpecParams(u32 spec_params);
    virtual bool ability_earthquake() { return m_kind == kind::giant; }
    virtual void event_on_step();
    virtual void on_threaten_execute();
    virtual void TranslateActionToPathParams();
    virtual bool ability_can_drag()
    {
        return m_kind == kind::flesh || m_kind == kind::boar || m_kind == kind::dog || m_kind == kind::pseudodog ||
            m_kind == kind::psydog || m_kind == kind::phantom || m_kind == kind::bloodsucker;
    }
    virtual void HitEntityInJump(const CEntity* pEntity);
    // net1347: вид zombie - ложная смерть (бывшие Hit/shedule_Update/reload CZombie)
    virtual void reload(LPCSTR section);
    virtual void Hit(SHit* pHDS);
    virtual void shedule_Update(u32 dt);
    // net1353: вид bloodsucker
    virtual bool ability_invisibility() { return m_kind == kind::bloodsucker; }
    virtual bool in_solid_state() { return true; }
    virtual bool can_be_seen() const { return m_kind == kind::bloodsucker ? get_visibility_state() == full_visibility : true; }
    virtual bool should_wait_to_use_corspe_visual() { return false; }
    virtual void on_attack_on_run_hit();
    virtual void HitEntity(const CEntity* pEntity, float fDamage, float impulse, Fvector& dir,
        ALife::EHitType hit_type = ALife::eHitTypeWound, bool draw_hit_marks = true);
    void renderable_Render(u32 context_id, IRenderable* root) override;
    // net1352: виды pseudodog / psydog / phantom
    virtual void Think();
    virtual void net_Destroy();
    virtual void Die(IGameObject* who);
    virtual bool ability_psi_attack() { return m_kind == kind::pseudodog || m_kind == kind::psydog || m_kind == kind::phantom; }
    u8 get_phantoms_count();
    bool must_hide();
    const xr_vector<CGenericMonster*>& psydog_phantoms() const;
    void psydog_register_phantom(CGenericMonster* phantom);
    void psydog_unregister_phantom(CGenericMonster* phantom);
    void phantom_destroy_from_parent();
    bool fake_death_fall_down(); // вид zombie; true - если упал
    void fake_death_stand_up();
    virtual bool ability_pitch_correction() { return m_kind != kind::zombie && m_kind != kind::bloodsucker && m_kind != kind::controller; }
    virtual bool use_center_to_aim() const override { return m_kind == kind::zombie || m_kind == kind::bloodsucker || m_kind == kind::controller; }
    // net1348: виды dog и snork
    virtual void jump(const Fvector& position, float factor);
    virtual bool ability_jump_over_physics() { return m_kind == kind::snork; }
    virtual bool ability_distant_feel() { return m_kind == kind::snork || m_kind == kind::burer; }
    virtual bool run_home_point_when_enemy_inaccessible() const { return m_kind != kind::snork && m_kind != kind::poltergeist && m_kind != kind::controller; }
    virtual bool check_start_conditions(ControlCom::EControlType type);
    virtual void on_activate_control(ControlCom::EControlType type);
    virtual u32 get_attack_rebuild_time();
    virtual bool can_use_agressive_jump(const IGameObject* enemy);
    pcstr get_monster_class_name() override;

    bool is_under_control() { return m_controlled && m_controlled->is_under_control(); }
    // net1345: состояния «под контролем» (CStateMonsterControlled*) зовут это у объекта - раньше давала база
    // CControlledEntity<T>; у вида без контролируемости - пустые данные и нет контролёра
    SControlledInfo& get_data()
    {
        static SControlledInfo none{eTaskNone, nullptr, Fvector().set(0.f, 0.f, 0.f), u32(-1), 0.f};
        return m_own_controlled ? m_own_controlled->get_data() : none;
    }
    CController* get_controller() { return m_own_controlled ? m_own_controlled->get_controller() : nullptr; }
    kind monster_kind() const { return m_kind; }

    // net1346: вид boar - взгляд головой на врага (бывшие поля CAI_Boar)
    static void BoneCallback(CBoneInstance* B);
    float _velocity{};
    float _cur_delta{}, _target_delta{};
    bool look_at_enemy{};

    // net1349: вид chimera - параметры прыжковой атаки (читает ChimeraAttackState)
    struct attack_params
    {
        float attack_radius;
        TTime prepare_jump_timeout;
        TTime attack_jump_timeout;
        TTime stealth_timeout;
        float force_attack_distance;
        u32 num_attack_jumps;
        u32 num_prepare_jumps;
    };
    attack_params const& get_attack_params() const { return m_attack_params; }
    virtual EAction CustomVelocityIndex2Action(u32 velocity_index);


    // ---- net1353: вид bloodsucker (бывший CAI_Bloodsucker); состояния и эффекты - в ai/monsters/bloodsucker/
    enum EBloodsuckerSounds
    {
        eAdditionalSounds = MonsterSound::eMonsterSoundCustom,

        eVampireGrasp = eAdditionalSounds | 0,
        eVampireSucking = eAdditionalSounds | 1,
        eVampireHit = eAdditionalSounds | 2,
        eVampireStartHunt = eAdditionalSounds | 3,

        eGrowl = eAdditionalSounds | 5,

        eChangeVisibility = eAdditionalSounds | 6,

        eAlien = eAdditionalSounds | 7,
    };

    enum visibility_t
    {
        unset = -1,
        no_visibility = 0,
        partial_visibility = 1,
        full_visibility = 2
    };

    CControlledActor m_ctrl_actor; // бывшая база CControlledActor: управление камерой/вводом актёра при вампиризме

    void move_actor_cam(float angle);
    bool is_collision_off() { return collision_off; }
    void set_collision_off(bool b_collision) { collision_off = b_collision; }

    void start_invisible_predator();
    void stop_invisible_predator();

    u32 m_vampire_min_delay{};
    static u32 m_time_last_vampire;
    SAnimationTripleData anim_triple_vampire;
    SPPInfo pp_vampire_effector;

    void ActivateVampireEffector();
    bool WantVampire();
    void SatisfyVampire();

    u32 get_last_critical_hit_tick() { return u32(m_last_critical_hit_tick); }
    void clear_last_critical_hit_tick() { m_last_critical_hit_tick = 0; }

    CBloodsuckerAlien m_alien_control;
    u32 m_time_lunge{};
    void set_alien_control(bool val);

    shared_str m_visual_default;
    LPCSTR m_visual_predator{};
    bool m_predator{};
    CEntityAlive* m_cob{};
    LPCSTR m_str_cel{};
    Fvector j_position{};
    float j_factor{};

    void predator_start();
    void predator_stop();
    void predator_freeze();
    void predator_unfreeze();
    void set_vis();
    void set_invis();
    void start_drag();
    void set_drag_jump(CEntityAlive* e, LPCSTR s, const Fvector& position, float factor);
    bool is_drag_anim_jump() { return m_drag_anim_jump; }
    bool is_animated() { return m_animated; }

    void set_manual_control(bool) {}
    void manual_activate();
    void manual_deactivate();
    float get_vampire_distance() const { return m_vampire_distance; }

    float get_full_visibility_radius();
    float get_partial_visibility_radius();
    TTime get_visibility_state_change_min_delay();
    void start_runaway_invisible() { m_runaway_invisible_time = Device.dwTimeGlobal; }
    void clear_runaway_invisible() { m_runaway_invisible_time = 0; }
    visibility_t get_visibility_state() const;
    void set_visibility_state(visibility_t new_state);
    void force_visibility_state(int state);
    void update_invisibility();

    void force_stand_sleep_animation(u32 index);
    void release_stand_sleep_animation();

    u32 m_hits_before_vampire{};
    u32 m_sufficient_hits_before_vampire{};
    int m_sufficient_hits_before_vampire_random{};
    bool done_enough_hits_before_vampire();

    static void BloodsuckerBoneCallback(CBoneInstance* B);

    // ---- net1354: вид poltergeist (бывший CPoltergeist); телекинез/энергия/способности - в polter_state (.cpp)
    bool is_poltergeist() const { return m_kind == kind::poltergeist; }
    class CTelekinesis& polter_tele();
    class CPolterSpecialAbility* ability();
    bool is_hidden() { return state_invisible; }
    bool net_hidden() override { return m_kind == kind::poltergeist ? (state_invisible && g_Alive()) : inherited::net_hidden(); }
    void net_remote_hidden(bool hidden) override;
    virtual void ForceFinalAnimation();
    virtual CMovementManager* create_movement_manager();
    virtual void net_Relcase(IGameObject* O);
    void set_actor_ignore(bool actor_ignore);
    bool get_actor_ignore() const;
    bool detected_enemy();
    float get_fly_around_distance() const;
    float get_fly_around_change_direction_time() const;
    float get_current_detection_level() const;
    float get_detection_success_level();
    float get_post_process_factor() const;
    void PhysicalImpulse(const Fvector& position);
    void StrangeSounds(const Fvector& position);
    void EnableHide();
    void DisableHide();
    void polter_on_activate(); // бывшие on_activate/on_deactivate CEnergyHolder
    void polter_on_deactivate();
    ref_sound m_strange_sound;
    Fvector m_current_position{}; // позиция на ноде (читает менеджер движения)
    float m_height{};
    u32 time_height_updated{};
    float target_height{};

    // ---- net1355: вид burer (бывший CBurer); телекинез и быстрая гравитация - в burer_state (.cpp)
    bool is_burer() const { return m_kind == kind::burer; }
    class CTelekinesis& burer_tele();
    virtual void PostLoad(LPCSTR section);
    bool need_shotmark() const override { return m_kind == kind::burer ? !m_shield_active : true; }
    void set_force_gravi_attack(bool force_gravi) { m_force_gravi_attack = force_gravi; }
    bool get_force_gravi_attack() const { return m_force_gravi_attack; }

    u32 last_hit_frame{};
    u32 time_last_scan{};

    struct GraviObject
    {
        bool active;
        Fvector cur_pos;
        Fvector target_pos;
        Fvector from_pos;
        u32 time_last_update;
        const CEntityAlive* enemy;

        GraviObject() : time_last_update(0)
        {
            active = false;
            enemy = 0;
        }

        void activate(const CEntityAlive* e, const Fvector& cp, const Fvector& tp)
        {
            active = true;
            from_pos = cp;
            cur_pos = cp;
            target_pos = tp;
            time_last_update = Device.dwTimeGlobal;
            enemy = e;
        }

        void deactivate()
        {
            active = false;
            enemy = nullptr;
        }
    } m_gravi_object;

    LPCSTR particle_gravi_wave{};
    LPCSTR particle_gravi_prepare{};
    LPCSTR particle_tele_object{};
    ref_sound sound_gravi_wave;
    ref_sound sound_scan;
    ref_sound sound_tele_hold;
    ref_sound sound_tele_throw;

    enum EBurerSounds
    {
        eBurerAdditionalSounds = MonsterSound::eMonsterSoundCustom,

        eMonsterSoundGraviAttack = eBurerAdditionalSounds | 0,
        eMonsterSoundTeleAttack = eBurerAdditionalSounds | 1,
    };

    struct gravi_params
    {
        float speed;
        u32 cooldown;
        float min_dist;
        float max_dist;
        float step;
        TTime time_to_hold;
        float radius;
        float impulse_to_objects;
        float impulse_to_enemy;
        float hit_power;
    } m_gravi{};

    u32 m_tele_max_handled_objects{};
    u32 m_tele_time_to_hold{};
    u32 m_tele_max_time{};
    float m_tele_object_min_mass{};
    float m_tele_object_max_mass{};
    float m_tele_find_radius{};
    float m_tele_min_distance{};
    float m_tele_max_distance{};
    float m_tele_raise_speed{};
    float m_tele_fly_velocity{};
    float m_tele_object_height{};

    float m_weight_to_stamina_hit{};
    float m_weapon_drop_stamina_k{};
    float m_runaway_distance{};
    float m_normal_distance{};
    TTime m_max_runaway_time{};
    float m_weapon_drop_velocity{};

    TTime m_shield_cooldown{};
    TTime m_shield_time{};
    bool m_shield_active{};
    LPCSTR m_shield_keep_particle{};
    TTime m_shield_keep_particle_period{};
    LPCSTR particle_fire_shield{};
    bool m_use_three_gravi_anims{};

    void UpdateGraviObject();
    void StartGraviPrepare();
    void StopGraviPrepare();
    void StartTeleObjectParticle(CGameObject* pO);
    void StopTeleObjectParticle(CGameObject* pO);
    void ActivateShield() { m_shield_active = true; }
    void DeactivateShield() { m_shield_active = false; }
    [[nodiscard]] bool CanDeactivateShieldEarly() const;
    void face_enemy();

    // ---- net1356: вид controller (бывший CController); закрытые данные - в controller_state (.cpp)
    bool is_controller() const { return m_kind == kind::controller; }
    IFactoryObject* _construct() override;
    void create_base_controls() override;
    const MonsterSpace::SBoneRotation& head_orientation() const override;
    void InitThink() override;
    bool is_relation_enemy(const CEntityAlive* tpEntityAlive) const override;

    CControllerAnimation& custom_anim();
    CControllerDirection& custom_dir();

    float aura_radius{};
    float aura_damage{};
    CControllerPsyHit* m_psy_hit{};

    ref_sound m_sound_aura_left_channel;
    ref_sound m_sound_aura_right_channel;
    ref_sound m_sound_aura_hit_left_channel;
    ref_sound m_sound_aura_hit_right_channel;
    ref_sound m_sound_tube_start;
    ref_sound m_sound_tube_pull;
    ref_sound m_sound_tube_hit_left;
    ref_sound m_sound_tube_hit_right;
    ref_sound m_sound_tube_prepare;

    SVelocityParam m_velocity_move_fwd;
    SVelocityParam m_velocity_move_bkwd;
    xr_vector<CEntity*> m_controlled_objects;

    void load_friend_community_overrides(LPCSTR section);
    bool is_community_friend_overrides(const CEntityAlive* tpEntityAlive) const;

    bool HasUnderControl() { return (!m_controlled_objects.empty()); }
    void UpdateControlled();
    void FreeFromControl();
    void OnFreedFromControl(const CEntity*); // если монстр сам себя освободил (destroyed || die)
    void set_controlled_task(u32 task);
    void play_control_sound_start();
    void play_control_sound_hit();
    void control_hit();
    void psy_fire();
    bool can_psy_fire();
    void tube_fire();
    bool can_tube_fire();

    float m_tube_damage{};
    u32 m_tube_condition_see_duration{};
    u32 m_tube_condition_min_delay{};
    float m_tube_condition_min_distance{};

    void set_psy_fire_delay_zero();
    void set_psy_fire_delay_default();
    float get_tube_min_distance() const { return m_tube_condition_min_distance; }
    bool tube_ready() const;
    void draw_fire_particles();

    enum EMentalState
    {
        eStateIdle,
        eStateDanger
    } m_mental_state{eStateIdle};

    void set_mental_state(EMentalState state);
    SAnimationTripleData anim_triple_control;

    // net1348: вид snork
    bool start_threaten{};
    u32 m_target_node{}; // читает CStateMonsterTestCover (state_test_state)

    // net1348: вид dog - простые «холостые» анимации (нюхает, воет, роет), поля читают групповые состояния
    void set_current_animation(u32 curr_anim = u32(-1));
    void start_animation();
    void anim_end_reinit();
    bool get_custom_anim_state() const { return b_state_anim; }
    void set_custom_anim_state(bool b_state_animation) { b_state_anim = b_state_animation; }
    u32 get_number_animation() const { return current_anim; }
    u32 random_anim();
    bool is_night();

    bool b_end_state_eat{};
    bool b_state_check{};
    bool b_state_end{};
    Fvector enemy_position{};
    u32 saved_state{u32(-1)};
    u32 m_anim_factor{50};
    u32 m_corpse_use_timeout{5000};
    u32 m_min_life_time{10000};
    u32 m_drive_out_time{10000};
    u32 m_min_sleep_time{5000};
    u32 m_start_smelling{u32(-1)};
    u32 m_smelling_count{};

private:
    bool b_state_anim{};
    bool b_anim_end{};
    u32 current_anim{};
    u32 min_move_dist{5};
    u32 max_move_dist{7};
    pcstr get_current_animation();
    static void animation_end(CBlend* B);

    kind m_kind{kind::tushkano};
    CControlledEntity<CGenericMonster>* m_own_controlled{};
    void load_tushkano(LPCSTR section);
    void load_fracture(LPCSTR section);
    void load_flesh(LPCSTR section);
    void load_boar(LPCSTR section);
    void load_cat(LPCSTR section);
    void load_zombie(LPCSTR section);
    void load_dog(LPCSTR section);
    void load_snork(LPCSTR section);
    void load_poltergeist(LPCSTR section);
    void polter_hide();
    void polter_show();
    void polter_update_height();
    void polter_update_detection();
    void polter_remove_pp_effector();
    bool polter_check_work_condition() const;
    float get_detection_near_range_factor();
    float get_detection_far_range_factor();
    float get_detection_speed_factor();
    float get_detection_loose_speed();
    float get_detection_far_range();
    struct polter_state* m_pl{};
    void load_burer(LPCSTR section);
    void StaminaHit();
    bool m_force_gravi_attack{};
    xr_vector<IGameObject*> m_burer_nearest;
    struct burer_state* m_bu{};
    void load_controller(LPCSTR section);
    void controller_update_cl();
    struct controller_state* m_ct{};
    void load_bloodsucker(LPCSTR section);
    void bloodsucker_assign_bones();
    void load_vampire_pp_effector(LPCSTR section);
    struct bloodsucker_state* m_bs{}; // кости (Bones) вида bloodsucker, в .cpp
    bool collision_hit_off{};
    bool collision_off{};
    SMotionVel invisible_vel;
    LPCSTR invisible_particle_name{};
    TTime m_last_critical_hit_tick{};
    float m_critical_hit_chance{0.25f}; // 0..1
    float m_vampire_want_value{};
    float m_vampire_want_speed{};
    float m_vampire_wound{};
    float m_vampire_gain_health{};
    float m_vampire_distance{};
    float m_vis_state{};
    bool m_drag_anim_jump{};
    bool m_animated{};
    static void animation_end_jump(CBlend* B);
    u32 m_visibility_state_change_min_delay{};
    float m_full_visibility_radius{};
    float m_partial_visibility_radius{};
    visibility_t m_visibility_state{unset};
    visibility_t m_force_visibility_state{unset};
    TTime m_visibility_state_last_changed_time{};
    TTime m_runaway_invisible_time{};
    void load_chimera(LPCSTR section);
    void load_giant(LPCSTR section);
    void load_pseudodog(LPCSTR section);
    void load_psydog(LPCSTR section);
    bool psydog_spawn_phantom();
    void psydog_delete_all_phantoms();
    void phantom_destroy_me();
    void phantom_try_to_register_to_parent();
    bool phantom_is_wait_to_destroy() const;
    void phantom_think();
    struct psydog_state* m_psydog{}; // состояние психо-пса (аура, фантомы), в .cpp
    struct phantom_state* m_phantom{}; // состояние фантома, в .cpp
    SVelocityParam m_velocity_rotate; // chimera
    SVelocityParam m_velocity_jump_start; // chimera
    attack_params m_attack_params{};
    struct giant_state* m_giant{}; // состояние вида giant (эффекторы, звуки, тайминги удара), в .cpp
    struct zombie_state* m_zombie{}; // состояние вида zombie (кости, тройные анимации ложной смерти), в .cpp

    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CGameObject);
};
