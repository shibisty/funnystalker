#include "StdAfx.h"
// net1344 (G5.1): монстр-вид - см. generic_monster.h. Тела видов - из бывших классов без изменений поведения
#include "generic_monster.h"
#include "entities/clsid_game.h"
#include "ai/monsters/monster_state_manager.h"
#include "ai/monsters/monster_velocity_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_direction_base.h"
#include "ai/monsters/control_movement_base.h"
#include "ai/monsters/control_path_builder_base.h"

#include "ai/monsters/states/monster_state_rest.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_attack.h"
#include "ai/monsters/states/monster_state_panic.h"
#include "ai/monsters/states/monster_state_hear_danger_sound.h"
#include "ai/monsters/states/monster_state_hitted.h"
#include "ai/monsters/states/monster_state_controlled.h"
#include "ai/monsters/states/monster_state_help_sound.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/state_test_look_actor.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
#include "objects/base/game_object_space.h"
#include "ai/monsters/ai_monster_bones.h"
#include "ai/monsters/anim_triple.h"
#include "ai/monsters/generic/zombie_state_attack_run.h"
#include "ai/movement/detail_path_manager.h"
#include "utils/date_time.h"
#include "level/Level.h"
#include "ai/monsters/monster_home.h"
#include "ai/monsters/ai_monster_squad.h"
#include "ai/monsters/ai_monster_squad_manager.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "physics/character/PHMovementControl.h"
#include "ai/ai_space.h"
#include "actor/Actor.h"
#include "ai/monsters/group_states/group_state_attack.h"
#include "ai/monsters/group_states/group_state_rest.h"
#include "ai/monsters/group_states/group_state_eat.h"
#include "ai/monsters/group_states/group_state_panic.h"
#include "ai/monsters/group_states/group_state_hear_danger_sound.h"
#include "ai/monsters/states/state_look_point.h"
#include "ai/monsters/states/state_test_state.h"
#include "ai/monsters/generic/chimera_attack_state.h"
#include "ai/monsters/pseudogigant/pseudo_gigant_step_effector.h"
#include "effects/ActorEffector.h"
#include "ai/monsters/ai_monster_effector.h"
#include "ai/monsters/ai_monster_utils.h"
#include "ai/monsters/controller/controller_animation.h"
#include "ai/monsters/controller/controller_direction.h"
#include "ai/monsters/controller/controller_psy_hit.h"
#include "ai/monsters/controller/controller_state_attack.h"
#include "ai/monsters/states/monster_state_attack_melee.h"
#include "ai/monsters/states/monster_state_attack_run.h"
#include "ai/monsters/states/state_test_state.h"
#include "ai/monsters/ai_monster_effector.h"
#include "ai/monsters/control_direction_base.h"
#include "ai/monsters/control_movement_base.h"
#include "ai/monsters/control_path_builder_base.h"
#include "gameplay/relations/monster_community.h"
#include "gameplay/relations/character_community.h"
#include "inventory/InventoryOwner.h"
#include "Game/xrGame/entities/character_info.h"
#include "ui/game/UIGameCustom.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "ai/monsters/monster_cover_manager.h"
#include "ai/cover/cover_point.h"
#include "ai/cover/cover_manager.h"
#include "ai/monsters/burer/burer_state_attack.h"
#include "ai/monsters/burer/burer_fast_gravi.h"
#include "ai/monsters/states/state_custom_action.h"
#include "ai/monsters/anti_aim_ability.h"
#include "inventory/Inventory.h"
#include "items/weapons/Weapon.h"
#include "Core/xrCore/_vector3d_ext.h"
#include "ai/monsters/poltergeist/poltergeist_ability.h"
#include "ai/monsters/poltergeist/poltergeist_movement.h"
#include "ai/monsters/poltergeist/poltergeist_state_rest.h"
#include "ai/monsters/poltergeist/poltergeist_state_attack_hidden.h"
#include "ai/monsters/energy_holder.h"
#include "ai/monsters/telekinesis.h"
#include "ai/movement/detail_path_manager.h"
#include "actor/actor_memory.h"
#include "ai/memory/visual_memory_manager.h"
#include "effects/ActorEffector.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "ai/monsters/bloodsucker/bloodsucker_vampire.h"
#include "ai/monsters/bloodsucker/bloodsucker_predator.h"
#include "ai/monsters/bloodsucker/bloodsucker_state_capture_jump.h"
#include "ai/monsters/bloodsucker/bloodsucker_attack_state.h"
#include "ai/monsters/bloodsucker/bloodsucker_vampire_effector.h"
#include "ai/components/material_manager.h"
#include "level/GamePersistent.h"
#include "actor/ActorCondition.h"
#include "ai/monsters/control_rotation_jump.h"
#include "objects/physics/PHDestroyable.h"
#include "ai/monsters/pseudodog/psy_dog_aura.h"
#include "ai/monsters/pseudodog/psy_dog_state_psy_attack.h"
#include "Game/xrGame/entities/xrServer_Object_Base.h"
#include "Game/xrGame/entities/xrServer_Objects_ALife_Monsters.h"
#include "server/xrServer.h"
#include "Core/xrCore/net/NET_Messages.h"
#include "ai/movement/restricted_object.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Engine/xrEngine/CameraBase.h"
#include "Engine/xrEngine/xr_level_controller.h"

#include "objects/base/EntityCondition.h"

namespace
{
// бывший CStateManagerTushkano
class state_manager_tushkano final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_tushkano(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateControlled, xr_new<CStateMonsterControlled<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);

        if (!object->is_under_control())
        {
            const CEntityAlive* enemy = object->EnemyMan.get_enemy();
            object->CorpseMan.get_corpse();

            if (enemy)
            {
                switch (object->EnemyMan.get_danger_type())
                {
                case eStrong: state_id = eStatePanic; break;
                case eWeak: state_id = eStateAttack; break;
                }
            }
            else if (object->HitMemory.is_hit())
            {
                state_id = eStateHitted;
            }
            else if (check_state(eStateHearHelpSound))
            {
                state_id = eStateHearHelpSound;
            }
            else if (object->hear_interesting_sound || object->hear_dangerous_sound)
            {
                state_id = eStateHearDangerousSound;
            }
            else
            {
                if (can_eat())
                    state_id = eStateEat;
                else
                    state_id = eStateRest;
            }
        }
        else
            state_id = eStateControlled;

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

// бывший CStateManagerFracture
class state_manager_fracture final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_fracture(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);
        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        if (enemy)
        {
            switch (object->EnemyMan.get_danger_type())
            {
            case eStrong: state_id = eStatePanic; break;
            case eWeak: state_id = eStateAttack; break;
            }
        }
        else if (object->HitMemory.is_hit())
        {
            state_id = eStateHitted;
        }
        else if (object->hear_interesting_sound || object->hear_dangerous_sound)
        {
            state_id = eStateHearDangerousSound;
        }
        else
        {
            if (can_eat())
                state_id = eStateEat;
            else
                state_id = eStateRest;
        }

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1346: бывшие CStateManagerFlesh (flesh_rule) и CStateManagerBoar
class state_manager_beast final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;
    bool m_flesh_rule;

public:
    state_manager_beast(CGenericMonster* obj, bool flesh_rule) : inherited(obj), m_flesh_rule(flesh_rule)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateControlled, xr_new<CStateMonsterControlled<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);

        if (!object->is_under_control())
        {
            const CEntityAlive* enemy = object->EnemyMan.get_enemy();

            if (enemy)
            {
                if (m_flesh_rule)
                {
                    state_id = object->EnemyMan.get_danger_type() == eStrong && !object->HitMemory.is_hit() ?
                        eStatePanic :
                        eStateAttack;
                }
                else
                {
                    switch (object->EnemyMan.get_danger_type())
                    {
                    case eStrong: state_id = eStatePanic; break;
                    case eWeak: state_id = eStateAttack; break;
                    }
                }
            }
            else if (object->HitMemory.is_hit())
            {
                state_id = eStateHitted;
            }
            else if (check_state(eStateHearHelpSound))
            {
                state_id = eStateHearHelpSound;
            }
            else if (object->hear_interesting_sound)
            {
                state_id = eStateHearInterestingSound;
            }
            else if (object->hear_dangerous_sound)
            {
                state_id = eStateHearDangerousSound;
            }
            else
            {
                if (can_eat())
                    state_id = eStateEat;
                else
                    state_id = eStateRest;
            }
        }
        else
            state_id = eStateControlled;

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

// net1346: бывший CStateManagerCat
class state_manager_cat final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_cat(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateThreaten, xr_new<CStateMonsterLookActor<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);
        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        if (enemy)
        {
            switch (object->EnemyMan.get_danger_type())
            {
            case eStrong: state_id = eStatePanic; break;
            case eWeak: state_id = eStateAttack; break;
            }
        }
        else if (object->HitMemory.is_hit())
        {
            state_id = eStateHitted;
        }
        else if (check_state(eStateHearHelpSound))
        {
            state_id = eStateHearHelpSound;
        }
        else if (object->hear_dangerous_sound)
        {
            state_id = eStateHearDangerousSound;
        }
        else if (object->hear_interesting_sound)
        {
            state_id = eStateHearInterestingSound;
        }
        else
        {
            if (can_eat())
                state_id = eStateEat;
            else
                state_id = eStateRest;
        }

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
} // namespace

const u32 _pmt_psy_attack_delay = 2000;
const float _pmt_psy_attack_min_angle = deg(5);

namespace detail::controller
{
// default settings for tube fire:
const u32 default_tube_condition_see_duration = 50;
const u32 default_tube_condition_min_delay = 10000;
const float default_tube_condition_min_distance = 10;
const float default_stamina_hit = 0.2f;
} // namespace detail::controller


// net1356: закрытые данные вида controller (бывшие поля CController)
struct controller_state
{
    u8 m_max_controlled_number{};
    ref_sound control_start_sound; // звук, который играется в голове у актёра
    ref_sound control_hit_sound;
    ref_sound m_sound_hit_fx;
    SndShockEffector* m_sndShockEffector{};
    SAttackEffector m_control_effector;
    u32 time_control_hit_started{};
    bool active_control_fx{};
    LPCSTR particles_fire{};
    CControllerAnimation* m_custom_anim_base{};
    CControllerDirection* m_custom_dir_base{};
    u32 m_psy_fire_start_time{};
    u32 m_psy_fire_delay{};
    bool m_tube_at_once{};
    float m_stamina_hit{};
    xr_vector<shared_str> m_friend_community_overrides;
};

// net1355: состояние вида burer (бывшая база CTelekinesis, быстрая гравитация)
struct burer_state
{
    ~burer_state() { xr_delete(fast_gravi); }
    CTelekinesis tele;
    CBurerFastGravi* fast_gravi{};
};

// net1354: состояние вида poltergeist (бывшие поля CPoltergeist и базы CTelekinesis/CEnergyHolder)
struct polter_energy final : CEnergyHolder
{
    CGenericMonster* owner;
    explicit polter_energy(CGenericMonster* o) : owner(o) {}
    void on_activate() override { owner->polter_on_activate(); }
    void on_deactivate() override { owner->polter_on_deactivate(); }
};

struct polter_state
{
    explicit polter_state(CGenericMonster* o) : energy(o) {}
    ~polter_state()
    {
        xr_delete(m_flame);
        xr_delete(m_tele);
    }
    CTelekinesis tele;
    polter_energy energy;
    CPolterSpecialAbility* m_flame{};
    CPolterSpecialAbility* m_tele{};
    bool m_disable_hide{};
    bool m_actor_ignore{};
    TTime m_last_detection_time{};
    Fvector m_last_actor_pos{};
    char const* m_detection_pp_effector_name{};
    u32 m_detection_pp_type_index{};
    float m_detection_near_range_factor{}, m_detection_far_range_factor{}, m_detection_far_range{};
    float m_detection_speed_factor{}, m_detection_loose_speed{}, m_current_detection_level{};
    float m_detection_success_level{}, m_detection_max_level{};
    float m_height_change_velocity{};
    u32 m_height_change_min_time{}, m_height_change_max_time{};
    float m_height_min{}, m_height_max{};
    float m_fly_around_level{}, m_fly_around_distance{}, m_fly_around_change_direction_time{};
};

// net1353: кости вида bloodsucker (качание позвоночника/головы)
struct bloodsucker_state
{
    bonesManipulation Bones;
    CBoneInstance* bone_spine{};
    CBoneInstance* bone_head{};
};

u32 CGenericMonster::m_time_last_vampire = 0;

// net1352: состояние психо-пса (бывшие поля CPsyDog)
struct psydog_state
{
    static constexpr u32 immediate_respawn_flag = 0;
    static constexpr u32 alive_flag = 1;
    CPsyDogAura* aura{};
    u8 min_phantoms_count{1};
    u8 max_phantoms_count{0};
    u32 time_phantom_respawn{};
    TTime* phantoms_die_time{};
    xr_vector<CGenericMonster*> storage; // живые фантомы
    ~psydog_state()
    {
        xr_delete(aura);
        xr_free(phantoms_die_time);
    }
};

// net1352: состояние фантома (бывшие поля CPsyDogPhantom)
struct phantom_state
{
    CGenericMonster* parent{};
    enum
    {
        eWaitToAppear,
        eAttack
    } state{eWaitToAppear};
    SAttackEffector appear_effector;
    LPCSTR particles_appear{};
    LPCSTR particles_disappear{};
    u16 parent_id{0xffff};
    u32 time_spawned{};
};

// net1349: состояние вида giant (бывшие поля CPseudoGigant)
struct giant_state
{
    xr_vector<IGameObject*> m_nearest;
    struct
    {
        float time;
        float amplitude;
        float period_number;
    } step_effector{};
    SAttackEffector m_threaten_effector;
    ref_sound m_sound_threaten_hit; // звук, который играется в голове у актера
    ref_sound m_sound_start_threaten;
    u32 m_time_next_threaten{};
    u32 m_threaten_delay_min{};
    u32 m_threaten_delay_max{};
    float m_threaten_dist_min{};
    float m_threaten_dist_max{};
    float m_kick_damage{};
    u32 m_time_kick_actor_slow_down{};
    LPCSTR m_kick_particles{};
};

// net1347: состояние вида zombie (бывшие поля CZombie)
struct zombie_state
{
    static constexpr int fake_death_types = 4;
    bonesManipulation Bones;
    CBoneInstance* bone_spine{};
    CBoneInstance* bone_head{};
    SAnimationTripleData anim_triple_death[fake_death_types];
    u8 active_triple_idx{u8(-1)};
    u32 time_dead_start{};
    u32 last_hit_frame{};
    u32 time_resurrect{};
    u8 fake_death_count{1};
    float health_death_threshold{};
    u8 fake_death_left{};
};

namespace
{
// бывший CStateManagerZombie
class state_manager_zombie final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_zombie(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStateAttack,
            xr_new<CStateMonsterAttack<CGenericMonster>>(obj, xr_new<CStateZombieAttackRun<CGenericMonster>>(obj),
                xr_new<CStateMonsterAttackMelee<CGenericMonster>>(obj)));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateControlled, xr_new<CStateMonsterControlled<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        if (object->com_man().ta_is_active())
            return;

        u32 state_id = u32(-1);

        if (!object->is_under_control())
        {
            const CEntityAlive* enemy = object->EnemyMan.get_enemy();

            if (enemy)
            {
                state_id = eStateAttack;
            }
            else if (check_state(eStateHearHelpSound))
            {
                state_id = eStateHearHelpSound;
            }
            else if (object->hear_interesting_sound || object->hear_dangerous_sound)
            {
                state_id = eStateHearInterestingSound;
            }
            else
            {
                if (can_eat())
                    state_id = eStateEat;
                else
                    state_id = eStateRest;
            }
        }
        else
            state_id = eStateControlled;

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1348: бывший CStateManagerDog
class state_manager_dog final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;
    static constexpr float atack_decision_maxdist = 6.f;

public:
    explicit state_manager_dog(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateGroupRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateGroupPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateGroupAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateGroupEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateGroupHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateControlled, xr_new<CStateMonsterControlled<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
        object->EatedCorpse = nullptr;
    }

    bool check_eat()
    {
        if (!object->CorpseMan.get_corpse())
        {
            if (!object->EatedCorpse)
                return false;
        }
        return inherited::check_state(eStateEat);
    }

    void execute() override
    {
        u32 state_id = u32(-1);

        CMonsterSquad* squad = monster_squad().get_squad(object);
        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        bool atack = false;
        if (enemy)
        {
            const Fvector3& enemy_pos = enemy->Position();

            if (squad)
            {
                if (object->Home->at_min_home(enemy_pos))
                    squad->set_home_in_danger();

                if (object->Position().distance_to(enemy_pos) < atack_decision_maxdist)
                    squad->set_home_in_danger();

                if (squad->home_in_danger())
                    atack = true;
            }

            if (object->Home->at_mid_home(enemy_pos))
                atack = true;
        }

        if (!object->is_under_control())
        {
            if (atack)
            {
                switch (object->EnemyMan.get_danger_type())
                {
                case eStrong: state_id = eStatePanic; break;
                case eWeak: state_id = eStateAttack; break;
                }
                if (state_id == eStatePanic && squad->squad_alife_count() > 2)
                    state_id = eStateAttack;
            }
            else if (object->HitMemory.is_hit())
            {
                // only inform squad of new hit (made not later then after 1 sec)
                if (current_substate != eStateHitted && time() < object->HitMemory.get_last_hit_time() + 1000)
                {
                    if (squad)
                        squad->set_home_in_danger();
                }

                state_id = eStateHitted;
            }
            else if (check_state(eStateHearHelpSound))
            {
                state_id = eStateHearHelpSound;
            }
            else if (object->hear_interesting_sound)
            {
                state_id = eStateHearInterestingSound;
            }
            else if (object->hear_dangerous_sound)
            {
                state_id = eStateHearDangerousSound;
            }
            else
            {
                if (object->get_custom_anim_state())
                    return;

                if (check_eat())
                {
                    state_id = eStateEat;
                    if (!object->EatedCorpse)
                    {
                        object->EatedCorpse = object->CorpseMan.get_corpse();
                        const_cast<CEntityAlive*>(object->EatedCorpse)->set_lock_corpse(true);
                    }
                }
                else
                {
                    state_id = eStateRest;
                }
            }
        }
        else
        {
            state_id = eStateControlled;
        }

        select_state(state_id);

        if (prev_substate != current_substate && object->get_custom_anim_state())
            object->anim_end_reinit();

        if (prev_substate == eStateEat && current_substate != eStateEat)
        {
            if (object->character_physics_support()->movement()->PHCapture())
                object->character_physics_support()->movement()->PHReleaseObject();
        }

        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

// net1348: бывший CStateManagerSnork
class state_manager_snork final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_snork(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateFindEnemy, xr_new<CStateMonsterTestCover<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);
        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        if (enemy)
        {
            switch (object->EnemyMan.get_danger_type())
            {
            case eStrong: state_id = eStatePanic; break;
            case eWeak: state_id = eStateAttack; break;
            }
        }
        else if (object->HitMemory.is_hit())
        {
            state_id = eStateHitted;
        }
        else if (check_state(eStateHearHelpSound))
        {
            state_id = eStateHearHelpSound;
        }
        else if (object->hear_dangerous_sound)
        {
            state_id = eStateHearDangerousSound;
        }
        else if (object->hear_interesting_sound)
        {
            state_id = eStateHearInterestingSound;
        }
        else
        {
            if (can_eat())
                state_id = eStateEat;
            else
                state_id = eStateRest;
        }

        select_state(state_id);

        if ((current_substate == eStateAttack) && (current_substate != prev_substate))
            object->start_threaten = true;

        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1349: бывший CStateManagerChimera
class state_manager_chimera final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_chimera(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<ChimeraAttackState<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);
        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        if (enemy)
        {
            switch (object->EnemyMan.get_danger_type())
            {
            case eStrong: state_id = eStatePanic; break;
            case eWeak: state_id = eStateAttack; break;
            }
        }
        else if (object->hear_dangerous_sound)
        {
            state_id = eStateHearDangerousSound;
        }
        else if (object->hear_interesting_sound)
        {
            state_id = eStateHearInterestingSound;
        }
        else
        {
            if (can_eat())
                state_id = eStateEat;
            else
                state_id = eStateRest;
        }

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

// net1349: бывший CStateManagerGigant
class state_manager_giant final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_giant(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateControlled, xr_new<CStateMonsterControlled<CGenericMonster>>(obj));
        add_state(eStateHearHelpSound, xr_new<CStateMonsterHearHelpSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        u32 state_id = u32(-1);

        if (!object->is_under_control())
        {
            const CEntityAlive* enemy = object->EnemyMan.get_enemy();

            if (enemy)
            {
                switch (object->EnemyMan.get_danger_type())
                {
                case eStrong: state_id = eStatePanic; break;
                case eWeak: state_id = eStateAttack; break;
                }
            }
            else if (object->HitMemory.is_hit())
            {
                state_id = eStateHitted;
            }
            else if (check_state(eStateHearHelpSound))
            {
                state_id = eStateHearHelpSound;
            }
            else if (object->hear_interesting_sound)
            {
                state_id = eStateHearInterestingSound;
            }
            else if (object->hear_dangerous_sound)
            {
                state_id = eStateHearDangerousSound;
            }
            else
            {
                if (can_eat())
                    state_id = eStateEat;
                else
                    state_id = eStateRest;
            }
        }
        else
            state_id = eStateControlled;

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1352: бывшие CStateManagerPseudodog и CStateManagerPsyDog (psy: + состояние «прячется от психо-атаки»)
class state_manager_pseudodog final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;
    bool m_psy;

public:
    state_manager_pseudodog(CGenericMonster* obj, bool psy) : inherited(obj), m_psy(psy)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        if (m_psy)
            add_state(eStateAttack_Psy, xr_new<CStatePsyDogPsyAttack<CGenericMonster>>(obj));
    }

    void execute() override
    {
        if (m_psy)
        {
            const CEntityAlive* enemy = object->EnemyMan.get_enemy();
            if (enemy && smart_cast<const CActor*>(enemy) && object->must_hide())
            {
                select_state(eStateAttack_Psy);
                get_state_current()->execute();
                prev_substate = current_substate;
                return;
            }
        }

        u32 state_id = u32(-1);
        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        if (enemy)
        {
            switch (object->EnemyMan.get_danger_type())
            {
            case eStrong: state_id = eStatePanic; break;
            case eWeak: state_id = eStateAttack; break;
            }
        }
        else if (object->HitMemory.is_hit())
        {
            state_id = eStateHitted;
        }
        else if (object->hear_interesting_sound)
        {
            state_id = eStateHearInterestingSound;
        }
        else if (object->hear_dangerous_sound)
        {
            state_id = eStateHearDangerousSound;
        }
        else
        {
            if (can_eat())
                state_id = eStateEat;
            else
                state_id = eStateRest;
        }

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1353: бывший CStateManagerBloodsucker
class state_manager_bloodsucker final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_bloodsucker(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateCustom, xr_new<CStateCaptureJumpBloodsucker<CGenericMonster>>(obj));
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateMonsterAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateVampire_Execute, xr_new<CStateBloodsuckerVampireExecute<CGenericMonster>>(obj));
    }

