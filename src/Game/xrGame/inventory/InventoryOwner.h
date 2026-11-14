/////////////////////////////////////////////////////
// Для персонажей, имеющих инвентарь
// InventoryOwner.h
//////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)
#include "InfoPortionDefs.h"
#include "attachment_owner.h"
#include "Engine/xrEngine/script/script_space_forward.hpp"
#include "character_info.h"
#include "inventory_space.h"
#include "Engine/xrEngine/api/engine/alife_space.h" // net1220: EHitType (броня)
class CBackpack; // net1224: указатель - без класса рюкзака

class CSE_Abstract;
class CInventory;
class CInventoryItem;
class CTrade;
class CPda;
class CGameObject;
class CEntityAlive;
class CCustomZone;
class CInfoPortionWrapper;
class NET_Packet;
class CCharacterInfo;
class CSpecificCharacter;
class CTradeParameters;
class CPurchaseList;
struct IWeapon; // net1209: хуки выстрела - через интерфейс
class CCustomOutfit;

class CInventoryOwner : public CAttachmentOwner
{
public:
    XRGAMEPLAY_API CInventoryOwner();
    XRGAMEPLAY_API virtual ~CInventoryOwner();

public:
    virtual CInventoryOwner* cast_inventory_owner() { return this; }
public:
    XRGAMEPLAY_API virtual IFactoryObject* _construct();
    XRGAMEPLAY_API virtual bool net_Spawn(CSE_Abstract* DC);
    XRGAMEPLAY_API virtual void net_Destroy();
    void Init();
    XRGAMEPLAY_API virtual void Load(LPCSTR section);
    XRGAMEPLAY_API virtual void reinit();
    XRGAMEPLAY_API virtual void reload(LPCSTR section);
    XRGAMEPLAY_API virtual void OnEvent(NET_Packet& P, u16 type);

    // serialization
    XRGAMEPLAY_API virtual void save(NET_Packet& output_packet);
    XRGAMEPLAY_API virtual void load(IReader& input_packet);

    //обновление
    XRGAMEPLAY_API virtual void UpdateInventoryOwner(u32 deltaT);
    virtual bool CanPutInSlot(PIItem item, u32 slot) { return true; };
    CPda* GetPDA() const;

    // инвентарь
    CInventory* m_inventory;

    ////////////////////////////////////
    //торговля и общение с персонажем

    XRGAMEPLAY_API virtual bool AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const;
    virtual void OnFollowerCmd(int cmd){}; // redefine for CAI_Stalkker
    bool bDisableBreakDialog;
    //инициализация объекта торговли
    CTrade* GetTrade();

    //для включения разговора
    XRGAMEPLAY_API virtual bool OfferTalk(CInventoryOwner* talk_partner);
    XRGAMEPLAY_API virtual void StartTalk(CInventoryOwner* talk_partner, bool start_trade = true);
    XRGAMEPLAY_API virtual void StopTalk();
    XRGAMEPLAY_API virtual bool IsTalking();

    void StartTrading();
    void StopTrading();
    bool IsTrading();

    virtual void EnableTalk() { m_bAllowTalk = true; }
    virtual void DisableTalk() { m_bAllowTalk = false; }
    virtual bool IsTalkEnabled() { return m_bAllowTalk; }
    void EnableTrade() { m_bAllowTrade = true; }
    void DisableTrade() { m_bAllowTrade = false; }
    bool IsTradeEnabled() { return m_bAllowTrade; }
    void EnableInvUpgrade() { m_bAllowInvUpgrade = true; }
    void DisableInvUpgrade() { m_bAllowInvUpgrade = false; }
    bool IsInvUpgradeEnabled() { return m_bAllowInvUpgrade; }
    CInventoryOwner* GetTalkPartner() { return m_pTalkPartner; }
    CInventoryOwner* latest_talker_to_me(); // net173
    XRGAMEPLAY_API virtual void NewPdaContact(CInventoryOwner*);
    XRGAMEPLAY_API virtual void LostPdaContact(CInventoryOwner*);

    //игровое имя
    XRGAMEPLAY_API virtual LPCSTR Name() const;
    XRGAMEPLAY_API LPCSTR IconName() const;
    u32 get_money() const { return m_money; }
    XRGAMEPLAY_API void set_money(u32 amount, bool bSendEvent);
    XRGAMEPLAY_API bool is_alive();

protected:
    u32 m_money;
    // торговля
    CTrade* m_pTrade{};
    bool m_bTrading;
    bool m_bTalking;
    CInventoryOwner* m_pTalkPartner;
    u32 m_talk_started = 0; // net173: время начала разговора (кто заговорил последним)

    bool m_bAllowTalk;
    bool m_bAllowTrade;
    bool m_bAllowInvUpgrade;

    u16 m_tmp_active_slot_num;

