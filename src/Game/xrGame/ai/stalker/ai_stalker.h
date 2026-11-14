////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker.h
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)
#include <atomic>
#include <memory>

#include "ai/monsters/common/CustomMonster.h"
#include "ai/object_handler/object_handler.h"
class CAI_PhraseDialogManager; // net1250 (G1b.18): разговор - компонент (stalker_talk.h), не база
#include "ai/movement/step_manager.h"

#ifdef DEBUG
template <typename _object_type>
class CActionBase;

template <typename _object_type>
class CPropertyEvaluator;

template <typename _object_type, bool _reverse_search, typename _world_operator, typename _condition_evaluator,
    typename _world_operator_ptr, typename _condition_evaluator_ptr>
class CActionPlanner;

typedef CActionPlanner<CScriptGameObject, false, CActionBase<CScriptGameObject>, CPropertyEvaluator<CScriptGameObject>,
    CActionBase<CScriptGameObject>*, CPropertyEvaluator<CScriptGameObject>*>
    script_planner;
#endif

namespace MonsterSpace
{
enum EMovementDirection : u32;
}

namespace StalkerSpace
{
enum EBodyAction : u32;
}

namespace smart_cover
{
class cover;
class loophole;

namespace transitions
{
class action;
}
}

enum ECriticalWoundType : u32;

class CALifeSimulator;
class CCharacterPhysicsSupport;
struct IWeapon; // net1209
class CCoverPoint;
class CCoverEvaluatorCloseToEnemy;
class CCoverEvaluatorFarFromEnemy;
class CCoverEvaluatorBest;
class CCoverEvaluatorAngle;
class CCoverEvaluatorSafe;
class CCoverEvaluatorAmbush;
class CAgentManager;
class CMotionDef;
class CStalkerAnimationManager;
class CStalkerPlanner;
class CSightManager;
class stalker_movement_manager_smart_cover;
class CStalkerSoundDataVisitor;
class CWeaponShotEffector;
struct SBoneProtections;
class CDangerLocation;
class CRestrictedObject;

class CAI_Stalker : public CCustomMonster, public CObjectHandler, public CStepManager
{
protected:
    using inherited = CCustomMonster;

public:
    using inherited::useful;
    using inherited::evaluate;

private:
    CStalkerAnimationManager* m_animation_manager;
    CStalkerPlanner* m_brain;
    CSightManager* m_sight_manager;
    stalker_movement_manager_smart_cover* m_movement_manager;

#ifdef DEBUG
    const script_planner* m_debug_planner;
#endif

    // ALife
private:
    SBoneProtections* m_boneHitProtection;

    // weapon dispersion
private:
    float m_disp_walk_stand;
    float m_disp_walk_crouch;
    float m_disp_run_stand;
    float m_disp_run_crouch;
    float m_disp_stand_stand;
    float m_disp_stand_crouch;
    float m_disp_stand_stand_zoom;
    float m_disp_stand_crouch_zoom;

private:
    float m_power_fx_factor;

private:
    float m_fRankDisperison;
    float m_fRankVisibility;
    float m_fRankImmunity;

    // best item/ammo selection members
public:
    // SDK: voice loading. LoadSounds() builds ~30 sound collections; cold, that
    // is ~200 ms of OGG header decoding on the game thread (measured: the only
    // spike above 10 ms in a crowded base). Now a worker warms the shared source
    // cache first and LoadSounds() runs a frame later as cache hits.
    bool m_sdk_snd_loaded;   // collections built?
    // Work + completion flag of the warm task. Shared so it outlives the
    // stalker: the task holds its own reference and never touches the object.
    // One shared_ptr is also all the task captures - Task has ~40 bytes of
    // inline storage for the callable.
    struct SdkVoiceWarm;
    std::shared_ptr<SdkVoiceWarm> m_sdk_snd_warm;
    bool m_item_actuality;
    CInventoryItem* m_best_item_to_kill;
    float m_best_item_value;
    CInventoryItem* m_best_ammo;
    const CInventoryItem* m_best_found_item_to_kill;
    const CInventoryItem* m_best_found_ammo;

    // covers being used
public:
    CCoverEvaluatorCloseToEnemy* m_ce_close;
    CCoverEvaluatorFarFromEnemy* m_ce_far;
    CCoverEvaluatorBest* m_ce_best;
    CCoverEvaluatorAngle* m_ce_angle;
    CCoverEvaluatorSafe* m_ce_safe;
    CCoverEvaluatorAmbush* m_ce_ambush;