    void drag_object()
    {
        CEntityAlive* const ph_obj = object->m_cob;
        if (!ph_obj)
            return;

        IKinematics* const kinematics = smart_cast<IKinematics*>(ph_obj->Visual());
        if (!kinematics)
            return;

        CMonsterSquad* const squad = monster_squad().get_squad(object);
        if (squad)
            squad->lock_corpse(ph_obj);

        {
            const u16 drag_bone = kinematics->LL_BoneID(object->m_str_cel);
            object->character_physics_support()->movement()->PHCaptureObject(ph_obj, drag_bone);
        }

        IPHCapture* const capture = object->character_physics_support()->movement()->PHCapture();

        if (capture && !capture->Failed() && object->is_animated())
            object->start_drag();
    }

    bool check_vampire()
    {
        if (prev_substate != eStateVampire_Execute)
        {
            if (get_state(eStateVampire_Execute)->check_start_conditions())
                return true;
        }
        else
        {
            if (!get_state(eStateVampire_Execute)->check_completion())
                return true;
        }
        return false;
    }

    void execute() override
    {
        u32 state_id = u32(-1);

        const CEntityAlive* enemy = object->EnemyMan.get_enemy();
        if (!object->is_drag_anim_jump() && !object->is_animated())
        {
            if (enemy)
            {
                if (check_vampire())
                {
                    state_id = eStateVampire_Execute;
                }
                else
                {
                    switch (object->EnemyMan.get_danger_type())
                    {
                    case eStrong: state_id = eStatePanic; break;
                    case eWeak: state_id = eStateAttack; break;
                    }
                }
            }
            else if (object->HitMemory.is_hit())
            {
                state_id = eStateHitted;
            }
            else if (object->hear_interesting_sound)
            {
                state_id = eStateHearInterestingSound;
            }
            else if (object->hear_dangerous_sound)
            {
                state_id = eStateHearDangerousSound;
            }
            else
            {
                if (can_eat())
                    state_id = eStateEat;
                else
                    state_id = eStateRest;
            }

            select_state(state_id);
            get_state_current()->execute();
            prev_substate = current_substate;
        }
        else
        {
            state_id = eStateCustom;

            if (object->is_drag_anim_jump())
            {
                select_state(state_id);
                get_state_current()->execute();
                prev_substate = current_substate;

                drag_object();
            }
        }
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1354: бывший CStateManagerPoltergeist
class state_manager_poltergeist final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_poltergeist(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CPoltergeistStateRest<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateAttack_AttackHidden, xr_new<CStatePoltergeistAttackHidden<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
    }

    void execute() override
    {
        const u32 state_id =
            (object->EnemyMan.get_enemy() && object->detected_enemy()) ? eStateAttack_AttackHidden : eStateRest;
        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1355: бывший CStateManagerBurer
class state_manager_burer final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_burer(CGenericMonster* monster) : inherited(monster)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(monster));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(monster));
        add_state(eStateAttack, xr_new<CStateBurerAttack<CGenericMonster>>(monster));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(monster));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(monster));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(monster));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(monster));
        add_state(eStateBurerScanning, xr_new<CStateMonsterCustomAction<CGenericMonster>>(monster));
    }

    void execute() override
    {
        constexpr u32 scan_state_time = 4000;
        u32 state = u32(-1);

        if (object->EnemyMan.get_enemy())
        {
            switch (object->EnemyMan.get_danger_type())
            {
            case eStrong: state = eStatePanic; break;
            case eWeak: state = eStateAttack; break;
            }
        }
        else if (object->HitMemory.is_hit() && (object->HitMemory.get_last_hit_time() + 10000 > Device.dwTimeGlobal))
            state = eStateHitted;
        else if (object->hear_interesting_sound)
            state = eStateHearInterestingSound;
        else if (object->hear_dangerous_sound)
            state = eStateHearDangerousSound;
        else if (object->time_last_scan + scan_state_time > Device.dwTimeGlobal)
            state = eStateBurerScanning;
        else if (can_eat())
            state = eStateEat;
        else
            state = eStateRest;

        select_state(state);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void setup_substates() override
    {
        if (current_substate == eStateBurerScanning)
        {
            SStateDataAction data;

            data.action = ACT_LOOK_AROUND;
            data.sound_type = MonsterSound::eMonsterSoundIdle;
            data.sound_delay = object->db().m_dwIdleSndDelay;

            get_state_current()->fill_data_with(&data, sizeof(SStateDataAction));
        }
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
// net1356: бывший CStateManagerController
class state_manager_controller final : public CMonsterStateManager<CGenericMonster>
{
    typedef CMonsterStateManager<CGenericMonster> inherited;

public:
    explicit state_manager_controller(CGenericMonster* obj) : inherited(obj)
    {
        add_state(eStateRest, xr_new<CStateMonsterRest<CGenericMonster>>(obj));
        add_state(eStatePanic, xr_new<CStateMonsterPanic<CGenericMonster>>(obj));
        add_state(eStateHearInterestingSound, xr_new<CStateMonsterHearInterestingSound<CGenericMonster>>(obj));
        add_state(eStateHearDangerousSound, xr_new<CStateMonsterHearDangerousSound<CGenericMonster>>(obj));
        add_state(eStateHitted, xr_new<CStateMonsterHitted<CGenericMonster>>(obj));
        add_state(eStateAttack, xr_new<CStateControllerAttack<CGenericMonster>>(obj));
        add_state(eStateEat, xr_new<CStateMonsterEat<CGenericMonster>>(obj));
        add_state(eStateCustom, xr_new<CStateControlHide<CGenericMonster>>(obj));
    }

    bool check_control_start_conditions(ControlCom::EControlType type) override
    {
        if (type == ControlCom::eAntiAim)
            return current_substate == eStateAttack_Run;

        return false;
    }

    void reinit() override
    {
        inherited::reinit();
        object->set_mental_state(CGenericMonster::eStateIdle);
    }

    void execute() override
    {
        u32 state_id = u32(-1);

        const CEntityAlive* enemy = object->EnemyMan.get_enemy();

        if (enemy)
            state_id = eStateAttack;
        else if (object->HitMemory.is_hit())
            state_id = eStateHitted;
        else if (object->hear_interesting_sound)
            state_id = eStateHearInterestingSound;
        else if (object->hear_dangerous_sound)
            state_id = eStateHearDangerousSound;
        else if (can_eat())
            state_id = eStateEat;
        else
            state_id = eStateRest;

        select_state(state_id);
        get_state_current()->execute();
        prev_substate = current_substate;
    }

    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
} // namespace

CGenericMonster::CGenericMonster() {}

CGenericMonster::~CGenericMonster()
{
    xr_delete(StateMan);
    m_controlled = nullptr;
    xr_delete(m_own_controlled);
    xr_delete(m_zombie);
    xr_delete(m_giant);
    xr_delete(m_psydog);
    xr_delete(m_phantom);
    polter_remove_pp_effector();
    if (m_ct)
        xr_delete(m_psy_hit);
    xr_delete(m_ct);
    xr_delete(m_bu);
    xr_delete(m_pl);
    xr_delete(m_bs);
}

pcstr CGenericMonster::get_monster_class_name()
{
    switch (m_kind)
    {
    case kind::fracture: return "fracture";
    case kind::flesh: return "flesh";
    case kind::boar: return "boar";
    case kind::cat: return "cat";
    case kind::zombie: return "zombie";
    case kind::dog: return "dog";
    case kind::snork: return "snork";
    case kind::chimera: return "chimera";
    case kind::giant: return "pseudogigant";
    case kind::psydog: return "psydog";
    case kind::bloodsucker: return "bloodsucker";
    case kind::poltergeist: return "poltergeist";
    case kind::burer: return "burer";
    case kind::controller: return "controller";
    case kind::pseudodog:
    case kind::phantom: return "pseudodog";
    default: return "tushkano";
    }
}

void CGenericMonster::Load(LPCSTR section)
{
    // вид - до базовой загрузки: имя вида нужно при чтении настроек (get_monster_class_name)
    if (CLS_ID == CLSID_AI_FRACTURE || CLS_ID == xray::make_clsid("SM_IZLOM"))
        m_kind = kind::fracture;
    else if (CLS_ID == CLSID_AI_FLESH || CLS_ID == xray::make_clsid("SM_FLESH"))
        m_kind = kind::flesh;
    else if (CLS_ID == CLSID_AI_BOAR || CLS_ID == xray::make_clsid("SM_BOARW"))
        m_kind = kind::boar;
    else if (CLS_ID == CLSID_AI_CAT || CLS_ID == xray::make_clsid("SM_CAT_S"))
        m_kind = kind::cat;
    else if (CLS_ID == CLSID_AI_ZOMBIE || CLS_ID == xray::make_clsid("SM_ZOMBI"))
        m_kind = kind::zombie;
    else if (CLS_ID == CLSID_AI_DOG_RED || CLS_ID == xray::make_clsid("SM_DOG_S"))
        m_kind = kind::dog;
    else if (CLS_ID == CLSID_AI_SNORK || CLS_ID == xray::make_clsid("SM_SNORK"))
        m_kind = kind::snork;
    else if (CLS_ID == CLSID_AI_CHIMERA || CLS_ID == xray::make_clsid("SM_CHIMS"))
        m_kind = kind::chimera;
    else if (CLS_ID == CLSID_AI_GIANT || CLS_ID == xray::make_clsid("SM_GIANT"))
        m_kind = kind::giant;
    else if (CLS_ID == CLSID_AI_DOG_BLACK || CLS_ID == xray::make_clsid("SM_P_DOG"))
        m_kind = kind::pseudodog;
    else if (CLS_ID == CLSID_AI_DOG_PSY || CLS_ID == xray::make_clsid("SM_DOG_P"))
        m_kind = kind::psydog;
    else if (CLS_ID == CLSID_AI_DOG_PSY_PHANTOM || CLS_ID == xray::make_clsid("SM_DOG_F"))
        m_kind = kind::phantom;
    else if (CLS_ID == CLSID_AI_BLOODSUCKER || CLS_ID == xray::make_clsid("SM_BLOOD"))
        m_kind = kind::bloodsucker;
    else if (CLS_ID == CLSID_AI_POLTERGEIST || CLS_ID == xray::make_clsid("SM_POLTR"))
        m_kind = kind::poltergeist;
    else if (CLS_ID == CLSID_AI_BURER || CLS_ID == xray::make_clsid("SM_BURER"))
        m_kind = kind::burer;
    else if (CLS_ID == CLSID_AI_CONTROLLER || CLS_ID == xray::make_clsid("SM_CONTR"))
        m_kind = kind::controller;
    else
        m_kind = kind::tushkano;
    if (pSettings->line_exist(section, "monster_kind"))
    {
        pcstr k = pSettings->r_string(section, "monster_kind");
        if (!xr_strcmp(k, "fracture")) m_kind = kind::fracture;
        else if (!xr_strcmp(k, "flesh")) m_kind = kind::flesh;
        else if (!xr_strcmp(k, "boar")) m_kind = kind::boar;
        else if (!xr_strcmp(k, "cat")) m_kind = kind::cat;
        else if (!xr_strcmp(k, "zombie")) m_kind = kind::zombie;
        else if (!xr_strcmp(k, "dog")) m_kind = kind::dog;
        else if (!xr_strcmp(k, "snork")) m_kind = kind::snork;
        else if (!xr_strcmp(k, "chimera")) m_kind = kind::chimera;
        else if (!xr_strcmp(k, "giant")) m_kind = kind::giant;
        else if (!xr_strcmp(k, "pseudodog")) m_kind = kind::pseudodog;
        else if (!xr_strcmp(k, "psydog")) m_kind = kind::psydog;
        else if (!xr_strcmp(k, "phantom")) m_kind = kind::phantom;
        else if (!xr_strcmp(k, "bloodsucker")) m_kind = kind::bloodsucker;
        else if (!xr_strcmp(k, "poltergeist")) m_kind = kind::poltergeist;
        else if (!xr_strcmp(k, "burer")) m_kind = kind::burer;
        else if (!xr_strcmp(k, "controller")) m_kind = kind::controller;
        else m_kind = kind::tushkano;
    }
    if (m_kind == kind::flesh)
        m_fEyeShiftYaw = PI_DIV_6; // бывший конструктор CAI_Flesh

    inherited::Load(section);

    const bool controllable = m_kind == kind::tushkano || m_kind == kind::flesh || m_kind == kind::boar || m_kind == kind::zombie || m_kind == kind::dog || m_kind == kind::giant; // бывшая база CControlledEntity<T>
    if (controllable && !m_own_controlled)
    {
        m_own_controlled = xr_new<CControlledEntity<CGenericMonster>>();
        m_own_controlled->init_external(this);
    }
    m_controlled = controllable ? m_own_controlled : nullptr;

    xr_delete(StateMan);
    switch (m_kind)
    {
    case kind::fracture:
        StateMan = xr_new<state_manager_fracture>(this);
        load_fracture(section);
        break;
    case kind::flesh:
        StateMan = xr_new<state_manager_beast>(this, true);
        load_flesh(section);
        break;
    case kind::boar:
        StateMan = xr_new<state_manager_beast>(this, false);
        load_boar(section);
        break;
    case kind::cat:
        StateMan = xr_new<state_manager_cat>(this);
        load_cat(section);
        break;
    case kind::zombie:
        StateMan = xr_new<state_manager_zombie>(this);
        load_zombie(section);
        break;
    case kind::dog:
        StateMan = xr_new<state_manager_dog>(this);
        load_dog(section);
        break;
    case kind::snork:
        StateMan = xr_new<state_manager_snork>(this);
        load_snork(section);
        break;
    case kind::chimera:
        StateMan = xr_new<state_manager_chimera>(this);
        load_chimera(section);
        break;
    case kind::giant:
        StateMan = xr_new<state_manager_giant>(this);
        load_giant(section);
        break;
    case kind::pseudodog:
    case kind::phantom:
        StateMan = xr_new<state_manager_pseudodog>(this, false);
        load_pseudodog(section);
        break;
    case kind::psydog:
        StateMan = xr_new<state_manager_pseudodog>(this, true);
        load_pseudodog(section);
        load_psydog(section);
        break;
    case kind::controller:
        StateMan = xr_new<state_manager_controller>(this);
        load_controller(section);
        break;
    case kind::burer:
        StateMan = xr_new<state_manager_burer>(this);
        load_burer(section);
        break;
    case kind::poltergeist:
        StateMan = xr_new<state_manager_poltergeist>(this);
        load_poltergeist(section);
        break;
    case kind::bloodsucker:
        StateMan = xr_new<state_manager_bloodsucker>(this);
        load_bloodsucker(section);
        break;
    default:
        StateMan = xr_new<state_manager_tushkano>(this);
        load_tushkano(section);
        break;
    }

#ifdef DEBUG
    anim().accel_chain_test();
#endif

    PostLoad(section);
}

// бывший CTushkano::Load
void CGenericMonster::load_tushkano(LPCSTR section)
{
    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_left_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_right_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimStandIdle);
    anim().LinkAction(ACT_SLEEP, eAnimStandIdle);
    anim().LinkAction(ACT_REST, eAnimStandIdle);
    anim().LinkAction(ACT_DRAG, eAnimStandIdle);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimStandIdle);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimStandIdle);
}

// бывший CFracture::Load
void CGenericMonster::load_fracture(LPCSTR section)
{
    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandDamaged, "stand_idle_dmg_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimDie, "stand_die_", 0, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSteal, "stand_crawl_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimLookAround, "stand_look_around_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimEat, "sit_eat_", -1, &velocity_none, PS_SIT);

    anim().AddTransition(PS_STAND, PS_SIT, eAnimStandSitDown, false);
    anim().AddTransition(PS_SIT, PS_STAND, eAnimSitStandUp, false);

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSitIdle);
    anim().LinkAction(ACT_REST, eAnimSitIdle);
    anim().LinkAction(ACT_DRAG, eAnimStandIdle);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);
}

void CGenericMonster::CheckSpecParams(u32 spec_params)
{
    switch (m_kind)
    {
    case kind::fracture: // бывший CFracture::CheckSpecParams
        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));

        if ((spec_params & ASP_STAND_SCARED) == ASP_STAND_SCARED)
            anim().SetCurAnim(eAnimLookAround);
        break;
    case kind::flesh: // бывший CAI_Flesh::CheckSpecParams
        if ((spec_params & ASP_DRAG_CORPSE) == ASP_DRAG_CORPSE)
            anim().SetCurAnim(eAnimDragCorpse);

        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));

        if ((spec_params & ASP_BACK_ATTACK) == ASP_BACK_ATTACK)
            com_man().seq_run(anim().get_motion_id(eAnimAttackFromBack));

        if ((spec_params & ASP_THREATEN) == ASP_THREATEN)
            anim().SetCurAnim(eAnimThreaten);
        break;
    case kind::cat: // бывший CCat::CheckSpecParams (ASP_ROTATION_JUMP был закомментирован)
        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));
        break;
    case kind::snork: // бывший CSnork::CheckSpecParams
        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));

        if ((spec_params & ASP_STAND_SCARED) == ASP_STAND_SCARED)
            anim().SetCurAnim(eAnimLookAround);
        break;
    case kind::dog: // бывший CAI_Dog::CheckSpecParams
        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));

        if ((spec_params & ASP_THREATEN) == ASP_THREATEN)
            anim().SetCurAnim(eAnimThreaten);

        if ((spec_params & ASP_MOVE_SMELLING) == ASP_MOVE_SMELLING)
            anim().SetCurAnim(eAnimHomeWalkGrowl);
        break;
    case kind::controller: // бывший CController::CheckSpecParams
        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));
        break;
    case kind::bloodsucker: // бывший CAI_Bloodsucker::CheckSpecParams
        if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
            com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));

        if ((spec_params & ASP_THREATEN) == ASP_THREATEN)
        {
            anim().SetCurAnim(eAnimThreaten);
            return;
        }

        if ((spec_params & ASP_STAND_SCARED) == ASP_STAND_SCARED)
        {
            anim().SetCurAnim(eAnimLookAround);
            return;
        }
        break;
    case kind::pseudodog: // бывший CAI_PseudoDog::CheckSpecParams
    case kind::psydog:
    case kind::phantom:
        if ((spec_params & ASP_PSI_ATTACK) == ASP_PSI_ATTACK)
            com_man().seq_run(anim().get_motion_id(eAnimAttackPsi));

        if ((spec_params & ASP_THREATEN) == ASP_THREATEN)
            anim().SetCurAnim(eAnimThreaten);
        break;
    default: break; // у тушкана и кабана особых реакций нет
    }
}

bool CGenericMonster::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;

    if (m_kind == kind::bloodsucker)
        bloodsucker_assign_bones();

    if (m_kind == kind::poltergeist && m_pl)
    {
        // бывший CPoltergeist::net_Spawn: спаунится невидимым
        character_physics_support()->movement()->DestroyCharacter();
        setVisible(false);
        ability()->on_hide();
    }

    if (m_kind == kind::phantom)
    {
        // бывший CPsyDogPhantom::net_Spawn
        if (!m_phantom)
            m_phantom = xr_new<phantom_state>();
        phantom_state& ph = *m_phantom;

        CSE_ALifeMonsterBase* se_monster = smart_cast<CSE_ALifeMonsterBase*>(DC);
        ph.parent_id = se_monster->m_spec_object_id;
        ph.parent = nullptr;
        VERIFY(ph.parent_id != 0xffff);

        phantom_try_to_register_to_parent();

        setVisible(FALSE);
        setEnabled(FALSE);

        load_effector(cNameSect().c_str(), "appear_effector", ph.appear_effector);

        ph.particles_appear = pSettings->r_string(cNameSect(), "particles_appear");
        ph.particles_disappear = pSettings->r_string(cNameSect(), "particles_disappear");

        ph.time_spawned = time();
    }

    if (m_kind == kind::zombie)
    {
        // бывший CZombie::vfAssignBones
        IKinematics* K = smart_cast<IKinematics*>(Visual());
        m_zombie->bone_spine = &K->LL_GetBoneInstance(K->LL_BoneID("bip01_spine"));
        m_zombie->bone_head = &K->LL_GetBoneInstance(K->LL_BoneID("bip01_head"));
        m_zombie->Bones.Reset();
        m_zombie->Bones.AddBone(m_zombie->bone_spine, AXIS_Z);
        m_zombie->Bones.AddBone(m_zombie->bone_spine, AXIS_Y);
        m_zombie->Bones.AddBone(m_zombie->bone_spine, AXIS_X);
        m_zombie->Bones.AddBone(m_zombie->bone_head, AXIS_Z);
        m_zombie->Bones.AddBone(m_zombie->bone_head, AXIS_Y);
    }

    if (m_kind == kind::boar)
    {
        if (!PPhysicsShell()) // нельзя ставить колбеки, если создан физ шел - у него стоят свои колбеки!!!
        {
            CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(
                smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_head"));
            BI.set_callback(bctCustom, BoneCallback, this);
        }

        _cur_delta = _target_delta = 0.f;
        _velocity = PI;
        look_at_enemy = false;
    }
    return true;
}

