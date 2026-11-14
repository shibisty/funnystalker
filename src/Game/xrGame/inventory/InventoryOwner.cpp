#include "pch_script.h"
#include "objects/base/player.h" // net1182: игрок без CActor
#include "InventoryOwner.h"
// net1214: разговор/торговля/ПДА/закупки/костюм - InventoryOwner_trade.cpp (домен)
#include "objects/base/entity_alive.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Items.h"
#include "character_info.h"
#include "script/game_object/script_game_object.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "level/Level.h"
#include "game_base_space.h"
#include "server/xrServer.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_registry_wrappers.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "objects/base/game_object_space.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "alife/alife_object_registry.h"
#include "inventory/weapon_api.h" // net1210: болт - IThrowable
#include "Core/xrCore/net/NET_Messages.h"

CInventoryOwner::CInventoryOwner()
    : m_inventory(xr_new<CInventory>()),
      bDisableBreakDialog(false),
      m_tmp_active_slot_num(NO_ACTIVE_SLOT),
      m_play_show_hide_reload_sounds(true),
      m_known_info_registry(xr_new<CInfoPortionWrapper>()),
      m_pCharacterInfo(xr_new<CCharacterInfo>()),
      m_need_osoznanie_mode(false),
      m_deadbody_can_take(true),
      m_deadbody_closed(false)
{
    EnableTalk();
    EnableTrade();
}

IFactoryObject* CInventoryOwner::_construct()
{
    return (smart_cast<IFactoryObject*>(this));
}


void CInventoryOwner::Load(LPCSTR section)
{
    if (pSettings->line_exist(section, "inv_max_weight"))
        m_inventory->SetMaxWeight(pSettings->r_float(section, "inv_max_weight"));

    m_need_osoznanie_mode = pSettings->read_if_exists(section, "need_osoznanie_mode", false);
}

void CInventoryOwner::reload(LPCSTR section)
{
    inventory().Clear();
    inventory().m_pOwner = this;
    inventory().SetSlotsUseful(true);

    m_money = 0;
    m_bTrading = false;
    m_bTalking = false;
    m_pTalkPartner = nullptr;

    CAttachmentOwner::reload(section);
}

void CInventoryOwner::reinit()
{
    CAttachmentOwner::reinit();
    m_item_to_spawn = shared_str();
    m_ammo_in_box_to_spawn = 0;
}


void CInventoryOwner::net_Destroy()
{
    CAttachmentOwner::net_Destroy();

    inventory().Clear();
    inventory().SetActiveSlot(NO_ACTIVE_SLOT);
}

void CInventoryOwner::save(NET_Packet& output_packet)
{
    if (inventory().GetActiveSlot() == NO_ACTIVE_SLOT)
        output_packet.w_u8((u8)NO_ACTIVE_SLOT);
    else
        output_packet.w_u8((u8)inventory().GetActiveSlot());

    CharacterInfo().save(output_packet);
    save_data(m_game_name, output_packet);
    save_data(m_money, output_packet);
}
void CInventoryOwner::load(IReader& input_packet)
{
    u8 active_slot = input_packet.r_u8();
    if (active_slot == NO_ACTIVE_SLOT)
        inventory().SetActiveSlot(NO_ACTIVE_SLOT);
    // else
    // inventory().Activate_deffered(active_slot, Device.dwFrame);

    m_tmp_active_slot_num = active_slot;

    CharacterInfo().load(input_packet);
    load_data(m_game_name, input_packet);
    load_data(m_money, input_packet);
}



//состояние диалога






//==============
void CInventoryOwner::renderable_Render(u32 context_id, IRenderable* root)
{
    if (inventory().ActiveItem())
        inventory().ActiveItem()->renderable_Render(context_id, root);

    CAttachmentOwner::renderable_Render(context_id, root);
}

void CInventoryOwner::OnItemTake(CInventoryItem* inventory_item)
{
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    object->callback(GameObject::eOnItemTake)(inventory_item->object().lua_game_object());

    attach(inventory_item);

    if (m_tmp_active_slot_num != NO_ACTIVE_SLOT && inventory_item->CurrPlace() == eItemPlaceSlot &&
        inventory_item->CurrSlot() == m_tmp_active_slot_num)
    {
        if (inventory().ItemFromSlot(m_tmp_active_slot_num))
        {
            inventory().Activate(m_tmp_active_slot_num);
            m_tmp_active_slot_num = NO_ACTIVE_SLOT;
        }
    }
}

