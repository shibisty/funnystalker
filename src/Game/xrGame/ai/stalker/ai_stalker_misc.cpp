////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_misc.cpp
//	Created 	: 27.02.2003
//  Modified 	: 27.02.2003
//	Author		: Dmitriy Iassenev
//	Description : Miscellaneous functions for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "ai_stalker.h"
#include "ai_stalker_impl.h"
#include "ai_stalker_space.h"
#include "inventory/Inventory.h"
#include "Game/xrGame/entities/character_info.h"
#include "objects/base/entity_relations.h" // net1224
#include "ai/memory/memory_manager.h"
#include "ai/memory/item_manager.h"
#include "stalker_movement_manager_smart_cover.h"
#include "inventory/weapon_api.h" // net1210
#include "ai/agent_manager/agent_manager.h"
#include "ai/agent_manager/agent_member_manager.h"
#include "ai/agent_manager/agent_explosive_manager.h"
#include "ai/agent_manager/agent_location_manager.h"
#include "ai/agent_manager/danger_object_location.h"
#include "ai/agent_manager/member_order.h"
#include "level/Level.h"
#include "ai/sound/sound_player.h"
#include "ai/memory/enemy_manager.h"
#include "ai/memory/danger_manager.h"
#include "ai/memory/visual_memory_manager.h"
#include "ai/agent_manager/agent_enemy_manager.h"

const u32 TOLLS_INTERVAL = 2000;
const u32 GRENADE_INTERVAL = 0 * 1000;
const float FRIENDLY_GRENADE_ALARM_DIST = 5.f;
const u32 DANGER_INFINITE_INTERVAL = 60000000;
const float DANGER_EXPLOSIVE_DISTANCE = 10.f;

bool CAI_Stalker::useful(const CItemManager* manager, const CGameObject* object) const
{
    const IExplosiveSource* explosive = smart_cast<const IExplosiveSource*>(object);

    // net147: менеджеры памяти работают и у куклы (net138), а менеджера
    // отряда у неё может не быть - без него отрядные записи просто не ведём.
    const bool squad = has_agent_manager();

    if (explosive && squad && smart_cast<const CInventoryItem*>(object))
        agent_manager().location().add(xr_new<CDangerObjectLocation>(
            object, Device.dwTimeGlobal, DANGER_INFINITE_INTERVAL, DANGER_EXPLOSIVE_DISTANCE));

    if (explosive && (explosive->explosive_parent_id() != 0xffff))
    {
        if (squad)
            agent_manager().explosive().register_explosive(explosive, object);
        CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(Level().Objects.net_Find(explosive->explosive_parent_id()));
        if (entity_alive)
            memory().danger().add(CDangerObject(entity_alive, object->Position(), Device.dwTimeGlobal,
                CDangerObject::eDangerTypeGrenade, CDangerObject::eDangerPerceiveTypeVisual, object));
    }

    if (!memory().item().useful(object))
        return (false);

    const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(object);
    if (!inventory_item || !inventory_item->useful_for_NPC())
        return (false);

    const IThrowable* bolt = smart_cast<const IThrowable*>(object);
    if (bolt && bolt->throwable_is_bolt())
        return (false);

    CInventory* inventory_non_const = const_cast<CInventory*>(&inventory());
    CInventoryItem* inventory_item_non_const = const_cast<CInventoryItem*>(inventory_item);
    if (!inventory_non_const->CanTakeItem(inventory_item_non_const))
        return (false);

    return (true);
}

float CAI_Stalker::evaluate(const CItemManager* manager, const CGameObject* object) const
{
    float distance = Position().distance_to_sqr(object->Position());
    distance = !fis_zero(distance) ? distance : EPS_L;
    return (distance);
}

bool CAI_Stalker::useful(const CEnemyManager* manager, const CEntityAlive* object) const
{
    if (has_agent_manager() && !agent_manager().enemy().useful_enemy(object, this)) // net147
        return (false);

    return (memory().enemy().useful(object));
}

ALife::ERelationType CAI_Stalker::tfGetRelationType(const CEntityAlive* tpEntityAlive) const
{
    const CInventoryOwner* pOtherIO = smart_cast<const CInventoryOwner*>(tpEntityAlive);

    ALife::ERelationType relation = ALife::eRelationTypeDummy;

    if (pOtherIO && !(const_cast<CEntityAlive*>(tpEntityAlive)->cast_base_monster()))
        relation = entity_relations::relation_type(static_cast<const CInventoryOwner*>(this), pOtherIO);

    if (ALife::eRelationTypeDummy != relation)
        return relation;
    else
        return inherited::tfGetRelationType(tpEntityAlive);
}

