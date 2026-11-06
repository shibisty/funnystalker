// net1214 (G3.1c-8): разговор, торговля, ПДА, закупки, костюм/рюкзак владельца инвентаря - домен (DOMAIN в
// game_layers.py). База CInventoryOwner (InventoryOwner.cpp) - механизм: инвентарь, слоты, сохранение, ранг,
// деньги, броски. Перенос без изменений кода.
#include "pch_script.h"
#include "objects/base/player.h" // net1182: игрок без CActor
#include "InventoryOwner.h"
#include "objects/base/entity_alive.h"
#include "items/pda/PDA.h"
#include "trade/trade.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Items.h"
#include "character_info.h"
#include "script/game_object/script_game_object.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "gameplay/dialogs/AI_PhraseDialogManager.h"
#include "level/Level.h"
#include "game_base_space.h"
#include "gameplay/dialogs/PhraseDialog.h"
#include "server/xrServer.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_registry_wrappers.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "objects/base/game_object_space.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "trade/trade_parameters.h"
#include "trade/purchase_list.h"
#include "alife/alife_object_registry.h"
#include "items/outfit/CustomOutfit.h"
#include "items/outfit/ActorBackpack.h"
#include "items/outfit/ActorHelmet.h" // net1220
#include "inventory/weapon_api.h" // net1210: болт - IThrowable
#include "Core/xrCore/net/NET_Messages.h"
#include "ui/game/UIGameSP.h"
#include "ui/UITalkWnd.h"

CInventoryOwner::~CInventoryOwner()
{
    xr_delete(m_inventory);
    xr_delete(m_pTrade);
    xr_delete(m_pCharacterInfo);
    xr_delete(m_known_info_registry);
    xr_delete(m_trade_parameters);
    xr_delete(m_purchase_list);
}

// call this after CGameObject::net_Spawn
bool CInventoryOwner::net_Spawn(CSE_Abstract* DC)
{
    if (!m_pTrade)
        m_pTrade = xr_new<CTrade>(this);

    if (m_trade_parameters)
        xr_delete(m_trade_parameters);

    m_trade_parameters = xr_new<CTradeParameters>(trade_section());

    //получить указатель на объект, InventoryOwner
    // m_inventory->setSlotsBlocked(false);
    CGameObject* pThis = smart_cast<CGameObject*>(this);
    if (!pThis)
        return FALSE;
    CSE_Abstract* E = (CSE_Abstract*)(DC);

    if (IsGameTypeSingle())
    {
        CSE_ALifeTraderAbstract* pTrader = NULL;
        if (E)
            pTrader = smart_cast<CSE_ALifeTraderAbstract*>(E);
        if (!pTrader)
            return FALSE;

        R_ASSERT(pTrader->character_profile().size());

        //синхронизируем параметры персонажа с серверным объектом
        CharacterInfo().Init(pTrader);

        //-------------------------------------
        m_known_info_registry->registry().init(E->ID);
        //-------------------------------------

        CAI_PhraseDialogManager* dialog_manager = smart_cast<CAI_PhraseDialogManager*>(this);
        if (dialog_manager && !dialog_manager->GetStartDialog().size())
        {
            dialog_manager->SetStartDialog(CharacterInfo().StartDialog());
            dialog_manager->SetDefaultStartDialog(CharacterInfo().StartDialog());
        }
        m_game_name = pTrader->m_character_name;

        m_deadbody_can_take = pTrader->m_deadbody_can_take;
        m_deadbody_closed = pTrader->m_deadbody_closed;
    }
    else
    {
        CharacterInfo().m_SpecificCharacter.Load("mp_actor");
        CharacterInfo().InitSpecificCharacter("mp_actor");
        CharacterInfo().m_SpecificCharacter.data()->m_sGameName =
            (E->name_replace()[0]) ? E->name_replace() : pThis->cName().c_str();
        m_game_name = (E->name_replace()[0]) ? E->name_replace() : pThis->cName().c_str();
    }

    if (!pThis->Local())
        return TRUE;

    return TRUE;
}

void CInventoryOwner::UpdateInventoryOwner(u32 deltaT)
{
    inventory().Update();

    if (m_pTrade)
    {
        m_pTrade->UpdateTrade();
    }
    if (IsTrading())
    {
        //если мы умерли, то нет "trade"
        if (!is_alive())
        {
            StopTrading();
        }
    }

    if (IsTalking())
    {
        //если наш собеседник перестал говорить с нами,
        //то и нам нечего ждать.
        // net173: у НПС - если с ним говорит ещё кто-то из игроков, разговор
        // продолжается с последним из них (к нему и повернуться); актёр же, как
        // раньше, заканчивает, когда закончил НПС.
        const bool partner_left = !m_pTalkPartner->IsTalking() ||
            (!IsPlayer(smart_cast<const CGameObject*>(this)) && m_pTalkPartner->GetTalkPartner() != this);
        if (partner_left)
        {
            CInventoryOwner* next = IsPlayer(smart_cast<const CGameObject*>(this)) ? nullptr : latest_talker_to_me();
            if (next)
            {
                m_pTalkPartner = next;
                m_talk_started = next->m_talk_started;
            }
            else
                StopTalk();
        }

        //если мы умерли, то тоже не говорить
        if (!is_alive())
        {
            StopTalk();
        }
    }
}

//достать PDA из специального слота инвентаря
CPda* CInventoryOwner::GetPDA() const { return (CPda*)(m_inventory->ItemFromSlot(PDA_SLOT)); }

CTrade* CInventoryOwner::GetTrade()
{
    R_ASSERT2(m_pTrade, "trade for object does not init yet");
    return m_pTrade;
}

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

