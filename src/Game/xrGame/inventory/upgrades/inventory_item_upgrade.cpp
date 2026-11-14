////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_item_upgrade.cpp
//	Created 	: 27.11.2007
//  Modified 	: 27.11.2007
//	Author		: Sokolov Evgeniy
//	Description : Inventory item upgrades class impl
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "inventory/inventory_item.h"
#include "inventory/inventory_item_impl.h"

#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Core/xrCore/common/object_broker.h"

#include "ai/ai_space.h"
#include "alife/alife_simulator.h"
#include "inventory_upgrade_manager.h"
#include "inventory_upgrade.h"
#include "level/Level.h"
#include "inventory/weapon_api.h" // net1209

extern XRGAMEPLAY_DATA int g_normalize_mouse_sens;
extern XRGAMEPLAY_DATA int g_normalize_upgrade_mouse_sens;

bool CInventoryItem::has_upgrade_group(const shared_str& upgrade_group_id)
{
    auto it = m_upgrades.cbegin();
    auto it_e = m_upgrades.cend();

    for (; it != it_e; ++it)
    {
        inventory::upgrade::Upgrade* upgrade = inventory::upgrade::manager().get_upgrade(*it);
        if (upgrade->parent_group_id() == upgrade_group_id)
            return true;
    }
    return false;
}

bool CInventoryItem::has_upgrade_group_by_upgrade_id(const shared_str& upgrade_id)
{
    inventory::upgrade::Upgrade* upgrade = inventory::upgrade::manager().get_upgrade(upgrade_id);

    if (!upgrade)
    {
        return false;
    }

    return has_upgrade_group(upgrade->parent_group_id());
}

bool CInventoryItem::has_upgrade(const shared_str& upgrade_id)
{
    if (m_section_id == upgrade_id)
    {
        return true;
    }
    return (std::find(m_upgrades.begin(), m_upgrades.end(), upgrade_id) != m_upgrades.end());
}

void CInventoryItem::add_upgrade(const shared_str& upgrade_id, bool loading)
{
    if (!has_upgrade(upgrade_id))
    {
        m_upgrades.push_back(upgrade_id);

        if (!loading)
        {
            NET_Packet P;
            CGameObject::u_EventGen(P, GE_INSTALL_UPGRADE, object_id());
            P.w_stringZ(upgrade_id);
            CGameObject::u_EventSend(P);
        }
    }
}

bool CInventoryItem::get_upgrades_str(string2048& res) const
{
    int prop_count = 0;
    res[0] = 0;
    auto ib = m_upgrades.cbegin();
    auto ie = m_upgrades.cend();
    inventory::upgrade::Upgrade* upgr;
    for (; ib != ie; ++ib)
    {
        upgr = inventory::upgrade::manager().get_upgrade(*ib);
        if (!upgr)
        {
            continue;
        }

        LPCSTR upgr_section = upgr->section();
        if (prop_count > 0)
        {
            xr_strcat(res, sizeof(res), ", ");
        }
        xr_strcat(res, sizeof(res), upgr_section);
        ++prop_count;
    }
    if (prop_count > 0)
    {
        return true;
    }
    return false;
}

bool CInventoryItem::equal_upgrades(Upgrades_type const& other_upgrades) const
{
    if (m_upgrades.size() != other_upgrades.size())
    {
        return false;
    }

    auto ib = m_upgrades.cbegin();
    auto ie = m_upgrades.cend();
    for (; ib != ie; ++ib)
    {
        shared_str const& name1 = (*ib);
        bool upg_equal = false;
        auto ib2 = other_upgrades.cbegin();
        auto ie2 = other_upgrades.cend();
        for (; ib2 != ie2; ++ib2)
        {
            if (name1.equal((*ib2)))
            {
                upg_equal = true;
                break; // from for2, in for1
            }
        }
        if (!upg_equal)
        {
            return false;
        }
    }
    return true;
}

#ifdef DEBUG
void CInventoryItem::log_upgrades()
{
    Msg("* all upgrades of item = %s", m_section_id.c_str());
    auto ib = m_upgrades.cbegin();
    auto ie = m_upgrades.cend();
    for (; ib != ie; ++ib)
    {
        Msg("    %s", (*ib).c_str());
    }
    Msg("* finish - upgrades of item = %s", m_section_id.c_str());
}
#endif // DEBUG

void CInventoryItem::net_Spawn_install_upgrades(CSE_Abstract* DC) // net_Spawn
{
    // net171: и на клиенте-марионетке - его менеджер без скриптов
    // (inventory::upgrade::manager()). Раньше без A-Life выход: клиентская
    // копия улучшенного оружия/костюма жила с базовыми параметрами.
    if (!IsGameTypeSingle())
    {
        return;
    }

    CSE_ALifeInventoryItem* pSE_InventoryItem = smart_cast<CSE_ALifeInventoryItem*>(DC);
    if (!pSE_InventoryItem)
    {
        return;
    }

    Upgrades_type saved_upgrades = pSE_InventoryItem->m_upgrades;

    m_upgrades.clear();

    inventory::upgrade::manager().init_install(*this); // from pSettings

    for (const auto& upgrade : saved_upgrades)
    {
        inventory::upgrade::manager().upgrade_install(*this, upgrade.c_str(), true);
    }
}