void CGenericMonster::reinit()
{
    if (m_kind == kind::controller)
    {
        // бывший CController::reinit: до базового (нужно компоненту анимации)
        m_mental_state = eStateIdle;
        m_ctrl_actor.reinit();
    }

    inherited::reinit();

    if (m_kind == kind::controller && m_ct)
    {
        m_ct->m_psy_fire_start_time = 0;
        m_ct->m_psy_fire_delay = _pmt_psy_attack_delay;

        control().path_builder().detail().add_velocity(MonsterMovement::eControllerVelocityParameterMoveFwd,
            CDetailPathManager::STravelParams(m_velocity_move_fwd.velocity.linear,
                m_velocity_move_fwd.velocity.angular_path, m_velocity_move_fwd.velocity.angular_real));
        control().path_builder().detail().add_velocity(MonsterMovement::eControllerVelocityParameterMoveBkwd,
            CDetailPathManager::STravelParams(m_velocity_move_bkwd.velocity.linear,
                m_velocity_move_bkwd.velocity.angular_path, m_velocity_move_bkwd.velocity.angular_real));

        m_ct->m_sndShockEffector = nullptr;
        m_ct->active_control_fx = false;
    }

    if (m_kind == kind::zombie && m_zombie)
    {
        m_zombie->Bones.Reset();
        m_zombie->time_dead_start = 0;
        m_zombie->last_hit_frame = 0;
        m_zombie->time_resurrect = 0;
        m_zombie->fake_death_left = m_zombie->fake_death_count;
        m_zombie->active_triple_idx = u8(-1);
    }

    if (m_kind == kind::dog)
    {
        // бывший CAI_Dog::reinit
        com_man().add_rotation_jump_data("1", "2", "3", "4", PI_DIV_2);
        com_man().add_rotation_jump_data("5", "6", "7", "8", deg(179));
        if (ShadowOfChernobylMode)
            com_man().add_melee_jump_data("5", "jump_right_0");

        b_anim_end = false;
        b_state_anim = false;
        b_state_end = false;
        b_state_check = false;
        b_end_state_eat = false;
        saved_state = u32(-1);
        Home->set_move_dists(min_move_dist, max_move_dist);
    }

    if (m_kind == kind::burer)
    {
        // бывший CBurer::reinit
        DeactivateShield();
        time_last_scan = 0;
    }

    if (m_kind == kind::poltergeist && m_pl)
    {
        // бывший CPoltergeist::reinit
        m_pl->energy.reinit();

        m_current_position = Position();

        target_height = 0.3f;
        time_height_updated = 0;

        m_pl->energy.set_auto_activate();
        m_pl->energy.set_auto_deactivate();
        m_pl->energy.enable();
        m_pl->m_actor_ignore = false;

        // start hidden
        state_invisible = true;
        setVisible(false);
        m_current_position = Position();
        character_physics_support()->movement()->DestroyCharacter();

        m_height = 0.3f;
        time_height_updated = 0;

        DisableHide();
    }

    if (m_kind == kind::bloodsucker && m_bs)
    {
        // бывший CAI_Bloodsucker::reinit
        m_force_visibility_state = unset;

        m_ctrl_actor.reinit();
        m_visual_default = cNameVisual();

        m_bs->Bones.Reset();

        com_man().ta_fill_data(anim_triple_vampire, "vampire_0", "vampire_1", "vampire_2", TA_EXECUTE_LOOPED,
            TA_DONT_SKIP_PREPARE, 0);

        m_alien_control.reinit();

        state_invisible = false;

        com_man().add_rotation_jump_data("run_turn_l_0", "run_turn_l_1", "run_turn_r_0", "run_turn_r_1", PI_DIV_2);

        com_man().load_jump_data("boloto_jump_prepare", 0, "boloto_jump_fly", "boloto_jump_end", u32(-1),
            MonsterMovement::eBloodsuckerVelocityParameterJumpGround, 0);

        m_vampire_want_value = 0.f;
        m_predator = false;
        m_vis_state = 0;

        start_invisible_predator();
    }

    if (m_kind == kind::pseudodog || m_kind == kind::psydog || m_kind == kind::phantom)
    {
        // бывший CAI_PseudoDog::reinit
        com_man().add_rotation_jump_data("1", "2", "3", "4", deg(90));
    }

    if (m_kind == kind::psydog && m_psydog)
        m_psydog->aura->reinit(); // бывший CPsyDog::reinit

    if (m_kind == kind::chimera)
    {
        // бывший CChimera::reinit
        move().load_velocity(cNameSect().c_str(), "Velocity_JumpGround", MonsterMovement::eChimeraVelocityParameterJumpGround);

        com_man().load_jump_data(0, 0, "jump_attack_1", "jump_attack_2", u32(-1),
            MonsterMovement::eChimeraVelocityParameterJumpGround, 0);
    }

    if (m_kind == kind::giant && m_giant)
    {
        // бывший CPseudoGigant::reinit
        m_giant->m_time_next_threaten = 0;

        move().load_velocity(cNameSect().c_str(), "Velocity_JumpPrepare", MonsterMovement::eGiantVelocityParameterJumpPrepare);
        move().load_velocity(cNameSect().c_str(), "Velocity_JumpGround", MonsterMovement::eGiantVelocityParameterJumpGround);
        com_man().add_rotation_jump_data("1", "2", "3", "4", PI_DIV_2);
        com_man().set_threaten_data("stand_kick_0", 0.43f);
    }

    if (m_kind == kind::snork)
    {
        // бывший CSnork::reinit
        move().load_velocity(cNameSect().c_str(), "Velocity_JumpGround", MonsterMovement::eSnorkVelocityParameterJumpGround);
        com_man().load_jump_data("stand_attack_2_0", 0, "stand_attack_2_1", "stand_somersault_0", u32(-1),
            MonsterMovement::eSnorkVelocityParameterJumpGround, 0);

        start_threaten = false;
        com_man().set_threaten_data("stand_threaten_0", 0.63f);

        m_target_node = 0;
    }

    if (m_kind == kind::boar)
    {
        com_man().add_rotation_jump_data("stand_jump_left_0", 0, "stand_jump_right_0", 0, PI - PI_DIV_6,
            SControlRotationJumpData::eStopAtOnce | SControlRotationJumpData::eRotateOnce);
    }
}

void CGenericMonster::UpdateCL()
{
    if (m_kind == kind::bloodsucker)
        update_invisibility(); // бывший CAI_Bloodsucker::UpdateCL: до базового

    if (m_kind == kind::poltergeist && m_pl)
        polter_update_detection();

    inherited::UpdateCL();

    if (m_kind == kind::controller && m_ct)
        controller_update_cl();

    if (m_kind == kind::burer)
        UpdateGraviObject();

    if (m_kind == kind::poltergeist && m_pl)
    {
        def_lerp(m_height, target_height, m_pl->m_height_change_velocity, client_update_fdelta());

        ability()->update_frame();

        if (Actor()->memory().visual().visible_now(this) && Actor()->Position().distance_to(Position()) < 85.f)
            MakeMeCrow();
    }

    if (m_kind == kind::bloodsucker)
    {
        m_ctrl_actor.frame_update();
        character_physics_support()->movement()->CollisionEnable(!is_collision_off());

        if (g_Alive())
        {
            // update vampire need
            m_vampire_want_value += m_vampire_want_speed * client_update_fdelta();
            clamp(m_vampire_want_value, 0.f, 1.f);
        }
    }
    if (m_kind == kind::dog)
    {
        if (!::detail::object_exists_in_alife_registry(ID()))
            return;

        if (b_anim_end)
        {
            b_anim_end = false;
            StateMan->update();
        }
    }
    if (m_kind == kind::boar)
        angle_lerp(_cur_delta, _target_delta, _velocity, client_update_fdelta());
}

void CGenericMonster::BoneCallback(CBoneInstance* B)
{
    CGenericMonster* P = static_cast<CGenericMonster*>(B->callback_param());

    if (!P->look_at_enemy)
        return;

    Fmatrix M;
    M.setHPB(0.0f, -P->_cur_delta, 0.0f);
    B->mTransform.mulB_43(M);
}

void CGenericMonster::HitEntityInJump(const CEntity* pEntity)
{
    pcstr jump_anim = nullptr;
    switch (m_kind)
    {
    case kind::cat: jump_anim = "jump_attack_2"; break;
    case kind::dog: jump_anim = "jump_ataka_02"; break;
    case kind::snork: jump_anim = "stand_attack_2_1"; break;
    case kind::chimera:
    case kind::giant: jump_anim = "jump_attack_1"; break;
    case kind::pseudodog:
    case kind::psydog:
    case kind::phantom: jump_anim = "run_jamp_1"; break;
    default: return;
    }
    SAAParam& params = anim().AA_GetParams(jump_anim);
    HitEntity(pEntity, params.hit_power, params.impulse, params.impulse_dir);
}

// net1346: бывший CAI_Flesh::Load
void CGenericMonster::load_flesh(LPCSTR section)
{

    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    SVelocityParam& velocity_drag = move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    // define animation set
    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);

    anim().AddAnim(eAnimLieIdle, "lie_idle_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimSleep, "lie_idle_", -1, &velocity_none, PS_LIE);

    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND);

    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);

    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimAttackFromBack, "stand_attack_back_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimCheckCorpse, "stand_eat_", 1, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimDie, "stand_die_", -1, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimStandLieDown, "stand_lie_down_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimLieStandUp, "lie_stand_up_", -1, &velocity_none, PS_LIE);

    anim().AddAnim(eAnimSteal, "stand_crawl_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimDragCorpse, "stand_drag_", -1, &velocity_drag, PS_STAND);

    anim().AddAnim(eAnimScared, "stand_scared_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimThreaten, "stand_threaten_", -1, &velocity_none, PS_STAND);

    // define transitions
    anim().AddTransition(PS_STAND, PS_LIE, eAnimStandLieDown, false);
    anim().AddTransition(PS_LIE, PS_STAND, eAnimLieStandUp, false, SKIP_IF_AGGRESSIVE);

    // define links from Action to animations
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkBkwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimLieIdle);
    anim().LinkAction(ACT_DRAG, eAnimDragCorpse);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimScared);
}

// net1346: бывший CAI_Boar::Load
void CGenericMonster::load_boar(LPCSTR section)
{

    if (!pSettings->line_exist(section, "is_friendly"))
        com_man().add_ability(ControlCom::eControlRunAttack);
    com_man().add_ability(ControlCom::eControlRotationJump);

    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);
    anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnLeft);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnRight);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    SVelocityParam& velocity_drag = move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    const SAnimItem::Effects fxs{ "fx_stand_f", "fx_stand_b", "fx_stand_l", "fx_stand_r" };

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);

    anim().AddAnim(eAnimLieIdle, "lie_sleep_", -1, &velocity_none, PS_LIE, fxs);
    anim().AddAnim(eAnimSleep, "lie_sleep_", -1, &velocity_none, PS_LIE, fxs);

    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimRun, "stand_run_fwd_", -1, &velocity_run, PS_STAND, fxs);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND, fxs);

    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND, fxs);

    anim().AddAnim(eAnimStandLieDown, "stand_lie_down_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimLieStandUp, "lie_stand_up_", -1, &velocity_none, PS_LIE, fxs);
    anim().AddAnim(eAnimLieToSleep, "lie_to_sleep_", -1, &velocity_none, PS_LIE, fxs);
    anim().AddAnim(eAnimDragCorpse, "stand_drag_", -1, &velocity_drag, PS_STAND, fxs);
    anim().AddAnim(eAnimLookAround, "stand_idle_", 2, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND, fxs);
    anim().AddAnim(eAnimDie, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimJumpLeft, "stand_jump_left_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimJumpRight, "stand_jump_right_", -1, &velocity_turn, PS_STAND, fxs);

    anim().AddAnim(eAnimRunTurnLeft, "stand_run_look_left_", -1, &velocity_run, PS_STAND, fxs);
    anim().AddAnim(eAnimRunTurnRight, "stand_run_look_right_", -1, &velocity_run, PS_STAND, fxs);
    //anim().AddAnim(eAnimAttackRun, "stand_run_attack_", -1, &velocity_run, PS_STAND, fxs, false);

    // define transitions
    anim().AddTransition(eAnimStandLieDown, eAnimSleep, eAnimLieToSleep, false);
    anim().AddTransition(PS_STAND, eAnimSleep, eAnimStandLieDown, true);
    anim().AddTransition(PS_STAND, PS_LIE, eAnimStandLieDown, false);
    anim().AddTransition(PS_LIE, PS_STAND, eAnimLieStandUp, false, SKIP_IF_AGGRESSIVE);

    // define links from Action to animations
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimDragCorpse);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimLieIdle);
    anim().LinkAction(ACT_DRAG, eAnimDragCorpse);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);
}

// net1346: бывший CCat::Load
void CGenericMonster::load_cat(LPCSTR section)
{

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    anim().AddReplacedAnim(&m_bDamaged, eAnimStandIdle, eAnimStandDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    SVelocityParam& velocity_drag = move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandDamaged, "stand_idle_dmg_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_dmg_", -1, &velocity_walk_dmg, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_run_fwd_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimLookAround, "stand_look_around_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimLieIdle, "lie_idle_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimLieStandUp, "lie_stand_up_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimDragCorpse, "stand_drag_", -1, &velocity_drag, PS_STAND);
    anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimStandLieDown, "stand_lie_down_", -1, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimJumpLeft, "stand_jump_ls_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimJumpRight, "stand_jump_rs_", -1, &velocity_none, PS_STAND);

    anim().AddTransition(PS_LIE, PS_STAND, eAnimLieStandUp, false);
    anim().AddTransition(PS_STAND, PS_LIE, eAnimStandLieDown, false);

    // link action
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimLieIdle);
    anim().LinkAction(ACT_REST, eAnimLieIdle);
    anim().LinkAction(ACT_DRAG, eAnimDragCorpse);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);
}

// net1347: бывший CZombie::Load
void CGenericMonster::load_zombie(LPCSTR section)
{
    if (!m_zombie)
        m_zombie = xr_new<zombie_state>();

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);

    m_zombie->fake_death_count = 1 + u8(Random.randI(pSettings->r_u8(section, "FakeDeathCount")));
    m_zombie->health_death_threshold = pSettings->r_float(section, "StartFakeDeathHealthThreshold");

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);

    const SAnimItem::Effects fxs{ "fx_stand_f", "fx_stand_b", "fx_stand_l", "fx_stand_r" };

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND, fxs);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimDie, "stand_die_", 0, &velocity_none, PS_STAND, fxs);

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimStandIdle);
    anim().LinkAction(ACT_SLEEP, eAnimStandIdle);
    anim().LinkAction(ACT_REST, eAnimStandIdle);
    anim().LinkAction(ACT_DRAG, eAnimStandIdle);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimWalkFwd);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimStandIdle);
}

void CGenericMonster::reload(LPCSTR section)
{
    inherited::reload(section);

    if (m_kind == kind::dog && !ShadowOfChernobylMode) // бывший CAI_Dog::reload
    {
        com_man().load_jump_data(0, "jump_ataka_01", "jump_ataka_02", "jump_ataka_03",
            MonsterMovement::eVelocityParameterRunNormal, MonsterMovement::eVelocityParameterRunNormal, 0);
    }

    if (m_kind == kind::pseudodog || m_kind == kind::psydog || m_kind == kind::phantom)
    {
        // бывший CAI_PseudoDog::reload
        sound().add(pSettings->r_string(section, "sound_psy_attack"), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
            MonsterSound::eHighPriority + 3, MonsterSound::eBaseChannel, MonsterSound::eMonsterSoundCustom, "bip01_head");

        com_man().load_jump_data(0, "run_jamp_0", "run_jamp_1", "run_jamp_2",
            MonsterMovement::eVelocityParameterRunNormal, MonsterMovement::eVelocityParameterRunNormal, 0);
    }

    if (m_kind == kind::controller)
        com_man().ta_fill_data(
            anim_triple_control, "stand_sit_down_attack_0", "control_attack_0", "sit_stand_up_attack_0", true, false);

    if (m_kind == kind::burer)
    {
        // бывший CBurer::reload
        sound().add(pSettings->r_string(section, "sound_gravi_attack"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eHighPriority + 2, u32(MonsterSound::eBaseChannel),
            eMonsterSoundGraviAttack, "head");

        sound().add(pSettings->r_string(section, "sound_tele_attack"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eHighPriority + 3, u32(MonsterSound::eBaseChannel),
            eMonsterSoundTeleAttack, "head");
    }

    if (m_kind == kind::poltergeist && m_pl)
        m_pl->energy.reload(section, "Invisible_");

    if (m_kind == kind::bloodsucker)
    {
        // бывший CAI_Bloodsucker::reload
        sound().add(pSettings->r_string(section, "Sound_Vampire_Grasp"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eHighPriority + 4, MonsterSound::eBaseChannel, eVampireGrasp,
            "bip01_head");
        sound().add(pSettings->r_string(section, "Sound_Vampire_Sucking"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eHighPriority + 3, MonsterSound::eBaseChannel, eVampireSucking,
            "bip01_head");
        sound().add(pSettings->r_string(section, "Sound_Vampire_Hit"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eHighPriority + 2, MonsterSound::eBaseChannel, eVampireHit,
            "bip01_head");
        sound().add(pSettings->r_string(section, "Sound_Vampire_StartHunt"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eHighPriority + 5, MonsterSound::eBaseChannel,
            eVampireStartHunt, "bip01_head");
        sound().add(pSettings->r_string(section, "Sound_Invisibility_Change_State"), DEFAULT_SAMPLE_COUNT,
            SOUND_TYPE_MONSTER_ATTACKING, MonsterSound::eNormalPriority, MonsterSound::eChannelIndependent << 1,
            eChangeVisibility, "bip01_head");
        sound().add(pSettings->r_string(section, "Sound_Growl"), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
            MonsterSound::eHighPriority + 6, MonsterSound::eBaseChannel, eGrowl, "bip01_head");
        sound().add(pSettings->r_string(section, "Sound_Alien"), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
            MonsterSound::eCriticalPriority, u32(MonsterSound::eCaptureAllChannels), eAlien, "bip01_head");
    }

    if (m_kind != kind::zombie)
        return;
    if (!m_zombie)
        m_zombie = xr_new<zombie_state>();
    auto* t = m_zombie->anim_triple_death;
    com_man().ta_fill_data(t[0], "fake_death_0_0", "fake_death_0_1", "fake_death_0_2", true, false);
    com_man().ta_fill_data(t[1], "fake_death_1_0", "fake_death_1_1", "fake_death_1_2", true, false);
    com_man().ta_fill_data(t[2], "fake_death_2_0", "fake_death_2_1", "fake_death_2_2", true, false);
    com_man().ta_fill_data(t[3], "fake_death_3_0", "fake_death_3_1", "fake_death_3_2", true, false);
}

#define TIME_FAKE_DEATH 5000
#define TIME_RESURRECT_RESTORE 2000

// бывший CZombie::Hit
void CGenericMonster::Hit(SHit* pHDS)
{
    if (m_kind == kind::phantom) // бывший CPsyDogPhantom::Hit - базовый Hit не зовётся
    {
        if (phantom_is_wait_to_destroy())
            return;
        if ((pHDS->who == EnemyMan.get_enemy()) && (pHDS->who != 0))
            phantom_destroy_me();
        return;
    }

    if (m_kind == kind::burer) // бывший CBurer::Hit
    {
        if (m_shield_active && pHDS->hit_type == ALife::eHitTypeFireWound && Device.dwFrame != last_hit_frame)
        {
            Fmatrix pos;
            CParticlesPlayer::MakeXFORM(this, pHDS->bone(), pHDS->dir, pHDS->p_in_bone_space, pos);

            CParticlesObject* ps = CParticlesObject::Create(particle_fire_shield, TRUE);

            ps->UpdateParent(pos, Fvector().set(0.f, 0.f, 0.f));
            GamePersistent().ps_needtoplay.push_back(ps);
        }
        else if (!m_shield_active)
        {
            inherited::Hit(pHDS);
        }

        last_hit_frame = Device.dwFrame;
        return;
    }

    if (m_kind == kind::bloodsucker && collision_hit_off) // бывший CAI_Bloodsucker::Hit
        return;

    if (m_kind == kind::poltergeist && m_pl) // бывший CPoltergeist::Hit
    {
        ability()->on_hit(pHDS);

        if (pHDS->who == Actor())
            m_pl->m_current_detection_level = m_pl->m_detection_max_level;
    }

    inherited::Hit(pHDS);

    if (m_kind != kind::zombie || !m_zombie || !g_Alive())
        return;
    zombie_state& z = *m_zombie;

    if ((pHDS->hit_type == ALife::eHitTypeFireWound) && (Device.dwFrame != z.last_hit_frame))
    {
        if (!com_man().ta_is_active() && (z.time_resurrect + TIME_RESURRECT_RESTORE < Device.dwTimeGlobal) &&
            (conditions().GetHealth() < z.health_death_threshold))
        {
            if (conditions().GetHealth() <
                (z.health_death_threshold -
                    float(z.fake_death_count - z.fake_death_left) * z.health_death_threshold / z.fake_death_count))
            {
                z.active_triple_idx = u8(Random.randI(zombie_state::fake_death_types));
                com_man().ta_activate(z.anim_triple_death[z.active_triple_idx]);
                move().stop();
                z.time_dead_start = Device.dwTimeGlobal;

                if (z.fake_death_left == 0)
                    z.fake_death_left = 1;
                z.fake_death_left--;
            }
        }
    }

    z.last_hit_frame = Device.dwFrame;
}

// бывший CZombie::shedule_Update
void CGenericMonster::shedule_Update(u32 dt)
{
    if (m_kind == kind::poltergeist && m_pl && !polter_check_work_condition())
        polter_remove_pp_effector();

    inherited::shedule_Update(dt);

    if (m_kind == kind::controller && m_ct) // бывший CController::shedule_Update
    {
        if (g_Alive())
        {
            UpdateControlled();
            if (can_tube_fire())
                tube_fire();
        }
    }

    if (m_kind == kind::burer && m_bu)
        m_bu->tele.schedule_update(); // бывший CBurer::shedule_Update

    if (m_kind == kind::poltergeist && m_pl) // бывший CPoltergeist::shedule_Update
    {
        m_pl->tele.schedule_update();
        m_pl->energy.schedule_update();

        polter_update_height();

        ability()->update_schedule();
        return;
    }

    if (m_kind == kind::bloodsucker) // бывший CAI_Bloodsucker::shedule_Update
    {
        if (!g_Alive())
        {
            setVisible(TRUE);
            if (state_invisible)
                stop_invisible_predator();
        }

        if (m_alien_control.active())
            sound().play(eAlien);
        return;
    }

    if (m_kind != kind::zombie || !m_zombie)
        return;
    zombie_state& z = *m_zombie;

    if (z.time_dead_start != 0 && z.time_dead_start + TIME_FAKE_DEATH < Device.dwTimeGlobal)
    {
        z.time_dead_start = 0;
        com_man().ta_pointbreak();
        z.time_resurrect = Device.dwTimeGlobal;
    }
}

// net1348: бывший CAI_Dog::Load
void CGenericMonster::load_dog(LPCSTR section)
{
    if (!ShadowOfChernobylMode) // бывший конструктор CAI_Dog
        com_man().add_ability(ControlCom::eControlJump);
    else
        com_man().add_ability(ControlCom::eControlMeleeJump);
    com_man().add_ability(ControlCom::eControlRotationJump);
    m_start_smelling = u32(-1);
    m_smelling_count = Random.randI(3);

    m_anim_factor = pSettings->read_if_exists<u32>(section, "anim_factor", 50);

    m_corpse_use_timeout = 1000 * pSettings->read_if_exists<u32>(section, "corpse_use_timeout", 5); // default is 5000 (5 * 1000)
    m_min_sleep_time = 1000 * pSettings->read_if_exists<u32>(section, "min_sleep_time", 5); // default is 5000 (5 * 1000)
    m_min_life_time = 1000 * pSettings->read_if_exists<u32>(section, "min_life_time", 10); // default is 10000 (10 * 1000)
    m_drive_out_time = 1000 * pSettings->read_if_exists<u32>(section, "drive_out_time", 10); // default is 10000 (10 * 1000)

    min_move_dist = pSettings->read_if_exists<u32>(section, "min_move_dist", 5);
    max_move_dist = pSettings->read_if_exists<u32>(section, "max_move_dist", 7);

    if (max_move_dist < min_move_dist)
    {
        min_move_dist = u32(5);
        max_move_dist = u32(7);
    }

    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);
    anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnLeft);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnRight);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    SVelocityParam& velocity_drag = move().get_velocity(MonsterMovement::eVelocityParameterDrag);
    SVelocityParam& velocity_walk_smell = move().get_velocity(MonsterMovement::eVelocityParameterWalkSmelling);
    SVelocityParam& velocity_walk_growl = move().get_velocity(MonsterMovement::eVelocityParameterWalkGrowl);

    // define animation set
    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSleep, "lie_sleep_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimLieIdle, "lie_idle_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_dmg_", -1, &velocity_walk_dmg, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);

    anim().AddAnim(eAnimRunTurnLeft, "stand_run_turn_left_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunTurnRight, "stand_run_turn_right_", -1, &velocity_run, PS_STAND);

    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimDragCorpse, "stand_drage_", -1, &velocity_drag, PS_STAND);
    // anim().AddAnim(eAnimSniff,		"stand_sniff_",			-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimHowling,		"stand_howling_",		-1,	&velocity_none,		PS_STAND);

    // anim().AddAnim(eAnimJumpGlide,   	"jump_glide_",			-1, &velocity_none,		PS_STAND);
    anim().AddAnim(eAnimJumpGlide, "stand_jump_left_", 0, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimSteal, "stand_walk_fwd_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimThreaten, "stand_threaten_", -1, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimSitLieDown, "sit_lie_down_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT);
    // anim().AddAnim(eAnimLieToSleep,	"lie_to_sleep_",		-1,	&velocity_none,		PS_LIE);
    anim().AddAnim(eAnimLieSitUp, "lie_to_sit_", -1, &velocity_none, PS_LIE);

    anim().AddAnim(eAnimJumpLeft, "stand_jump_left_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimJumpRight, "stand_jump_right_", -1, &velocity_none, PS_STAND);

    /////////////mob home

    anim().AddAnim(eAnimHomeWalkSmelling, "stand_walk_smelling_", -1, &velocity_walk_smell, PS_STAND);
    anim().AddAnim(eAnimHomeWalkGrowl, "stand_growl_walk_", -1, &velocity_walk_growl, PS_STAND);

    /////////////end mob home

    // define transitions
    // order : 1. [anim -> anim]	2. [anim->state]	3. [state -> anim]		4. [state -> state]
    anim().AddTransition(PS_SIT, PS_LIE, eAnimSitLieDown, false);
    anim().AddTransition(PS_STAND, PS_SIT, eAnimStandSitDown, false);
    anim().AddTransition(PS_SIT, PS_STAND, eAnimSitStandUp, false, SKIP_IF_AGGRESSIVE);
    anim().AddTransition(PS_LIE, PS_SIT, eAnimLieSitUp, false, SKIP_IF_AGGRESSIVE);

    // todo: stand -> lie

    // define links from Action to animations
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkBkwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimSitIdle);
    anim().LinkAction(ACT_DRAG, eAnimDragCorpse);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimStandIdle);

    /////////////mob home

    anim().LinkAction(ACT_HOME_WALK_SMELLING, eAnimHomeWalkSmelling);
    anim().LinkAction(ACT_HOME_WALK_GROWL, eAnimHomeWalkGrowl);

/////////////end mob home
}

// net1348: бывший CSnork::Load
void CGenericMonster::load_snork(LPCSTR section)
{
    com_man().add_ability(ControlCom::eControlJump); // бывший конструктор CSnork
    com_man().add_ability(ControlCom::eControlThreaten);


    anim().accel_load(section);

    anim().AddReplacedAnim(&m_bDamaged, eAnimStandIdle, eAnimStandDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    // SVelocityParam &velocity_drag		= move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    const SAnimItem::Effects fxs{ "stand_fx_f", "stand_fx_b", "stand_fx_l", "stand_fx_r" };

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimStandDamaged, "stand_idle_damaged_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_damaged_", -1, &velocity_walk_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimRunDamaged, "stand_run_damaged_", -1, &velocity_run_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND, fxs);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimDie, "stand_die_", 0, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimLookAround, "stand_look_around_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND, fxs);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND, fxs);

    if (anim().AddAnim(eAnimRunTurnLeft, "stand_run_look_left_", -1, &velocity_run, PS_STAND, fxs, false) ||
        anim().AddAnim(eAnimRunTurnLeft,       "run_look_left_", -1, &velocity_run, PS_STAND, fxs, false))
    {
        anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    }

    if (anim().AddAnim(eAnimRunTurnRight, "stand_run_look_right_", -1, &velocity_run, PS_STAND, fxs, false) ||
        anim().AddAnim(eAnimRunTurnRight,       "run_look_right_", -1, &velocity_run, PS_STAND, fxs, false))
    {
        anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);
    }

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimStandIdle);
    anim().LinkAction(ACT_REST, eAnimStandIdle);
    anim().LinkAction(ACT_DRAG, eAnimStandIdle);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);
}