    // physics support
public:
    CCharacterPhysicsSupport* m_pPhysics_support;

public:
    bool m_wounded;

public:
    XRGAMEPLAY_API CAI_Stalker();
    XRGAMEPLAY_API virtual ~CAI_Stalker();

public:
    virtual CCharacterPhysicsSupport* character_physics_support() { return m_pPhysics_support; }
    virtual const CCharacterPhysicsSupport* character_physics_support() const { return m_pPhysics_support; }
    XRGAMEPLAY_API virtual CPHDestroyable* ph_destroyable();
    virtual CAttachmentOwner* cast_attachment_owner() { return this; }
    virtual CInventoryOwner* cast_inventory_owner() { return this; }
    virtual CEntityAlive* cast_entity_alive() { return this; }
    virtual CEntity* cast_entity() { return this; }
    virtual CGameObject* cast_game_object() { return this; }
    virtual CPhysicsShellHolder* cast_physics_shell_holder() { return this; }
    virtual CParticlesPlayer* cast_particles_player() { return this; }
    virtual Feel::Sound* dcast_FeelSound() { return this; }
    virtual CAI_Stalker* cast_stalker() { return this; }
    virtual CCustomMonster* cast_custom_monster() { return this; }
    virtual CScriptEntity* cast_script_entity() { return this; }
public:
    void init();
    XRGAMEPLAY_API virtual void Load(LPCSTR section);
    XRGAMEPLAY_API virtual void reinit();
    XRGAMEPLAY_API virtual void reload(LPCSTR section);
    XRGAMEPLAY_API virtual void LoadSounds(LPCSTR section);

    XRGAMEPLAY_API virtual bool net_Spawn(CSE_Abstract* DC);
    XRGAMEPLAY_API virtual void net_Export(NET_Packet& P);
    XRGAMEPLAY_API virtual void net_Import(NET_Packet& P);
    XRGAMEPLAY_API virtual void net_Destroy();
    XRGAMEPLAY_API virtual void net_Save(NET_Packet& P);
    XRGAMEPLAY_API virtual bool net_SaveRelevant();
    XRGAMEPLAY_API virtual void net_Relcase(IGameObject* O);

    // save/load server serialization
    XRGAMEPLAY_API virtual void save(NET_Packet& output_packet);
    XRGAMEPLAY_API virtual void load(IReader& input_packet);

    XRGAMEPLAY_API virtual void UpdateCL();
    XRGAMEPLAY_API virtual void shedule_Update(u32 dt);
    XRGAMEPLAY_API virtual void Think();
    XRGAMEPLAY_API virtual void SelectAnimation(const Fvector& _view, const Fvector& _move, float speed);
    virtual bool UsedAI_Locations();

    XRGAMEPLAY_API virtual void g_WeaponBones(int& L, int& R1, int& R2);
    XRGAMEPLAY_API virtual void g_fireParams(const CHudItem* pHudItem, Fvector& P, Fvector& D);
    XRGAMEPLAY_API virtual void HitSignal(float P, Fvector& vLocalDir, IGameObject* who, s16 element);
    XRGAMEPLAY_API virtual void Die(IGameObject* who);

    XRGAMEPLAY_API virtual void OnEvent(NET_Packet& P, u16 type);
    XRGAMEPLAY_API virtual void feel_touch_new(IGameObject* O);
    XRGAMEPLAY_API virtual void feel_touch_delete(IGameObject* O);
    XRGAMEPLAY_API void on_ownership_reject(IGameObject* O, bool just_before_destroy);
    XRGAMEPLAY_API void renderable_Render(u32 context_id, IRenderable* root) override;
    XRGAMEPLAY_API virtual void Exec_Look(float dt);
    XRGAMEPLAY_API virtual void Hit(SHit* pHDS);
    XRGAMEPLAY_API virtual void PHHit(SHit& H);
    XRGAMEPLAY_API virtual bool feel_vision_isRelevant(IGameObject* who);
    XRGAMEPLAY_API virtual float Radius() const;
#ifdef DEBUG
    XRGAMEPLAY_API void OnHUDDraw(u32 context_id, CCustomHUD* hud, IRenderable* root) override;
    XRGAMEPLAY_API virtual void OnRender();
    XRGAMEPLAY_API void debug_text();
    bool m_dbg_hud_draw;
#endif

    XRGAMEPLAY_API virtual bool useful(const CItemManager* manager, const CGameObject* object) const;
    XRGAMEPLAY_API virtual float evaluate(const CItemManager* manager, const CGameObject* object) const;
    XRGAMEPLAY_API virtual bool useful(const CEnemyManager* manager, const CEntityAlive* object) const;

    // PDA && Dialogs
    //	virtual void						ReceivePdaMessage					(u16 who, EPdaMsg msg, shared_str
    // info_id);
    // net1250 (G1b.18): менеджер диалогов - компонент (создаётся/удаляется доменом через stalker_talk::hooks)
    CAI_PhraseDialogManager* m_dialogs{};
public:
    CAI_PhraseDialogManager* dialog_manager() const { return m_dialogs; }
public:

    // scripts
    XRGAMEPLAY_API virtual CGameObject* GetCurrentWeapon() const; // net1209: предмет активного оружия (для Lua)
    XRGAMEPLAY_API virtual u32 GetWeaponAmmo() const;
    //	virtual CInventoryItem				*GetCurrentEquipment	() const; <- moved to
    // InventoryOwner::GetCurrentOutfit
    XRGAMEPLAY_API virtual CInventoryItem* GetMedikit() const;
    XRGAMEPLAY_API virtual CInventoryItem* GetFood() const;
    XRGAMEPLAY_API virtual bool bfAssignMovement(CScriptEntityAction* tpEntityAction);
    XRGAMEPLAY_API virtual bool bfAssignWatch(CScriptEntityAction* tpEntityAction);
    XRGAMEPLAY_API virtual void ResetScriptData(void* P = 0);
    XRGAMEPLAY_API virtual bool bfAssignObject(CScriptEntityAction* tpEntityAction);
    XRGAMEPLAY_API virtual bool bfAssignAnimation(CScriptEntityAction* tpEntityAction);

    // physics
    virtual u16 PHGetSyncItemsNumber() { return inherited::PHGetSyncItemsNumber(); }
    virtual CPHSynchronize* PHGetSyncItem(u16 item) { return inherited::PHGetSyncItem(item); }
    virtual void PHUnFreeze() { return inherited::PHUnFreeze(); }
    virtual void PHFreeze() { return inherited::PHFreeze(); }
    // miscellanious functions
    XRGAMEPLAY_API void DropItemSendMessage(IGameObject* O);
    XRGAMEPLAY_API bool bfCheckForNodeVisibility(u32 dwNodeID, bool bIfRyPick = false);
    XRGAMEPLAY_API virtual ALife::ERelationType tfGetRelationType(const CEntityAlive* tpEntityAlive) const;
    XRGAMEPLAY_API virtual const SRotation Orientation() const;
    XRGAMEPLAY_API virtual const MonsterSpace::SBoneRotation& head_orientation() const;

    // InventoryOwner stuff
    virtual bool CanPutInSlot(PIItem item, u32 slot) { return (slot != OUTFIT_SLOT) && (slot != PDA_SLOT); };
    //////////////////////////////////////////////////////////////////////////
    // action/evaluators support functions
    //////////////////////////////////////////////////////////////////////////
public:
    XRGAMEPLAY_API virtual void OnItemTake(CInventoryItem* inventory_item);
    XRGAMEPLAY_API virtual void OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy);
    XRGAMEPLAY_API bool item_to_kill();
    XRGAMEPLAY_API bool item_can_kill();
    XRGAMEPLAY_API bool remember_item_to_kill();
    XRGAMEPLAY_API bool remember_ammo();
    XRGAMEPLAY_API bool ready_to_kill();
    XRGAMEPLAY_API bool ready_to_detour();
    XRGAMEPLAY_API void update_best_item_info();
    XRGAMEPLAY_API void update_best_item_info_impl();
    XRGAMEPLAY_API void ResetBoneProtections(pcstr imm_sect, pcstr bone_sect);
    XRGAMEPLAY_API virtual float GetWeaponAccuracy() const;
    XRGAMEPLAY_API virtual bool unlimited_ammo();
    XRGAMEPLAY_API virtual void spawn_supplies();
    IC CAgentManager& agent_manager() const;
    XRGAMEPLAY_API bool has_agent_manager() const; // net122
    // net138: маска отряда без разыменования нуля. Тип - u64, он же
    // MemorySpace::squad_mask_type (memory_space.h:45); пишем u64, чтобы не
    // тащить memory_space.h в этот заголовок.
    XRGAMEPLAY_API u64 squad_mask() const;

    virtual bool human_being() const { return (true); }
    XRGAMEPLAY_API bool undetected_anomaly();
    XRGAMEPLAY_API bool inside_anomaly();

private:
    bool m_can_kill_member;
    bool m_can_kill_enemy;
    float m_pick_distance;
    u32 m_pick_frame_id;
    // True while Think() is on the stack for this stalker. Kept after the
    // can_kill experiment was reverted: it is the only cheap way to tell a
    // planner-side call from a per-frame one, and that distinction is what the
    // experiment turned on. See doc/traces/README.md.
    bool m_in_think;
    // Last logged answer to "is this stalker under script control", 2 = never
    // logged. Diagnostics only, see the note in shedule_Update.
    u8 m_trace_control_state;
    collide::rq_results rq_storage;

private:
    XRGAMEPLAY_API void can_kill_entity(
        const Fvector& position, const Fvector& direction, float distance, collide::rq_results& rq_storage);
    XRGAMEPLAY_API void can_kill_entity_from(const Fvector& position, Fvector direction, float distance);
    XRGAMEPLAY_API void update_can_kill_info();

public:
    XRGAMEPLAY_API bool can_kill_member();
    XRGAMEPLAY_API bool can_kill_enemy();
    XRGAMEPLAY_API float pick_distance();
    XRGAMEPLAY_API IC float start_pick_distance() const;
    XRGAMEPLAY_API bool fire_make_sense();

    virtual LPCSTR Name() const;
    XRGAMEPLAY_API virtual bool feel_touch_contact(IGameObject* O);
    XRGAMEPLAY_API virtual bool feel_touch_on_contact(IGameObject* O);

    //флаги, какие действия совершал актер по отношению к сталкеру
    //(помог, атаковал и т.д.)
    Flags32 m_actor_relation_flags;

    // ALife