// net171: клиент - апгрейд, установленный сервером (GE_INSTALL_UPGRADE или вид
// окна апгрейда). Ставится как при загрузке: без условий, эффектов скриптов и
// pre_install_upgrade (разрядку магазина и снятие аддонов сделал сервер, их
// итог приходит своими событиями). Повторная установка того же апгрейда
// удвоила бы параметры (can_install при loading не проверяет has_upgrade),
// отсюда проверка.
void CInventoryItem::net_install_upgrade(const shared_str& upgrade_id)
{
    inventory::upgrade::Manager& mgr = inventory::upgrade::manager();
    if (!upgrade_id.size() || has_upgrade(upgrade_id) || !mgr.get_root(m_section_id) || !mgr.get_upgrade(upgrade_id))
        return;
    mgr.upgrade_install(*this, upgrade_id, true);
}

bool CInventoryItem::install_upgrade(LPCSTR section) { return install_upgrade_impl(section, false); }
bool CInventoryItem::verify_upgrade(LPCSTR section) { return install_upgrade_impl(section, true); }

bool CInventoryItem::install_upgrade_impl(LPCSTR section, bool test)
{
    bool result = process_if_exists(section, "cost", &CInifile::r_u32, m_data->cost, test); // net1233: данные в item
    result |= process_if_exists(section, "inv_weight", &CInifile::r_float, m_data->weight, test);

    bool result2 = false;
    if (BaseSlot() != NO_ACTIVE_SLOT)
    {
        bool value = m_flags.test(FRuckDefault);
        result2 = process_if_exists_set(section, "default_to_ruck", &CInifile::r_bool, value, test);
        if (result2 && !test)
        {
            m_flags.set(FRuckDefault, value);
        }
        result |= result2;

        value = m_flags.test(FAllowSprint);
        result2 = process_if_exists_set(section, "sprint_allowed", &CInifile::r_bool, value, test);
        if (result2 && !test)
        {
            m_flags.set(FAllowSprint, value);
        }
        result |= result2;

        if (!g_normalize_upgrade_mouse_sens)
        {
            result |= process_if_exists(section, "control_inertion_factor", &CInifile::r_float, m_fControlInertionFactor, test);
        }

        const bool needsNormalizedUpgradeSens = g_normalize_mouse_sens && !g_normalize_upgrade_mouse_sens;
        if (needsNormalizedUpgradeSens)
        {
            if (m_fControlInertionFactor < 0.f)
            {
                float upgr_factor = pSettings->read_if_exists<float>(section, "control_inertion_factor", 1.0f);
                if (abs(upgr_factor) > 1)
                    upgr_factor /= 4;
                else if (abs(upgr_factor) >= 0.5)
                    upgr_factor /= 3;
                else if (abs(upgr_factor) > 0.1)
                    upgr_factor /= 2;

                m_fControlInertionFactor = 1.f + upgr_factor;
                clamp(m_fControlInertionFactor, 0.1f, 1.f);
            }
        }
    }

    pcstr str = nullptr;
    result2 = process_if_exists_set(section, "immunities_sect", &CInifile::r_string, str, test);
    if (result2 && !test)
        CHitImmunity::LoadImmunities(str, pSettings);

    result2 = process_if_exists_set(section, "immunities_sect_add", &CInifile::r_string, str, test);
    if (result2 && !test)
        CHitImmunity::AddImmunities(str, pSettings);

    return result;
}

void CInventoryItem::pre_install_upgrade()
{
    IWeaponMagazine* wm = smart_cast<IWeaponMagazine*>(this);
    if (wm)
    {
        wm->UnloadMagazine();

        IWeaponGrenadeLauncher* wg = smart_cast<IWeaponGrenadeLauncher*>(this);
        IWeapon* wgw = wg ? smart_cast<IWeapon*>(this) : nullptr;
        if (wg && wgw)
        {
            if (wgw->IsGrenadeLauncherAttached())
            {
                wg->PerformSwitchGL();
                wm->UnloadMagazine();
                wg->PerformSwitchGL(); // restore state
            }
        }
    }

    IWeapon* weapon = smart_cast<IWeapon*>(this);
    IWeaponMagazine* weapon_m = smart_cast<IWeaponMagazine*>(this); // net1209: Detach - у магазинного
    if (weapon && weapon_m)
    {
        if (weapon->ScopeAttachable() && weapon->IsScopeAttached())
        {
            weapon_m->Detach(weapon->GetScopeName().c_str(), true);
        }
        if (weapon->SilencerAttachable() && weapon->IsSilencerAttached())
        {
            weapon_m->Detach(weapon->GetSilencerName().c_str(), true);
        }
        if (weapon->GrenadeLauncherAttachable() && weapon->IsGrenadeLauncherAttached())
        {
            weapon_m->Detach(weapon->GetGrenadeLauncherName().c_str(), true);
        }
    }
}
