////////////////////////////////////////////////////////////////////////////
//	Module 		: eatable_item.cpp
//	Created 	: 24.03.2003
//  Modified 	: 29.01.2004
//	Author		: Yuri Dobronravin
//	Description : Eatable item
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "eatable_item.h"
#include "entities/clsid_game.h" // net1292
#include "objects/base/bp_check.h" // net1304
#include "xrMessages.h"
#include "physic_item.h"
#include "level/Level.h"
#include "objects/base/entity_alive.h"
#include "objects/base/EntityCondition.h"
#include "InventoryOwner.h"
#include "eatable_item_net.h" // net1215: эффект удалённому игроку (net313) - домен

CEatableItem::CEatableItem()
{
    m_physic_item = 0;
    m_iRemainingUses = 1;
}

CEatableItem::~CEatableItem() {}
IFactoryObject* CEatableItem::_construct()
{
    m_physic_item = smart_cast<CPhysicItem*>(this);
    return (inherited::_construct());
}

void CEatableItem::Load(LPCSTR section)
{
    inherited::Load(section);

    // net1278 (GS3): `eat_portions_num` ЗП - запасной ключ к `max_uses` OpenXRay
    m_iRemainingUses = m_eat->max_uses =
        READ_IF_EXISTS(pSettings, r_u8, section, "max_uses", READ_IF_EXISTS(pSettings, r_u8, section, "eat_portions_num", 1));
    // net1270 (G4.6): блюпринт `eatable.max_uses` (блюпринт - из строки секции: компоненты к этому моменту могут быть
    // ещё не собраны)
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp) && pSettings->line_exist(bp, "eatable.max_uses"))
            m_iRemainingUses = m_eat->max_uses = pSettings->r_u8(bp, "eatable.max_uses");
    }
    m_eat->remove_after_use = READ_IF_EXISTS(pSettings, r_bool, section, "remove_after_use", true);
    m_eat->weight_full = m_data->weight; // net1233
    m_eat->weight_empty = READ_IF_EXISTS(pSettings, r_float, section, "empty_weight", 0.0f);

    if (IsUsingCondition())
    {
        if (m_eat->max_uses > 0)
            SetCondition(float(m_iRemainingUses) / float(m_eat->max_uses)); // net1278: было целочисленное деление
        else
            SetCondition(0.f);
    }
}

void CEatableItem::load(IReader& packet)
{
    inherited::load(packet);

    m_iRemainingUses = packet.r_u8();
    // net1278 (GS3): остаток - состояние, максимум - свойство блюпринта: остаток не больше максимума (255 - бесконечный)
    if (m_eat->max_uses != u8(-1) && m_iRemainingUses != u8(-1) && m_iRemainingUses > m_eat->max_uses)
        m_iRemainingUses = m_eat->max_uses;
}

void CEatableItem::save(NET_Packet& packet)
{
    inherited::save(packet);

    packet.w_u8(m_iRemainingUses);
}

bool CEatableItem::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return FALSE;

    if (IsUsingCondition())
    {
        if (m_eat->max_uses > 0)
            SetCondition(float(m_iRemainingUses) / float(m_eat->max_uses)); // net1278: было целочисленное деление
        else
            SetCondition(0);
    }

    return TRUE;
};

bool CEatableItem::Useful() const
{
    if (!inherited::Useful())
        return false;

    //проверить не все ли еще съедено
    if (m_iRemainingUses == 0 && CanDelete())
        return false;

    return true;
}

void CEatableItem::OnH_A_Independent()
{
    inherited::OnH_A_Independent();
    if (!Useful())
    {
        if (object().Local() && OnServer())
            object().DestroyObject();
    }
}

void CEatableItem::OnH_B_Independent(bool just_before_destroy)
{
    if (!Useful())
    {
        object().setVisible(FALSE);
        object().setEnabled(FALSE);
        if (m_physic_item)
            m_physic_item->m_ready_to_destroy = true;
    }
    inherited::OnH_B_Independent(just_before_destroy);
}