private:
    struct CTradeItem
    {
        CInventoryItem* m_item;
        ALife::_OBJECT_ID m_owner_id;
        ALife::_OBJECT_ID m_new_owner_id;

        IC CTradeItem(CInventoryItem* item, ALife::_OBJECT_ID owner_id, ALife::_OBJECT_ID new_owner_id)
        {
            m_item = item;
            m_owner_id = owner_id;
            m_new_owner_id = new_owner_id;
        }

        IC bool operator<(const CTradeItem& trade_item) const;
        IC bool operator==(u16 id) const;
    };

private:
    CGameObject* m_trader_game_object;
    CInventoryOwner* m_current_trader;
    xr_vector<CTradeItem> m_temp_items;
    u32 m_total_money;
    bool m_sell_info_actuality;
    bool m_can_select_weapon;

public:
    bool can_select_weapon() { return m_can_select_weapon; }
    void can_select_weapon(bool can) { m_can_select_weapon = can; }
    XRGAMEPLAY_API bool can_take(CInventoryItem const* item);

protected:
    u32 fill_items(CInventory& inventory, CGameObject* old_owner, ALife::_OBJECT_ID new_owner_id);

    IC void buy_item_virtual(CTradeItem& item);
    void attach_available_ammo(IWeapon* weapon);
    void choose_food();
    void choose_weapon(ALife::EWeaponPriorityType weapon_priority_type);
    void choose_medikit();
    void choose_detector();
    void choose_equipment();

    void select_items();
    void transfer_item(CInventoryItem* item, CGameObject* old_owner, CGameObject* new_owner);

    void update_sell_info();
    bool tradable_item(CInventoryItem* inventory_item, const u16& current_owner_id);
    bool can_sell(CInventoryItem* item);

    bool non_conflicted(const CInventoryItem* item, const IWeapon* new_weapon) const;
    bool enough_ammo(const IWeapon* new_weapon) const;
    bool conflicted(
        const CInventoryItem* item, const IWeapon* new_weapon, bool new_wepon_enough_ammo, int new_weapon_rank) const;
    void update_conflicted(CInventoryItem* item, const IWeapon* new_weapon);
    void remove_personal_only_ammo(const CInventoryItem* item);
    XRGAMEPLAY_API void on_after_take(const CGameObject* object);
    // net1249 (G1b.17): тела - домен, механизм зовёт через stalker_alife_hooks (указатели на члены)
public:
    bool can_take_domain(CInventoryItem const* item);
    void on_after_take_domain(const CGameObject* object);
    bool AllowItemToTrade_domain(CInventoryItem const* item, const SInvItemPlace& place) const;

    XRGAMEPLAY_API virtual bool AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const;

public:
    IC CStalkerAnimationManager& animation() const;
    IC CStalkerPlanner& brain() const;
    IC CSightManager& sight() const;

private:
    CStalkerSoundDataVisitor* m_sound_user_data_visitor;

protected:
    XRGAMEPLAY_API virtual CSound_UserDataVisitor* create_sound_visitor();
    XRGAMEPLAY_API virtual CMemoryManager* create_memory_manager();
    XRGAMEPLAY_API virtual CMovementManager* create_movement_manager();

public:
    IC stalker_movement_manager_smart_cover& movement() const;
    XRGAMEPLAY_API virtual IFactoryObject* _construct();

private:
    IC bool frame_check(u32& frame);
    virtual bool natural_weapon() const { return false; }
    virtual bool natural_detector() const { return false; }
    XRGAMEPLAY_API virtual bool use_center_to_aim() const;
    XRGAMEPLAY_API void process_enemies();

private:
    bool m_group_behaviour;

public:
    IC bool group_behaviour() const;
    XRGAMEPLAY_API virtual void update_range_fov(float& new_range, float& new_fov, float start_range, float start_fov);
    XRGAMEPLAY_API void update_object_handler();
    XRGAMEPLAY_API bool mt_object_handler_update_allowed() const;
    XRGAMEPLAY_API bool zoom_state() const;
    XRGAMEPLAY_API void react_on_grenades();
    XRGAMEPLAY_API void react_on_member_death();

private:
    CWeaponShotEffector* m_weapon_shot_effector;
    s32 m_weapon_shot_random_seed;

public:
    XRGAMEPLAY_API virtual void on_weapon_shot_start(IWeapon* weapon);
    XRGAMEPLAY_API virtual void on_weapon_shot_update();
    XRGAMEPLAY_API virtual void on_weapon_shot_stop();
    XRGAMEPLAY_API virtual void on_weapon_shot_remove(IWeapon* weapon);
    XRGAMEPLAY_API virtual void on_weapon_hide(IWeapon* weapon);
    IC CWeaponShotEffector& weapon_shot_effector() const;
    IC Fvector weapon_shot_effector_direction(const Fvector& current) const;
    XRGAMEPLAY_API virtual void UpdateCamera();
    XRGAMEPLAY_API virtual bool can_attach(const CInventoryItem* inventory_item) const;