// ---- net1348: вид dog - «холостые» анимации (бывшие методы CAI_Dog)
bool CGenericMonster::is_night()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    split_time(Level().GetGameTime(), year, month, day, hours, mins, secs, milisecs);
    return hours <= 6 || hours >= 21;
}

u32 CGenericMonster::random_anim()
{
    if (m_anim_factor > u32(Random.randI(100)))
    {
        if (is_night())
            return 5;
        return 4;
    }
    return Random.randI(4);
}

void CGenericMonster::set_current_animation(u32 curr_anim)
{
    b_state_check = true;
    b_state_end = false;
    current_anim = curr_anim;
}

void CGenericMonster::start_animation()
{
    // Lain: check if animation is captured
    CControl_Com* capturer = control().get_capturer(ControlCom::eControlAnimation);
    if (capturer && capturer->ced() != NULL)
        return;

    // The idle flavours - smelling, digging, howling, sitting - come from the Call of Pripyat dog model.
    // Shadow of Chernobyl's dog.ogf carries only a handful of them, and PlayCycle() asserts on a missing cycle,
    // so ask the model first and treat "no such cycle" as "the idle is over".
    auto* kinematics = smart_cast<IKinematicsAnimated*>(Visual());
    if (!kinematics)
        return;

    LPCSTR animation = get_current_animation();
    if (!kinematics->ID_Cycle_Safe(animation).valid())
    {
        b_state_anim = false;
        b_anim_end = true;
        b_state_end = false;
        return;
    }

    b_state_anim = true;
    com_man().script_capture(ControlCom::eControlAnimation);
    kinematics->PlayCycle(animation, TRUE, animation_end, this);
    b_state_end = true;
}

void CGenericMonster::animation_end(CBlend* B)
{
    auto* self = static_cast<CGenericMonster*>(B->CallbackParam);
    self->b_state_anim = false;
    self->b_anim_end = true;
    self->com_man().script_release(ControlCom::eControlAnimation);
    self->b_state_end = false;
}

void CGenericMonster::anim_end_reinit()
{
    b_state_anim = false;
    b_anim_end = true;
    com_man().script_release(ControlCom::eControlAnimation);
}

pcstr CGenericMonster::get_current_animation()
{
    switch (current_anim)
    {
    case 1: return "stand_idle_smelling_up_0"; // нюхает вверх
    case 2: return "stand_idle_smelling_down_0"; // нюхает вниз
    case 3: return "stand_idle_smelling_look_around_0"; // нюхает по кругу
    case 4: return "stand_idle_dig_ground_0"; // обнюхивает и роет землю
    case 5: return "stand_idle_howl_0"; // воет
    case 6: return "stand_growl_idle_0"; // рычит стоя
    case 7: return "stand_idle_shake_0"; // отряхивается
    case 8: return "stand_sit_down_0"; // садится
    case 9: return "sit_idle_0"; // сидит
    case 10: return "sit_idle_1"; // чешется сидя
    case 11: return "sit_idle_2"; // оглядывается сидя
    case 12: return "sit_stand_up_0"; // встаёт
    case 13: return "sit_lie_down_0"; // ложится
    case 14: return "lie_to_sit_0"; // поднимается
    case 15: return "stand_eat_0"; // отрывает куски
    case 16: return "stand_threaten_0"; // лает
    default: return "stand_idle_1"; // нюхает вперёд
    }
}

// ---- net1348: прыжок и управление (dog, snork)
void CGenericMonster::jump(const Fvector& position, float factor)
{
    if (m_kind != kind::snork && m_kind != kind::chimera && m_kind != kind::bloodsucker)
    {
        inherited::jump(position, factor);
        return;
    }
    com_man().script_jump(position, factor);
    sound().play(MonsterSound::eMonsterSoundAggressive);
}

bool CGenericMonster::check_start_conditions(ControlCom::EControlType type)
{
    if (m_kind == kind::bloodsucker) // бывший CAI_Bloodsucker::check_start_conditions
    {
        if (type == ControlCom::eControlJump)
            return false;

        if (!inherited::check_start_conditions(type))
            return false;

        if (type == ControlCom::eControlRunAttack)
            return !state_invisible;

        return true;
    }

    if (m_kind == kind::dog && type == ControlCom::eControlJump)
    {
        // Lain: if leader or enemy is higher - can jump
        if (const CEntityAlive* enemy = EnemyMan.get_enemy())
        {
            if (can_use_agressive_jump(enemy))
                return inherited::check_start_conditions(type);
        }

        if (CMonsterSquad* squad = monster_squad().get_squad(this))
        {
            if (squad->GetLeader() != this)
                return false;
        }
    }

    if (m_kind == kind::snork)
    {
        if (!inherited::check_start_conditions(type))
            return false;

        if (type == ControlCom::eControlThreaten)
        {
            if (!start_threaten)
                return false;
            start_threaten = false;
            if (Random.randI(100) < 50)
                return false;
        }
        return true;
    }

    if (m_kind == kind::giant && m_giant)
    {
        // бывший CPseudoGigant::check_start_conditions
        if (!inherited::check_start_conditions(type))
            return false;

        if (type == ControlCom::eControlRunAttack)
            return true;

        if (type == ControlCom::eControlThreaten)
        {
            giant_state& g = *m_giant;
            if (g.m_time_next_threaten > time())
                return false;

            if (!EnemyMan.get_enemy())
                return false;

            float dist = EnemyMan.get_enemy()->Position().distance_to(Position());
            if ((dist > g.m_threaten_dist_max) || (dist < g.m_threaten_dist_min))
                return false;
        }
        return true;
    }

    return inherited::check_start_conditions(type);
}

void CGenericMonster::on_activate_control(ControlCom::EControlType type)
{
    if (m_kind == kind::snork && type == ControlCom::eControlThreaten)
        sound().play(MonsterSound::eMonsterSoundThreaten);

    if (m_kind == kind::giant && m_giant && type == ControlCom::eControlThreaten)
    {
        giant_state& g = *m_giant;
        g.m_sound_start_threaten.play_at_pos(this, get_head_position(this));
        g.m_time_next_threaten = time() + Random.randI(g.m_threaten_delay_min, g.m_threaten_delay_max);
    }
}

// Lain: added
u32 CGenericMonster::get_attack_rebuild_time()
{
    if (m_kind != kind::dog)
        return inherited::get_attack_rebuild_time();
    float dist = EnemyMan.get_enemy()->Position().distance_to(Position());
    return 100 + u32(25 * dist);
}

bool CGenericMonster::can_use_agressive_jump(const IGameObject* enemy)
{
    if (m_kind != kind::dog)
        return inherited::can_use_agressive_jump(enemy);

    float delta_y = 0.8f;
    if (enemy == Actor())
    {
        if (Actor()->is_jump())
            delta_y += 0.8f;
    }

    return enemy->Position().y - Position().y > delta_y;
}

// net1349: бывший CChimera::Load
void CGenericMonster::load_chimera(LPCSTR section)
{
    com_man().add_ability(ControlCom::eControlJump); // бывший конструктор CChimera


    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnLeft);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnRight);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);
    anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);

    m_velocity_rotate.Load(section, "Velocity_Rotate");
    m_velocity_jump_start.Load(section, "Velocity_JumpStart");

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);

    //@

    //IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(Visual());
    //MotionID idle_motion_id1 = KA->LL_MotionID("stand_idle_0");
    //MotionID idle_motion_id2 = KA->LL_MotionID("stand_idle_1");

    anim().AddAnim(eAnimLieIdle, "stand_idle_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimSleep, "stand_idle_", -1, &velocity_none, PS_LIE);

    anim().AddAnim(eAnimWalkFwd, "stand_walk_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);

    anim().AddAnim(eAnimFastStandTurnLeft, "stand_run_turn_90_ls_", -1, &m_velocity_rotate, PS_STAND);
    anim().AddAnim(eAnimFastStandTurnRight, "stand_run_turn_90_rs_", -1, &m_velocity_rotate, PS_STAND);

    anim().AddAnim(eAnimWalkDamaged, "stand_walk_dmg_", -1, &velocity_walk_dmg, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_run_fwd_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimAttack, "stand_idle_", -1, &velocity_turn, PS_STAND);

    anim().AddAnim(eAnimLookAround, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSteal, "stand_walk_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimPrepareAttack, "stand_agressive_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSteal, "stand_walk_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimDie, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimThreaten, "stand_idle_", -1, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimRunTurnLeft, "stand_run_turn_ls_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunTurnRight, "stand_run_turn_rs_", -1, &velocity_run, PS_STAND);

    anim().AddAnim(eAnimUpperAttack, "jump_attack_", -1, &m_velocity_jump_start, PS_STAND);

    // link action
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    // anim().LinkAction						(ACT_WALK_BKWD,		eAnimDragCorpse);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimLieIdle);
    // anim().LinkAction						(ACT_DRAG,			eAnimDragCorpse);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);

    m_attack_params.attack_radius = READ_IF_EXISTS(pSettings, r_float, section, "attack_radius", 10.f);
    m_attack_params.prepare_jump_timeout = READ_IF_EXISTS(pSettings, r_u32, section, "prepare_jump_timeout", 2000);
    m_attack_params.attack_jump_timeout = READ_IF_EXISTS(pSettings, r_u32, section, "attack_jump_timeout", 1000);
    m_attack_params.stealth_timeout = READ_IF_EXISTS(pSettings, r_u32, section, "stealth_timeout", 2000);
    m_attack_params.force_attack_distance = READ_IF_EXISTS(pSettings, r_float, section, "force_attack_distance", 8);
    m_attack_params.num_attack_jumps = READ_IF_EXISTS(pSettings, r_u32, section, "num_attack_jumps", 4);
    m_attack_params.num_prepare_jumps = READ_IF_EXISTS(pSettings, r_u32, section, "num_prepare_jumps", 2);
}

// net1349: бывший CPseudoGigant::Load
void CGenericMonster::load_giant(LPCSTR section)
{
    if (!m_giant)
        m_giant = xr_new<giant_state>();
    giant_state& g = *m_giant;
    com_man().add_ability(ControlCom::eControlRunAttack); // бывший конструктор CPseudoGigant
    com_man().add_ability(ControlCom::eControlThreaten);
    com_man().add_ability(ControlCom::eControlRotationJump);


    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    anim().accel_load(section);
    // anim().accel_chain_add		(eAnimWalkFwd,		eAnimRun);
    // anim().accel_chain_add		(eAnimWalkFwd,		eAnimRunTurnLeft);
    // anim().accel_chain_add		(eAnimWalkFwd,		eAnimRunTurnRight);
    // anim().accel_chain_add		(eAnimWalkDamaged,	eAnimRunDamaged);

    g.step_effector.time = pSettings->r_float(section, "step_effector_time");
    g.step_effector.amplitude = pSettings->r_float(section, "step_effector_amplitude");
    g.step_effector.period_number = pSettings->r_float(section, "step_effector_period_number");

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    // SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    //	SVelocityParam &velocity_run_dmg	= move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);

    const SAnimItem::Effects fxs{ "fx_stand_f", "fx_stand_b", "fx_stand_l", "fx_stand_r" };

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimLieIdle, "stand_sleep_", -1, &velocity_none, PS_LIE, fxs);
    anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT, fxs);
    anim().AddAnim(eAnimSleep, "stand_sleep_", -1, &velocity_none, PS_LIE, fxs);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimRun, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().AddAnim(eAnimRunDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimLookAround, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND, fxs);
    anim().AddAnim(eAnimDie, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimStandLieDown, "stand_lie_down_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimLieToSleep, "lie_to_sleep_", -1, &velocity_none, PS_LIE, fxs);

    // anim().AddAnim(eAnimRunTurnLeft, "stand_run_left_", -1, &velocity_run, PS_STAND, false);
    // anim().AddAnim(eAnimRunTurnRight, "stand_run_right_", -1, &velocity_run, PS_STAND, false);
    // anim().AddReplacedAnim(&m_bRunTurnLeft,		eAnimRun,		eAnimRunTurnLeft);
    // anim().AddReplacedAnim(&m_bRunTurnRight,	eAnimRun,		eAnimRunTurnRight);

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimSleep);
    anim().LinkAction(ACT_DRAG, eAnimWalkFwd);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimStandIdle);

    // define transitions
    anim().AddTransition(eAnimStandLieDown, eAnimSleep, eAnimLieToSleep, false);
    anim().AddTransition(PS_STAND, eAnimSleep, eAnimStandLieDown, true);
    anim().AddTransition(PS_STAND, PS_LIE, eAnimStandLieDown, false);


    // Load psi postprocess --------------------------------------------------------
    LPCSTR ppi_section = pSettings->r_string(section, "threaten_effector");
    g.m_threaten_effector.ppi.duality.h = pSettings->r_float(ppi_section, "duality_h");
    g.m_threaten_effector.ppi.duality.v = pSettings->r_float(ppi_section, "duality_v");
    g.m_threaten_effector.ppi.gray = pSettings->r_float(ppi_section, "gray");
    g.m_threaten_effector.ppi.blur = pSettings->r_float(ppi_section, "blur");
    g.m_threaten_effector.ppi.noise.intensity = pSettings->r_float(ppi_section, "noise_intensity");
    g.m_threaten_effector.ppi.noise.grain = pSettings->r_float(ppi_section, "noise_grain");
    g.m_threaten_effector.ppi.noise.fps = pSettings->r_float(ppi_section, "noise_fps");
    VERIFY(!fis_zero(g.m_threaten_effector.ppi.noise.fps));

    sscanf(pSettings->r_string(ppi_section, "color_base"), "%f,%f,%f", &g.m_threaten_effector.ppi.color_base.r,
        &g.m_threaten_effector.ppi.color_base.g, &g.m_threaten_effector.ppi.color_base.b);
    sscanf(pSettings->r_string(ppi_section, "color_gray"), "%f,%f,%f", &g.m_threaten_effector.ppi.color_gray.r,
        &g.m_threaten_effector.ppi.color_gray.g, &g.m_threaten_effector.ppi.color_gray.b);
    sscanf(pSettings->r_string(ppi_section, "color_add"), "%f,%f,%f", &g.m_threaten_effector.ppi.color_add.r,
        &g.m_threaten_effector.ppi.color_add.g, &g.m_threaten_effector.ppi.color_add.b);

    g.m_threaten_effector.time = pSettings->r_float(ppi_section, "time");
    g.m_threaten_effector.time_attack = pSettings->r_float(ppi_section, "time_attack");
    g.m_threaten_effector.time_release = pSettings->r_float(ppi_section, "time_release");

    g.m_threaten_effector.ce_time = pSettings->r_float(ppi_section, "ce_time");
    g.m_threaten_effector.ce_amplitude = pSettings->r_float(ppi_section, "ce_amplitude");
    g.m_threaten_effector.ce_period_number = pSettings->r_float(ppi_section, "ce_period_number");
    g.m_threaten_effector.ce_power = pSettings->r_float(ppi_section, "ce_power");

    // --------------------------------------------------------------------------------

    g.m_sound_threaten_hit.create(pSettings->r_string(section, "sound_threaten_hit"), st_Effect, SOUND_TYPE_WORLD);
    g.m_sound_start_threaten.create(pSettings->r_string(section, "sound_threaten_start"), st_Effect, SOUND_TYPE_MONSTER_ATTACKING);

    g.m_kick_damage = pSettings->r_float(section, "HugeKick_Damage");
    g.m_kick_particles = pSettings->r_string(section, "HugeKick_Particles");
    read_distance(section, "HugeKick_MinMaxDist", g.m_threaten_dist_min, g.m_threaten_dist_max);
    read_delay(section, "HugeKick_MinMaxDelay", g.m_threaten_delay_min, g.m_threaten_delay_max);

    g.m_time_kick_actor_slow_down = pSettings->r_u32(section, "HugeKick_Time_SlowDown");
}

// net1349: giant - землетрясение шагов, удар-угроза, путь
#define MAX_STEP_RADIUS 60.f

void CGenericMonster::event_on_step()
{
    if (m_kind != kind::giant || !m_giant)
        return;
    giant_state& step_g = *m_giant;
    //////////////////////////////////////////////////////////////////////////
    // Earthquake Effector	//////////////
    CActor* pActor = smart_cast<CActor*>(Level().CurrentEntity());
    if (pActor)
    {
        float dist_to_actor = pActor->Position().distance_to(Position());
        float max_dist = MAX_STEP_RADIUS;
        if (dist_to_actor < max_dist)
            Actor()->Cameras().AddCamEffector(xr_new<CPseudogigantStepEffector>(step_g.step_effector.time, step_g.step_effector.amplitude,
                step_g.step_effector.period_number, (max_dist - dist_to_actor) / (1.2f * max_dist)));
    }
    //////////////////////////////////
}

void CGenericMonster::on_threaten_execute()
{
    if (m_kind != kind::giant || !m_giant)
        return;
    giant_state& g = *m_giant;
    // разбросить объекты
    g.m_nearest.clear();
    Level().ObjectSpace.GetNearest(g.m_nearest, Position(), 15.f, NULL);
    for (u32 i = 0; i < g.m_nearest.size(); i++)
    {
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(g.m_nearest[i]);
        if (!obj || !obj->m_pPhysicsShell)
            continue;

        Fvector dir;
        Fvector pos;
        pos.set(obj->Position());
        pos.y += 2.f;
        dir.sub(pos, Position());
        dir.normalize();
        obj->m_pPhysicsShell->applyImpulse(dir, 20 * obj->m_pPhysicsShell->getMass());
    }

    // играть звук
    Fvector pos;
    pos.set(Position());
    pos.y += 0.1f;
    g.m_sound_threaten_hit.play_at_pos(this, pos);

    // играть партиклы
    PlayParticles(g.m_kick_particles, pos, Direction());

    CActor* pA = const_cast<CActor*>(smart_cast<const CActor*>(EnemyMan.get_enemy()));
    if (!pA)
        return;
    if ((pA->MovingState() & ACTOR_DEFS::mcJump) != 0)
        return;

    float dist_to_enemy = pA->Position().distance_to(Position());
    float hit_value;
    hit_value = g.m_kick_damage - g.m_kick_damage * dist_to_enemy / g.m_threaten_dist_max;
    clamp(hit_value, 0.f, 1.f);

    // запустить эффектор
    Actor()->Cameras().AddCamEffector(
        xr_new<CMonsterEffectorHit>(g.m_threaten_effector.ce_time, g.m_threaten_effector.ce_amplitude * hit_value,
            g.m_threaten_effector.ce_period_number, g.m_threaten_effector.ce_power * hit_value));
    Actor()->Cameras().AddPPEffector(xr_new<CMonsterEffector>(g.m_threaten_effector.ppi, g.m_threaten_effector.time,
        g.m_threaten_effector.time_attack, g.m_threaten_effector.time_release, hit_value));

    // развернуть камеру
    if (pA->cam_Active())
    {
        pA->cam_Active()->Move(Random.randI(2) ? kRIGHT : kLEFT, Random.randF(0.3f * hit_value));
        pA->cam_Active()->Move(Random.randI(2) ? kUP : kDOWN, Random.randF(0.3f * hit_value));
    }

    Actor()->lock_accel_for(g.m_time_kick_actor_slow_down);

    // Нанести хит
    NET_Packet l_P;
    SHit HS;

    HS.GenHeader(GE_HIT, pA->ID()); //	u_EventGen	(l_P,GE_HIT, pA->ID());
    HS.whoID = (ID()); //	l_P.w_u16	(ID());
    HS.weaponID = (ID()); //	l_P.w_u16	(ID());
    HS.dir = (Fvector().set(0.f, 1.f, 0.f)); //	l_P.w_dir	(Fvector().set(0.f,1.f,0.f));
    HS.power = (hit_value); //	l_P.w_float	(g.m_kick_damage);
    HS.boneID = (smart_cast<IKinematics*>(
        pA->Visual())->LL_GetBoneRoot()); //	l_P.w_s16	(smart_cast<IKinematics*>(pA->Visual())->LL_GetBoneRoot());
    HS.p_in_bone_space = (Fvector().set(0.f, 0.f, 0.f)); //	l_P.w_vec3	(Fvector().set(0.f,0.f,0.f));
    HS.impulse = (80 * pA->character_physics_support()->movement()->GetMass()); //	l_P.w_float	(20 *
                                                                                //pA->movement_control()->GetMass());
    HS.hit_type = (ALife::eHitTypeStrike); //	l_P.w_u16	( u16(ALife::eHitTypeWound) );
    HS.Write_Packet(l_P);
    u_EventSend(l_P);
}