//возвращает текуший разброс стрельбы с учетом движения (в радианах)
float CInventoryOwner::GetWeaponAccuracy() const { return 0.f; }

void CInventoryOwner::spawn_supplies()
{
    // net109: болт и ПДА - это рождение предметов в мире, решение хозяина, а
    // не картинка. Защита ниже (!ai().get_alife() && IsGameTypeSingle())
    // спрашивает не то: она проверяет, есть ли симулятор A-Life У МЕНЯ. У хоста
    // он есть, и ветка мертва; у куклы своего симулятора нет - он на хосте, - а
    // IsGameTypeSingle() на ней тоже истинно, поэтому оба условия сходились и
    // клиент рождал комплект каждому владельцу инвентаря, которого ему прислал
    // хост, и слал хосту настоящий M_SPAWN. У болта защиты не было вовсе.
    //
    // Перепись отправок назвала это поимённо: spawn: device_pda=49 bolt=48 в
    // первую же секунду после входа. Ровно по паре на каждого сталкера в поле
    // зрения. Спрашивать надо не про свой симулятор, а про власть.
    //
    // Второй такой же дефект закрыт в CGameObject::spawn_supplies (net107) -
    // функции две, с одинаковым именем в разных классах.
    if (Level().IsPuppetClient())
        return;

    CGameObject* game_object = smart_cast<CGameObject*>(this);
    VERIFY(game_object);
    if (smart_cast<CBaseMonster*>(this))
        return;

    if (use_bolts())
        Level().spawn_item(
            "bolt", game_object->Position(), game_object->ai_location().level_vertex_id(), game_object->ID());

    if (!ai().get_alife() && IsGameTypeSingle())
    {
        CSE_Abstract* abstract = Level().spawn_item("device_pda", game_object->Position(),
            game_object->ai_location().level_vertex_id(), game_object->ID(), true);
        CSE_ALifeItemPDA* pda = smart_cast<CSE_ALifeItemPDA*>(abstract);
        R_ASSERT(pda);
        pda->m_original_owner = (u16)game_object->ID();
        NET_Packet P;
        abstract->Spawn_Write(P, TRUE);
        Level().Send(P, net_flags(TRUE));
        F_entity_Destroy(abstract);
    }
}

//игровое имя
LPCSTR CInventoryOwner::Name() const
{
    //	return CharacterInfo().Name();
    return m_game_name.c_str();
}

LPCSTR CInventoryOwner::IconName() const { return CharacterInfo().IconName().c_str(); }
void CInventoryOwner::NewPdaContact(CInventoryOwner* pInvOwner) {}
void CInventoryOwner::LostPdaContact(CInventoryOwner* pInvOwner) {}
//////////////////////////////////////////////////////////////////////////
//для работы с relation system
u16 CInventoryOwner::object_id() const { return smart_cast<const CGameObject*>(this)->ID(); }
//////////////////////////////////////////////////////////////////////////
//установка группировки на клиентском и серверном объкте

// Серверная сущность владельца в реестре A-Life. Актёра второго игрока там
// нет (он вне A-Life), а у клиента-марионетки нет и самого A-Life; реестр с
// no_assert=false на этом падал (RELATION_REGISTRY::Action -> SetReputation
// при первом же выстреле по НПС, 10 сентября). Без сущности эти сеттеры
// просто не трогают серверную копию.
static CSE_Abstract* inventory_owner_alife_entity(u16 id)
{
    if (!ai().get_alife())
        return nullptr;
    return ai().alife().objects().object(id, true);
}

void CInventoryOwner::SetCommunity(CHARACTER_COMMUNITY_INDEX new_community)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(this);
    VERIFY(EA);

    CSE_Abstract* e_entity = inventory_owner_alife_entity(EA->ID());
    if (!e_entity)
        return;

    CharacterInfo().SetCommunity(new_community);
    if (EA->g_Alive())
    {
        EA->ChangeTeam(CharacterInfo().Community().team(), EA->g_Squad(), EA->g_Group());
    }

    // XXX: special case for trader, investigate if we can get rid of it
    CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(e_entity);
    if (!trader)
        return;
    //	EA->id_Team = CharacterInfo().Community().team();
    trader->m_community_index = new_community;
}

void CInventoryOwner::SetMonsterCommunity() const
{
    CHARACTER_COMMUNITY community;
    community.set("monster", true);
    if (community.index() != NO_COMMUNITY_INDEX)
        CharacterInfo().SetCommunity(community.index());
}