#ifdef DEBUG
    void debug_planner(const script_planner* planner);
#endif

private:
    u32 m_pstl_min_queue_size_far;
    u32 m_pstl_max_queue_size_far;
    u32 m_pstl_min_queue_interval_far;
    u32 m_pstl_max_queue_interval_far;

    u32 m_pstl_min_queue_size_medium;
    u32 m_pstl_max_queue_size_medium;
    u32 m_pstl_min_queue_interval_medium;
    u32 m_pstl_max_queue_interval_medium;

    u32 m_pstl_min_queue_size_close;
    u32 m_pstl_max_queue_size_close;
    u32 m_pstl_min_queue_interval_close;
    u32 m_pstl_max_queue_interval_close;

    u32 m_shtg_min_queue_size_far;
    u32 m_shtg_max_queue_size_far;
    u32 m_shtg_min_queue_interval_far;
    u32 m_shtg_max_queue_interval_far;

    u32 m_shtg_min_queue_size_medium;
    u32 m_shtg_max_queue_size_medium;
    u32 m_shtg_min_queue_interval_medium;
    u32 m_shtg_max_queue_interval_medium;

    u32 m_shtg_min_queue_size_close;
    u32 m_shtg_max_queue_size_close;
    u32 m_shtg_min_queue_interval_close;
    u32 m_shtg_max_queue_interval_close;

    u32 m_snp_min_queue_size_far;
    u32 m_snp_max_queue_size_far;
    u32 m_snp_min_queue_interval_far;
    u32 m_snp_max_queue_interval_far;

    u32 m_snp_min_queue_size_medium;
    u32 m_snp_max_queue_size_medium;
    u32 m_snp_min_queue_interval_medium;
    u32 m_snp_max_queue_interval_medium;

    u32 m_snp_min_queue_size_close;
    u32 m_snp_max_queue_size_close;
    u32 m_snp_min_queue_interval_close;
    u32 m_snp_max_queue_interval_close;

    u32 m_mchg_min_queue_size_far;
    u32 m_mchg_max_queue_size_far;
    u32 m_mchg_min_queue_interval_far;
    u32 m_mchg_max_queue_interval_far;

    u32 m_mchg_min_queue_size_medium;
    u32 m_mchg_max_queue_size_medium;
    u32 m_mchg_min_queue_interval_medium;
    u32 m_mchg_max_queue_interval_medium;

    u32 m_mchg_min_queue_size_close;
    u32 m_mchg_max_queue_size_close;
    u32 m_mchg_min_queue_interval_close;
    u32 m_mchg_max_queue_interval_close;

    u32 m_auto_min_queue_size_far;
    u32 m_auto_max_queue_size_far;
    u32 m_auto_min_queue_interval_far;
    u32 m_auto_max_queue_interval_far;

    u32 m_auto_min_queue_size_medium;
    u32 m_auto_max_queue_size_medium;
    u32 m_auto_min_queue_interval_medium;
    u32 m_auto_max_queue_interval_medium;

    u32 m_auto_min_queue_size_close;
    u32 m_auto_max_queue_size_close;
    u32 m_auto_min_queue_interval_close;
    u32 m_auto_max_queue_interval_close;

    //	float			m_pstl_queue_fire_dist_close;
    float m_pstl_queue_fire_dist_med;
    float m_pstl_queue_fire_dist_far;

    //	float			m_shtg_queue_fire_dist_close;
    float m_shtg_queue_fire_dist_med;
    float m_shtg_queue_fire_dist_far;

    //	float			m_snp_queue_fire_dist_close;
    float m_snp_queue_fire_dist_med;
    float m_snp_queue_fire_dist_far;

    //	float			m_mchg_queue_fire_dist_close;
    float m_mchg_queue_fire_dist_med;
    float m_mchg_queue_fire_dist_far;

    //	float			m_auto_queue_fire_dist_close;
    float m_auto_queue_fire_dist_med;
    float m_auto_queue_fire_dist_far;

