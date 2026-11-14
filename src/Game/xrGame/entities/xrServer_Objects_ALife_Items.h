#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)
////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Objects_ALife_Items.h
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server objects items for ALife simulator
////////////////////////////////////////////////////////////////////////////

#ifndef xrServer_Objects_ALife_ItemsH
#define xrServer_Objects_ALife_ItemsH

#include "xrServer_Objects_ALife.h"
#include "PHSynchronize.h"
#include "inventory_space.h"

#include "character_info_defs.h"
#include "InfoPortionDefs.h"

#pragma warning(push)
#pragma warning(disable : 4005)

class CSE_ALifeItemAmmo;

class CSE_ALifeInventoryItem
{
public:
    enum
    {
        inventory_item_state_enabled = u8(1) << 0,
        inventory_item_angular_null = u8(1) << 1,
        inventory_item_linear_null = u8(1) << 2,
    };

    union mask_num_items
    {
        struct
        {
            u8 num_items : 5;
            u8 mask : 3;
        };
        u8 common;
    };

private:
    static constexpr
    bool check_mask(const u8& mask, const u8& test)
    {
        return mask & test;
    }

public:
    float m_fCondition;
    float m_fMass;
    u32 m_dwCost;
    s32 m_iHealthValue;
    s32 m_iFoodValue;
    float m_fDeteriorationValue;
    CSE_ALifeObject* m_self;
    u32 m_last_update_time;
    xr_vector<shared_str> m_upgrades;

public:
    XRGAMEPLAY_API CSE_ALifeInventoryItem(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeInventoryItem();
    // we need this to prevent virtual inheritance :-(
    virtual CSE_Abstract* base() = 0;
    virtual const CSE_Abstract* base() const = 0;
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    virtual CSE_Abstract* cast_abstract() { return nullptr; };
    virtual CSE_ALifeInventoryItem* cast_inventory_item() { return this; };
    XRGAMEPLAY_API virtual u32 update_rate() const;
    XRGAMEPLAY_API virtual BOOL Net_Relevant();

    XRGAMEPLAY_API bool has_upgrade(const shared_str& upgrade_id);
    XRGAMEPLAY_API void add_upgrade(const shared_str& upgrade_id);

private:
    bool prev_freezed;
    bool freezed;
    u32 m_freeze_time;
    XRGAMEPLAY_DATA static const u32 m_freeze_delta_time;
    XRGAMEPLAY_DATA static const u32 random_limit;
    CRandom m_relevent_random;

public:
    // end of the virtual inheritance dependant code

    IC bool attached() const { return (base()->ID_Parent < ALife::INVALID_OBJECT_ID); }
    XRGAMEPLAY_API virtual bool bfUseful();

    /////////// network ///////////////
    u8 m_u8NumItems;
    SPHNetState State;
    ///////////////////////////////////
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItem : public CSE_ALifeDynamicObjectVisual, public CSE_ALifeInventoryItem
{
    using inherited1 = CSE_ALifeDynamicObjectVisual;
    using inherited2 = CSE_ALifeInventoryItem;

public:
    bool m_physics_disabled;

    XRGAMEPLAY_API CSE_ALifeItem(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItem();
    XRGAMEPLAY_API virtual CSE_Abstract* base();
    XRGAMEPLAY_API virtual const CSE_Abstract* base() const;
    XRGAMEPLAY_API virtual CSE_Abstract* init();
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeInventoryItem* cast_inventory_item() { return this; };
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    XRGAMEPLAY_API virtual void OnEvent(NET_Packet& tNetPacket, u16 type, u32 time, ClientID sender);
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeDynamicObjectVisual, CSE_ALifeInventoryItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemTorch : public CSE_ALifeItem
{
    typedef CSE_ALifeItem inherited;

public:
    enum EStats
    {
        eTorchActive = (1 << 0),
        eNightVisionActive = (1 << 1),
        eAttached = (1 << 2)
    };
    bool m_active;
    bool m_nightvision_active;
    bool m_attached;
    XRGAMEPLAY_API CSE_ALifeItemTorch(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemTorch();
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemAmmo : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u16 a_elapsed;
    u16 m_boxSize;

    XRGAMEPLAY_API CSE_ALifeItemAmmo(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemAmmo();
    virtual CSE_ALifeItemAmmo* cast_item_ammo() { return this; };
    XRGAMEPLAY_API virtual bool can_switch_online() const /* noexcept */;
    XRGAMEPLAY_API virtual bool can_switch_offline() const /* noexcept */;
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemWeapon : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    typedef ALife::EWeaponAddonStatus EWeaponAddonStatus;

    //текущее состояние аддонов
    enum EWeaponAddonState
    {
        eWeaponAddonScope = 0x01,
        eWeaponAddonGrenadeLauncher = 0x02,
        eWeaponAddonSilencer = 0x04
    };

    EWeaponAddonStatus m_scope_status;
    EWeaponAddonStatus m_silencer_status;
    EWeaponAddonStatus m_grenade_launcher_status;

    u32 timestamp;
    u8 wpn_flags;
    u8 wpn_state;
    u8 ammo_type;
    u16 a_current;
    u16 a_elapsed;
    // count of grenades to spawn in grenade launcher [ttcccccc]
    // WARNING! hight 2 bits (tt bits) indicate type of grenade, so maximum grenade count is 2^6 = 64
    struct grenade_count_t
    {
        u8 grenades_count : 6;
        u8 grenades_type : 2;
        u8 pack_to_byte() const { return (grenades_type << 6) | grenades_count; }
        void unpack_from_byte(u8 const b)
        {
            grenades_type = (b >> 6);
            grenades_count = b & 0x3f; // 111111
        }
    }; // struct grenade_count_t
    grenade_count_t a_elapsed_grenades;

    float m_fHitPower;
    ALife::EHitType m_tHitType;
    LPCSTR m_caAmmoSections;
    u32 m_dwAmmoAvailable;
    Flags8 m_addon_flags;
    u8 m_bZoom;
    u32 m_ef_main_weapon_type;
    u32 m_ef_weapon_type;

    XRGAMEPLAY_API CSE_ALifeItemWeapon(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemWeapon();
    XRGAMEPLAY_API virtual void OnEvent(NET_Packet& P, u16 type, u32 time, ClientID sender);
    XRGAMEPLAY_API virtual u32 ef_main_weapon_type() const;
    XRGAMEPLAY_API virtual u32 ef_weapon_type() const;
    XRGAMEPLAY_API u8 get_slot();
    XRGAMEPLAY_API u16 get_ammo_limit();
    XRGAMEPLAY_API u16 get_ammo_total();
    XRGAMEPLAY_API u16 get_ammo_elapsed();
    XRGAMEPLAY_API void set_ammo_elapsed(u16 count);
    XRGAMEPLAY_API u16 get_ammo_magsize();
    XRGAMEPLAY_API void clone_addons(CSE_ALifeItemWeapon* parent);

    XRGAMEPLAY_API virtual BOOL Net_Relevant();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemWeaponMagazined : public CSE_ALifeItemWeapon
{
    typedef CSE_ALifeItemWeapon inherited;

public:
    u8 m_u8CurFireMode;
    XRGAMEPLAY_API CSE_ALifeItemWeaponMagazined(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemWeaponMagazined();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItemWeapon); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemWeaponMagazinedWGL : public CSE_ALifeItemWeaponMagazined
{
    using inherited = CSE_ALifeItemWeaponMagazined;

public:
    bool m_bGrenadeMode;
    XRGAMEPLAY_API CSE_ALifeItemWeaponMagazinedWGL(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemWeaponMagazinedWGL();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItemWeaponMagazined); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemWeaponShotGun : public CSE_ALifeItemWeaponMagazined
{
    using inherited = CSE_ALifeItemWeaponMagazined;

public:
    xr_vector<u8> m_AmmoIDs;
    XRGAMEPLAY_API CSE_ALifeItemWeaponShotGun(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemWeaponShotGun();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItemWeapon); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemWeaponAutoShotGun : public CSE_ALifeItemWeaponShotGun
{
    using inherited = CSE_ALifeItemWeaponShotGun;

public:
    XRGAMEPLAY_API CSE_ALifeItemWeaponAutoShotGun(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemWeaponAutoShotGun();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItemWeapon); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemDetector : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_detector_type;
    XRGAMEPLAY_API CSE_ALifeItemDetector(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemDetector();
    XRGAMEPLAY_API virtual u32 ef_detector_type() const;
    virtual CSE_ALifeItemDetector* cast_item_detector() { return this; }
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemArtefact : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    float m_fAnomalyValue;
    XRGAMEPLAY_API CSE_ALifeItemArtefact(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemArtefact();
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemPDA : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u16 m_original_owner{ 0xffff };
    shared_str m_specific_character;
    shared_str m_info_portion;

    XRGAMEPLAY_API CSE_ALifeItemPDA(LPCSTR caSection);
    virtual CSE_ALifeItemPDA* cast_item_pda() { return this; };
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemDocument : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    shared_str m_wDoc;
    XRGAMEPLAY_API CSE_ALifeItemDocument(LPCSTR caSection);
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemGrenade : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_weapon_type;
    XRGAMEPLAY_API CSE_ALifeItemGrenade(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemGrenade();
    XRGAMEPLAY_API virtual u32 ef_weapon_type() const;
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemExplosive : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    XRGAMEPLAY_API CSE_ALifeItemExplosive(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemExplosive();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemBolt : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_weapon_type;
    XRGAMEPLAY_API CSE_ALifeItemBolt(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemBolt();
    XRGAMEPLAY_API virtual bool can_save() const /* noexcept */;
    XRGAMEPLAY_API virtual bool used_ai_locations() const /* noexcept */;
    XRGAMEPLAY_API virtual u32 ef_weapon_type() const;
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemCustomOutfit : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_equipment_type;
    XRGAMEPLAY_API CSE_ALifeItemCustomOutfit(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemCustomOutfit();
    XRGAMEPLAY_API virtual u32 ef_equipment_type() const;
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

class CSE_ALifeItemHelmet : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    XRGAMEPLAY_API CSE_ALifeItemHelmet(LPCSTR caSection);
    XRGAMEPLAY_API virtual ~CSE_ALifeItemHelmet();
    XRGAMEPLAY_API virtual BOOL Net_Relevant();
    XRGAMEPLAY_API virtual void UPDATE_Read(NET_Packet& P);
    XRGAMEPLAY_API virtual void UPDATE_Write(NET_Packet& P);
    XRGAMEPLAY_API virtual void STATE_Read(NET_Packet& P, u16 size);
    XRGAMEPLAY_API virtual void STATE_Write(NET_Packet& P);
    SERVER_ENTITY_EDITOR_METHODS_API(XRGAMEPLAY_API)

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CSE_ALifeItem); // net1257: узел - в .cpp с script_register (домен)
};

#pragma warning(pop)

#endif
