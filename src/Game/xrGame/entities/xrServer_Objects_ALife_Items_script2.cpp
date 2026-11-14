////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Objects_ALife_Items_script2.cpp
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Dmitriy Iassenev
//	Description : Server items for ALife simulator, script export, the second part
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "xrServer_Objects_ALife_Items.h"
#include "xrServer_script_macroses.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemPDA, CSE_ALifeItem) // net1257
void CSE_ALifeItemPDA::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemPDA, "cse_alife_item_pda", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemDocument, CSE_ALifeItem) // net1257
void CSE_ALifeItemDocument::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemDocument, "cse_alife_item_document", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemGrenade, CSE_ALifeItem) // net1257
void CSE_ALifeItemGrenade::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemGrenade, "cse_alife_item_grenade", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemExplosive, CSE_ALifeItem) // net1257
void CSE_ALifeItemExplosive::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemExplosive, "cse_alife_item_explosive", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemBolt, CSE_ALifeItem) // net1257
void CSE_ALifeItemBolt::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemBolt, "cse_alife_item_bolt", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemCustomOutfit, CSE_ALifeItem) // net1257
void CSE_ALifeItemCustomOutfit::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemCustomOutfit, "cse_alife_item_custom_outfit", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemHelmet, CSE_ALifeItem) // net1257
void CSE_ALifeItemHelmet::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(CSE_ALifeItemHelmet, "cse_alife_item_helmet", CSE_ALifeItem)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemWeaponMagazined, CSE_ALifeItemWeapon) // net1257
void CSE_ALifeItemWeaponMagazined::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_item1(
            CSE_ALifeItemWeaponMagazined, "cse_alife_item_weapon_magazined", CSE_ALifeItemWeapon)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CSE_ALifeItemWeaponMagazinedWGL, CSE_ALifeItemWeaponMagazined) // net1257
void CSE_ALifeItemWeaponMagazinedWGL::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
        [
            luabind_class_item1(
                CSE_ALifeItemWeaponMagazinedWGL, "cse_alife_item_weapon_magazined_w_gl", CSE_ALifeItemWeaponMagazined)
        ];
}
