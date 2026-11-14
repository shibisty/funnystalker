////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_ALife.h
//  Created     : 19.09.2002
//  Modified    : 04.06.2003
//  Author      : Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//  Description : Server objects monsters for ALife simulator
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)
#ifndef xrServer_Objects_ALife_MonstersH
#define xrServer_Objects_ALife_MonstersH

#include "xrServer_Objects_ALife.h"
#include "xrServer_Objects_ALife_Items.h"
#include "character_info_defs.h"
#include "Core/xrCore/Containers/AssociativeVector.hpp"
#include "alife_movement_manager_holder.h"
#include "Core/xrCore/common/misc_math_types.h"

class CALifeMonsterBrain;
class CALifeHumanBrain;
class CALifeOnlineOfflineGroupBrain;

#pragma warning(push)
#pragma warning(disable : 4005)

class CSE_ALifeTraderAbstract
{
public:
    enum eTraderFlags
    {
        eTraderFlagInfiniteAmmo = u32(1) << 0,
        eTraderFlagDummy = u32(-1),
    };
    //  float                           m_fCumulativeItemMass;
    //  int                             m_iCumulativeItemVolume;
    u32 m_dwMoney;
    float m_fMaxItemMass;
    Flags32 m_trader_flags;

////////////////////////////////////////////////////
// character profile info
#ifndef AI_COMPILER
    XRGAMEPLAY_API shared_str character_profile();
    XRGAMEPLAY_API void set_character_profile(shared_str);
    XRGAMEPLAY_API shared_str specific_character();
    XRGAMEPLAY_API void set_specific_character(shared_str);
#endif

    CHARACTER_COMMUNITY_INDEX m_community_index;
    CHARACTER_REPUTATION_VALUE m_reputation;
    CHARACTER_RANK_VALUE m_rank;
    xr_string m_character_name;
    shared_str m_icon_name;

    bool m_deadbody_can_take;
    bool m_deadbody_closed;

#ifdef XRGAME_EXPORTS
    //для работы с relation system
    XRGAMEPLAY_API u16 object_id() const;
    XRGAMEPLAY_API CHARACTER_COMMUNITY_INDEX Community() const;
    XRGAMEPLAY_API LPCSTR CommunityName() const;
    XRGAMEPLAY_API CHARACTER_RANK_VALUE Rank();
    XRGAMEPLAY_API CHARACTER_REPUTATION_VALUE Reputation();
    XRGAMEPLAY_API void SetRank(CHARACTER_RANK_VALUE val);

#endif

    shared_str m_sCharacterProfile;
    shared_str m_SpecificCharacter;