void CInventoryOwner::SetRank(CHARACTER_RANK_VALUE rank)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(this);
    VERIFY(EA);
    CSE_Abstract* e_entity = inventory_owner_alife_entity(EA->ID());
    if (!e_entity)
        return;
    CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(e_entity);
    if (!trader)
        return;

    CharacterInfo().m_CurrentRank.set(rank);
    trader->m_rank = rank;
}

void CInventoryOwner::ChangeRank(CHARACTER_RANK_VALUE delta) { SetRank(Rank() + delta); }
void CInventoryOwner::SetReputation(CHARACTER_REPUTATION_VALUE reputation)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(this);
    VERIFY(EA);
    CSE_Abstract* e_entity = inventory_owner_alife_entity(EA->ID());
    if (!e_entity)
        return;

    CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(e_entity);
    if (!trader)
        return;

    CharacterInfo().m_CurrentReputation.set(reputation);
    trader->m_reputation = reputation;
}

void CInventoryOwner::ChangeReputation(CHARACTER_REPUTATION_VALUE delta) { SetReputation(Reputation() + delta); }
void CInventoryOwner::OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy)
{
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    object->callback(GameObject::eOnItemDrop)(inventory_item->object().lua_game_object());

    detach(inventory_item);
}

void CInventoryOwner::OnItemDropUpdate() {}

void CInventoryOwner::OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    /* avo: script callback */
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    object->callback(GameObject::eItemToBelt)(inventory_item->object().lua_game_object());
}

void CInventoryOwner::OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    /* avo: script callback */
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    object->callback(GameObject::eItemToRuck)(inventory_item->object().lua_game_object());

    detach(inventory_item);
}

void CInventoryOwner::OnItemSlot(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    /* avo: script callback */
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    object->callback(GameObject::eItemToSlot)(inventory_item->object().lua_game_object());

    attach(inventory_item);
}



void CInventoryOwner::on_weapon_shot_start(IWeapon* weapon) {}
void CInventoryOwner::on_weapon_shot_update() {}
void CInventoryOwner::on_weapon_shot_stop() {}
void CInventoryOwner::on_weapon_shot_remove(IWeapon* weapon) {}
void CInventoryOwner::on_weapon_hide(IWeapon* weapon) {}





void CInventoryOwner::set_money(u32 amount, bool bSendEvent)
{
    if (InfinitiveMoney())
        m_money = _max(m_money, amount);
    else
        m_money = amount;

    // net166: у клиента-марионетки деньги - проекция с сервера; своё значение
    // серверу не сообщаем (иначе CUIActorMenu::TransferItems перезаписывал
    // серверную сущность устаревшими клиентскими суммами).
    if (bSendEvent && !Level().IsPuppetClient())
    {
        CGameObject* object = smart_cast<CGameObject*>(this);
        NET_Packet packet;
        object->u_EventGen(packet, GE_MONEY, object->ID());
        packet.w_u32(m_money);
        object->u_EventSend(packet);
    }
}

bool CInventoryOwner::use_default_throw_force() { return (true); }
float CInventoryOwner::missile_throw_force()
{
    NODEFAULT;
#ifdef DEBUG
    return (0.f);
#endif
}

bool CInventoryOwner::use_throw_randomness() { return (true); }
bool CInventoryOwner::is_alive()
{
    CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(this);
    R_ASSERT(pEntityAlive);
    return (!!pEntityAlive->g_Alive());
}

void CInventoryOwner::deadbody_can_take(bool status)
{
    if (is_alive())
    {
        return;
    }
    m_deadbody_can_take = status;

    NET_Packet P;
    CGameObject::u_EventGen(P, GE_INV_OWNER_STATUS, object_id());
    P.w_u8((m_deadbody_can_take) ? 1 : 0);
    P.w_u8((m_deadbody_closed) ? 1 : 0);
    CGameObject::u_EventSend(P);
}

void CInventoryOwner::deadbody_closed(bool status)
{
    if (is_alive())
    {
        return;
    }
    m_deadbody_closed = status;

    NET_Packet P;
    CGameObject::u_EventGen(P, GE_INV_OWNER_STATUS, object_id());
    P.w_u8((m_deadbody_can_take) ? 1 : 0);
    P.w_u8((m_deadbody_closed) ? 1 : 0);
    CGameObject::u_EventSend(P);
}