void CEatableItem::ApplyEffects(CEntityAlive* entity_alive, const shared_str& section)
{
    SMedicineInfluenceValues V;
    LoadInfluence(V, section); // net1270: блюпринт поверх секции
    entity_alive->conditions().ApplyInfluence(V, section);

    // net1271 (G4.7): бустеры - секция и `eatable.boost_*` / `eatable.boost_time` блюпринта поверх (блюпринт может
    // добавить бустер, которого в секции нет); net1278 - в LoadBooster
    for (u8 i = 0; i < (u8)eBoostMaxCount; i++)
    {
        SBooster B;
        if (LoadBooster(B, section, i))
            entity_alive->conditions().ApplyBooster(B, section);
    }
}

// net1278 (GS3): бустер типа type секции с блюпринтом поверх; false - у предмета такого нет. Из ApplyEffects (net1271) -
// и для профиля игрока: действующий бустер хранится секцией и остатком времени, значение - отсюда
bool CEatableItem::LoadBooster(SBooster& B, const shared_str& section, int type_index)
{
    const EBoostParams type = EBoostParams(type_index);
    shared_str bp;
    if (pSettings->line_exist(section, "blueprint"))
    {
        bp = pSettings->r_string(section, "blueprint");
        if (!pSettings->section_exist(bp))
            bp = nullptr;
    }
    string64 bp_key;
    xr_sprintf(bp_key, "eatable.%s", ef_boosters_section_names[type]);
    const bool in_section = pSettings->line_exist(section.c_str(), ef_boosters_section_names[type]);
    const bool in_bp = bp.size() && pSettings->line_exist(bp, bp_key);
    if (!in_section && !in_bp)
        return false;
    if (in_section)
        B.Load(section, type);
    else
    {
        B.m_type = type;
        B.fBoostValue = 0.f;
        B.fBoostTime = pSettings->read_if_exists<float>(section, "boost_time", 0.f);
    }
    if (bp.size())
    {
        B.fBoostTime = pSettings->read_if_exists<float>(bp, "eatable.boost_time", B.fBoostTime);
        B.fBoostValue = pSettings->read_if_exists<float>(bp, bp_key, B.fBoostValue);
    }
    B.source = section;
    return true;
}

// net1270 (G4.6): `eatable.<ключ>` блюпринта (eat_health, eat_power, eat_satiety, eat_radiation, wounds_heal_perc,
// eat_max_power, eat_alcohol, apply_time_sec) поверх секции; блюпринт - из строки `blueprint` секции, поэтому то же и у
// клиента кооператива (ItemEffect несёт только секцию)
void CEatableItem::LoadInfluence(SMedicineInfluenceValues& V, const shared_str& section)
{
    V.Load(section);
    if (!pSettings->line_exist(section, "blueprint"))
        return;
    const shared_str bp = pSettings->r_string(section, "blueprint");
    if (!pSettings->section_exist(bp))
        return;
    V.fHealth = pSettings->read_if_exists<float>(bp, "eatable.eat_health", V.fHealth);
    V.fPower = pSettings->read_if_exists<float>(bp, "eatable.eat_power", V.fPower);
    V.fSatiety = pSettings->read_if_exists<float>(bp, "eatable.eat_satiety", V.fSatiety);
    V.fRadiation = pSettings->read_if_exists<float>(bp, "eatable.eat_radiation", V.fRadiation);
    V.fWoundsHeal = pSettings->read_if_exists<float>(bp, "eatable.wounds_heal_perc", V.fWoundsHeal);
    clamp(V.fWoundsHeal, 0.f, 1.f);
    V.fMaxPowerUp = pSettings->read_if_exists<float>(bp, "eatable.eat_max_power", V.fMaxPowerUp);
    V.fAlcohol = pSettings->read_if_exists<float>(bp, "eatable.eat_alcohol", V.fAlcohol);
    V.fTimeTotal = pSettings->read_if_exists<float>(bp, "eatable.apply_time_sec", V.fTimeTotal);
}