public:
    IC u32 pstl_min_queue_size_far() const;
    IC u32 pstl_max_queue_size_far() const;
    IC u32 pstl_min_queue_interval_far() const;
    IC u32 pstl_max_queue_interval_far() const;

    IC u32 pstl_min_queue_size_medium() const;
    IC u32 pstl_max_queue_size_medium() const;
    IC u32 pstl_min_queue_interval_medium() const;
    IC u32 pstl_max_queue_interval_medium() const;

    IC u32 pstl_min_queue_size_close() const;
    IC u32 pstl_max_queue_size_close() const;
    IC u32 pstl_min_queue_interval_close() const;
    IC u32 pstl_max_queue_interval_close() const;

    IC u32 shtg_min_queue_size_far() const;
    IC u32 shtg_max_queue_size_far() const;
    IC u32 shtg_min_queue_interval_far() const;
    IC u32 shtg_max_queue_interval_far() const;

    IC u32 shtg_min_queue_size_medium() const;
    IC u32 shtg_max_queue_size_medium() const;
    IC u32 shtg_min_queue_interval_medium() const;
    IC u32 shtg_max_queue_interval_medium() const;

    IC u32 shtg_min_queue_size_close() const;
    IC u32 shtg_max_queue_size_close() const;
    IC u32 shtg_min_queue_interval_close() const;
    IC u32 shtg_max_queue_interval_close() const;

    IC u32 snp_min_queue_size_far() const;
    IC u32 snp_max_queue_size_far() const;
    IC u32 snp_min_queue_interval_far() const;
    IC u32 snp_max_queue_interval_far() const;

    IC u32 snp_min_queue_size_medium() const;
    IC u32 snp_max_queue_size_medium() const;
    IC u32 snp_min_queue_interval_medium() const;
    IC u32 snp_max_queue_interval_medium() const;

    IC u32 snp_min_queue_size_close() const;
    IC u32 snp_max_queue_size_close() const;
    IC u32 snp_min_queue_interval_close() const;
    IC u32 snp_max_queue_interval_close() const;

    IC u32 mchg_min_queue_size_far() const;
    IC u32 mchg_max_queue_size_far() const;
    IC u32 mchg_min_queue_interval_far() const;
    IC u32 mchg_max_queue_interval_far() const;

    IC u32 mchg_min_queue_size_medium() const;
    IC u32 mchg_max_queue_size_medium() const;
    IC u32 mchg_min_queue_interval_medium() const;
    IC u32 mchg_max_queue_interval_medium() const;

    IC u32 mchg_min_queue_size_close() const;
    IC u32 mchg_max_queue_size_close() const;
    IC u32 mchg_min_queue_interval_close() const;
    IC u32 mchg_max_queue_interval_close() const;

    IC u32 auto_min_queue_size_far() const;
    IC u32 auto_max_queue_size_far() const;
    IC u32 auto_min_queue_interval_far() const;
    IC u32 auto_max_queue_interval_far() const;

    IC u32 auto_min_queue_size_medium() const;
    IC u32 auto_max_queue_size_medium() const;
    IC u32 auto_min_queue_interval_medium() const;
    IC u32 auto_max_queue_interval_medium() const;

    IC u32 auto_min_queue_size_close() const;
    IC u32 auto_max_queue_size_close() const;
    IC u32 auto_min_queue_interval_close() const;
    IC u32 auto_max_queue_interval_close() const;

    //	IC		float						pstl_queue_fire_dist_close		() const;
    IC float pstl_queue_fire_dist_med() const;
    IC float pstl_queue_fire_dist_far() const;

    //	IC		float						shtg_queue_fire_dist_close		() const;
    IC float shtg_queue_fire_dist_med() const;
    IC float shtg_queue_fire_dist_far() const;

    //	IC		float						snp_queue_fire_dist_close		() const;
    IC float snp_queue_fire_dist_med() const;
    IC float snp_queue_fire_dist_far() const;

    //	IC		float						mchg_queue_fire_dist_close		() const;
    IC float mchg_queue_fire_dist_med() const;
    IC float mchg_queue_fire_dist_far() const;

    //	IC		float						auto_queue_fire_dist_close		() const;
    IC float auto_queue_fire_dist_med() const;
    IC float auto_queue_fire_dist_far() const;

public:
    typedef fastdelegate::FastDelegate<void(const CCoverPoint*, const CCoverPoint*)> on_best_cover_changed_delegate;
    typedef fastdelegate::FastDelegate<bool(SHit const*)> HitCallback;

private:
    typedef xr_vector<on_best_cover_changed_delegate> cover_delegates;

private:
    cover_delegates m_cover_delegates;
    const CCoverPoint* m_best_cover;
    float m_best_cover_value;
    bool m_best_cover_actual;
    bool m_best_cover_can_try_advance;
    const CCoverPoint* m_best_cover_advance_cover;

public:
    XRGAMEPLAY_API const CCoverPoint* find_best_cover(const Fvector& position_to_cover_from);

private:
    XRGAMEPLAY_API float best_cover_value(const Fvector& position_to_cover_from);
    XRGAMEPLAY_API void compute_enemy_distances(float& minimum_enemy_distance, float& maximum_enemy_distance);
    XRGAMEPLAY_API void update_best_cover_actuality(const Fvector& position_to_cover_from);
    XRGAMEPLAY_API void on_best_cover_changed(const CCoverPoint* new_cover, const CCoverPoint* old_cover);

public:
    XRGAMEPLAY_API void best_cover_invalidate();
    XRGAMEPLAY_API void best_cover_can_try_advance();
    XRGAMEPLAY_API const CCoverPoint* best_cover(const Fvector& position_to_cover_from);
    IC CCoverPoint const* const& current_best_cover() const;

public:
    XRGAMEPLAY_API void subscribe_on_best_cover_changed(const on_best_cover_changed_delegate& delegate);
    XRGAMEPLAY_API void unsubscribe_on_best_cover_changed(const on_best_cover_changed_delegate& delegate);