// net173: НПС - самый поздний из актёров, которые ещё говорят именно с ним.
CInventoryOwner* CInventoryOwner::latest_talker_to_me()
{
    CInventoryOwner* best = nullptr;
    for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
    {
        IGameObject* o = Level().Objects.o_get_by_iterator(i);
        CInventoryOwner* actor = IsPlayer(o) ? smart_cast<CInventoryOwner*>(o) : nullptr; // net1182
        if (!actor || !actor->IsTalking() || actor->GetTalkPartner() != this)
            continue;
        if (!best || actor->m_talk_started > best->m_talk_started)
            best = actor;
    }
    return best;
}

void CInventoryOwner::StopTalk()
{
    m_pTalkPartner = NULL;
    m_bTalking = false;

    CUIGameSP* ui_sp = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (ui_sp && ui_sp->TalkMenu->IsShown())
        ui_sp->TalkMenu->Stop();
}

bool CInventoryOwner::IsTalking() { return m_bTalking; }

void CInventoryOwner::StartTrading() { m_bTrading = true; }

void CInventoryOwner::StopTrading()
{
    m_bTrading = false;

    CUIGameSP* ui_sp = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (ui_sp)
    {
        ui_sp->HideActorMenu();
    }
}

bool CInventoryOwner::IsTrading() { return m_bTrading; }

//максимальный переносимы вес
float CInventoryOwner::MaxCarryWeight() const
{
    float ret = inventory().GetMaxWeight();

    const CCustomOutfit* outfit = GetOutfit();
    if (outfit)
        ret += outfit->m_additional_weight2;

    return ret;
}

CCustomOutfit* CInventoryOwner::GetOutfit() const
{
    return smart_cast<CCustomOutfit*>(inventory().ItemFromSlot(OUTFIT_SLOT));
}

CBackpack* CInventoryOwner::GetBackpack() const
{
    return smart_cast<CBackpack*>(inventory().ItemFromSlot(BACKPACK_SLOT));
}

LPCSTR CInventoryOwner::trade_section() const
{
    const CGameObject* game_object = smart_cast<const CGameObject*>(this);
    VERIFY(game_object);
    return (READ_IF_EXISTS(pSettings, r_string, game_object->cNameSect(), "trade_section", "trade"));
}

float CInventoryOwner::deficit_factor(const shared_str& section) const
{
    if (!m_purchase_list)
        return (1.f);

    return (m_purchase_list->deficit(section));
}

void CInventoryOwner::buy_supplies(CInifile& ini_file, LPCSTR section)
{
    if (!m_purchase_list)
        m_purchase_list = xr_new<CPurchaseList>();

    m_purchase_list->process(ini_file, section, *this);
}

void CInventoryOwner::sell_useless_items()
{
    CGameObject* object = smart_cast<CGameObject*>(this);

    TIItemContainer::iterator I = inventory().m_all.begin();
    TIItemContainer::iterator E = inventory().m_all.end();
    for (; I != E; ++I)
    {
        if (IThrowable* t = smart_cast<IThrowable*>(*I); t && t->throwable_is_bolt())
        {
            continue;
        }
        CInventoryItem* item = smart_cast<CInventoryItem*>(*I);
        if (item->CurrSlot() && item->cast_weapon())
            continue;

        CPda* pda = smart_cast<CPda*>(*I);
        if (pda)
        {
            if (pda->GetOriginalOwnerID() == object->ID())
            {
                continue;
            }
        }
        (*I)->SetDropManual(FALSE);
        (*I)->object().DestroyObject();
    }
}

bool CInventoryOwner::AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const
{
    return (trade_parameters().enabled(CTradeParameters::action_sell(0), item->object().cNameSect()));
}

// net1218: костюм для инвентаря (механизм) - без CCustomOutfit
bool CInventoryOwner::outfit_allows_helmet() const
{
    const CCustomOutfit* outfit = GetOutfit();
    return !outfit || outfit->bIsHelmetAvaliable;
}

u32 CInventoryOwner::outfit_artefact_slots() const
{
    const CCustomOutfit* outfit = GetOutfit();
    return outfit ? outfit->get_artefact_count() : 0;
}

// net1220: броня для CEntityCondition (перенесено из HitOutfitEffect/HitPowerEffect без изменений)
bool CInventoryOwner::armor_worn() const
{
    return inventory().ItemFromSlot(OUTFIT_SLOT) || inventory().ItemFromSlot(HELMET_SLOT);
}

float CInventoryOwner::armor_hit_through(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type)
{
    CCustomOutfit* pOutfit = (CCustomOutfit*)inventory().ItemFromSlot(OUTFIT_SLOT);
    CHelmet* pHelmet = (CHelmet*)inventory().ItemFromSlot(HELMET_SLOT);
    float new_hit_power = hit_power;
    if (pOutfit)
        new_hit_power = pOutfit->HitThroughArmor(hit_power, element, ap, add_wound, hit_type);
    if (pHelmet)
        new_hit_power = pHelmet->HitThroughArmor(new_hit_power, element, ap, add_wound, hit_type);
    return new_hit_power;
}

float CInventoryOwner::armor_power_loss(float power_loss) const
{
    const CCustomOutfit* pOutfit = GetOutfit();
    if (!pOutfit)
        return power_loss * 0.5f;
    return power_loss * pOutfit->GetPowerLoss();
}

float CInventoryOwner::outfit_hit_protection(ALife::EHitType hit_type) const // net1224
{
    const CCustomOutfit* outfit = GetOutfit();
    return outfit ? outfit->GetDefHitTypeProtection(hit_type) : 0.f;
}