void CGenericMonster::TranslateActionToPathParams()
{
    if (m_kind != kind::giant && m_kind != kind::controller)
    {
        inherited::TranslateActionToPathParams();
        return;
    }
    if ((anim().m_tAction != ACT_RUN) && (anim().m_tAction != ACT_WALK_FWD))
    {
        inherited::TranslateActionToPathParams();
        return;
    }

    u32 vel_mask = (m_bDamaged ? MonsterMovement::eVelocityParamsWalkDamaged : MonsterMovement::eVelocityParamsWalk);
    u32 des_mask =
        (m_bDamaged ? MonsterMovement::eVelocityParameterWalkDamaged : MonsterMovement::eVelocityParameterWalkNormal);

    if (m_force_real_speed)
        vel_mask = des_mask;

    path().set_velocity_mask(vel_mask);
    path().set_desirable_mask(des_mask);
    path().enable_path();
}

// net1349: chimera
EAction CGenericMonster::CustomVelocityIndex2Action(u32 velocity_index)
{
    if (m_kind != kind::chimera)
        return inherited::CustomVelocityIndex2Action(velocity_index);

    switch (velocity_index)
    {
    case MonsterMovement::eChimeraVelocityParameterJumpGround: return ACT_RUN;
    case MonsterMovement::eChimeraVelocityParameterPrepare: return ACT_RUN;
    }

    return ACT_STAND_IDLE;
}

// бывшие CZombie::fake_death_fall_down/stand_up (зовутся из Lua)
bool CGenericMonster::fake_death_fall_down()
{
    if (m_kind != kind::zombie || !m_zombie || com_man().ta_is_active())
        return false;

    com_man().ta_activate(m_zombie->anim_triple_death[u8(Random.randI(zombie_state::fake_death_types))]);
    move().stop();
    return true;
}

void CGenericMonster::fake_death_stand_up()
{
    if (m_kind != kind::zombie || !m_zombie)
        return;

    bool active = false;
    for (int i = 0; i < zombie_state::fake_death_types; i++)
    {
        if (com_man().ta_is_active(m_zombie->anim_triple_death[i]))
        {
            active = true;
            break;
        }
    }
    if (!active)
        return;

    com_man().ta_pointbreak();
}

// net1352: бывший CAI_PseudoDog::Load
void CGenericMonster::load_pseudodog(LPCSTR section)
{
    com_man().add_ability(ControlCom::eControlJump); // бывший конструктор CAI_PseudoDog
    com_man().add_ability(ControlCom::eControlRotationJump);


    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);
    anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);


    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    SVelocityParam& velocity_drag = move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    // define animation set
    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSleep, "lie_sleep_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimLieIdle, "lie_idle_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_dmg_", -1, &velocity_walk_dmg, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimDragCorpse, "stand_drag_", -1, &velocity_drag, PS_STAND);
    anim().AddAnim(eAnimSniff, "stand_sniff_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimHowling, "stand_howling_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimJumpGlide, "jump_glide_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimDie, "stand_die_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSitLieDown, "sit_lie_down_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimLieToSleep, "lie_to_sleep_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimSleepStandUp, "lie_to_stand_up_", -1, &velocity_none, PS_LIE);
    anim().AddAnim(eAnimAttackPsi, "stand_psi_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimThreaten, "stand_howling_", -1, &velocity_none, PS_STAND);

    anim().AddAnim(eAnimRunTurnLeft, "stand_run_turn_left_", -1, &velocity_run, PS_STAND);
    anim().AddAnim(eAnimRunTurnRight, "stand_run_turn_right_", -1, &velocity_run, PS_STAND);

    // define transitions
    // order : 1. [anim -> anim]	2. [anim->state]	3. [state -> anim]		4. [state -> state]
    anim().AddTransition(eAnimLieIdle, eAnimSleep, eAnimLieToSleep, false);
    anim().AddTransition(eAnimSleep, PS_STAND, eAnimSleepStandUp, false);
    anim().AddTransition(PS_SIT, PS_LIE, eAnimSitLieDown, false);
    anim().AddTransition(PS_STAND, PS_SIT, eAnimStandSitDown, false);
    anim().AddTransition(PS_SIT, PS_STAND, eAnimSitStandUp, false);

    // define links from Action to animations
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimLieIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkBkwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimSitIdle);
    anim().LinkAction(ACT_DRAG, eAnimDragCorpse);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimWalkFwd);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimSniff);
}

// ---- net1352: психо-пёс и фантом
void CGenericMonster::load_psydog(LPCSTR section)
{
    // бывший CPsyDog::Load
    if (!m_psydog)
    {
        m_psydog = xr_new<psydog_state>();
        m_psydog->aura = xr_new<CPsyDogAura>(this);
    }
    psydog_state& d = *m_psydog;

    d.aura->load(pSettings->r_string(section, "aura_effector"));

    d.min_phantoms_count = pSettings->read_if_exists<u8>(section, "Min_Phantoms_Count", 1);
    pSettings->read_if_exists(d.max_phantoms_count, section, "Phantoms_Count", "Max_Phantoms_Count", true);

    xr_free(d.phantoms_die_time);
    d.phantoms_die_time = xr_alloc<TTime>(d.max_phantoms_count);

    for (int i = 0; i < d.max_phantoms_count; ++i)
        d.phantoms_die_time[i] = psydog_state::immediate_respawn_flag;

    pSettings->read_if_exists(d.time_phantom_respawn, section, "Time_Phantom_Respawn", "Time_Phantom_Appear", true);
}

u8 CGenericMonster::get_phantoms_count() { return m_psydog ? u8(m_psydog->storage.size()) : u8(0); }
bool CGenericMonster::must_hide() { return m_psydog && get_phantoms_count() < m_psydog->min_phantoms_count; }

const xr_vector<CGenericMonster*>& CGenericMonster::psydog_phantoms() const
{
    static const xr_vector<CGenericMonster*> none;
    return m_psydog ? m_psydog->storage : none;
}

void CGenericMonster::psydog_register_phantom(CGenericMonster* phantom) { m_psydog->storage.push_back(phantom); }

void CGenericMonster::psydog_unregister_phantom(CGenericMonster* phantom)
{
    if (!m_psydog)
        return;
    auto& st = m_psydog->storage;
    const auto it = std::find(st.begin(), st.end(), phantom);
    VERIFY(it != st.end());
    if (it == st.end())
        return;

    const auto idx = std::distance(st.begin(), it);
    st.erase(it);

    if (idx < m_psydog->max_phantoms_count)
        m_psydog->phantoms_die_time[idx] = time();
}

bool CGenericMonster::psydog_spawn_phantom()
{
    u32 node;
    if (!control().path_builder().get_node_in_radius(ai_location().level_vertex_id(), 4, 8, 5, node))
        return false;

    // Alundaio:
    pcstr phantomSection = READ_IF_EXISTS(pSettings, r_string, this->get_section(), "phantom_section", "psy_dog_phantom");
    CSE_Abstract* phantom = Level().spawn_item(phantomSection, ai().level_graph().vertex_position(node), node, 0xffff, true);
    CSE_ALifeMonsterBase* pSE_Monster = smart_cast<CSE_ALifeMonsterBase*>(phantom);
    VERIFY(pSE_Monster);

    pSE_Monster->m_spec_object_id = ID();

    NET_Packet P;
    phantom->Spawn_Write(P, TRUE);
    Level().Send(P, net_flags(TRUE));
    F_entity_Destroy(phantom);

    return true;
}

void CGenericMonster::psydog_delete_all_phantoms()
{
    if (!m_psydog)
        return;
    // destroy_from_parent не трогает storage (фантом убирает себя событием), как и раньше - очищаем после
    auto copy = m_psydog->storage;
    for (CGenericMonster* ph : copy)
        ph->phantom_destroy_from_parent();

    m_psydog->storage.clear();
}

void CGenericMonster::Think()
{
    if (m_kind == kind::phantom)
    {
        phantom_think();
        return;
    }

    inherited::Think();

    if (m_kind != kind::psydog || !m_psydog)
        return;
    if (!g_Alive())
        return;
    psydog_state& d = *m_psydog;

    d.aura->update_schedule();

    // check spawn / destroy phantoms
    if (EnemyMan.get_enemy() && get_phantoms_count() < d.max_phantoms_count)
    {
        for (int i = 0; i < d.max_phantoms_count; ++i)
        {
            if (d.phantoms_die_time[i] != psydog_state::alive_flag &&
                time() > d.phantoms_die_time[i] + d.time_phantom_respawn)
            {
                if (psydog_spawn_phantom())
                    d.phantoms_die_time[i] = psydog_state::alive_flag;
            }
        }
    }
    else
    {
        if (!EnemyMan.get_enemy() && !d.storage.empty())
            psydog_delete_all_phantoms();
    }
}

void CGenericMonster::net_Destroy()
{
    if (m_kind == kind::psydog)
        psydog_delete_all_phantoms();

    if (m_kind == kind::phantom && m_phantom)
    {
        phantom_state& ph = *m_phantom;
        Fvector center;
        Center(center);
        PlayParticles(ph.particles_disappear, center, Fvector().set(0.f, 1.f, 0.f));

        if (ph.parent && !phantom_is_wait_to_destroy())
        {
            ph.parent->psydog_unregister_phantom(this);
            ph.parent = nullptr;
            ph.parent_id = 0xffff;
        }
    }

    inherited::net_Destroy();

    if (m_kind == kind::poltergeist && m_pl)
    {
        m_pl->tele.deactivate();
        m_pl->energy.disable();

        ability()->on_destroy();
    }

    if (m_kind == kind::controller && m_ct)
        FreeFromControl(); // бывший CController::net_Destroy
}

void CGenericMonster::Die(IGameObject* who)
{
    if (m_kind == kind::poltergeist && m_pl && m_pl->m_tele && state_invisible)
    {
        setVisible(true);

        if (PPhysicsShell())
        {
            Fmatrix M;
            M.set(XFORM());
            M.translate_over(m_current_position);
            PPhysicsShell()->SetTransform(M, mh_unspecified);
        }
        else
            Position() = m_current_position;
    }

    inherited::Die(who);

    if (m_kind == kind::poltergeist && m_pl)
    {
        m_pl->tele.deactivate();
        m_pl->energy.disable();

        ability()->on_die();
    }

    if (m_kind == kind::burer && m_bu) // бывший CBurer::Die
    {
        if (com_man().ta_is_active())
            com_man().ta_deactivate();

        m_bu->tele.Deactivate();
    }

    if (m_kind == kind::controller && m_ct) // бывший CController::Die
    {
        FreeFromControl();

        m_psy_hit->on_death();
    }

    if (m_kind == kind::bloodsucker)
        stop_invisible_predator();

    if (m_kind == kind::psydog && m_psydog)
    {
        m_psydog->aura->on_death();
        psydog_delete_all_phantoms();
    }
    if (m_kind == kind::phantom)
        phantom_destroy_me();
}

bool CGenericMonster::phantom_is_wait_to_destroy() const { return m_phantom && m_phantom->parent_id == 0xffff; }

void CGenericMonster::phantom_think()
{
    if (!m_phantom || phantom_is_wait_to_destroy())
        return;
    phantom_state& ph = *m_phantom;

    inherited::Think();

    phantom_try_to_register_to_parent();

    if (ph.parent && ph.parent->Position().distance_to(Position()) > 30)
    {
        phantom_destroy_me();
        return;
    }

    // still have no parent ?
    if (!ph.parent)
    {
        // if there is no parent long period of time - destroy me
        const u32 pmt_time_wait_parent = 10000;
        if (ph.time_spawned + pmt_time_wait_parent > time())
            phantom_destroy_me();
        return;
    }

    if (ph.state != phantom_state::eWaitToAppear)
        return;

    EnemyMan.transfer_enemy(ph.parent);

    if (EnemyMan.get_enemy())
        if (!control().direction().is_face_target(EnemyMan.get_enemy(), PI_DIV_6))
            return;

    Fvector target;
    target.mad(Position(), Direction(), 10.f);

    // нода в прямой видимости?
    control().path_builder().restrictions().add_border(Position(), target);
    u32 node = ai().level_graph().check_position_in_direction(ai_location().level_vertex_id(), Position(), target);
    control().path_builder().restrictions().remove_border();

    if (ai().level_graph().valid_vertex_id(node) && control().path_builder().accessible(node))
    {
        target.y += 1.f;
        com_man().jump(target);
    }

    ph.state = phantom_state::eAttack;

    setVisible(TRUE);
    setEnabled(TRUE);

    CParticlesPlayer::StartParticles(ph.particles_appear, Fvector().set(0.0f, 0.1f, 0.0f), ID());

    if (EnemyMan.get_enemy() != Actor())
        return;

    Actor()->Cameras().AddCamEffector(xr_new<CMonsterEffectorHit>(ph.appear_effector.ce_time,
        ph.appear_effector.ce_amplitude, ph.appear_effector.ce_period_number, ph.appear_effector.ce_power));
    Actor()->Cameras().AddPPEffector(xr_new<CMonsterEffector>(
        ph.appear_effector.ppi, ph.appear_effector.time, ph.appear_effector.time_attack, ph.appear_effector.time_release));
}

void CGenericMonster::phantom_try_to_register_to_parent()
{
    phantom_state& ph = *m_phantom;
    // parent not ready yet
    if (ph.parent)
        return;

    IGameObject* obj = Level().Objects.net_Find(ph.parent_id);
    if (obj)
    {
        CGenericMonster* dog = smart_cast<CGenericMonster*>(obj);
        VERIFY(dog && dog->monster_kind() == kind::psydog);
        if (!dog || dog->monster_kind() != kind::psydog)
            return;

        ph.parent = dog;
        ph.parent->psydog_register_phantom(this);

        movement().restrictions().add_restrictions(ph.parent->movement().restrictions().out_restrictions(),
            ph.parent->movement().restrictions().in_restrictions());

        ph.state = phantom_state::eWaitToAppear;
    }
}

void CGenericMonster::phantom_destroy_me()
{
    if (!m_phantom)
        return;
    phantom_state& ph = *m_phantom;
    VERIFY(!phantom_is_wait_to_destroy());

    if (ph.parent)
    {
        ph.parent->psydog_unregister_phantom(this);
        ph.parent = nullptr;
        ph.parent_id = 0xffff;
    }

    NET_Packet P;
    u_EventGen(P, GE_DESTROY, ID());
    u_EventSend(P);
}

void CGenericMonster::phantom_destroy_from_parent()
{
    if (!m_phantom)
        return;
    m_phantom->parent_id = 0xffff;

    NET_Packet P;
    u_EventGen(P, GE_DESTROY, ID());
    u_EventSend(P);
}

// ---- net1353: вид bloodsucker
namespace detail::bloodsucker
{
// default hit settings
float const default_critical_hit_chance = 0.25f;
//float const default_hit_camera_effector_angle = 0;
//float const default_critical_hit_camera_effector_angle = 3.1415f / 6;

//float const default_camera_effector_move_angular_speed = 1.5f;
u32 const default_visibility_state_change_min_delay = 1000;

float const default_full_visibility_radius = 5;
float const default_partial_visibility_radius = 10;
float const default_runaway_invisible_time = 3000;

char const* const full_visibility_radius_string = "full_visibility_radius";
char const* const partial_visibility_radius_string = "partial_visibility_radius";
char const* const visibility_state_change_min_delay_string = "visibility_state_change_min_delay";
} // namespace detail::bloodsucker

// бывший CAI_Bloodsucker::Load
void CGenericMonster::load_bloodsucker(LPCSTR section)
{
    if (!m_bs)
        m_bs = xr_new<bloodsucker_state>();
    m_alien_control.init_external(this); // бывший конструктор CAI_Bloodsucker
    m_drag_anim_jump = false;
    m_animated = false;
    collision_off = false;
    m_force_visibility_state = unset;
    m_runaway_invisible_time = 0;
    m_critical_hit_chance = ::detail::bloodsucker::default_critical_hit_chance;


    if (pSettings->line_exist(section, "collision_hit_off"))
    {
        collision_hit_off = true;
    }
    else
        collision_hit_off = false;
    if (!pSettings->line_exist(section, "is_friendly"))
        com_man().add_ability(ControlCom::eControlRunAttack);
    com_man().add_ability(ControlCom::eControlRotationJump);
    com_man().add_ability(ControlCom::eControlJump);

    invisible_vel.set(0.1f, 0.1f);

    EnemyMemory.init_external(this, 40000);

    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimStandIdle, eAnimStandDamaged);
    anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnLeft);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRunTurnRight);
    anim().accel_chain_add(eAnimWalkDamaged, eAnimRunDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);

    if (pSettings->line_exist(section, "is_no_fx"))
    {
        anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
        anim().AddAnim(eAnimStandDamaged, "stand_damaged_", -1, &velocity_none, PS_STAND);
        anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
        anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);
        anim().AddAnim(eAnimSleep, "lie_sleep_", -1, &velocity_none, PS_LIE);
        anim().AddAnim(eAnimSleepStanding, "stand_sleep_", -1, &velocity_none, PS_STAND, false);
        anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
        anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND);
        anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND);
        anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND);

        anim().AddAnim(eAnimRunTurnLeft, "stand_run_turn_left_", -1, &velocity_run, PS_STAND);
        anim().AddAnim(eAnimRunTurnRight, "stand_run_turn_right_", -1, &velocity_run, PS_STAND);
        anim().AddAnim(eAnimScared, "stand_scared_", -1, &velocity_none, PS_STAND);

        anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
        anim().AddAnim(eAnimEat, "sit_eat_", -1, &velocity_none, PS_SIT);

        anim().AddAnim(eAnimDie, "stand_idle_", -1, &velocity_none, PS_STAND);

        anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
        anim().AddAnim(eAnimAttackRun, "stand_attack_run_", -1, &velocity_run, PS_STAND);

        anim().AddAnim(eAnimLookAround, "stand_look_around_", -1, &velocity_none, PS_STAND);
        anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT);
        anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT);
        anim().AddAnim(eAnimSitToSleep, "sit_sleep_down_", -1, &velocity_none, PS_SIT);
        anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND);

        anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND);

        anim().AddAnim(eAnimThreaten, "stand_threaten_", -1, &velocity_none, PS_STAND);
        anim().AddAnim(eAnimMiscAction_00, "stand_to_aggressive_", -1, &velocity_none, PS_STAND);
    }
    else
    {
        const SAnimItem::Effects fxs{ "fx_run_f", "fx_stand_b", "fx_stand_l", "fx_stand_r" };

        anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
        anim().AddAnim(eAnimStandDamaged, "stand_damaged_", -1, &velocity_none, PS_STAND, fxs);
        anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
        anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);
        anim().AddAnim(eAnimSleep, "lie_sleep_", -1, &velocity_none, PS_LIE, fxs);
        anim().AddAnim(eAnimSleepStanding, "stand_sleep_", -1, &velocity_none, PS_STAND, fxs, false);
        anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
        anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND, fxs);
        anim().AddAnim(eAnimRun, "stand_run_", -1, &velocity_run, PS_STAND, fxs);
        anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND, fxs);

        anim().AddAnim(eAnimRunTurnLeft, "stand_run_turn_left_", -1, &velocity_run, PS_STAND, fxs);
        anim().AddAnim(eAnimRunTurnRight, "stand_run_turn_right_", -1, &velocity_run, PS_STAND, fxs);
        anim().AddAnim(eAnimScared, "stand_scared_", -1, &velocity_none, PS_STAND, fxs);

        anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND, fxs);
        anim().AddAnim(eAnimEat, "sit_eat_", -1, &velocity_none, PS_SIT, fxs);

        anim().AddAnim(eAnimDie, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);

        anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND, fxs);
        anim().AddAnim(eAnimAttackRun, "stand_attack_run_", -1, &velocity_run, PS_STAND, fxs);

        anim().AddAnim(eAnimLookAround, "stand_look_around_", -1, &velocity_none, PS_STAND, fxs);
        anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT, fxs);
        anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT, fxs);
        anim().AddAnim(eAnimSitToSleep, "sit_sleep_down_", -1, &velocity_none, PS_SIT, fxs);
        anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND, fxs);

        anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND, fxs);

        anim().AddAnim(eAnimThreaten, "stand_threaten_", -1, &velocity_none, PS_STAND, fxs);
        anim().AddAnim(eAnimMiscAction_00, "stand_to_aggressive_", -1, &velocity_none, PS_STAND, fxs);
    }

    // define transitions
    //	anim().AddTransition(PS_STAND,			eAnimThreaten,	eAnimMiscAction_00,	false);
    anim().AddTransition(eAnimStandSitDown, eAnimSleep, eAnimSitToSleep, false);
    anim().AddTransition(PS_STAND, eAnimSleep, eAnimStandSitDown, true);
    anim().AddTransition(PS_STAND, PS_SIT, eAnimStandSitDown, false);
    anim().AddTransition(PS_STAND, PS_LIE, eAnimStandSitDown, false);
    anim().AddTransition(PS_SIT, PS_STAND, eAnimSitStandUp, false);
    anim().AddTransition(PS_LIE, PS_STAND, eAnimSitStandUp, false);

    // define links from Action to animations
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    // anim().LinkAction(ACT_CAPTURE_PREPARE,	eAnimCapturePrepare);
    anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkBkwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimSitIdle);
    // anim().LinkAction(ACT_DRAG,			eAnimWalkBkwd);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);

    m_hits_before_vampire = 0;


    // load other misc stuff
    invisible_vel.set(pSettings->r_float(section, "Velocity_Invisible_Linear"),
        pSettings->r_float(section, "Velocity_Invisible_Angular"));
    movement().detail().add_velocity(MonsterMovement::eVelocityParameterInvisible,
        CDetailPathManager::STravelParams(invisible_vel.linear, invisible_vel.angular));

    load_vampire_pp_effector(pSettings->r_string(section, "vampire_effector"));
    m_vampire_min_delay = pSettings->r_u32(section, "Vampire_Delay");

    m_visual_predator = pSettings->r_string(section, "Predator_Visual");

    m_vampire_want_speed = pSettings->r_float(section, "Vampire_Want_Speed");
    m_vampire_wound = pSettings->r_float(section, "Vampire_Wound");
    m_vampire_gain_health = pSettings->read_if_exists<float>(section, "Vampire_GainHealth", 0.5f);
    m_vampire_distance = pSettings->read_if_exists<float>(section, "Vampire_Distance", 1.0f);
    m_sufficient_hits_before_vampire = pSettings->read_if_exists<u32>(section, "Vampire_Sufficient_Hits", 5);
    m_sufficient_hits_before_vampire_random = -1 + (rand() % 3);

    invisible_particle_name = pSettings->r_string(section, "Particle_Invisible");

    using namespace ::detail::bloodsucker;

    READ_IF_EXISTS(pSettings, r_float, section, "separate_factor", 0.f);

    m_critical_hit_chance = pSettings->read_if_exists<float>(section, "critical_hit_chance",
        default_critical_hit_chance);

    m_visibility_state_change_min_delay = READ_IF_EXISTS(
        pSettings, r_u32, section, "visibility_state_change_min_delay", default_visibility_state_change_min_delay);

    m_full_visibility_radius =
        READ_IF_EXISTS(pSettings, r_float, section, full_visibility_radius_string, default_full_visibility_radius);
    m_partial_visibility_radius = READ_IF_EXISTS(
        pSettings, r_float, section, partial_visibility_radius_string, default_partial_visibility_radius);
    m_visibility_state = unset;
    m_visibility_state_last_changed_time = 0;
}