// net1245 (G1b.9): методы с телами в домене - вызов через inventory_owner_hooks (см. InventoryOwner.h)
CInventoryOwner::~CInventoryOwner() { (this->*inventory_owner_hooks.destroy)(); }
bool CInventoryOwner::net_Spawn(CSE_Abstract* DC) { return (this->*inventory_owner_hooks.net_Spawn)(DC); }
void CInventoryOwner::UpdateInventoryOwner(u32 deltaT) { (this->*inventory_owner_hooks.UpdateInventoryOwner)(deltaT); }
void CInventoryOwner::StopTalk() { (this->*inventory_owner_hooks.StopTalk)(); }
float CInventoryOwner::MaxCarryWeight() const { return (this->*inventory_owner_hooks.MaxCarryWeight)(); }
bool CInventoryOwner::AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const { return (this->*inventory_owner_hooks.AllowItemToTrade)(item, place); }
float CInventoryOwner::armor_hit_through(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type) { return (this->*inventory_owner_hooks.armor_hit_through)(hit_power, element, ap, add_wound, hit_type); }
float CInventoryOwner::armor_power_loss(float power_loss) const { return (this->*inventory_owner_hooks.armor_power_loss)(power_loss); }
bool CInventoryOwner::outfit_allows_helmet() const { return (this->*inventory_owner_hooks.outfit_allows_helmet)(); }
u32 CInventoryOwner::outfit_artefact_slots() const { return (this->*inventory_owner_hooks.outfit_artefact_slots)(); }
float CInventoryOwner::outfit_hit_protection(ALife::EHitType hit_type) const { return (this->*inventory_owner_hooks.outfit_hit_protection)(hit_type); }
void CInventoryOwner::OnEvent(NET_Packet& P, u16 type) { (this->*inventory_owner_hooks.OnEvent)(P, type); }
bool CInventoryOwner::OnReceiveInfo(shared_str info_id) const { return (this->*inventory_owner_hooks.OnReceiveInfo)(info_id); }
void CInventoryOwner::OnDisableInfo(shared_str info_id) const { (this->*inventory_owner_hooks.OnDisableInfo)(info_id); }
void CInventoryOwner::TransferInfo(shared_str info_id, bool add_info) const { (this->*inventory_owner_hooks.TransferInfo)(info_id, add_info); }
bool CInventoryOwner::HasInfo(shared_str info_id) const { return (this->*inventory_owner_hooks.HasInfo)(info_id); }
bool CInventoryOwner::GetInfo(shared_str info_id, INFO_DATA& info_data) const { return (this->*inventory_owner_hooks.GetInfo)(info_id, info_data); }

// net1245: перенесено из InventoryOwner_trade.cpp (домена не касается)
//нам предлагают поговорить,
//проверяем наше отношение
//и если не враг начинаем разговор
bool CInventoryOwner::OfferTalk(CInventoryOwner* talk_partner)
{
    if (!IsTalkEnabled())
        return false;

    //проверить отношение к собеседнику
    CEntityAlive* pPartnerEntityAlive = smart_cast<CEntityAlive*>(talk_partner);
    R_ASSERT(pPartnerEntityAlive);

    //	ALife::ERelationType relation = RELATION_REGISTRY().GetRelationType(this, talk_partner);
    //	if(relation == ALife::eRelationTypeEnemy) return false;

    if (!is_alive() || !pPartnerEntityAlive->g_Alive())
        return false;

    StartTalk(talk_partner);

    return true;
}
void CInventoryOwner::StartTalk(CInventoryOwner* talk_partner, bool start_trade)
{
    // net173: у НПС собеседников может быть несколько (игроки говорят с ним
    // одновременно, у каждого - своя сессия на сервере, remote_talk.h);
    // m_pTalkPartner - последний заговоривший, к нему НПС и повёрнут
    // (xr_meet: npc:talk_partner()).
    m_bTalking = true;
    m_pTalkPartner = talk_partner;
    m_talk_started = Device.dwTimeGlobal;
}
bool CInventoryOwner::IsTalking() { return m_bTalking; }
LPCSTR CInventoryOwner::trade_section() const
{
    const CGameObject* game_object = smart_cast<const CGameObject*>(this);
    VERIFY(game_object);
    return (READ_IF_EXISTS(pSettings, r_string, game_object->cNameSect(), "trade_section", "trade"));
}
// net1220: броня для CEntityCondition (перенесено из HitOutfitEffect/HitPowerEffect без изменений)
bool CInventoryOwner::armor_worn() const
{
    return inventory().ItemFromSlot(OUTFIT_SLOT) || inventory().ItemFromSlot(HELMET_SLOT);
}