    bool m_play_show_hide_reload_sounds;
    //////////////////////////////////////////////////////////////////////////
    // сюжетная информация
public:
    //персонаж получил новую порцию информации
    XRGAMEPLAY_API virtual bool OnReceiveInfo(shared_str info_id) const;
    //убрать информацию
    XRGAMEPLAY_API virtual void OnDisableInfo(shared_str info_id) const;
    //передать/удалить информацию через сервер
    XRGAMEPLAY_API virtual void TransferInfo(shared_str info_id, bool add_info) const;
    //есть ли информация у персонажа
    XRGAMEPLAY_API virtual bool HasInfo(shared_str info_id) const;
	XRGAMEPLAY_API virtual bool GetInfo(shared_str info_id, INFO_DATA&) const;

#ifdef DEBUG
    void DumpInfo() const;
#endif

    CInfoPortionWrapper* m_known_info_registry;

    //////////////////////////////////////////////////////////////////////////
    // инвентарь
public:
    const CInventory& inventory() const
    {
        VERIFY(m_inventory);
        return (*m_inventory);
    }
    CInventory& inventory()
    {
        VERIFY(m_inventory);
        return (*m_inventory);
    }

    //возвращает текуший разброс стрельбы (в радианах) с учетом движения
    XRGAMEPLAY_API virtual float GetWeaponAccuracy() const;
    //максимальный переносимы вес
    XRGAMEPLAY_API virtual float MaxCarryWeight() const;

    CCustomOutfit* GetOutfit() const;
    XRGAMEPLAY_API bool outfit_allows_helmet() const; // net1218: для инвентаря без класса костюма
    XRGAMEPLAY_API u32 outfit_artefact_slots() const; // net1218: ячейки пояса от костюма (0 - нет костюма)
    // net1220: броня костюма и шлема для состояния (CEntityCondition) без классов брони
    XRGAMEPLAY_API bool armor_worn() const; // костюм или шлем надет
    XRGAMEPLAY_API float armor_hit_through(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type);
    XRGAMEPLAY_API float armor_power_loss(float power_loss) const; // без костюма - половина
    XRGAMEPLAY_API float outfit_hit_protection(ALife::EHitType hit_type) const; // net1224: защита костюма (0 - нет костюма)
    CBackpack* GetBackpack() const;

    bool CanPlayShHdRldSounds() const { return m_play_show_hide_reload_sounds; };
    void SetPlayShHdRldSounds(bool play) { m_play_show_hide_reload_sounds = play; };
    //////////////////////////////////////////////////////////////////////////
    //игровые характеристики персонажа
public:
    CCharacterInfo& CharacterInfo() const
    {
        VERIFY(m_pCharacterInfo);
        return *m_pCharacterInfo;
    }
    IC const CSpecificCharacter& SpecificCharacter() const { return CharacterInfo().m_SpecificCharacter; };
    bool InfinitiveMoney() { return CharacterInfo().m_SpecificCharacter.MoneyDef().inf_money; }
    //установка группировки на клиентском и серверном объкте
    XRGAMEPLAY_API virtual void SetCommunity(CHARACTER_COMMUNITY_INDEX);
    XRGAMEPLAY_API virtual void SetRank(CHARACTER_RANK_VALUE);
    XRGAMEPLAY_API virtual void ChangeRank(CHARACTER_RANK_VALUE);
    XRGAMEPLAY_API virtual void SetReputation(CHARACTER_REPUTATION_VALUE);
    XRGAMEPLAY_API virtual void ChangeReputation(CHARACTER_REPUTATION_VALUE);

    virtual void SetIcon(const shared_str& iconName)
    {
        CharacterInfo().m_SpecificCharacter.data()->m_icon_name = iconName;
    }

    XRGAMEPLAY_API void SetMonsterCommunity() const;

    //для работы с relation system
    XRGAMEPLAY_API u16 object_id() const;
    CHARACTER_COMMUNITY_INDEX Community() const { return CharacterInfo().Community().index(); };
    CHARACTER_RANK_VALUE Rank() const { return CharacterInfo().Rank().value(); };
    CHARACTER_REPUTATION_VALUE Reputation() const { return CharacterInfo().Reputation().value(); };
    float Sympathy() const { return CharacterInfo().Sympathy(); }
protected:
    CCharacterInfo* m_pCharacterInfo;
    xr_string m_game_name;

public:
    XRGAMEPLAY_API void renderable_Render(u32 context_id, IRenderable* root) override;
    XRGAMEPLAY_API virtual void OnItemTake(CInventoryItem* inventory_item);

    XRGAMEPLAY_API virtual void OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place);
    XRGAMEPLAY_API virtual void OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place);
    XRGAMEPLAY_API virtual void OnItemSlot(CInventoryItem* inventory_item, const SInvItemPlace& previous_place);

    XRGAMEPLAY_API virtual void OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy);
    XRGAMEPLAY_API virtual void OnItemDropUpdate();
    virtual bool use_bolts() const { return (true); }
    XRGAMEPLAY_API virtual void spawn_supplies();

protected:
    shared_str m_item_to_spawn;
    u32 m_ammo_in_box_to_spawn;