public:
    XRGAMEPLAY_API virtual void on_enemy_change(const CEntityAlive* enemy);
    XRGAMEPLAY_API virtual void on_restrictions_change();
    XRGAMEPLAY_API void on_cover_blocked(const CCoverPoint* cover);
    XRGAMEPLAY_API void on_danger_location_add(const CDangerLocation& location);
    XRGAMEPLAY_API void on_danger_location_remove(const CDangerLocation& location);

public:
    XRGAMEPLAY_API void wounded(bool value);
    XRGAMEPLAY_API bool wounded(const CRestrictedObject* object) const;
    XRGAMEPLAY_API IC bool wounded() const;

    // throwing grenades
private:
    // actuality parameters
    bool m_throw_actual;
    Fvector m_computed_object_position;
    Fvector m_computed_object_direction;
    // target parameters
    Fvector m_throw_target_position;
    IGameObject* m_throw_ignore_object;
    // computed
    Fvector m_throw_position;
    Fvector m_throw_velocity;
    // collision prediction
    Fvector m_throw_collide_position;
    bool m_throw_enabled;

    u32 m_last_throw_time;
    u32 m_throw_time_interval;

#ifdef DEBUG
    xr_vector<trajectory_pick> m_throw_picks;
    xr_vector<Fvector> m_throw_collide_tris;
#endif // DEBUG

public:
    IC const bool& throw_enabled();

private:
    bool m_can_throw_grenades;

public:
    IC const bool& can_throw_grenades() const;
    IC void can_throw_grenades(const bool& value);

private:
    XRGAMEPLAY_API bool throw_check_error(
        float low, float high, const Fvector& start, const Fvector& velocity, const Fvector& gravity);
    XRGAMEPLAY_API void check_throw_trajectory(const float& throw_time);
    XRGAMEPLAY_API void throw_target_impl(const Fvector& position, IGameObject* throw_ignore_object);
    XRGAMEPLAY_API void compute_throw_miss(u32 const vertex_id);

public:
    XRGAMEPLAY_API virtual bool use_default_throw_force();
    XRGAMEPLAY_API virtual float missile_throw_force();
    XRGAMEPLAY_API virtual bool use_throw_randomness();
    XRGAMEPLAY_API void throw_target(const Fvector& position, IGameObject* throw_ignore_object);
    XRGAMEPLAY_API void throw_target(const Fvector& position, u32 const vertex_id, IGameObject* throw_ignore_object);
    XRGAMEPLAY_API IC const Fvector& throw_target() const;
    XRGAMEPLAY_API void update_throw_params();
    XRGAMEPLAY_API void on_throw_completed();
    IC const u32& last_throw_time() const;

#ifdef DEBUG
public:
    XRGAMEPLAY_API void dbg_draw_vision();
    XRGAMEPLAY_API void dbg_draw_visibility_rays();
    // net1251 (G1b.19): отладка сталкера - тела в домене (ai_stalker_debug.cpp: актёр, HUD), механизм зовёт через
    // stalker_debug_hooks (указатели на члены)
    void OnHUDDraw_domain(u32 context_id, CCustomHUD* hud, IRenderable* root);
    void OnRender_domain();
    void debug_text_domain();
    void dbg_draw_vision_domain();
    void dbg_draw_visibility_rays_domain();
#endif

    //////////////////////////////////////////////////////////////////////////
    // Critical Wounds
    //////////////////////////////////////////////////////////////////////////
private:
    XRGAMEPLAY_API virtual void load_critical_wound_bones();
    XRGAMEPLAY_API virtual bool critical_wound_external_conditions_suitable();
    XRGAMEPLAY_API virtual void critical_wounded_state_start();

    XRGAMEPLAY_API void fill_bones_body_parts(LPCSTR bone_id, const ECriticalWoundType& wound_type);

public:
    typedef xr_vector<float> CRITICAL_WOUND_WEIGHTS;

private:
    CRITICAL_WOUND_WEIGHTS m_critical_wound_weights;

public:
    XRGAMEPLAY_API bool critically_wounded();
    IC const CRITICAL_WOUND_WEIGHTS& critical_wound_weights() const;

private:
    XRGAMEPLAY_API bool can_cry_enemy_is_wounded() const;
    XRGAMEPLAY_API void on_critical_wound_initiator(const CAI_Stalker* critically_wounded);
    XRGAMEPLAY_API void on_enemy_wounded_or_killed(const CAI_Stalker* wounded_or_killed);
    XRGAMEPLAY_API void notify_on_wounded_or_killed(IGameObject* object);
    XRGAMEPLAY_API void notify_on_wounded_or_killed();
    XRGAMEPLAY_API void remove_critical_hit();
    //////////////////////////////////////////////////////////////////////////
private:
    bool m_registered_in_combat_on_migration;

public:
    XRGAMEPLAY_API virtual void on_before_change_team();
    XRGAMEPLAY_API virtual void on_after_change_team();

public:
    XRGAMEPLAY_API virtual void create_anim_mov_ctrl(CBlend* b, Fmatrix* start_pose, bool local_animation);
    XRGAMEPLAY_API virtual void destroy_anim_mov_ctrl();

