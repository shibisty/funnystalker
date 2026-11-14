#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API
////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_upgrade_manager.h
//	Created 	: 19.10.2007
//  Modified 	: 27.11.2007
//	Author		: Dmitriy Iassenev, Evgeniy Sokolov
//	Description : inventory upgrade manager class
////////////////////////////////////////////////////////////////////////////

#ifndef INVENTORY_UPGRADE_MANAGER_H_INCLUDED
#define INVENTORY_UPGRADE_MANAGER_H_INCLUDED

#include "Core/xrCore/common/Noncopyable.hpp"
#include "Core/xrCore/Containers/AssociativeVector.hpp"
#include "inventory/inventory_item_object.h"

#include "inventory_upgrade_base.h"

namespace inventory
{
namespace upgrade
{
class Upgrade;
class Root;
class Group;
class Property;

struct shared_str_predicate
{
    IC bool operator()(const shared_str& a, const shared_str& b) const { return (a._get() < b._get()); }
};

class XRGAMEPLAY_API Manager : private Noncopyable
{
public:
    typedef AssociativeVector<shared_str, Property*, shared_str_predicate> Properties_type;

private:
    typedef AssociativeVector<shared_str, Root*, shared_str_predicate> Roots_type;
    typedef AssociativeVector<shared_str, Group*, shared_str_predicate> Groups_type;
    typedef AssociativeVector<shared_str, Upgrade*, shared_str_predicate> Upgrades_type;

public:
    // net171: scripted = false - менеджер клиента-марионетки: то же дерево
    // апгрейдов из конфигов, но без функторов условий/эффектов/подсказок
    // (inventory_upgrades.script считает деньги и условия через db.actor и
    // механика - это мир сервера). Состояния апгрейдов клиент берёт из вида,
    // присланного сервером (mp/client/upgrade.h).
    Manager(bool scripted = true);
    virtual ~Manager(); // change this to debug_make_final<Manager>();

    bool scripted() const { return m_scripted; }

public:
    Root* get_root(shared_str const& root_id);
    Group* get_group(shared_str const& group_id);
    Upgrade* get_upgrade(shared_str const& upgrade_id);
    Property* get_property(shared_str const& property_id);

    Root* add_root(shared_str const& root_id);
    Group* add_group(shared_str const& group_id, UpgradeBase& parent_upgrade);
    Upgrade* add_upgrade(shared_str const& upgrade_id, Group& parent_group);
    Property* add_property(shared_str const& property_id);

    bool make_known_upgrade(CInventoryItem& item, shared_str const& upgrade_id);
    bool make_known_upgrade(shared_str const& upgrade_id);
    bool is_known_upgrade(CInventoryItem& item, shared_str const& upgrade_id);
    bool is_known_upgrade(shared_str const& upgrade_id);
    //*			bool		is_disabled_upgrade( CInventoryItem& item, shared_str const& upgrade_id );

    bool can_install_upgrade(CInventoryItem& item, shared_str const& upgrade_id);
    bool can_add_upgrade(CInventoryItem& item, shared_str const& upgrade_id);
    bool upgrade_install(CInventoryItem& item, shared_str const& upgrade_id, bool loading);
    bool upgrade_add(CInventoryItem& item, shared_str const& upgrade_id);
    void init_install(CInventoryItem& item);

    bool compute_range(LPCSTR parameter, float& low, float& high);
    LPCSTR get_item_scheme(CInventoryItem& item);
    LPCSTR get_upgrade_by_index(CInventoryItem& item, Ivector2 const& index);

#ifdef DEBUG
    void log_hierarchy();
    void test_all_upgrades(CInventoryItem& item);
#endif // DEBUG

    void highlight_hierarchy(CInventoryItem& item, shared_str const& upgrade_id);
    void reset_highlight(CInventoryItem& item);

private:
    void load_all_inventory();
    void load_all_properties();

    Upgrade* upgrade_verify(shared_str const& item_section, shared_str const& upgrade_id);
    static bool item_upgrades_exist(shared_str const& item_id);

    void compute_range_section(LPCSTR section, LPCSTR parameter, float& low, float& high);

private:
    Roots_type m_roots;
    Groups_type m_groups;
    Upgrades_type m_upgrades;

public:
    Properties_type m_properties;

private:
    bool m_scripted;

}; // class Manager

// net171: менеджер апгрейдов этого процесса. Где есть A-Life (хост, сервер) -
// его менеджер; на клиенте-марионетке - свой, без скриптов, создаётся по
// первому обращению и живёт до сноса уровня (destroy_client_manager в
// ~CLevel: держит luabind-функторы свойств, их надо отпустить до Lua).
// Раньше клиент не имел менеджера вовсе: окно апгрейда не строилось, а
// установленные апгрейды предметов на клиенте не применялись
// (net_Spawn_install_upgrades выходил без A-Life) - оружие клиента жило с
// базовыми характеристиками.
XRGAMEPLAY_API Manager& manager(); // net1257
XRGAMEPLAY_API void destroy_client_manager();

} // namespace upgrade
} // namespace inventory

#include "inventory_upgrade_manager_inline.h"

#endif // INVENTORY_UPGRADE_MANAGER_H_INCLUDED