void CGenericMonster::BloodsuckerBoneCallback(CBoneInstance* B)
{
    CGenericMonster* this_class = static_cast<CGenericMonster*>(B->callback_param());
    this_class->m_bs->Bones.Update(B, Device.dwTimeGlobal);
}

void CGenericMonster::bloodsucker_assign_bones()
{
    // Установка callback на кости
    bloodsucker_state& b = *m_bs;
    b.bone_spine = &smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(
        smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_spine"));
    b.bone_head = &smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(
        smart_cast<IKinematics*>(Visual())->LL_BoneID("bip01_head"));
    if (!PPhysicsShell()) //нельзя ставить колбеки, если создан физ шел - у него стоят свои колбеки!!!
    {
        b.bone_spine->set_callback(bctCustom, BloodsuckerBoneCallback, this);
        b.bone_head->set_callback(bctCustom, BloodsuckerBoneCallback, this);
    }

    // Bones settings
    b.Bones.Reset();
    b.Bones.AddBone(b.bone_spine, AXIS_X);
    b.Bones.AddBone(b.bone_spine, AXIS_Y);
    b.Bones.AddBone(b.bone_head, AXIS_X);
    b.Bones.AddBone(b.bone_head, AXIS_Y);
}

void CGenericMonster::HitEntity(
    const CEntity* pEntity, float fDamage, float impulse, Fvector& dir, ALife::EHitType hit_type, bool draw_hit_marks)
{
    if (m_kind == kind::controller && m_ct && pEntity == Actor() && !GodMode()) // бывший CController::HitEntity
    {
        Actor()->conditions().PowerHit(m_ct->m_stamina_hit, false);
        if (Actor()->conditions().GetPower() < m_ct->m_stamina_hit)
        {
            if (!Actor()->inventory().Action((u16)kDROP, CMD_STOP))
                Actor()->g_PerformDrop();
        }
    }

    if (m_kind == kind::bloodsucker)
    {
        bool is_critical = rand() / (float)RAND_MAX <= m_critical_hit_chance;

        if (is_critical)
            impulse *= 10.f;
    }

    inherited::HitEntity(pEntity, fDamage, impulse, dir, hit_type, draw_hit_marks);
}

void CGenericMonster::renderable_Render(u32 context_id, IRenderable* root)
{
    if (m_kind == kind::bloodsucker && m_visibility_state == no_visibility)
        return;
    if (m_kind == kind::poltergeist)
        Visual()->getVisData().hom_frame = Device.dwFrame;
    inherited::renderable_Render(context_id, root);
}







void CGenericMonster::load_vampire_pp_effector(LPCSTR section)
{
    pp_vampire_effector.duality.h = pSettings->r_float(section, "duality_h");
    pp_vampire_effector.duality.v = pSettings->r_float(section, "duality_v");
    pp_vampire_effector.gray = pSettings->r_float(section, "gray");
    pp_vampire_effector.blur = pSettings->r_float(section, "blur");
    pp_vampire_effector.noise.intensity = pSettings->r_float(section, "noise_intensity");
    pp_vampire_effector.noise.grain = pSettings->r_float(section, "noise_grain");
    pp_vampire_effector.noise.fps = pSettings->r_float(section, "noise_fps");
    VERIFY(!fis_zero(pp_vampire_effector.noise.fps));

    sscanf(pSettings->r_string(section, "color_base"), "%f,%f,%f", &pp_vampire_effector.color_base.r,
        &pp_vampire_effector.color_base.g, &pp_vampire_effector.color_base.b);
    sscanf(pSettings->r_string(section, "color_gray"), "%f,%f,%f", &pp_vampire_effector.color_gray.r,
        &pp_vampire_effector.color_gray.g, &pp_vampire_effector.color_gray.b);
    sscanf(pSettings->r_string(section, "color_add"), "%f,%f,%f", &pp_vampire_effector.color_add.r,
        &pp_vampire_effector.color_add.g, &pp_vampire_effector.color_add.b);
}



//#define MAX_BONE_ANGLE PI_DIV_4


void CGenericMonster::ActivateVampireEffector()
{
    Actor()->Cameras().AddCamEffector(
        xr_new<CVampireCameraEffector>(6.0f, get_head_position(this), get_head_position(Actor())));
    Actor()->Cameras().AddPPEffector(xr_new<CVampirePPEffector>(pp_vampire_effector, 6.0f));
}

bool CGenericMonster::WantVampire() { return !!fsimilar(m_vampire_want_value, 1.f); }
void CGenericMonster::SatisfyVampire()
{
    m_vampire_want_value = 0.f;

    float health = conditions().GetHealth();
    health += m_vampire_gain_health;

    health = std::min(health, conditions().GetMaxHealth());
    conditions().SetHealth(health);
}



float CGenericMonster::get_full_visibility_radius()
{
    using namespace ::detail::bloodsucker;
    return override_if_debug(full_visibility_radius_string, m_full_visibility_radius);
}

float CGenericMonster::get_partial_visibility_radius()
{
    using namespace ::detail::bloodsucker;
    return override_if_debug(partial_visibility_radius_string, m_partial_visibility_radius);
}

TTime CGenericMonster::get_visibility_state_change_min_delay()
{
    using namespace ::detail::bloodsucker;
    return override_if_debug(visibility_state_change_min_delay_string, m_visibility_state_change_min_delay);
}

CGenericMonster::visibility_t CGenericMonster::get_visibility_state() const
{
    return m_force_visibility_state != unset ? m_force_visibility_state : m_visibility_state;
}

void CGenericMonster::set_visibility_state(visibility_t new_state)
{
    if (m_force_visibility_state != unset)
    {
        new_state = m_force_visibility_state;
    }

    if (new_state == unset)
    {
        return;
    }

    if (m_visibility_state == new_state)
    {
        return;
    }

    if (Device.dwTimeGlobal < m_visibility_state_last_changed_time + get_visibility_state_change_min_delay())
    {
        return;
    }

    m_visibility_state_last_changed_time = Device.dwTimeGlobal;

    m_visibility_state = new_state;

    if (m_visibility_state == full_visibility)
    {
        stop_invisible_predator();
    }
    else if (m_visibility_state == partial_visibility)
    {
        start_invisible_predator();
    }
    else
    {
        sound().play(CGenericMonster::eChangeVisibility);
    }
}

void CGenericMonster::force_visibility_state(int state)
{
    m_force_visibility_state = (visibility_t)state;
    set_visibility_state((visibility_t)state);
}

void CGenericMonster::update_invisibility()
{
    using namespace ::detail::bloodsucker;

    if (!g_Alive())
    {
        set_visibility_state(full_visibility);
    }
    else if (Device.dwTimeGlobal < m_runaway_invisible_time + default_runaway_invisible_time / 6)
    {
        set_visibility_state(partial_visibility);
    }
    else if (Device.dwTimeGlobal < m_runaway_invisible_time + default_runaway_invisible_time)
    {
        set_visibility_state(no_visibility);
    }
    else if (CEntityAlive const* const enemy = EnemyMan.get_enemy())
    {
        float const dist2enemy = enemy->Position().distance_to(Position());

        if (dist2enemy <= get_full_visibility_radius())
        {
            set_visibility_state(full_visibility);
        }
        else if (dist2enemy <= get_partial_visibility_radius())
        {
            set_visibility_state(partial_visibility);
        }
        else
        {
            set_visibility_state(no_visibility);
        }
    }
    else
    {
        set_visibility_state(full_visibility);
    }
}






void CGenericMonster::set_alien_control(bool val) { val ? m_alien_control.activate() : m_alien_control.deactivate(); }
void CGenericMonster::set_vis()
{
    m_vis_state = 1;
    predator_stop();
}

void CGenericMonster::set_invis()
{
    m_vis_state = -1;
    predator_start();
}


void CGenericMonster::set_drag_jump(CEntityAlive* e, LPCSTR s, const Fvector& position, float factor)
{
    j_position = position;
    j_factor = factor;
    m_cob = e;
    m_str_cel = s;
    m_drag_anim_jump = true;
    m_animated = true;
}
void CGenericMonster::start_drag()
{
    if (m_animated)
    {
        com_man().script_capture(ControlCom::eControlAnimation);
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(
            "boloto_attack_link_bone", TRUE, animation_end_jump, this);
        m_animated = false;
    }
}

void CGenericMonster::animation_end_jump(CBlend* B)
{
    ((CGenericMonster*)B->CallbackParam)->set_invis();
    ((CGenericMonster*)B->CallbackParam)
        ->jump(((CGenericMonster*)B->CallbackParam)->j_position, ((CGenericMonster*)B->CallbackParam)->j_factor);
}

void CGenericMonster::predator_start()
{
    // if m_predator==false  is_invisible
    if (m_vis_state != 0)
    {
        if (m_vis_state == 1)
        {
            return;
        }
        m_predator = false;
    }
    if (m_predator)
        return;

    cNameVisual_set(m_visual_predator);
    CDamageManager::reload(cNameSect().c_str(), "damage", pSettings);

    control().animation().restart();

    CParticlesPlayer::StartParticles(invisible_particle_name, Fvector().set(0.0f, 0.1f, 0.0f), ID());
    sound().play(CGenericMonster::eChangeVisibility);

    m_predator = true;
    // state_invisible				= false;
}

void CGenericMonster::predator_stop()
{
    if (m_vis_state != 0)
    {
        if (m_vis_state == -1)
        {
            return;
        }

        m_predator = true;
    }
    // if m_predator==true  is_visible
    if (!m_predator)
    {
        return;
    }

    cNameVisual_set(m_visual_default.c_str());
    character_physics_support()->in_ChangeVisual();

    CDamageManager::reload(cNameSect().c_str(), "damage", pSettings);

    control().animation().restart();

    CParticlesPlayer::StartParticles(invisible_particle_name, Fvector().set(0.0f, 0.1f, 0.0f), ID());
    sound().play(CGenericMonster::eChangeVisibility);
    m_predator = false;
}

void CGenericMonster::predator_freeze() { control().animation().freeze(); }
void CGenericMonster::predator_unfreeze() { control().animation().unfreeze(); }
void CGenericMonster::move_actor_cam(float angle)
{
    if (Actor()->cam_Active())
    {
        Actor()->cam_Active()->Move(Random.randI(2) ? kRIGHT : kLEFT, angle);
        Actor()->cam_Active()->Move(Random.randI(2) ? kUP : kDOWN, angle);
    }
}



void CGenericMonster::start_invisible_predator()
{
    state_invisible = true;
    predator_start();
}
void CGenericMonster::stop_invisible_predator()
{
    state_invisible = false;
    predator_stop();
}

void CGenericMonster::manual_activate()
{
    state_invisible = true;
    setVisible(FALSE);
}

void CGenericMonster::manual_deactivate()
{
    state_invisible = false;
    setVisible(TRUE);
}


bool CGenericMonster::done_enough_hits_before_vampire()
{
    return (int)m_hits_before_vampire >=
        (int)m_sufficient_hits_before_vampire + m_sufficient_hits_before_vampire_random;
}

void CGenericMonster::on_attack_on_run_hit() { ++m_hits_before_vampire; }
void CGenericMonster::force_stand_sleep_animation(u32 index)
{
    anim().set_override_animation(eAnimSleepStanding, index);
}

void CGenericMonster::release_stand_sleep_animation() { anim().clear_override_animation(); }

// ---- net1354: вид poltergeist
void SetActorVisibility(u16 who, float value);

CTelekinesis& CGenericMonster::polter_tele() { return m_pl->tele; }

CPolterSpecialAbility* CGenericMonster::ability() { return m_pl->m_flame ? m_pl->m_flame : m_pl->m_tele; }

void CGenericMonster::set_actor_ignore(bool actor_ignore)
{
    if (m_pl)
        m_pl->m_actor_ignore = actor_ignore;
}

bool CGenericMonster::get_actor_ignore() const { return m_pl && m_pl->m_actor_ignore; }

float CGenericMonster::get_fly_around_distance() const { return m_pl->m_fly_around_distance; }

float CGenericMonster::get_fly_around_change_direction_time() const { return m_pl->m_fly_around_change_direction_time; }

float CGenericMonster::get_current_detection_level() const { return m_pl->m_current_detection_level; }

void CGenericMonster::EnableHide()
{
    if (m_pl)
        m_pl->m_disable_hide = false;
}

void CGenericMonster::DisableHide()
{
    if (m_pl)
        m_pl->m_disable_hide = true;
}

void CGenericMonster::net_Relcase(IGameObject* O)
{
    inherited::net_Relcase(O);
    if (m_pl)
        m_pl->tele.remove_links(O);

    if (m_kind == kind::burer && m_bu)
    {
        m_bu->tele.remove_links(O); // бывший CBurer::net_Relcase
        if (m_gravi_object.enemy == O)
            m_gravi_object.deactivate();
    }
}

CMovementManager* CGenericMonster::create_movement_manager()
{
    // менеджер создаётся до Load (вида ещё нет): общий для всех видов, поведение полтергейста - только у вида poltergeist
    m_movement_manager = xr_new<CPoltergeisMovementManager>(this);

    control().add(m_movement_manager, ControlCom::eControlPath);
    control().install_path_manager(m_movement_manager);
    control().set_base_controller(m_path_base, ControlCom::eControlPath);

    return (m_movement_manager);
}

// бывший CPoltergeist::Load
void CGenericMonster::load_poltergeist(LPCSTR section)
{
    if (!m_pl)
        m_pl = xr_new<polter_state>(this);
    invisible_vel.set(0.1f, 0.1f);
    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);

    invisible_vel.set(pSettings->r_float(section, "Velocity_Invisible_Linear"),
        pSettings->r_float(section, "Velocity_Invisible_Angular"));
    movement().detail().add_velocity(MonsterMovement::eVelocityParameterInvisible,
        CDetailPathManager::STravelParams(invisible_vel.linear, invisible_vel.angular));

    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    // SVelocityParam &velocity_steal		= move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    // SVelocityParam &velocity_drag		= move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    const SAnimItem::Effects fxs{ "fx_stand_f", "fx_stand_b", "fx_stand_l", "fx_stand_r" };

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().AddAnim(eAnimRun, "stand_run_fwd_", -1, &velocity_run, PS_STAND, fxs);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimDie, "stand_idle_", 0, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimMiscAction_00, "fall_down_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimMiscAction_01, "fly_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimEat, "stand_eat_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimLookAround, "stand_look_around_", -1, &velocity_none, PS_STAND, fxs);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_dmg_", -1, &velocity_walk_dmg, PS_STAND, fxs);
    anim().AddAnim(eAnimRunDamaged, "stand_walk_dmg_", -1, &velocity_run_dmg, PS_STAND, fxs);

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimStandIdle);
    anim().LinkAction(ACT_REST, eAnimStandIdle);
    anim().LinkAction(ACT_DRAG, eAnimStandIdle);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimWalkFwd);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);

#ifdef DEBUG
    anim().accel_chain_test();
#endif

    // READ_IF_EXISTS(pSettings,r_u32,section,"PsyAura_Fake_Delay", 8000);
    // READ_IF_EXISTS(pSettings,r_float,section,"PsyAura_Fake_MaxAddDist", 90.f);

    m_pl->m_height_change_velocity = READ_IF_EXISTS(pSettings, r_float, section, "Height_Change_Velocity", 0.5f);
    m_pl->m_height_change_min_time = READ_IF_EXISTS(pSettings, r_u32, section, "Height_Change_Min_Time", 3000);
    m_pl->m_height_change_max_time = READ_IF_EXISTS(pSettings, r_u32, section, "Height_Change_Max_Time", 10000);
    m_pl->m_height_min = READ_IF_EXISTS(pSettings, r_float, section, "Height_Min", 0.4f);
    m_pl->m_height_max = READ_IF_EXISTS(pSettings, r_float, section, "Height_Max", 2.f);

    m_pl->m_fly_around_level = READ_IF_EXISTS(pSettings, r_float, section, "detection_fly_around_level", 5.f);
    m_pl->m_fly_around_distance = READ_IF_EXISTS(pSettings, r_float, section, "detection_fly_around_distance", 15.f);

    m_pl->m_fly_around_change_direction_time =
        READ_IF_EXISTS(pSettings, r_float, section, "detection_fly_around_change_direction_time", 7);

    LPCSTR polter_type = pSettings->r_string(section, "type");

    if (xr_strcmp(polter_type, "flamer") == 0)
    {
        m_pl->m_flame = xr_new<CPolterFlame>(this);
        m_pl->m_flame->load(section);
    }
    else
    {
        m_pl->m_tele = xr_new<CPolterTele>(this);
        m_pl->m_tele->load(section);
    }

    m_pl->m_detection_pp_effector_name = READ_IF_EXISTS(pSettings, r_string, section, "detection_pp_effector_name", "");
    m_pl->m_detection_near_range_factor = READ_IF_EXISTS(pSettings, r_float, section, "detection_near_range_factor", 2.f);
    m_pl->m_detection_far_range_factor = READ_IF_EXISTS(pSettings, r_float, section, "detection_far_range_factor", 1.f);
    m_pl->m_detection_speed_factor = READ_IF_EXISTS(pSettings, r_float, section, "detection_speed_factor", 1.f);
    m_pl->m_detection_loose_speed = READ_IF_EXISTS(pSettings, r_float, section, "detection_loose_speed", 5.f);
    m_pl->m_detection_far_range = READ_IF_EXISTS(pSettings, r_float, section, "detection_far_range", 20.f);
    m_pl->m_detection_success_level = READ_IF_EXISTS(pSettings, r_float, section, "detection_success_level", 4.f);
    m_pl->m_detection_max_level = READ_IF_EXISTS(pSettings, r_float, section, "detection_max_level", 100.f);

    m_pl->m_current_detection_level = 0;
    m_pl->m_last_detection_time = 0;
    m_pl->m_detection_pp_type_index = 0;
}

float CGenericMonster::get_post_process_factor() const
{
    float factor = m_pl->m_current_detection_level / m_pl->m_detection_success_level;
    clamp(factor, 0.f, 1.f);
    return factor;
}

bool CGenericMonster::polter_check_work_condition() const { return g_Alive() && Actor() && Actor()->g_Alive(); }
void CGenericMonster::polter_remove_pp_effector()
{
    if (!m_pl)
        return;
    if (m_pl->m_detection_pp_type_index != 0 && Actor())
    {
        RemoveEffector(Actor(), m_pl->m_detection_pp_type_index);
        m_pl->m_detection_pp_type_index = 0;
    }
}


void CGenericMonster::polter_update_detection()
{
    if (!polter_check_work_condition())
    {
        polter_remove_pp_effector();
        return;
    }

    //-------------------------------------------------------------------
    // calculate detection level and turn on/off post processing effect
    //-------------------------------------------------------------------
    Fvector const actor_pos = Actor()->Position();
    float const dist2actor = actor_pos.distance_to(Position());

    float const time_passed_sec = float(Device.dwTimeGlobal - m_pl->m_last_detection_time) / 1000.f;
    m_pl->m_last_detection_time = Device.dwTimeGlobal;

    if (!get_actor_ignore() && time_passed_sec > 0.f && time_passed_sec < 2.f && dist2actor < get_detection_far_range())
    {
        float const relative_range = dist2actor / get_detection_far_range();
        float const range_factor = relative_range * get_detection_far_range_factor() +
            (1.f - relative_range) * get_detection_near_range_factor();

        float const speed_factor = get_detection_speed_factor();
        float const raw_speed = m_pl->m_last_actor_pos.distance_to(actor_pos) / time_passed_sec;

        float const speed = powf(1.f + raw_speed, speed_factor) - 1.f;

        float const actor_psy_immunity = Actor()->conditions().GetHitImmunity(ALife::eHitTypeTelepatic);
        m_pl->m_current_detection_level += time_passed_sec * 0.03f * actor_psy_immunity * range_factor * speed;
    }

    m_pl->m_current_detection_level -= time_passed_sec * get_detection_loose_speed();
    m_pl->m_current_detection_level = (m_pl->m_current_detection_level < 0) ? 0.f : m_pl->m_current_detection_level;

    if (m_pl->m_current_detection_level > m_pl->m_detection_max_level)
        m_pl->m_current_detection_level = m_pl->m_detection_max_level;

    if (time_passed_sec != 0.f)
        m_pl->m_last_actor_pos = actor_pos;

    SetActorVisibility(ID(), get_post_process_factor());

    if (m_pl->m_current_detection_level > 0.01f && m_pl->m_detection_pp_effector_name && m_pl->m_detection_pp_effector_name[0])
    {
        if (!m_pl->m_detection_pp_type_index)
        {
            for (m_pl->m_detection_pp_type_index = (u32)effPoltergeistTeleDetectStartEffect;
                 Actor()->Cameras().GetPPEffector((EEffectorPPType)m_pl->m_detection_pp_type_index);
                 ++m_pl->m_detection_pp_type_index)
            {
                ;
            }

            AddEffector(Actor(), m_pl->m_detection_pp_type_index, m_pl->m_detection_pp_effector_name,
                GET_KOEFF_FUNC(this, &CGenericMonster::get_post_process_factor));
        }
    }
    else if (m_pl->m_detection_pp_type_index != 0)
    {
        RemoveEffector(Actor(), m_pl->m_detection_pp_type_index);
        m_pl->m_detection_pp_type_index = 0;
    }
}

bool CGenericMonster::detected_enemy() { return m_pl && get_current_detection_level() > m_pl->m_fly_around_level; }

void CGenericMonster::polter_hide()
{
    if (state_invisible)
        return;

    state_invisible = true;
    setVisible(false);

    m_current_position = Position();
    character_physics_support()->movement()->DestroyCharacter();

    ability()->on_hide();
}

void CGenericMonster::polter_show()
{
    if (!state_invisible)
        return;

    state_invisible = false;

    setVisible(TRUE);

    com_man().seq_run(anim().get_motion_id(eAnimMiscAction_00));

    Position() = m_current_position;
    character_physics_support()->movement()->SetPosition(Position());
    character_physics_support()->movement()->CreateCharacter();

    ability()->on_show();
}