private:
    bool m_can_select_items;

public:
    IC const u32& throw_time_interval() const;
    IC void throw_time_interval(const u32& value);

public:
    XRGAMEPLAY_API bool too_far_to_kill_enemy(const Fvector& position);

public:
    XRGAMEPLAY_API virtual float shedule_Scale() const;

private:
    bool m_sniper_update_rate;
    bool m_sniper_fire_mode;

public:
    IC void sniper_update_rate(bool value);
    IC bool sniper_update_rate() const;
    IC void sniper_fire_mode(bool value);
    IC bool sniper_fire_mode() const;

private:
    shared_str m_aim_bone_id;

public:
    XRGAMEPLAY_API void aim_bone_id(shared_str const& bone_id);
    XRGAMEPLAY_API shared_str const& aim_bone_id() const;
    XRGAMEPLAY_API void aim_target(Fvector& result, const CGameObject* object);

private:
    HitCallback m_hit_callback;

public:
    IC void hit_callback(HitCallback const& callback);
    XRGAMEPLAY_API void use_smart_covers_only(bool value);
    XRGAMEPLAY_API bool use_smart_covers_only() const;

public:
    typedef fastdelegate::FastDelegate<void(Fmatrix&)> EyeMatrixCallback;

private:
    XRGAMEPLAY_API virtual bool AlwaysTheCrow();

public:
    IC void take_items_enabled(bool value);
    IC bool take_items_enabled() const;

    IC void death_sound_enabled(bool value);
    IC bool death_sound_enabled() const;

private:
    bool m_take_items_enabled;
    bool m_death_sound_enabled;

public:
    XRGAMEPLAY_API smart_cover::cover const* get_current_smart_cover();
    XRGAMEPLAY_API smart_cover::loophole const* get_current_loophole();
    XRGAMEPLAY_API bool can_fire_right_now();

public:
    typedef xr_vector<IGameObject*> ignored_touched_objects_type;
    inline ignored_touched_objects_type& ignored_touched_objects() { return m_ignored_touched_objects; }
    XRGAMEPLAY_API void generate_take_event(IGameObject const* const object) const;

private:
    ignored_touched_objects_type m_ignored_touched_objects;

    DECLARE_SCRIPT_REGISTER_FUNCTION_API(XRGAMEPLAY_API, CGameObject, CScriptActionPlannerExport); // net1257: узел - в ai_stalker_script.cpp

public:
    // Шаг 8a: две стороны одного сталкера. simulate() - всё, что решает
    // (схемы, планировщик, осязание, ключевой кадр в NET); playback_tick() -
    // клиентский тик марионетки. Перепись сторон печатается раз в 3000 тиков
    // и на net_Stop, счётчики накопительные за процесс. См. ai_stalker.cpp.
    XRGAMEPLAY_API void simulate(u32 DT);
    XRGAMEPLAY_API void playback_tick(u32 DT);
    XRGAMEPLAY_API static void report_side_census(pcstr when);

private:
    // Биндер схем приостановлен ключом ai_stalker_remote именно нами, а не
    // кем-то ещё; только в этом случае мы его и возвращаем.
    bool m_binder_suspended_by_remote;
    // Последнее записанное в трассу действие планировщика, u32(-1) = ещё нет.
    u32 m_trace_last_action;

public:
    // Марионетка: активный слот инвентаря с хоста (предмет в руках); 0xff -
    // пусто. Пока только хранится - см. net_Import.
    u8 m_puppet_active_slot{0xff};
    XRGAMEPLAY_API void report_animation_census(pcstr side, u32 legs, u32 torso);
};

#include "ai_stalker_inline.h"

// net1249 (G1b.17): таблица тел CAI_Stalker в домене (экземпляр - objects/base/domain_hooks.cpp)
struct stalker_alife_hooks_t
{
    bool (CAI_Stalker::*can_take)(CInventoryItem const* item){};
    void (CAI_Stalker::*on_after_take)(const CGameObject* object){};
    bool (CAI_Stalker::*AllowItemToTrade)(CInventoryItem const* item, const SInvItemPlace& place) const{};
};
extern XRGAMEPLAY_DATA stalker_alife_hooks_t stalker_alife_hooks;

#ifdef DEBUG
// net1251 (G1b.19): таблица отладки сталкера (экземпляр - ai_stalker.cpp, заполняет ai_stalker_debug.cpp)
struct stalker_debug_hooks_t
{
    void (CAI_Stalker::*OnHUDDraw)(u32 context_id, CCustomHUD* hud, IRenderable* root){};
    void (CAI_Stalker::*OnRender)(){};
    void (CAI_Stalker::*debug_text)(){};
    void (CAI_Stalker::*dbg_draw_vision)(){};
    void (CAI_Stalker::*dbg_draw_visibility_rays)(){};
    void (*restore_actor)(){};
    void (*try_change_current_entity)(){};
};
extern XRGAMEPLAY_DATA stalker_debug_hooks_t stalker_debug_hooks;
#endif