bool CEatableItem::UseBy(CEntityAlive* entity_alive)
{
    CInventoryOwner* IO = smart_cast<CInventoryOwner*>(entity_alive);
    R_ASSERT(IO);
    R_ASSERT(m_pInventory == IO->m_inventory);
    R_ASSERT(object().H_Parent()->ID() == entity_alive->ID());

    ApplyEffects(entity_alive, m_physic_item->cNameSect());

    eatable_item_net::forward_effect(entity_alive, m_physic_item->cNameSect()); // net313

    if (!IsGameTypeSingle() && OnServer())
    {
        NET_Packet tmp_packet;
        CGameObject::u_EventGen(tmp_packet, GEG_PLAYER_USE_BOOSTER, entity_alive->ID());
        tmp_packet.w_u16(object_id());
        Level().Send(tmp_packet);
    }

    // If uses 255, then skip the decrement for infinite usages
    const u8 uses_before = m_iRemainingUses; // net1304
    if (m_iRemainingUses != u8(-1))
    {
        if (m_iRemainingUses > 0)
            --m_iRemainingUses;
        else
            m_iRemainingUses = 0;
    }
    // net1304 (bp_expect): употребление - ровно минус доза (eatable.max_uses); 255 - бесконечный
    if (uses_before != u8(-1) && uses_before > 0 && m_iRemainingUses != uses_before - 1)
    {
        string128 what;
        xr_sprintf(what, "use: doses %u -> %u, expected %u (max_uses %u)", u32(uses_before), u32(m_iRemainingUses),
            u32(uses_before - 1), u32(m_eat->max_uses));
        gameplay::bp_check::expect_failed(object(), what);
    }

    if (IsUsingCondition())
    {
        if (m_eat->max_uses > 0)
            SetCondition(float(m_iRemainingUses) / float(m_eat->max_uses)); // net1278: было целочисленное деление
        else
            SetCondition(0.f);
    }

    return true;
}

float CEatableItem::Weight() const
{
    float res = inherited::Weight();

    if (IsUsingCondition())
    {
        const float net_weight = m_eat->weight_full - m_eat->weight_empty;
        const float use_weight = m_eat->max_uses > 0 ? net_weight / m_eat->max_uses : 0.f;

        res = m_eat->weight_empty + m_iRemainingUses * use_weight;
    }

    return res;
}

// net1292 (G4.18): см. eatable_item.h
pcstr CEatableItem::UseActionText() const
{
    const shared_str& sect = object().cNameSect();
    if (pSettings->line_exist(sect, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(sect, "blueprint");
        if (pSettings->section_exist(bp) && pSettings->line_exist(bp, "eatable.use_action"))
            return pSettings->r_string(bp, "eatable.use_action");
    }
    if (pSettings->line_exist(sect, "use_action"))
        return pSettings->r_string(sect, "use_action");
    switch (object().CLS_ID)
    {
    case CLSID_IITEM_MEDKIT:
    case CLSID_IITEM_BANDAGE:
    case CLSID_IITEM_ANTIRAD:
    case xray::make_clsid("S_MEDKI "):
    case xray::make_clsid("S_BANDG "):
    case xray::make_clsid("S_ANTIR "): return "st_use";
    case CLSID_IITEM_BOTTLE:
    case xray::make_clsid("S_BOTTL "): return "st_drink";
    default: break;
    }
    // XXX: Xottab_DUTY - прежняя эвристика по имени секции
    if (!xr_strcmp(sect, "vodka") || !xr_strcmp(sect, "energy_drink"))
        return "st_drink";
    if (!xr_strcmp(sect, "bread") || !xr_strcmp(sect, "kolbasa") || !xr_strcmp(sect, "conserva"))
        return "st_eat";
    return "st_use";
}