void CGenericMonster::net_remote_hidden(bool hidden)
{
    if (m_kind != kind::poltergeist || !m_pl)
    {
        inherited::net_remote_hidden(hidden);
        return;
    }
    if (!g_Alive())
    {
        setVisible(TRUE);
        return;
    }
    if (hidden)
        m_current_position = Position(); // куда встанет тело при смерти (Die)
    if (hidden == state_invisible)
        return;
    state_invisible = hidden;
    setVisible(!hidden);
    if (hidden)
    {
        character_physics_support()->movement()->DestroyCharacter();
        ability()->on_hide();
    }
    else
    {
        character_physics_support()->movement()->SetPosition(Position());
        character_physics_support()->movement()->CreateCharacter();
        ability()->on_show();
    }
}

void CGenericMonster::ForceFinalAnimation()
{
    if (m_kind == kind::poltergeist && state_invisible)
        anim().SetCurAnim(eAnimMiscAction_01);
}

void CGenericMonster::polter_update_height()
{
    if (!state_invisible)
        return;

    u32 cur_time = Device.dwTimeGlobal;

    if (time_height_updated < cur_time)
    {
        time_height_updated = cur_time + Random.randI(m_pl->m_height_change_min_time, m_pl->m_height_change_max_time);
        target_height = Random.randF(m_pl->m_height_min, m_pl->m_height_max);
    }
}

void CGenericMonster::polter_on_activate()
{
    if (m_pl->m_disable_hide)
        return;

    polter_hide();

    m_height = 0.3f;
    time_height_updated = 0;
}

void CGenericMonster::polter_on_deactivate()
{
    if (m_pl->m_disable_hide)
        return;

    polter_show();
}

float CGenericMonster::get_detection_near_range_factor()
{
    return override_if_debug("detection_near_range_factor", m_pl->m_detection_near_range_factor);
}

float CGenericMonster::get_detection_far_range_factor()
{
    return override_if_debug("detection_far_range_factor", m_pl->m_detection_far_range_factor);
}

float CGenericMonster::get_detection_speed_factor()
{
    return override_if_debug("detection_speed_factor", m_pl->m_detection_speed_factor);
}

float CGenericMonster::get_detection_loose_speed()
{
    return override_if_debug("detection_loose_speed", m_pl->m_detection_loose_speed);
}

float CGenericMonster::get_detection_far_range()
{
    return override_if_debug("detection_far_range", m_pl->m_detection_far_range);
}

float CGenericMonster::get_detection_success_level()
{
    return override_if_debug("detection_success_level", m_pl->m_detection_success_level);
}


// ---- net1355: вид burer
CTelekinesis& CGenericMonster::burer_tele() { return m_bu->tele; }

void CGenericMonster::PostLoad(LPCSTR section)
{
    inherited::PostLoad(section);
    if (m_kind == kind::burer)
        m_anti_aim->set_callback(anti_aim_ability::hit_callback(this, &CGenericMonster::StaminaHit));
}

// бывший CBurer::Load
void CGenericMonster::load_burer(LPCSTR section)
{
    if (!m_bu)
    {
        m_bu = xr_new<burer_state>();
        m_bu->fast_gravi = xr_new<CBurerFastGravi>();
        control().add(m_bu->fast_gravi, ControlCom::eComCustom1);
    }

    anim().accel_load(section);
    anim().accel_chain_add(eAnimWalkFwd, eAnimRun);

    particle_gravi_wave = pSettings->r_string(section, "Particle_Gravi_Wave");
    particle_gravi_prepare = pSettings->r_string(section, "Particle_Gravi_Prepare");
    particle_tele_object = pSettings->r_string(section, "Particle_Tele_Object");

    sound_gravi_wave.create(pSettings->r_string(section, "sound_gravi_wave"), st_Effect, SOUND_TYPE_WORLD);
    sound_tele_hold.create(pSettings->r_string(section, "sound_tele_hold"), st_Effect, SOUND_TYPE_WORLD);
    sound_tele_throw.create(pSettings->r_string(section, "sound_tele_throw"), st_Effect, SOUND_TYPE_WORLD);

    m_gravi.speed = pSettings->r_float(section, "Gravi_Speed");
    m_gravi.step = pSettings->r_float(section, "Gravi_Step");
    m_gravi.time_to_hold = pSettings->r_u32(section, "Gravi_Time_To_Hold");
    m_gravi.radius = pSettings->r_float(section, "Gravi_Radius");
    m_gravi.impulse_to_objects = pSettings->r_float(section, "Gravi_Impulse_To_Objects");
    m_gravi.impulse_to_enemy = pSettings->r_float(section, "Gravi_Impulse_To_Enemy");
    m_gravi.hit_power = pSettings->r_float(section, "Gravi_Hit_Power");

    m_gravi.min_dist = pSettings->read_if_exists<float>(section, "Gravi_MinDist", 1.0f);
    m_gravi.max_dist = pSettings->read_if_exists<float>(section, "Gravi_MaxDist", m_gravi.radius * 3.0f);

    const u32 default_cooldown = u32(std::round(m_gravi.impulse_to_enemy / m_gravi.hit_power * 5.0f));
    m_gravi.cooldown = pSettings->read_if_exists<u32>(section, "Gravi_Cooldown", default_cooldown);

    m_weight_to_stamina_hit = READ_IF_EXISTS(pSettings, r_float, section, "weight_to_stamina_hit", 0.02f);
    m_weapon_drop_stamina_k = READ_IF_EXISTS(pSettings, r_float, section, "weapon_drop_stamina_k", 3.f);

    m_runaway_distance = READ_IF_EXISTS(pSettings, r_float, section, "runaway_distance", 6.f);
    m_normal_distance = READ_IF_EXISTS(pSettings, r_float, section, "normal_distance", 12.f);
    m_max_runaway_time = READ_IF_EXISTS(pSettings, r_u32, section, "max_runaway_time", 5000);

    m_weapon_drop_velocity = READ_IF_EXISTS(pSettings, r_float, section, "weapon_drop_velocity", 8);

    m_shield_cooldown = READ_IF_EXISTS(pSettings, r_u32, section, "shield_cooldown", 4000);
    m_shield_time = READ_IF_EXISTS(pSettings, r_u32, section, "shield_time", 3000);
    m_shield_keep_particle = READ_IF_EXISTS(pSettings, r_string, section, "shield_keep_particle", 0);
    m_shield_keep_particle_period = READ_IF_EXISTS(pSettings, r_u32, section, "shield_keep_particle_period", 1000);

    m_tele_max_handled_objects = pSettings->r_u32(section, "Tele_Max_Handled_Objects");
    m_tele_max_time = READ_IF_EXISTS(pSettings, r_u32, section, "Tele_Max_Time", 10000);
    m_tele_time_to_hold = pSettings->r_u32(section, "Tele_Time_To_Hold");
    m_tele_object_min_mass = pSettings->r_float(section, "Tele_Object_Min_Mass");
    m_tele_object_max_mass = pSettings->r_float(section, "Tele_Object_Max_Mass");
    m_tele_find_radius = pSettings->r_float(section, "Tele_Find_Radius");
    m_tele_min_distance = READ_IF_EXISTS(pSettings, r_float, section, "tele_min_distance", 8);
    m_tele_max_distance = READ_IF_EXISTS(pSettings, r_float, section, "tele_max_distance", 30);
    m_tele_raise_speed = READ_IF_EXISTS(pSettings, r_float, section, "tele_raise_speed", 5.f);
    m_tele_fly_velocity = READ_IF_EXISTS(pSettings, r_float, section, "tele_fly_velocity", 30.f);
    m_tele_object_height = READ_IF_EXISTS(pSettings, r_float, section, "tele_object_height", 2.f);

    particle_fire_shield = pSettings->r_string(section, "Particle_Shield");

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    SVelocityParam& velocity_run  = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);

    SVelocityParam& velocity_walk_dmg = move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    SVelocityParam& velocity_run_dmg  = move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal    = move().get_velocity(MonsterMovement::eVelocityParameterSteal);

    const SAnimItem::Effects fxs{ "fx_stand_f", "fx_stand_b", "fx_stand_l", "fx_stand_r" };

    // Stand idle + damaged + turn + look around
    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);

    if (anim().AddAnim(eAnimStandDamaged, "stand_idle_dmg_", -1, &velocity_none, PS_STAND, fxs, false))
        anim().AddReplacedAnim(&m_bDamaged, eAnimStandIdle, eAnimStandDamaged);

    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND, fxs);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND, fxs);

    if (anim().AddAnim(eAnimLookAround, "stand_idle_look_around", -1, &velocity_none, PS_STAND, fxs, false))
        anim().LinkAction(ACT_LOOK_AROUND, eAnimLookAround);

    // Stand walk + damaged
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND, fxs);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_DRAG, eAnimWalkFwd);

    if (anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_dmg_", -1, &velocity_walk_dmg, PS_STAND, fxs, false))
        anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    // Stand run + damaged + rurn
    anim().AddAnim(eAnimRun, "stand_run_fwd_", -1, &velocity_run, PS_STAND, fxs);
    anim().LinkAction(ACT_RUN, eAnimRun);

    if (anim().AddAnim(eAnimRunDamaged, "stand_run_dmg_", -1, &velocity_run_dmg, PS_STAND, fxs, false))
        anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);

    if (anim().AddAnim(eAnimRunTurnLeft, "stand_run_fwd_turn_left_", -1, &velocity_run, PS_STAND, false))
        anim().AddReplacedAnim(&m_bRunTurnLeft, eAnimRun, eAnimRunTurnLeft);
    if (anim().AddAnim(eAnimRunTurnRight, "stand_run_fwd_turn_right_", -1, &velocity_run, PS_STAND, false))
        anim().AddReplacedAnim(&m_bRunTurnRight, eAnimRun, eAnimRunTurnRight);

    // Stand steal
    if (anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND, fxs, false))
        anim().LinkAction(ACT_STEAL, eAnimSteal);

    // anim().AddAnim(eAnimScared, "stand_scared_", -1, &velocity_none, PS_STAND, fxs, false);

    // Attack
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND, fxs);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);

    // Die
    anim().AddAnim(eAnimDie, "stand_die_", -1, &velocity_none, PS_STAND, fxs);

    // Shield
    if (!anim().AddAnim(eAnimShieldStart, "stand_shield_", -1, &velocity_turn, PS_STAND, fxs, false))
        anim().AddAnim(eAnimShieldStart, "stand_gravi_", 0, &velocity_turn, PS_STAND, fxs, false);

    if (!anim().AddAnim(eAnimShieldContinue, "stand_shield_idle_", -1, &velocity_turn, PS_STAND, fxs, false))
        anim().AddAnim(eAnimShieldContinue, "stand_gravi_", 1, &velocity_turn, PS_STAND, fxs, false);

    // Telekinesis
    if (!anim().AddAnim(eAnimTelekinesis, "telekinesis_", -1, &velocity_turn, PS_STAND, fxs, false))
        anim().AddAnim(eAnimTelekinesis, "stand_tele_", -1, &velocity_turn, PS_STAND, fxs, false);

    if (!anim().AddAnim(eAnimTeleFire, "stand_power_attack_", -1, &velocity_turn, PS_STAND, fxs, false))
        anim().AddAnim(eAnimTeleFire, "stand_tele_", 2, &velocity_turn, PS_STAND, fxs, false);

    // Gravi attack
    m_use_three_gravi_anims = false;
    if (!anim().AddAnim(eAnimGraviFire, "stand_power_attack_", -1, &velocity_turn, PS_STAND, fxs, false))
    {
        if (anim().AddAnim(eAnimGraviFire, "stand_gravi_", -1, &velocity_turn, PS_STAND, fxs, false))
            m_use_three_gravi_anims = true;
    }

    // Sit
    if (anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT, fxs, false))
        anim().AddTransition(PS_SIT, PS_STAND, eAnimSitStandUp, false);

    if (anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND, fxs, false))
        anim().AddTransition(PS_STAND, PS_SIT, eAnimStandSitDown, false);

    if (anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT, fxs, false))
    {
        anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
        anim().LinkAction(ACT_LIE_IDLE, eAnimSitIdle);
        anim().LinkAction(ACT_SLEEP, eAnimSitIdle);
        anim().LinkAction(ACT_REST, eAnimSitIdle);
    }
    else
    {
        anim().LinkAction(ACT_SLEEP, eAnimStandIdle);
        anim().LinkAction(ACT_REST, eAnimStandIdle);
    }

    if (anim().AddAnim(eAnimEat, "sit_eat_", -1, &velocity_none, PS_SIT, fxs, false))
        anim().LinkAction(ACT_EAT, eAnimEat);

    // anim().AddAnim(eAnimCheckCorpse, "sit_check_corpse_", -1, &velocity_none, PS_SIT, fxs, false);


    m_force_gravi_attack = false;
}

void CGenericMonster::StaminaHit()
{
    if (GodMode())
    {
        return;
    }

    CWeapon* const active_weapon = smart_cast<CWeapon*>(Actor()->inventory().ActiveItem());
    if (!active_weapon)
    {
        return;
    }

    float const weight = active_weapon->Weight();
    float const stamina_hit = weight * m_weight_to_stamina_hit;

    bool const do_weapon_drop = Actor()->conditions().GetPower() < stamina_hit * m_weapon_drop_stamina_k;

    Actor()->conditions().PowerHit(stamina_hit, false);

    if (do_weapon_drop)
    {
        Fvector dir = Actor()->Direction();
        if (dir.y < 0.f)
        {
            dir.y = -dir.y;
        }
        active_weapon->SetActivationSpeedOverride(normalize(dir) * m_weapon_drop_velocity);

        if (!Actor()->inventory().Action((u16)kDROP, CMD_STOP))
        {
            Actor()->g_PerformDrop();
        }
    }
}

void CGenericMonster::UpdateGraviObject()
{
    if (!m_gravi_object.active)
    {
        return;
    }

    if (!m_gravi_object.enemy || (m_gravi_object.enemy && m_gravi_object.enemy->getDestroy()))
    {
        m_gravi_object.deactivate();
        return;
    }

    if (m_gravi_object.from_pos.distance_to(m_gravi_object.cur_pos) >
        m_gravi_object.from_pos.distance_to(m_gravi_object.target_pos))
    {
        m_gravi_object.deactivate();
        return;
    }

    float dt = float(Device.dwTimeGlobal - m_gravi_object.time_last_update);
    float dist = dt * float(m_gravi.speed) / 1000.f;

    if (dist < m_gravi.step)
        return;

    Fvector new_pos;
    Fvector dir;
    dir.sub(m_gravi_object.target_pos, m_gravi_object.cur_pos);
    dir.normalize();

    new_pos.mad(m_gravi_object.cur_pos, dir, dist);

    // Trace to enemy
    Fvector enemy_center;
    m_gravi_object.enemy->Center(enemy_center);
    dir.sub(enemy_center, new_pos);
    dir.normalize();

    float trace_dist = float(m_gravi.step);

    collide::rq_result l_rq;
    if (Level().ObjectSpace.RayPick(new_pos, dir, trace_dist, collide::rqtBoth, l_rq, NULL))
    {
        const IGameObject* enemy = smart_cast<const IGameObject*>(m_gravi_object.enemy);
        if ((l_rq.O == enemy) && (l_rq.range < trace_dist))
        {
            // check for visibility
            bool b_enemy_visible = false;
            xr_vector<IGameObject*> visible_objects;
            feel_vision_get(visible_objects);

            // find object
            for (u32 i = 0; i < visible_objects.size(); i++)
            {
                if (visible_objects[i] == enemy)
                {
                    b_enemy_visible = true;
                    break;
                }
            }

            if (b_enemy_visible)
            {
                Fvector impulse_dir;

                impulse_dir.set(0.0f, 0.0f, 1.0f);
                impulse_dir.normalize();

                HitEntity(m_gravi_object.enemy, m_gravi.hit_power, m_gravi.impulse_to_enemy, impulse_dir,
                    ALife::eHitTypeStrike, false);
                m_gravi_object.deactivate();
                return;
            }
        }
    }

    m_gravi_object.cur_pos = new_pos;
    m_gravi_object.time_last_update = Device.dwTimeGlobal;

    // ---------------------------------------------------------------------
    // draw particle
    CParticlesObject* ps = CParticlesObject::Create(particle_gravi_wave, TRUE);

    // вычислить позицию и направленность партикла
    Fmatrix pos;
    pos.identity();
    pos.k.set(dir);
    Fvector::generate_orthonormal_basis_normalized(pos.k, pos.j, pos.i);
    // установить позицию
    pos.translate_over(m_gravi_object.cur_pos);

    ps->UpdateParent(pos, zero_vel);
    ps->Play(false);

    // hit objects
    m_burer_nearest.clear();
    Level().ObjectSpace.GetNearest(m_burer_nearest, m_gravi_object.cur_pos, m_gravi.radius, NULL);
    // xr_vector<IGameObject*> &m_burer_nearest = Level().ObjectSpace.q_nearest;

    for (u32 i = 0; i < m_burer_nearest.size(); i++)
    {
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(m_burer_nearest[i]);
        if (!obj || !obj->m_pPhysicsShell)
            continue;

        Fvector dir;
        dir.sub(obj->Position(), m_gravi_object.cur_pos);
        dir.normalize();
        obj->m_pPhysicsShell->applyImpulse(dir, m_gravi.impulse_to_objects * obj->m_pPhysicsShell->getMass());
    }

    // играть звук
    Fvector snd_pos = m_gravi_object.cur_pos;
    snd_pos.y += 0.5f;
    if (sound_gravi_wave._feedback())
    {
        sound_gravi_wave.set_position(snd_pos);
    }
    else
        sound_gravi_wave.play_at_pos(0, snd_pos);
}

void CGenericMonster::StartGraviPrepare()
{
    const CEntityAlive* enemy = EnemyMan.get_enemy();
    if (!enemy)
        return;

    CActor* pA = const_cast<CActor*>(smart_cast<const CActor*>(enemy));
    if (!pA)
        return;

    pA->CParticlesPlayer::StartParticles(particle_gravi_prepare, Fvector().set(0.0f, 0.1f, 0.0f), pA->ID());
}

void CGenericMonster::StopGraviPrepare()
{
    CActor* pA = Actor();
    if (!pA)
        return;
    pA->CParticlesPlayer::StopParticles(particle_gravi_prepare, BI_NONE, true);
}

void CGenericMonster::StartTeleObjectParticle(CGameObject* pO)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pO);
    if (!PP)
        return;
    PP->StartParticles(particle_tele_object, Fvector().set(0.0f, 0.1f, 0.0f), pO->ID());
}

void CGenericMonster::StopTeleObjectParticle(CGameObject* pO)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pO);
    if (!PP)
        return;
    PP->StopParticles(particle_tele_object, BI_NONE, true);
}

void CGenericMonster::face_enemy()
{
    if (!EnemyMan.get_enemy())
    {
        return;
    }
    Fvector const enemy_pos = EnemyMan.get_enemy()->Position();
    Fvector const self_pos = Position();
    Fvector const self2enemy = enemy_pos - self_pos;
    bool const good_aiming = angle_between_vectors(self2enemy, Direction()) < deg2rad(20.f);

    if (!good_aiming)
    {
        dir().face_target(enemy_pos);
    }

    set_action(ACT_STAND_IDLE);
}

bool CGenericMonster::CanDeactivateShieldEarly() const
{
    CEntityAlive const* enemy = EnemyMan.get_enemy();
    if (!enemy)
        return true;

    auto* inv_owner = smart_cast<const CInventoryOwner*>(enemy);
    if (!inv_owner)
        return false;

    CWeapon* const active_weapon = smart_cast<CWeapon*>(inv_owner->inventory().ActiveItem());

    // When there's no weapon we should return false, otherwise
    // it would be easy to exploit the shield:
    // i.e. hide the weapon, see shield deactivated, take the weapon again.
    if (active_weapon && active_weapon->GetState() == CWeapon::eReload)
    {
        // We want burers to be smart enough, so return true only
        // if the enemy has a weapon right now and reloading it.
        return true;
    }

    return false;
}


// ---- net1356: вид controller
IFactoryObject* CGenericMonster::_construct()
{
    // фабрика проставляет CLS_ID до _construct: вид controller нужен уже при создании базовых компонент
    if (CLS_ID == CLSID_AI_CONTROLLER || CLS_ID == xray::make_clsid("SM_CONTR"))
        m_kind = kind::controller;
    return inherited::_construct();
}

void CGenericMonster::create_base_controls()
{
    if (m_kind != kind::controller)
    {
        inherited::create_base_controls();
        return;
    }

    // бывший CController::create_base_controls
    if (!m_ct)
        m_ct = xr_new<controller_state>();
    m_ct->m_custom_anim_base = xr_new<CControllerAnimation>();
    m_ct->m_custom_dir_base = xr_new<CControllerDirection>();

    m_anim_base = m_ct->m_custom_anim_base;
    m_dir_base = m_ct->m_custom_dir_base;

    m_move_base = xr_new<CControlMovementBase>();
    m_path_base = xr_new<CControlPathBuilderBase>();
}

CControllerAnimation& CGenericMonster::custom_anim() { return *m_ct->m_custom_anim_base; }
CControllerDirection& CGenericMonster::custom_dir() { return *m_ct->m_custom_dir_base; }

const MonsterSpace::SBoneRotation& CGenericMonster::head_orientation() const
{
    if (m_kind == kind::controller && m_ct && m_ct->m_custom_dir_base)
        return m_ct->m_custom_dir_base->get_head_orientation();
    return inherited::head_orientation();
}

void CGenericMonster::InitThink()
{
    if (m_kind != kind::controller)
        return;

    for (u32 i = 0; i < m_controlled_objects.size(); i++)
    {
        CBaseMonster* base = smart_cast<CBaseMonster*>(m_controlled_objects[i]);
        if (!base)
            continue;
        if (base->EnemyMan.get_enemy())
            EnemyMemory.add_enemy(base->EnemyMan.get_enemy(), base->EnemyMan.get_enemy_position(),
                base->EnemyMan.get_enemy_vertex(), base->EnemyMan.get_enemy_time_last_seen());
    }
}