    //буферный вектор проверенных персонажей
    xr_vector<shared_str> m_CheckedCharacters;
    xr_vector<shared_str> m_DefaultCharacters;

public:
    XRGAMEPLAY_API CSE_ALifeTraderAbstract(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeTraderAbstract();
    // we need this to prevent virtual inheritance :-(
    virtual CSE_Abstract* base() = 0;
    virtual const CSE_Abstract* base() const = 0;
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    virtual CSE_Abstract* cast_abstract() { return nullptr; };
    virtual CSE_ALifeTraderAbstract* cast_trader_abstract() { return this; };
    // end of the virtual inheritance dependant code
    XRGAMEPLAY_API void OnChangeProfile(PropValue* sender);

#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void add_online(const bool& update_registries);
    XRGAMEPLAY_API virtual void add_offline(const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries);
#if 0 // def DEBUG
            XRGAMEPLAY_API bool                    check_inventory_consistency ();
#endif
    XRGAMEPLAY_API void vfInitInventory();
    XRGAMEPLAY_API virtual void spawn_supplies();
#endif
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeTrader : public CSE_ALifeDynamicObjectVisual, public CSE_ALifeTraderAbstract
{
    using inherited1 = CSE_ALifeDynamicObjectVisual;
    using inherited2 = CSE_ALifeTraderAbstract;

public:
    XRGAMEPLAY_API CSE_ALifeTrader(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeTrader();
    XRGAMEPLAY_API virtual bool interactive() const /* noexcept */;
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    virtual bool natural_weapon() const { return false; }
    virtual bool natural_detector() const { return false; }
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API u32 dwfGetItemCost(CSE_ALifeInventoryItem* tpALifeInventoryItem);
    XRGAMEPLAY_API virtual void spawn_supplies();
    XRGAMEPLAY_API virtual void add_online(const bool& update_registries);
    XRGAMEPLAY_API virtual void add_offline(const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries);
#endif
#ifdef DEBUG
    XRGAMEPLAY_API virtual bool match_configuration() const /* noexcept */;
#endif
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeTraderAbstract* cast_trader_abstract() { return this; };
    virtual CSE_ALifeTrader* cast_trader() { return this; };
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeDynamicObjectVisual, CSE_ALifeTraderAbstract); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeCustomZone : public CSE_ALifeSpaceRestrictor
{
    using inherited = CSE_ALifeSpaceRestrictor;

public:
    bool has_spawn_properties() const override { return true; } // net1279
    XRGAMEPLAY_API void copy_spawn_properties(const CSE_Abstract& source) override;
    f32 m_maxPower;
    ALife::EHitType m_tHitType;
    u32 m_owner_id;
    u32 m_enabled_time;
    u32 m_disabled_time;
    u32 m_start_time_shift;

    XRGAMEPLAY_API CSE_ALifeCustomZone(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeCustomZone();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeDynamicObject, CSE_Shape); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeAnomalousZone : public CSE_ALifeCustomZone
{
    typedef CSE_ALifeCustomZone inherited;

public:
    bool has_spawn_properties() const override { return true; } // net1279
    XRGAMEPLAY_API void copy_spawn_properties(const CSE_Abstract& source) override;
    CSE_ALifeItemWeapon* m_tpCurrentBestWeapon;
    float m_offline_interactive_radius;
    u32 m_artefact_position_offset;
    u16 m_artefact_spawn_count;

    XRGAMEPLAY_API CSE_ALifeAnomalousZone(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeAnomalousZone();
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeAnomalousZone* cast_anomalous_zone() { return this; };
    XRGAMEPLAY_API virtual u32 ef_anomaly_type() const;
    XRGAMEPLAY_API virtual u32 ef_weapon_type() const;
    XRGAMEPLAY_API virtual u32 ef_creature_type() const;
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API void spawn_artefacts();
    XRGAMEPLAY_API virtual void on_spawn();
    XRGAMEPLAY_API virtual CSE_ALifeItemWeapon* tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower);
    XRGAMEPLAY_API virtual ALife::EMeetActionType tfGetActionType(
        CSE_ALifeSchedulable* tpALifeSchedulable, int iGroupIndex, bool bMutualDetection);
    XRGAMEPLAY_API virtual bool bfActive();
    XRGAMEPLAY_API virtual CSE_ALifeDynamicObject* tpfGetBestDetector();
    XRGAMEPLAY_API virtual bool keep_saved_data_anyway() const /* noexcept */;
#endif
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeCustomZone); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeTorridZone : public CSE_ALifeCustomZone, public CSE_Motion
{
    using inherited1 = CSE_ALifeCustomZone;
    using inherited2 = CSE_Motion;

public:
    XRGAMEPLAY_API CSE_ALifeTorridZone(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeTorridZone();
    XRGAMEPLAY_API virtual CSE_Motion* motion();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeCustomZone, CSE_Motion); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeZoneVisual : public CSE_ALifeAnomalousZone, public CSE_Visual
{
    using inherited1 = CSE_ALifeAnomalousZone;
    using inherited2 = CSE_Visual;

public:
    bool has_spawn_properties() const override { return true; } // net1279
    XRGAMEPLAY_API void copy_spawn_properties(const CSE_Abstract& source) override;
    shared_str attack_animation;
    XRGAMEPLAY_API CSE_ALifeZoneVisual(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeZoneVisual();
    XRGAMEPLAY_API virtual CSE_Visual* visual();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeAnomalousZone, CSE_Visual); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeCreatureAbstract : public CSE_ALifeDynamicObjectVisual
{
    using inherited = CSE_ALifeDynamicObjectVisual;

private:
    float fHealth;
    ALife::_OBJECT_ID m_killer_id;

public:
    u8 s_team;
    u8 s_squad;
    u8 s_group;

    float m_fMorale;
    float m_fAccuracy;
    float m_fIntelligence;

    u32 timestamp; // server(game) timestamp
    u8 flags;
    float o_model; // model yaw
    SRotation o_torso; // torso in world coords
    bool m_bDeathIsProcessed;

    xr_vector<ALife::_OBJECT_ID> m_dynamic_out_restrictions;
    xr_vector<ALife::_OBJECT_ID> m_dynamic_in_restrictions;

    u32 m_ef_creature_type;
    u32 m_ef_weapon_type;
    u32 m_ef_detector_type;

    ALife::_TIME_ID m_game_death_time;

    XRGAMEPLAY_API CSE_ALifeCreatureAbstract(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeCreatureAbstract();
    XRGAMEPLAY_API virtual u8 g_team();
    XRGAMEPLAY_API virtual u8 g_squad();
    XRGAMEPLAY_API virtual u8 g_group();

    IC float get_health() const { return fHealth; }
    IC ALife::_OBJECT_ID get_killer_id() const { return m_killer_id; }
    XRGAMEPLAY_API void set_health(float const health_value);
    XRGAMEPLAY_API void set_killer_id(ALife::_OBJECT_ID const killer_id);

    IC bool g_Alive() const { return (get_health() > 0.f); }
    XRGAMEPLAY_API virtual bool used_ai_locations() const /* noexcept */;
    XRGAMEPLAY_API virtual bool can_switch_online() const /* noexcept */;
    XRGAMEPLAY_API virtual bool can_switch_offline() const /* noexcept */;
    XRGAMEPLAY_API virtual u32 ef_creature_type() const;
    XRGAMEPLAY_API virtual u32 ef_weapon_type() const;
    XRGAMEPLAY_API virtual u32 ef_detector_type() const;
    virtual CSE_ALifeCreatureAbstract* cast_creature_abstract() { return this; };
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void on_death(CSE_Abstract* killer);
    XRGAMEPLAY_API virtual void on_spawn();
#endif
#ifdef DEBUG
    XRGAMEPLAY_API virtual bool match_configuration() const /* noexcept */;
#endif
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeDynamicObjectVisual); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeMonsterAbstract : public CSE_ALifeCreatureAbstract,
                                 public CSE_ALifeSchedulable,
                                 public CMovementManagerHolder
{
    using inherited1 = CSE_ALifeCreatureAbstract;
    using inherited2 = CSE_ALifeSchedulable;
    using inherited3 = CMovementManagerHolder;

public:
    float m_fMaxHealthValue;
    float m_fRetreatThreshold;
    float m_fEyeRange;
    float m_fHitPower;
    ALife::EHitType m_tHitType;
    shared_str m_out_space_restrictors;
    shared_str m_in_space_restrictors;
    svector<float, ALife::eHitTypeMax> m_fpImmunityFactors;

    ALife::_OBJECT_ID m_smart_terrain_id;

    //---------------------------------------------------------
    // bool if monster under smart terrain and currently executes task
    // if monster on the way then (m_smart_terrain_id != ALife::INVALID_TERRAIN_ID) && (!m_task_reached)
    bool m_task_reached;
    //---------------------------------------------------------

    int m_rank;

    ALife::_TIME_ID m_stay_after_death_time_interval;

public:
    ALife::_OBJECT_ID m_group_id;

public:
    XRGAMEPLAY_API CSE_ALifeMonsterAbstract(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeMonsterAbstract();
    IC float g_MaxHealth() const { return m_fMaxHealthValue; }
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeSchedulable* cast_schedulable() { return this; };
    virtual CSE_ALifeMonsterAbstract* cast_monster_abstract() { return this; };
    // Сервер шлёт обновления только "относящимся к сети" сущностям; раньше это
    // были одни актёры (в мультиплеере других существ нет). Второму игроку
    // одиночной игры нужны и монстры, и сталкеры хоста.
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    IC CALifeMonsterBrain& brain() const
    {
        VERIFY(m_brain);
        return (*m_brain);
    }
    XRGAMEPLAY_API virtual CALifeMonsterBrain* create_brain();
    XRGAMEPLAY_API virtual u32 ef_creature_type() const;
    XRGAMEPLAY_API virtual u32 ef_weapon_type() const;
    XRGAMEPLAY_API virtual u32 ef_detector_type() const;

    IC int Rank() { return m_rank; }
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API void kill();
    XRGAMEPLAY_API bool has_detector();
#endif // #ifdef XRGAME_EXPORTS

#ifndef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void update(){};
#else
    XRGAMEPLAY_API virtual void update();
    XRGAMEPLAY_API virtual CSE_ALifeItemWeapon* tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower);
    XRGAMEPLAY_API virtual ALife::EMeetActionType tfGetActionType(
        CSE_ALifeSchedulable* tpALifeSchedulable, int iGroupIndex, bool bMutualDetection);
    XRGAMEPLAY_API virtual bool bfActive();
    XRGAMEPLAY_API virtual CSE_ALifeDynamicObject* tpfGetBestDetector();
    virtual void vfDetachAll(bool bFictitious = false){};
    XRGAMEPLAY_API void vfCheckForPopulationChanges();
    XRGAMEPLAY_API virtual void add_online(const bool& update_registries);
    XRGAMEPLAY_API virtual void add_offline(const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries);
    XRGAMEPLAY_API virtual void on_register();
    XRGAMEPLAY_API virtual void on_unregister();
    XRGAMEPLAY_API virtual Fvector draw_level_position() const;
    XRGAMEPLAY_API virtual bool redundant() const;
    XRGAMEPLAY_API virtual void on_location_change() const;
    virtual CSE_ALifeDynamicObject const& get_object() const { return *this; }
    virtual CSE_ALifeDynamicObject& get_object() { return *this; }

#endif
    XRGAMEPLAY_API virtual bool need_update(CSE_ALifeDynamicObject* object);

private:
    CALifeMonsterBrain* m_brain;

public:
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeCreatureAbstract, CSE_ALifeSchedulable); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeCreatureActor : public CSE_ALifeCreatureAbstract, public CSE_ALifeTraderAbstract, public CSE_PHSkeleton
{
    using inherited1 = CSE_ALifeCreatureAbstract;
    using inherited2 = CSE_ALifeTraderAbstract;
    using inherited3 = CSE_PHSkeleton;

public:
    u16 mstate;
    Fvector accel;
    Fvector velocity;
    //  float                           fArmor;
    float fRadiation;
    u8 weapon;
    ///////////////////////////////////////////
    u16 m_u16NumItems;
    u16 m_holderID;
    //  DEF_DEQUE       (PH_STATES, SPHNetState);
    SPHNetState m_AliveState;
    //  PH_STATES                       m_DeadStates;

    // статический массив - 6 float(вектора пределов квантизации) + m_u16NumItems*(7 u8) (позиция и поворот кости)
    u8 m_BoneDataSize;
    char m_DeadBodyData[1024];
    ///////////////////////////////////////////
    XRGAMEPLAY_API CSE_ALifeCreatureActor(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeCreatureActor();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    XRGAMEPLAY_API virtual void load(NET_Packet& tNetPacket);
    virtual bool can_save() const /* noexcept */ { return true; }
    virtual bool natural_weapon() const { return false; }
    virtual bool natural_detector() const { return false; }
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void spawn_supplies();
    XRGAMEPLAY_API virtual void add_online(const bool& update_registries);
    XRGAMEPLAY_API virtual void add_offline(const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries);
#endif
#ifdef DEBUG
    XRGAMEPLAY_API virtual bool match_configuration() const /* noexcept */;
#endif
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeTraderAbstract* cast_trader_abstract() { return this; };
public:
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeCreatureAbstract, CSE_ALifeTraderAbstract, CSE_PHSkeleton); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeCreatureCrow : public CSE_ALifeCreatureAbstract
{
    using inherited = CSE_ALifeCreatureAbstract;

public:
    XRGAMEPLAY_API CSE_ALifeCreatureCrow(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeCreatureCrow();
    XRGAMEPLAY_API virtual bool used_ai_locations() const /* noexcept */;
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeCreatureAbstract); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeCreaturePhantom : public CSE_ALifeCreatureAbstract
{
    using inherited = CSE_ALifeCreatureAbstract;

public:
    XRGAMEPLAY_API CSE_ALifeCreaturePhantom(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeCreaturePhantom();
    XRGAMEPLAY_API virtual bool used_ai_locations() const /* noexcept */;
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeCreatureAbstract); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeMonsterRat : public CSE_ALifeMonsterAbstract, public CSE_ALifeInventoryItem
{
    using inherited1 = CSE_ALifeMonsterAbstract;
    using inherited2 = CSE_ALifeInventoryItem;

public:
    // Personal characteristics:
    float fEyeFov;
    float fEyeRange;
    float fMinSpeed;
    float fMaxSpeed;
    float fAttackSpeed;
    float fMaxPursuitRadius;
    float fMaxHomeRadius;
    // morale
    float fMoraleSuccessAttackQuant;
    float fMoraleDeathQuant;
    float fMoraleFearQuant;
    float fMoraleRestoreQuant;
    u16 u16MoraleRestoreTimeInterval;
    float fMoraleMinValue;
    float fMoraleMaxValue;
    float fMoraleNormalValue;
    // attack
    float fHitPower;
    u16 u16HitInterval;
    float fAttackDistance;
    float fAttackAngle;
    float fAttackSuccessProbability;

    XRGAMEPLAY_API CSE_ALifeMonsterRat(LPCSTR caSection); // constructor for variable initialization
    XRGAMEPLAY_API virtual ~CSE_ALifeMonsterRat();
    XRGAMEPLAY_API virtual bool bfUseful();
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeInventoryItem* cast_inventory_item() { return this; };
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeMonsterAbstract, CSE_ALifeInventoryItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeMonsterZombie : public CSE_ALifeMonsterAbstract
{
    using inherited = CSE_ALifeMonsterAbstract;

public:
    // Personal characteristics:
    float fEyeFov;
    float fEyeRange;
    float fMinSpeed;
    float fMaxSpeed;
    float fAttackSpeed;
    float fMaxPursuitRadius;
    float fMaxHomeRadius;
    // attack
    float fHitPower;
    u16 u16HitInterval;
    float fAttackDistance;
    float fAttackAngle;

    XRGAMEPLAY_API CSE_ALifeMonsterZombie(LPCSTR caSection); // constructor for variable initialization
    XRGAMEPLAY_API virtual ~CSE_ALifeMonsterZombie();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeMonsterAbstract); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeMonsterBase : public CSE_ALifeMonsterAbstract, public CSE_PHSkeleton
{
    using inherited1 = CSE_ALifeMonsterAbstract;
    using inherited2 = CSE_PHSkeleton;

public:
    u16 m_spec_object_id;

    // net132: кадр анимации для клиента-марионетки. Три слота
    // CControlAnimation (global, legs, torso) готовым MotionID::val и
    // скорость глобального слота; u32(-1) - слот пуст. Только UPDATE, в сейв
    // не идёт. Живёт здесь, а не в CSE_ALifeMonsterAbstract: тот общий со
    // сталкерами, у которых свой кодек на пять слотов.
    u32 m_puppet_animation[3]{u32(-1), u32(-1), u32(-1)};
    u8 m_puppet_animation_seq[3]{0, 0, 0}; // net151: номера запусков слотов
    float m_puppet_animation_speed{-1.f};

    XRGAMEPLAY_API CSE_ALifeMonsterBase(LPCSTR caSection); // constructor for variable initialization
    XRGAMEPLAY_API virtual ~CSE_ALifeMonsterBase();
    XRGAMEPLAY_API virtual void load(NET_Packet& tNetPacket);
    virtual CSE_Abstract* cast_abstract() { return this; }
    virtual void spawn_supplies(LPCSTR) {}
    virtual void spawn_supplies() {}
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void on_spawn();
    XRGAMEPLAY_API virtual void add_online(const bool& update_registries);
    XRGAMEPLAY_API virtual void add_offline(const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries);
#endif // XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeMonsterAbstract, CSE_PHSkeleton); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifePsyDogPhantom : public CSE_ALifeMonsterBase
{
    using inherited = CSE_ALifeMonsterBase;

public:
    XRGAMEPLAY_API CSE_ALifePsyDogPhantom(LPCSTR caSection); // constructor for variable initialization
    XRGAMEPLAY_API virtual ~CSE_ALifePsyDogPhantom();
    virtual CSE_Abstract* cast_abstract() { return this; }
    virtual bool bfActive() { return false; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeMonsterBase); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeHumanAbstract : public CSE_ALifeTraderAbstract, public CSE_ALifeMonsterAbstract
{
    using inherited1 = CSE_ALifeTraderAbstract;
    using inherited2 = CSE_ALifeMonsterAbstract;

public:
    XRGAMEPLAY_API CSE_ALifeHumanAbstract(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeHumanAbstract();
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeTraderAbstract* cast_trader_abstract() { return this; };
    virtual CSE_ALifeHumanAbstract* cast_human_abstract() { return this; };
    virtual bool natural_weapon() const { return false; }
    virtual bool natural_detector() const { return false; }
    IC CALifeHumanBrain& brain() const
    {
        VERIFY(m_brain);
        return (*m_brain);
    }
    XRGAMEPLAY_API virtual CALifeMonsterBrain* create_brain();

#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual void update();
    XRGAMEPLAY_API virtual CSE_ALifeItemWeapon* tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower);
    XRGAMEPLAY_API virtual bool bfPerformAttack();
    XRGAMEPLAY_API virtual void vfUpdateWeaponAmmo();
    XRGAMEPLAY_API virtual void vfProcessItems();
    XRGAMEPLAY_API virtual void vfAttachItems(ALife::ETakeType tTakeType = ALife::eTakeTypeAll);
    XRGAMEPLAY_API virtual ALife::EMeetActionType tfGetActionType(
        CSE_ALifeSchedulable* tpALifeSchedulable, int iGroupIndex, bool bMutualDetection);
    XRGAMEPLAY_API virtual CSE_ALifeDynamicObject* tpfGetBestDetector();
    XRGAMEPLAY_API virtual void vfDetachAll(bool bFictitious = false);
    XRGAMEPLAY_API virtual void spawn_supplies();
    XRGAMEPLAY_API virtual void on_register();
    XRGAMEPLAY_API virtual void on_unregister();
    XRGAMEPLAY_API virtual void add_online(const bool& update_registries);
    XRGAMEPLAY_API virtual void add_offline(const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries);
#endif

private:
    CALifeHumanBrain* m_brain;

public:
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeTraderAbstract, CSE_ALifeMonsterAbstract); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeHumanStalker : public CSE_ALifeHumanAbstract, public CSE_PHSkeleton
{
    using inherited1 = CSE_ALifeHumanAbstract;
    using inherited2 = CSE_PHSkeleton;

public:
    shared_str m_start_dialog;
    // Состояние движения для марионетки на другом клиенте (шаг 8, дискретное
    // состояние): по нему её менеджер анимаций выбирает ноги без планировщика.
    // Идёт только в UPDATE, в сейв не попадает.
    u8 m_puppet_body_state{1}; // eBodyStateStand
    u8 m_puppet_movement_type{2}; // eMovementTypeStand
    u8 m_puppet_mental_state{1}; // eMentalStateFree
    // Анимации по пяти слотам менеджера (global, head, torso, legs, script) -
    // готовый выбор хоста, MotionID::val; u32(-1) - слот пуст. И активный
    // слот инвентаря (предмет в руках), 0xff - пусто.
    u32 m_puppet_animation[5]{u32(-1), u32(-1), u32(-1), u32(-1), u32(-1)};
    u8 m_puppet_active_slot{0xff};
    // Присоединённые предметы (гитара, еда, бутылка - CAttachableItem с
    // enable(true) у хоста): идентификаторы, не больше четырёх.
    u8 m_puppet_attached_count{0};
    u16 m_puppet_attached[4]{};

    XRGAMEPLAY_API CSE_ALifeHumanStalker(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeHumanStalker();
    XRGAMEPLAY_API virtual void load(NET_Packet& tNetPacket);
    virtual CSE_Abstract* cast_abstract() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeHumanAbstract, CSE_PHSkeleton); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeOnlineOfflineGroup : public CSE_ALifeDynamicObject,
                                    public CSE_ALifeSchedulable,
                                    public CMovementManagerHolder
{
    using inherited1 = CSE_ALifeDynamicObject;
    using inherited2 = CSE_ALifeSchedulable;
    using inherited3 = CMovementManagerHolder;

public:
    XRGAMEPLAY_API CSE_ALifeOnlineOfflineGroup(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeOnlineOfflineGroup();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeSchedulable* cast_schedulable() { return this; };
    virtual CSE_ALifeOnlineOfflineGroup* cast_online_offline_group() { return this; };
#ifdef XRGAME_EXPORTS
    XRGAMEPLAY_API virtual CALifeSmartTerrainTask* get_current_task();
#endif // #ifdef XRGAME_EXPORTS

public:
    typedef CSE_ALifeMonsterAbstract MEMBER;
    typedef AssociativeVector<ALife::_OBJECT_ID, MEMBER*> MEMBERS;

private:
    MEMBERS m_members;

#ifdef XRGAME_EXPORTS

private:
    CALifeOnlineOfflineGroupBrain* m_brain;

public:
    IC CALifeOnlineOfflineGroupBrain& brain() const
    {
        VERIFY(m_brain);
        return (*m_brain);
    }

public:
    XRGAMEPLAY_API virtual CSE_ALifeItemWeapon* tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower);
    XRGAMEPLAY_API virtual ALife::EMeetActionType tfGetActionType(
        CSE_ALifeSchedulable* tpALifeSchedulable, int iGroupIndex, bool bMutualDetection);
    XRGAMEPLAY_API virtual bool bfActive();
    XRGAMEPLAY_API virtual CSE_ALifeDynamicObject* tpfGetBestDetector();
    XRGAMEPLAY_API virtual void update();
    XRGAMEPLAY_API virtual bool need_update(CSE_ALifeDynamicObject* object);
    XRGAMEPLAY_API void register_member(ALife::_OBJECT_ID member_id);
    XRGAMEPLAY_API void unregister_member(ALife::_OBJECT_ID member_id);
    XRGAMEPLAY_API void notify_on_member_death(MEMBER* member);
    XRGAMEPLAY_API MEMBER* member(ALife::_OBJECT_ID member_id, bool no_assert = false);
    XRGAMEPLAY_API virtual void on_before_register();
    XRGAMEPLAY_API void on_after_game_load();
    XRGAMEPLAY_API virtual bool synchronize_location();
    XRGAMEPLAY_API virtual void try_switch_online();
    XRGAMEPLAY_API virtual void try_switch_offline();
    XRGAMEPLAY_API virtual void switch_online();
    XRGAMEPLAY_API virtual void switch_offline();
    XRGAMEPLAY_API virtual bool redundant() const;
    XRGAMEPLAY_API virtual void on_location_change() const;
    virtual CSE_ALifeDynamicObject const& get_object() const { return *this; }
    virtual CSE_ALifeDynamicObject& get_object() { return *this; }
    XRGAMEPLAY_API ALife::_OBJECT_ID commander_id();
    XRGAMEPLAY_API MEMBERS const& squad_members() const;
    XRGAMEPLAY_API u32 npc_count() const;
    XRGAMEPLAY_API void clear_location_types();
    XRGAMEPLAY_API void add_location_type(LPCSTR mask);
    XRGAMEPLAY_API void force_change_position(Fvector position);
    //void force_change_game_vertex_id(GameGraph::_GRAPH_ID game_vertex_id);
    XRGAMEPLAY_API virtual void on_failed_switch_online();
#else
public:
    XRGAMEPLAY_API virtual void update(){};
#endif
public:
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeDynamicObject, CSE_ALifeSchedulable); // net1257: узел - в .cpp с script_register (домен)
};

#pragma warning(pop)

#endif