public:
    IC const shared_str& item_to_spawn() const { return m_item_to_spawn; }
    IC const u32& ammo_in_box_to_spawn() const { return m_ammo_in_box_to_spawn; }
public:
    virtual bool unlimited_ammo() = 0;
    XRGAMEPLAY_API virtual void on_weapon_shot_start(IWeapon* weapon);
    XRGAMEPLAY_API virtual void on_weapon_shot_update();
    XRGAMEPLAY_API virtual void on_weapon_shot_stop();
    XRGAMEPLAY_API virtual void on_weapon_shot_remove(IWeapon* weapon);
    XRGAMEPLAY_API virtual void on_weapon_hide(IWeapon* weapon);

private:
    CTradeParameters* m_trade_parameters{};
    CPurchaseList* m_purchase_list{};
    bool m_need_osoznanie_mode;
    bool m_deadbody_can_take;
    bool m_deadbody_closed;

public:
    IC CTradeParameters& trade_parameters() const;
    XRGAMEPLAY_API virtual LPCSTR trade_section() const;
    float deficit_factor(const shared_str& section) const;
    void buy_supplies(CInifile& ini_file, LPCSTR section);
    void sell_useless_items();
    virtual void on_before_sell(CInventoryItem* item) {}
    virtual void on_before_buy(CInventoryItem* item) {}
    virtual bool can_use_dynamic_lights() { return true; }

// net1245 (G1b.9): тела (домен: InventoryOwner_trade.cpp, inventory_owner_info.cpp) - методы *_domain; механизм
// (InventoryOwner.cpp) определяет публичные методы как вызов через эту таблицу - без линковки с доменом
public:
    void destroy_domain();
    bool net_Spawn_domain(CSE_Abstract* DC);
    void UpdateInventoryOwner_domain(u32 deltaT);
    void StopTalk_domain();
    float MaxCarryWeight_domain() const;
    bool AllowItemToTrade_domain(CInventoryItem const* item, const SInvItemPlace& place) const;
    float armor_hit_through_domain(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type);
    float armor_power_loss_domain(float power_loss) const;
    bool outfit_allows_helmet_domain() const;
    u32 outfit_artefact_slots_domain() const;
    float outfit_hit_protection_domain(ALife::EHitType hit_type) const;
    void OnEvent_domain(NET_Packet& P, u16 type);
    bool OnReceiveInfo_domain(shared_str info_id) const;
    void OnDisableInfo_domain(shared_str info_id) const;
    void TransferInfo_domain(shared_str info_id, bool add_info) const;
    bool HasInfo_domain(shared_str info_id) const;
    bool GetInfo_domain(shared_str info_id, INFO_DATA& info_data) const;
    XRGAMEPLAY_API virtual bool use_default_throw_force();
    XRGAMEPLAY_API virtual float missile_throw_force();
    XRGAMEPLAY_API virtual bool use_throw_randomness();
    virtual bool NeedOsoznanieMode() { return m_need_osoznanie_mode; }
    XRGAMEPLAY_API void deadbody_can_take(bool status);
    IC bool deadbody_can_take_status() const { return m_deadbody_can_take; }
    XRGAMEPLAY_API void deadbody_closed(bool status);
    IC bool deadbody_closed_status() const { return m_deadbody_closed; }
};

#include "inventory_owner_inline.h"

// net1245 (G1b.9): таблица тел CInventoryOwner в домене (экземпляр - objects/base/domain_hooks.cpp)
struct inventory_owner_hooks_t
{
    void (CInventoryOwner::*destroy)(){};
    bool (CInventoryOwner::*net_Spawn)(CSE_Abstract* DC){};
    void (CInventoryOwner::*UpdateInventoryOwner)(u32 deltaT){};
    void (CInventoryOwner::*StopTalk)(){};
    float (CInventoryOwner::*MaxCarryWeight)() const{};
    bool (CInventoryOwner::*AllowItemToTrade)(CInventoryItem const* item, const SInvItemPlace& place) const{};
    float (CInventoryOwner::*armor_hit_through)(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type){};
    float (CInventoryOwner::*armor_power_loss)(float power_loss) const{};
    bool (CInventoryOwner::*outfit_allows_helmet)() const{};
    u32 (CInventoryOwner::*outfit_artefact_slots)() const{};
    float (CInventoryOwner::*outfit_hit_protection)(ALife::EHitType hit_type) const{};
    void (CInventoryOwner::*OnEvent)(NET_Packet& P, u16 type){};
    bool (CInventoryOwner::*OnReceiveInfo)(shared_str info_id) const{};
    void (CInventoryOwner::*OnDisableInfo)(shared_str info_id) const{};
    void (CInventoryOwner::*TransferInfo)(shared_str info_id, bool add_info) const{};
    bool (CInventoryOwner::*HasInfo)(shared_str info_id) const{};
    bool (CInventoryOwner::*GetInfo)(shared_str info_id, INFO_DATA& info_data) const{};
};
extern XRGAMEPLAY_DATA inventory_owner_hooks_t inventory_owner_hooks;