// бывший CController::Load
void CGenericMonster::load_controller(LPCSTR section)
{
    if (!m_ct)
        m_ct = xr_new<controller_state>();

    m_psy_hit = xr_new<CControllerPsyHit>();
    control().add(m_psy_hit, ControlCom::eComCustom1);

    m_ct->m_max_controlled_number = pSettings->r_u8(section, "Max_Controlled_Count");
    m_controlled_objects.reserve(m_ct->m_max_controlled_number);

    anim().accel_load(section);
    // anim().accel_chain_add		(eAnimWalkFwd,		eAnimRun);
    // anim().accel_chain_add		(eAnimWalkDamaged,	eAnimRunDamaged);

    m_ct->control_start_sound.create(pSettings->r_string(section, "sound_control_start"), st_Effect, SOUND_TYPE_WORLD);
    m_ct->control_hit_sound.create(pSettings->r_string(section, "sound_control_hit"), st_Effect, SOUND_TYPE_WORLD);

    anim().AddReplacedAnim(&m_bDamaged, eAnimStandIdle, eAnimStandDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimRun, eAnimRunDamaged);
    anim().AddReplacedAnim(&m_bDamaged, eAnimWalkFwd, eAnimWalkDamaged);

    // Load control postprocess --------------------------------------------------------
    LPCSTR ppi_section = pSettings->r_string(section, "control_effector");
    m_ct->m_control_effector.ppi.duality.h = pSettings->r_float(ppi_section, "duality_h");
    m_ct->m_control_effector.ppi.duality.v = pSettings->r_float(ppi_section, "duality_v");
    m_ct->m_control_effector.ppi.gray = pSettings->r_float(ppi_section, "gray");
    m_ct->m_control_effector.ppi.blur = pSettings->r_float(ppi_section, "blur");
    m_ct->m_control_effector.ppi.noise.intensity = pSettings->r_float(ppi_section, "noise_intensity");
    m_ct->m_control_effector.ppi.noise.grain = pSettings->r_float(ppi_section, "noise_grain");
    m_ct->m_control_effector.ppi.noise.fps = pSettings->r_float(ppi_section, "noise_fps");
    VERIFY(!fis_zero(m_ct->m_control_effector.ppi.noise.fps));

    sscanf(pSettings->r_string(ppi_section, "color_base"), "%f,%f,%f", &m_ct->m_control_effector.ppi.color_base.r,
        &m_ct->m_control_effector.ppi.color_base.g, &m_ct->m_control_effector.ppi.color_base.b);
    sscanf(pSettings->r_string(ppi_section, "color_gray"), "%f,%f,%f", &m_ct->m_control_effector.ppi.color_gray.r,
        &m_ct->m_control_effector.ppi.color_gray.g, &m_ct->m_control_effector.ppi.color_gray.b);
    sscanf(pSettings->r_string(ppi_section, "color_add"), "%f,%f,%f", &m_ct->m_control_effector.ppi.color_add.r,
        &m_ct->m_control_effector.ppi.color_add.g, &m_ct->m_control_effector.ppi.color_add.b);

    m_ct->m_control_effector.time = pSettings->r_float(ppi_section, "time");
    m_ct->m_control_effector.time_attack = pSettings->r_float(ppi_section, "time_attack");
    m_ct->m_control_effector.time_release = pSettings->r_float(ppi_section, "time_release");

    m_ct->m_control_effector.ce_time = pSettings->r_float(ppi_section, "ce_time");
    m_ct->m_control_effector.ce_amplitude = pSettings->r_float(ppi_section, "ce_amplitude");
    m_ct->m_control_effector.ce_period_number = pSettings->r_float(ppi_section, "ce_period_number");
    m_ct->m_control_effector.ce_power = pSettings->r_float(ppi_section, "ce_power");

    SVelocityParam& velocity_none = move().get_velocity(MonsterMovement::eVelocityParameterIdle);
    SVelocityParam& velocity_turn = move().get_velocity(MonsterMovement::eVelocityParameterStand);
    SVelocityParam& velocity_walk = move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal);
    // SVelocityParam &velocity_run		= move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    // SVelocityParam &velocity_walk_dmg	= move().get_velocity(MonsterMovement::eVelocityParameterWalkDamaged);
    // SVelocityParam &velocity_run_dmg	= move().get_velocity(MonsterMovement::eVelocityParameterRunDamaged);
    SVelocityParam& velocity_steal = move().get_velocity(MonsterMovement::eVelocityParameterSteal);
    // SVelocityParam &velocity_drag		= move().get_velocity(MonsterMovement::eVelocityParameterDrag);

    anim().AddAnim(eAnimStandIdle, "stand_idle_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandTurnLeft, "stand_turn_ls_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandTurnRight, "stand_turn_rs_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimStandDamaged, "stand_idle_dmg_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSitIdle, "sit_idle_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimEat, "sit_eat_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimWalkFwd, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimWalkDamaged, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimRun, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimRunDamaged, "stand_walk_fwd_", -1, &velocity_walk, PS_STAND);
    anim().AddAnim(eAnimAttack, "stand_attack_", -1, &velocity_turn, PS_STAND);
    anim().AddAnim(eAnimSteal, "stand_steal_", -1, &velocity_steal, PS_STAND);
    anim().AddAnim(eAnimCheckCorpse, "stand_check_corpse_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimDie, "stand_die_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimStandSitDown, "stand_sit_down_", -1, &velocity_none, PS_STAND);
    anim().AddAnim(eAnimSitStandUp, "sit_stand_up_", -1, &velocity_none, PS_SIT);
    anim().AddAnim(eAnimSleep, "sit_sleep_", -1, &velocity_none, PS_SIT);

    // anim().AddAnim(eAnimStandIdle,		"new_torso_steal_",			-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimStandTurnLeft,	"new_torso_steal_",			-1, &velocity_turn,		PS_STAND);
    // anim().AddAnim(eAnimStandTurnRight,	"new_torso_steal_",			-1, &velocity_turn,		PS_STAND);
    // anim().AddAnim(eAnimStandDamaged,	"new_torso_steal_",			-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimSitIdle,		"sit_idle_",			-1, &velocity_none,		PS_SIT);
    // anim().AddAnim(eAnimEat,			"sit_eat_",				-1, &velocity_none,		PS_SIT);
    // anim().AddAnim(eAnimWalkFwd,		"new_torso_steal_",			-1, &velocity_steal,	PS_STAND);
    // anim().AddAnim(eAnimWalkDamaged,	"new_torso_steal_",			-1, &velocity_steal,	PS_STAND);
    // anim().AddAnim(eAnimRun,			"new_torso_steal_",			-1,	&velocity_steal,	PS_STAND);
    // anim().AddAnim(eAnimRunDamaged,		"new_torso_steal_",			-1, &velocity_steal,	PS_STAND);
    // anim().AddAnim(eAnimAttack,			"stand_attack_",		-1, &velocity_turn,		PS_STAND);
    // anim().AddAnim(eAnimSteal,			"new_torso_steal_",			-1, &velocity_steal,	PS_STAND);
    // anim().AddAnim(eAnimCheckCorpse,	"stand_check_corpse_",	-1,	&velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimDie,			"stand_die_",			-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimStandSitDown,	"stand_sit_down_",		-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimSitStandUp,		"sit_stand_up_",		-1, &velocity_none,		PS_SIT);
    // anim().AddAnim(eAnimSleep,			"sit_sleep_",			-1, &velocity_none,		PS_SIT);

    // anim().AddAnim(eAnimStandIdle,		"stand_idle_",			-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimStandTurnLeft,	"stand_turn_ls_",		-1, &velocity_turn,		PS_STAND);
    // anim().AddAnim(eAnimStandTurnRight,	"stand_turn_rs_",		-1, &velocity_turn,		PS_STAND);
    // anim().AddAnim(eAnimStandDamaged,	"stand_idle_dmg_",		-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimSitIdle,		"sit_idle_",			-1, &velocity_none,		PS_SIT);
    // anim().AddAnim(eAnimEat,			"sit_eat_",				-1, &velocity_none,		PS_SIT);
    // anim().AddAnim(eAnimWalkFwd,		"stand_walk_fwd_",		-1, &velocity_walk,		PS_STAND);
    // anim().AddAnim(eAnimWalkDamaged,	"stand_walk_dmg_",		-1, &velocity_walk_dmg,	PS_STAND);
    // anim().AddAnim(eAnimRun,			"run_scared_",			-1,	&velocity_run,		PS_STAND);
    // anim().AddAnim(eAnimRunDamaged,		"stand_run_dmg_",		-1, &velocity_run_dmg,	PS_STAND);
    // anim().AddAnim(eAnimAttack,			"stand_attack_",		-1, &velocity_turn,		PS_STAND);
    // anim().AddAnim(eAnimSteal,			"stand_steal_",			-1, &velocity_steal,	PS_STAND);
    // anim().AddAnim(eAnimCheckCorpse,	"stand_check_corpse_",	-1,	&velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimDie,			"stand_die_",			-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimStandSitDown,	"stand_sit_down_",		-1, &velocity_none,		PS_STAND);
    // anim().AddAnim(eAnimSitStandUp,		"sit_stand_up_",		-1, &velocity_none,		PS_SIT);
    // anim().AddAnim(eAnimSleep,			"sit_sleep_",			-1, &velocity_none,		PS_SIT);

    anim().LinkAction(ACT_STAND_IDLE, eAnimStandIdle);
    anim().LinkAction(ACT_SIT_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_LIE_IDLE, eAnimSitIdle);
    anim().LinkAction(ACT_WALK_FWD, eAnimWalkFwd);
    anim().LinkAction(ACT_WALK_BKWD, eAnimWalkFwd);
    anim().LinkAction(ACT_RUN, eAnimRun);
    anim().LinkAction(ACT_EAT, eAnimEat);
    anim().LinkAction(ACT_SLEEP, eAnimSleep);
    anim().LinkAction(ACT_REST, eAnimSitIdle);
    anim().LinkAction(ACT_DRAG, eAnimStandIdle);
    anim().LinkAction(ACT_ATTACK, eAnimAttack);
    anim().LinkAction(ACT_STEAL, eAnimSteal);
    anim().LinkAction(ACT_LOOK_AROUND, eAnimStandIdle);

    anim().AddTransition(PS_STAND, PS_SIT, eAnimStandSitDown, false);
    anim().AddTransition(PS_SIT, PS_STAND, eAnimSitStandUp, false);

#ifdef DEBUG
    anim().accel_chain_test();
#endif

    m_velocity_move_fwd.Load(section, "Velocity_MoveFwd");
    m_velocity_move_bkwd.Load(section, "Velocity_MoveBkwd");

    load_friend_community_overrides(section);

    // load
    m_ct->m_sound_hit_fx.create("affects" DELIMITER "tinnitus3a", st_Effect, sg_SourceType);

    m_sound_aura_left_channel.create("monsters" DELIMITER "controller" DELIMITER "controller_psy_aura_l", st_Effect, sg_SourceType);
    m_sound_aura_right_channel.create("monsters" DELIMITER "controller" DELIMITER "controller_psy_aura_r", st_Effect, sg_SourceType);
    m_sound_aura_hit_left_channel.create("monsters" DELIMITER "controller" DELIMITER "controller_psy_hit_l", st_Effect, sg_SourceType);
    m_sound_aura_hit_right_channel.create("monsters" DELIMITER "controller" DELIMITER "controller_psy_hit_l", st_Effect, sg_SourceType);

    m_sound_tube_start.create("monsters" DELIMITER "controller" DELIMITER "controller_first_hit", st_Effect, sg_SourceType);
    m_sound_tube_pull.create("monsters" DELIMITER "controller" DELIMITER "controller_whoosh", st_Effect, sg_SourceType);
    m_sound_tube_hit_left.create("monsters" DELIMITER "controller" DELIMITER "controller_final_hit_l", st_Effect, sg_SourceType);
    m_sound_tube_hit_right.create("monsters" DELIMITER "controller" DELIMITER "controller_final_hit_r", st_Effect, sg_SourceType);

    m_sound_tube_prepare.create("monsters" DELIMITER "controller" DELIMITER "controller_tube_prepare", st_Effect, sg_SourceType);

    m_ct->particles_fire = pSettings->r_string(section, "Control_Hit");

    m_tube_damage = pSettings->r_float(section, "tube_damage");
    m_ct->m_tube_at_once = !!pSettings->r_bool(section, "tube_at_once");

    LPCSTR tube_see_duration_line = "tube_condition_see_duration";
    LPCSTR tube_condition_min_delay_line = "tube_condition_min_delay";
    LPCSTR tube_condition_min_distance_line = "tube_condition_min_distance";

    using namespace ::detail::controller;
    m_tube_condition_see_duration = pSettings->line_exist(section, tube_see_duration_line) ?
        pSettings->r_u32(section, tube_see_duration_line) :
        default_tube_condition_see_duration;

    m_tube_condition_min_delay = pSettings->line_exist(section, tube_condition_min_delay_line) ?
        pSettings->r_u32(section, tube_condition_min_delay_line) :
        default_tube_condition_min_delay;

    m_tube_condition_min_distance = pSettings->line_exist(section, tube_condition_min_distance_line) ?
        pSettings->r_float(section, tube_condition_min_distance_line) :
        default_tube_condition_min_distance;

    m_ct->m_stamina_hit = READ_IF_EXISTS(pSettings, r_float, section, "stamina_hit", default_stamina_hit);
}

#define TEXTURE_SIZE_PERCENT 2.f

void CGenericMonster::controller_update_cl()
{
    if (m_ct->m_sndShockEffector)
    {
        m_ct->m_sndShockEffector->Update();
        if (!m_ct->m_sndShockEffector->InWork())
            xr_delete(m_ct->m_sndShockEffector);
    }

    if (m_ct->active_control_fx)
    {
        u32 time_to_show = 150;
        float percent = float((Device.dwTimeGlobal - m_ct->time_control_hit_started)) / float(time_to_show);
        float percent2 = 1 - (percent - TEXTURE_SIZE_PERCENT) / 2;

        if (percent < TEXTURE_SIZE_PERCENT)
        {
            CurrentGameUI()->RemoveCustomStatic("controller_fx2");
            StaticDrawableWrapper* s = CurrentGameUI()->AddCustomStatic("controller_fx", true);

            float x1 = Device.dwWidth / 2 - ((Device.dwWidth / 2) * percent);
            float y1 = Device.dwHeight / 2 - ((Device.dwHeight / 2) * percent);
            float x2 = Device.dwWidth / 2 + ((Device.dwWidth / 2) * percent);
            float y2 = Device.dwHeight / 2 + ((Device.dwHeight / 2) * percent);

            s->wnd()->SetWndRect(Frect().set(x1, y1, x2 - x1, y2 - y1));
        }
        else if (percent2 > 0)
        {
            CurrentGameUI()->RemoveCustomStatic("controller_fx");
            StaticDrawableWrapper* s = CurrentGameUI()->AddCustomStatic("controller_fx2", true);

            float x1 = Device.dwWidth / 2 - ((Device.dwWidth / 2) * percent2);
            float y1 = Device.dwHeight / 2 - ((Device.dwHeight / 2) * percent2);
            float x2 = Device.dwWidth / 2 + ((Device.dwWidth / 2) * percent2);
            float y2 = Device.dwHeight / 2 + ((Device.dwHeight / 2) * percent2);

            s->wnd()->SetWndRect(Frect().set(x1, y1, x2 - x1, y2 - y1));
        }
        else
        {
            m_ct->active_control_fx = false;
            CurrentGameUI()->RemoveCustomStatic("controller_fx");
            CurrentGameUI()->RemoveCustomStatic("controller_fx2");
        }
    }
}

bool CGenericMonster::is_relation_enemy(const CEntityAlive* tpEntityAlive) const
{
    if (m_kind == kind::controller)
    {
        if (xr_strcmp(tpEntityAlive->cNameSect().c_str(), "stalker_zombied") == 0)
            return false;
        if (is_community_friend_overrides(tpEntityAlive))
            return false;
    }

    return inherited::is_relation_enemy(tpEntityAlive);
}

void CGenericMonster::load_friend_community_overrides(LPCSTR section)
{
    LPCSTR src = pSettings->r_string(section, "Friend_Community_Overrides");

    // parse src
    int item_count = _GetItemCount(src);
    m_ct->m_friend_community_overrides.resize(item_count);
    for (int i = 0; i < item_count; i++)
    {
        string128 st;
        _GetItem(src, i, st);
        m_ct->m_friend_community_overrides[i] = st;
    }
}

bool CGenericMonster::is_community_friend_overrides(const CEntityAlive* entity_alive) const
{
    const CInventoryOwner* IO = smart_cast<const CInventoryOwner*>(entity_alive);
    if (!IO)
        return false;
    if (const_cast<CEntityAlive*>(entity_alive)->cast_base_monster())
        return false;

    return (std::find(m_ct->m_friend_community_overrides.begin(), m_ct->m_friend_community_overrides.end(),
                IO->CharacterInfo().Community().id()) != m_ct->m_friend_community_overrides.end());
}

void CGenericMonster::UpdateControlled()
{
    // если есть враг, проверить может ли быть враг взят под контроль
    if (EnemyMan.get_enemy())
    {
        CControlledEntityBase* entity = controlled_entity_of(const_cast<CEntityAlive*>(EnemyMan.get_enemy())); // net1344
        if (entity)
        {
            if (!entity->is_under_control() && (m_controlled_objects.size() < m_ct->m_max_controlled_number))
            {
                // взять под контроль
                entity->set_under_control(this);
                entity->set_task_follow(this);
                m_controlled_objects.push_back(const_cast<CEntityAlive*>(EnemyMan.get_enemy()));
            }
        }
    }
}

void CGenericMonster::set_controlled_task(u32 task)
{
    if (!HasUnderControl())
        return;

    const CEntity* object =
        ((((ETask)task) == eTaskNone) ? 0 : ((((ETask)task) == eTaskFollow) ? this : EnemyMan.get_enemy()));

    for (u32 i = 0; i < m_controlled_objects.size(); i++)
    {
        CControlledEntityBase* entity = controlled_entity_of(m_controlled_objects[i]); // net1344
        entity->get_data().m_object = object;
        entity->get_data().m_task = (ETask)task;
    }
}

void CGenericMonster::play_control_sound_start()
{
    Fvector pos = EnemyMan.get_enemy()->Position();
    pos.y += 1.5f;

    if (m_ct->control_start_sound._feedback())
        m_ct->control_start_sound.stop();
    m_ct->control_start_sound.play_at_pos(const_cast<CEntityAlive*>(EnemyMan.get_enemy()), pos);
}

void CGenericMonster::play_control_sound_hit()
{
    Fvector pos = EnemyMan.get_enemy()->Position();
    pos.y += 1.5f;

    if (m_ct->control_hit_sound._feedback())
        m_ct->control_hit_sound.stop();
    m_ct->control_hit_sound.play_at_pos(const_cast<CEntityAlive*>(EnemyMan.get_enemy()), pos);
}

void CGenericMonster::control_hit()
{
    Hit_Psy(const_cast<CEntityAlive*>(EnemyMan.get_enemy()), 30.f);

    // start postprocess
    CActor* pA = const_cast<CActor*>(smart_cast<const CActor*>(EnemyMan.get_enemy()));
    if (!pA)
        return;

    Actor()->Cameras().AddCamEffector(xr_new<CMonsterEffectorHit>(m_ct->m_control_effector.ce_time,
        m_ct->m_control_effector.ce_amplitude, m_ct->m_control_effector.ce_period_number, m_ct->m_control_effector.ce_power));
    Actor()->Cameras().AddPPEffector(xr_new<CMonsterEffector>(m_ct->m_control_effector.ppi, m_ct->m_control_effector.time,
        m_ct->m_control_effector.time_attack, m_ct->m_control_effector.time_release));

    play_control_sound_hit();
    /*
        m_ct->active_control_fx			= true;
        m_ct->time_control_hit_started	= Device.dwTimeGlobal;
    */
}

#define TEXTURE_SIZE_PERCENT 2.f

void CGenericMonster::FreeFromControl()
{
    for (u32 i = 0; i < m_controlled_objects.size(); i++)
        controlled_entity_of(m_controlled_objects[i])->free_from_control(); // net1344
    m_controlled_objects.clear();
}

void CGenericMonster::OnFreedFromControl(const CEntity* entity)
{
    for (u32 i = 0; i < m_controlled_objects.size(); i++)
        if (m_controlled_objects[i] == entity)
        {
            m_controlled_objects[i] = m_controlled_objects.back();
            m_controlled_objects.pop_back();
            return;
        }
}

//////////////////////////////////////////////////////////////////////////

void CGenericMonster::draw_fire_particles()
{
    if (!EnemyMan.get_enemy())
        return;
    CEntityAlive* enemy = const_cast<CEntityAlive*>(EnemyMan.get_enemy());
    if (!EnemyMan.see_enemy_now())
        return;

    // вычислить позицию и направленность партикла
    Fvector my_head_pos;
    my_head_pos.set(get_head_position(this));

    Fvector position;
    position.set(get_head_position(enemy));
    position.y -= 0.5f;

    Fvector dir;
    dir.sub(position, my_head_pos);
    dir.normalize();

    PlayParticles(m_ct->particles_fire, my_head_pos, dir);

    // check probability
    /*if (Random.randI(100) > 30)*/
    {
        //		Hit_Psy						(enemy, m_tube_damage / 2.f);
        play_control_sound_hit();
    }

    // m_ct->m_sound_hit_fx.set_volume(10.0f);
    // if(!m_ct->m_sndShockEffector)
    //	m_ct->m_sndShockEffector = new SndShockEffector();

    // m_ct->m_sndShockEffector->Start(m_ct->m_sound_hit_fx._handle()->length_ms(), 10.f );
    // m_ct->m_sound_hit_fx.play_at_pos(this, Level().CurrentEntity()->Position());
}

void CGenericMonster::psy_fire()
{
    if (!EnemyMan.get_enemy())
        return;

    draw_fire_particles();
    /*
        m_ct->active_control_fx			= true;
        m_ct->time_control_hit_started	= Device.dwTimeGlobal;
    */
}

bool CGenericMonster::can_psy_fire()
{
    if (m_ct->m_psy_fire_start_time + m_ct->m_psy_fire_delay > time())
    {
        return false;
    }

    if (!EnemyMan.get_enemy())
    {
        return false;
    }

    if (!EnemyMan.see_enemy_now())
    {
        return false;
    }

    float cur_yaw = custom_dir().get_head_orientation().current.yaw;
    float dir_yaw = Fvector().sub(EnemyMan.get_enemy()->Position(), Position()).getH();
    dir_yaw = angle_normalize(-dir_yaw);

    if (angle_difference(cur_yaw, dir_yaw) > _pmt_psy_attack_min_angle)
    {
        return false;
    }

    m_ct->m_psy_fire_start_time = time();
    return true;
}

void CGenericMonster::set_psy_fire_delay_zero() { m_ct->m_psy_fire_delay = 0; }
void CGenericMonster::set_psy_fire_delay_default() { m_ct->m_psy_fire_delay = _pmt_psy_attack_delay; }
//////////////////////////////////////////////////////////////////////////
// TUBE
//////////////////////////////////////////////////////////////////////////

void CGenericMonster::tube_fire() { control().activate(ControlCom::eComCustom1); }
bool CGenericMonster::can_tube_fire()
{
    using namespace ::detail::controller;

    if (0 && m_ct->m_tube_at_once)
    {
        if (EnemyMan.get_enemy() && EnemyMan.see_enemy_now() && m_psy_hit->check_start_conditions())
        {
            return true;
        }

        return false;
    }

    if (!EnemyMan.get_enemy())
        return false;

    if (EnemyMan.see_enemy_duration() < m_tube_condition_see_duration)
        return false;

    if (!m_psy_hit->check_start_conditions())
        return false;

    if (EnemyMan.get_enemy()->Position().distance_to(Position()) < m_tube_condition_min_distance)
        return false;

    return true;
}

//////////////////////////////////////////////////////////////////////////

void CGenericMonster::set_mental_state(EMentalState state)
{
    if (m_mental_state == state)
        return;

    m_mental_state = state;

    m_ct->m_custom_anim_base->on_switch_controller();
}

bool CGenericMonster::tube_ready() const { return m_psy_hit && m_psy_hit->tube_ready(); }



// net1224: команда контролёра и отпускание - для CControlledEntity (механизм монстра) без класса контролёра
namespace monster_control
{
void controller_team(CController* controller, int& team, int& squad, int& group)
{
    team = controller->g_Team();
    squad = controller->g_Squad();
    group = controller->g_Group();
}
void controller_freed(CController* controller, const CEntity* object)
{
    static_cast<CGenericMonster*>(controller)->OnFreedFromControl(object);
}
const CEntity* controller_entity(CController* controller) { return controller; }
} // namespace monster_control