void CAI_Stalker::react_on_grenades()
{
    CMemberOrder* const order = agent_manager().member().member_safe(this); // net135
    if (!order)
        return;
    CMemberOrder::CGrenadeReaction& reaction = order->grenade_reaction();
    if (!reaction.m_processing)
        return;

    if (Device.dwTimeGlobal < reaction.m_time + GRENADE_INTERVAL)
        return;

    //	u32							interval = AFTER_GRENADE_DESTROYED_INTERVAL;
    const IThrowable* missile = dynamic_cast<const IThrowable*>(reaction.m_grenade); // net1210
    const CGameObject* missile_object = dynamic_cast<const CGameObject*>(reaction.m_grenade);
    //	if (missile && (missile->destroy_time() > Device.dwTimeGlobal))
    //		interval				= missile->destroy_time() - Device.dwTimeGlobal + AFTER_GRENADE_DESTROYED_INTERVAL;
    //	m_object->agent_manager().add_danger_location(reaction.m_game_object->Position(),Device.dwTimeGlobal,interval,GRENADE_RADIUS);

    if (missile && missile_object && agent_manager().member().group_behaviour())
    {
        //		Msg						("%6d : Stalker %s : grenade reaction",Device.dwTimeGlobal,*m_object->cName());
        CEntityAlive* initiator =
            smart_cast<CEntityAlive*>(Level().Objects.net_Find(reaction.m_grenade->explosive_parent_id()));
        /*		VERIFY2					(
                    initiator,
                    make_string(
                        "grenade[%d][%s], parent[%d]",
                        missile->ID(),
                        missile->cName().c_str(),
                        reaction.m_grenade->explosive_parent_id()
                    )
                );
        */
        if (initiator)
        {
            if (is_relation_enemy(initiator))
                sound().play(StalkerSpace::eStalkerSoundGrenadeAlarm);
            else if (missile_object->Position().distance_to(Position()) < FRIENDLY_GRENADE_ALARM_DIST)
            {
                u32 const time = missile->throwable_destroy_time() >= Device.dwTimeGlobal ?
                    u32(missile->throwable_destroy_time() - Device.dwTimeGlobal) :
                    0;
                sound().play(StalkerSpace::eStalkerSoundFriendlyGrenadeAlarm, time + 1500, time + 1000);
            }
        }
    }

    reaction.clear();
}

void CAI_Stalker::react_on_member_death()
{
    CMemberOrder* const order = agent_manager().member().member_safe(this); // net135
    if (!order)
        return;
    CMemberOrder::CMemberDeathReaction& reaction = order->member_death_reaction();
    if (!reaction.m_processing)
        return;

    if (Device.dwTimeGlobal < reaction.m_time + TOLLS_INTERVAL)
        return;

    if (agent_manager().member().group_behaviour())
    {
        if (!reaction.m_member->g_Alive())
            sound().play(StalkerSpace::eStalkerSoundTolls, 3000, 2000);
        else
            sound().play(StalkerSpace::eStalkerSoundWounded, 3000, 2000);
    }

    reaction.clear();
}

void CAI_Stalker::process_enemies()
{
    if (memory().enemy().selected())
        return;

    typedef MemorySpace::squad_mask_type squad_mask_type;
    typedef CVisualMemoryManager::VISIBLES VISIBLES;

    squad_mask_type mask = memory().visual().mask();
    VISIBLES::const_iterator I = memory().visual().objects().begin();
    VISIBLES::const_iterator E = memory().visual().objects().end();
    for (; I != E; ++I)
    {
        if (!(*I).visible(mask))
            continue;

        const CAI_Stalker* member = smart_cast<const CAI_Stalker*>((*I).m_object);
        if (!member)
            continue;

        if (is_relation_enemy(member))
            continue;

        if (!member->g_Alive())
            continue;

        if (!member->memory().enemy().selected())
        {
            if (!memory().danger().selected() && member->memory().danger().selected())
                memory().danger().add(*member->memory().danger().selected());
            continue;
        }

        //Alundaio: Only transfer enemy if I can see member at this very moment!
        if (!memory().visual().visible_now(member))
            continue;
        //Alundaio: END

        memory().make_object_visible_somewhen(member->memory().enemy().selected());
        break;
    }
}
