#include "pch_script.h"

#include "Weapon.h"
#include "WeaponMagazined.h"
#include "WeaponMagazinedWGrenade.h"
#include "WeaponCustomPistol.h"
#include "Grenade.h"
#include "WeaponBinoculars.h"
#include "WeaponAmmo.h"
#include "WeaponKnife.h"
#include "WeaponAutomaticShotgun.h"
#include "WeaponShotgun.h"
#include "inventory/eatable_item_object.h" // net1292
#include "inventory/inventory_item_object.h" // net1307
#include "items/explosives/ExplosiveItem.h"
#include "objects/InventoryBox.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeapon, CGameObject) // net1257
void CWeapon::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeapon, CGameObject>("CWeapon")
            .def(constructor<>())
            .def("can_kill", (bool (CWeapon::*)() const)&CWeapon::can_kill)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponMagazined, CWeapon) // net1257
void CWeaponMagazined::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponMagazined, CWeapon>("CWeaponMagazined")
            .def(constructor<>())
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponMagazinedWGrenade, CWeaponMagazined) // net1257
void CWeaponMagazinedWGrenade::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponMagazinedWGrenade, CWeaponMagazined>("CWeaponMagazinedWGrenade")
            .def(constructor<>())
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponBinoculars, CWeaponMagazined) // net1257
void CWeaponBinoculars::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponBinoculars, CWeaponMagazined>("CWeaponBinoculars")
            .def(constructor<>())
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponShotgun, CWeaponMagazined) // net1257
void CWeaponShotgun::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
        [
            class_<CWeaponShotgun, CWeaponMagazined>("CWeaponShotgun")
                .def(constructor<>())
        ];
}

// net1268 (G4.1): CWeaponFN2000 убран (пустой класс; wpn_fn2000 - CWeaponMagazined)

IMPLEMENT_SCRIPT_REGISTER_NODE(CGrenade, CGameObject, CExplosive) // net1288 (было CF1)
void CGrenade::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CGrenade, bases<CGameObject, CExplosive>>("CGrenade") // net1288: F1, РГД-5 - секции
            .def(constructor<>()),
        // new 14.10.08 peacemaker
        class_<CWeaponAmmo, CGameObject>("CWeaponAmmo")
            .def(constructor<>()),
        class_<CInventoryItemObject, CGameObject>("CInventoryItemObject") // net1307: прицел, глушитель, подствольник - класс конфига
            .def(constructor<>()),
        class_<CEatableItemObject, CGameObject>("CEatableItemObject") // net1292: аптечки, антирад, еда, бутылка - секции
            .def(constructor<>()),
        class_<CInventoryBox, CGameObject>("CInventoryBox")
            .def(constructor<>()),
        class_<CExplosiveItem, bases<CGameObject, CExplosive>>("CExplosiveItem")
            .def(constructor<>())
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponKnife, CWeapon) // net1257
void CWeaponKnife::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponKnife, CWeapon>("CWeaponKnife")
            .def(constructor<>())
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponAutomaticShotgun, CWeaponMagazined) // net1257
void CWeaponAutomaticShotgun::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponAutomaticShotgun, CWeaponMagazined>("CWeaponAutomaticShotgun")
            .def(constructor<>())
    ];
}

// net1288 (G4.17): пистолеты - секции (ПМ, ПБ, HPSA, USP45, Walther; СВУ - CWeaponCustomPistol)
IMPLEMENT_SCRIPT_REGISTER_NODE(CWeaponCustomPistol, CWeaponMagazined)
void CWeaponCustomPistol::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponCustomPistol, CWeaponMagazined>("CWeaponCustomPistol")
            .def(constructor<>())
    ];
}
