////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_switch_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator switch manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_switch_manager.h"
#include "xrServer_Objects_ALife.h"
#include "alife_graph_registry.h"
#include "alife_object_registry.h"
#include "alife_schedule_registry.h"
#include "Game/xrAICore/Navigation/game_level_cross_table.h"
#include "server/xrServer.h"
#include "ai/ai_space.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Core/xrCore/net/NET_Messages.h"

#include "alife_online_prefetch.h" // net918 (RS2); net1254: не только DEBUG - прогрев зовётся во всех сборках
#include "xrServer_Objects_ALife_Monsters.h"
#ifdef DEBUG
#include "level/Level.h"
#endif // DEBUG

using namespace ALife;

struct remove_non_savable_predicate
{
    IPureServer* m_server;

    IC remove_non_savable_predicate(IPureServer* server)
    {
        VERIFY(server);
        m_server = server;
    }

    IC bool operator()(const ALife::_OBJECT_ID& id) const
    {
        CSE_Abstract* object = m_server->GetGameState()->get_entity_from_eid(id);
        VERIFY(object);
        CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(object);
        VERIFY(alife_object);
        return (!alife_object->can_save());
    }
};

CALifeSwitchManager::~CALifeSwitchManager() {}
void CALifeSwitchManager::add_online(CSE_ALifeDynamicObject* object, bool update_registries)
{
    START_PROFILE("ALife/switch/add_online")
    VERIFY((ai().game_graph().vertex(object->m_tGraphID)->level_id() == graph().level().level_id()));

    object->m_bOnline = true;

    NET_Packet tNetPacket;
    CSE_Abstract* l_tpAbstract = smart_cast<CSE_Abstract*>(object);
    server().entity_Destroy(l_tpAbstract);
    object->s_flags._or (M_SPAWN_UPDATE);
    ClientID clientID;
    clientID.set(server().GetServerClient() ? server().GetServerClient()->ID.value() : 0);
    server().Process_spawn(tNetPacket, clientID, FALSE, l_tpAbstract);
    object->s_flags._and (u16(-1) ^ M_SPAWN_UPDATE);

	//Alundaio: Workaround for crash with corpses that end up outside AI map
    //R_ASSERT3(!object->used_ai_locations() || ai().level_graph().valid_vertex_id(object->m_tNodeID),
    //          "Invalid vertex for object ", object->name_replace());

#ifndef MASTER_GOLD
    if (psAI_Flags.test(aiALife))
        Msg("[LSS] Spawning object [%s][%s][%d]", object->name_replace(), object->s_name.c_str(), object->ID);
#endif

    object->add_online(update_registries);
    STOP_PROFILE
}

void CALifeSwitchManager::remove_online(CSE_ALifeDynamicObject* object, bool update_registries)
{
    START_PROFILE("ALife/switch/remove_online")
    object->m_bOnline = false;

    m_saved_chidren = object->children;
    CSE_ALifeTraderAbstract* inventory_owner = smart_cast<CSE_ALifeTraderAbstract*>(object);
    if (inventory_owner)
    {
        m_saved_chidren.erase(
            std::remove_if(m_saved_chidren.begin(), m_saved_chidren.end(), remove_non_savable_predicate(&server())),
            m_saved_chidren.end());
    }

    server().Perform_destroy(object, net_flags(TRUE, TRUE));
    VERIFY(object->children.empty());

    _OBJECT_ID object_id = object->ID;
    object->ID = server().PerformIDgen(object_id);

#ifdef DEBUG
    if (psAI_Flags.test(aiALife))
        Msg("[LSS] Destroying object [%s][%s][%d]", object->name_replace(), object->s_name.c_str(), object->ID);
#endif

    object->add_offline(m_saved_chidren, update_registries);
    STOP_PROFILE
}

void CALifeSwitchManager::switch_online(CSE_ALifeDynamicObject* object)
{
    START_PROFILE("ALife/switch/switch_online")
#ifdef DEBUG
    //	if (psAI_Flags.test(aiALife))
    Msg("[LSS][%d] Going online [%d][%s][%d] ([%f][%f][%f] : [%f][%f][%f]), on '%s'", Device.dwFrame,
        Device.dwTimeGlobal, object->name_replace(), object->ID, VPUSH(graph().actor()->o_Position),
        VPUSH(object->o_Position), "*SERVER*");
#endif
    object->switch_online();
    STOP_PROFILE
}

void CALifeSwitchManager::switch_offline(CSE_ALifeDynamicObject* object)
{
    START_PROFILE("ALife/switch/switch_offline")
#ifdef DEBUG
    //	if (psAI_Flags.test(aiALife))
    Msg("[LSS][%d] Going offline [%d][%s][%d] ([%f][%f][%f] : [%f][%f][%f]), on '%s'", Device.dwFrame,
        Device.dwTimeGlobal, object->name_replace(), object->ID, VPUSH(graph().actor()->o_Position),
        VPUSH(object->o_Position), "*SERVER*");
#endif
    object->switch_offline();
    STOP_PROFILE
}

bool CALifeSwitchManager::synchronize_location(CSE_ALifeDynamicObject* I)
{
    START_PROFILE("ALife/switch/synchronize_location")
#ifdef DEBUG
    VERIFY3(ai().level_graph().level_id() == ai().game_graph().vertex(I->m_tGraphID)->level_id(), I->s_name.c_str(),
        I->name_replace());
    if (!I->children.empty())
    {
        u32 size = I->children.size();
        ALife::_OBJECT_ID* test = (ALife::_OBJECT_ID*)xr_alloca(size * sizeof(ALife::_OBJECT_ID));
        memcpy(test, &*I->children.begin(), size * sizeof(ALife::_OBJECT_ID));
        std::sort(test, test + size);
        for (u32 i = 1; i < size; ++i)
        {
            VERIFY3(test[i - 1] != test[i], "Child is registered twice in the child list", (*I).name_replace());
        }
    }
#endif // DEBUG

    // check if we do not use ai locations
    if (!I->used_ai_locations())
        return (true);

    // check if we are not attached
    if (ALife::INVALID_OBJECT_ID != I->ID_Parent)
        return (true);

    // check if we are not online and have an invalid level vertex id
    if (!I->m_bOnline && !ai().level_graph().valid_vertex_id(I->m_tNodeID))
        return (true);

    return ((*I).synchronize_location());
    STOP_PROFILE
}

void CALifeSwitchManager::try_switch_online(CSE_ALifeDynamicObject* I)
{
    START_PROFILE("ALife/switch/try_switch_online")
    // so, the object is offline
    // checking if the object is not attached
    if (ALife::INVALID_OBJECT_ID != I->ID_Parent)
    {
// so, object is attached
// checking if parent is offline too
#ifdef DEBUG
        if (psAI_Flags.test(aiALife))
        {
            CSE_ALifeCreatureAbstract* l_tpALifeCreatureAbstract =
                smart_cast<CSE_ALifeCreatureAbstract*>(objects().object(I->ID_Parent));
            if (l_tpALifeCreatureAbstract && (l_tpALifeCreatureAbstract->get_health() < EPS_L))
                Msg("! uncontrolled situation [%d][%d][%s][%f]", I->ID, I->ID_Parent,
                    l_tpALifeCreatureAbstract->name_replace(), l_tpALifeCreatureAbstract->get_health());
            VERIFY2(!l_tpALifeCreatureAbstract || (l_tpALifeCreatureAbstract->get_health() >= EPS_L),
                "Parent online, item offline...");
            if (objects().object(I->ID_Parent)->m_bOnline)
                Msg("! uncontrolled situation [%d][%d][%s][%f]", I->ID, I->ID_Parent,
                    l_tpALifeCreatureAbstract->name_replace(), l_tpALifeCreatureAbstract->get_health());
        }
        VERIFY2(!objects().object(I->ID_Parent)->m_bOnline, "Parent online, item offline...");
#endif
        return;
    }

    // net768: объект только что ушёл в офлайн, а клиентский двойник ещё на уровне - уничтожение отложенное
    // (GE_DESTROY в очереди сети или в destroy_queue списка объектов). Раньше здесь был VERIFY (Debug): под
    // ASan кадр длинный, A-Life успевал вернуть объект в онлайн до уничтожения - «offline, but is on the level».
    // В Release то же место давало второй M_SPAWN с тем же id. Теперь онлайн откладывается, пока двойник не
    // уйдёт; держится дольше 10 с - это уже не задержка, а рассинхрон: тогда прежняя проверка с дампом списка.
    static xr_map<ALife::_OBJECT_ID, u32> s_pending; // только поток A-Life
    if (ai().game_graph().vertex(I->m_tGraphID)->level_id() == ai().level_graph().level_id())
    {
        if (IGameObject* client = Level().Objects.net_Find(I->ID))
        {
            const u32 now = Device.dwTimeGlobal;
            if (s_pending.size() > 256) // забытые (объект удалён или ушёл с уровня) - не копим
                s_pending.clear();
            const auto [it, first] = s_pending.emplace(I->ID, now);
            if (first)
                Msg("~ alife: [%s][%d] switch online postponed - client object still on the level (destroy %s)",
                    I->name_replace(), I->ID, client->getDestroy() ? "pending" : "not requested yet");
            VERIFY2(now - it->second < 10000 || Level().Objects.dump_all_objects(),
                make_string("frame [%d] time [%d] object [%s] with id [%d] is offline, but is on the level for %u ms",
                    Device.dwFrame, now, I->name_replace(), I->ID, now - it->second));
            return;
        }
    }
    if (!s_pending.empty())
        s_pending.erase(I->ID);

    // net918 (RS2, AI16): опережающий прогрев - офлайн-объект ближе online_distance x res_prefetch_ahead: модель,
    // худ-модели вещей и звуки монстра читаются заранее, чтобы выход в онлайн не грузил их в кадре
    if (g_res_prefetch_ahead > 0.f && graph().actor() && ai().game_graph().vertex(I->m_tGraphID)->level_id() ==
            ai().level_graph().level_id())
    {
        const float d = graph().actor()->o_Position.distance_to(I->o_Position);
        if (d <= online_distance() * g_res_prefetch_ahead)
        {
            std::vector<std::string> children;
            for (const u16 cid : I->children)
                if (CSE_ALifeDynamicObject* c = objects().object(cid, true))
                    if (c->s_name.c_str())
                        children.emplace_back(c->s_name.c_str());
            CSE_Visual* vis = smart_cast<CSE_Visual*>(I);
            alife_online_prefetch::request(I->ID, I->s_name.c_str(), vis ? vis->get_visual() : nullptr, children,
                smart_cast<CSE_ALifeMonsterBase*>(I) != nullptr);
        }
    }

    I->try_switch_online();

    if (!I->m_bOnline && !I->keep_saved_data_anyway())
        I->clear_client_data();

    STOP_PROFILE
}

void CALifeSwitchManager::try_switch_offline(CSE_ALifeDynamicObject* I)
{
    START_PROFILE("ALife/switch/try_switch_offline")
    // checking if the object is not attached
    if (ALife::INVALID_OBJECT_ID != I->ID_Parent)
    {
#ifdef DEBUG
        // checking if parent is online too
        CSE_ALifeCreatureAbstract* l_tpALifeCreatureAbstract =
            smart_cast<CSE_ALifeCreatureAbstract*>(objects().object(I->ID_Parent));
        if (l_tpALifeCreatureAbstract && (l_tpALifeCreatureAbstract->get_health() < EPS_L))
            Msg("! uncontrolled situation [%d][%d][%s][%f]", I->ID, I->ID_Parent,
                l_tpALifeCreatureAbstract->name_replace(), l_tpALifeCreatureAbstract->get_health());

        VERIFY2(!smart_cast<CSE_ALifeCreatureAbstract*>(objects().object(I->ID_Parent)) ||
                (smart_cast<CSE_ALifeCreatureAbstract*>(objects().object(I->ID_Parent))->get_health() >= EPS_L),
            "Parent offline, item online...");

        if (!objects().object(I->ID_Parent)->m_bOnline)
            Msg("! uncontrolled situation [%d][%d][%s][%f]", I->ID, I->ID_Parent,
                l_tpALifeCreatureAbstract->name_replace(), l_tpALifeCreatureAbstract->get_health());

        VERIFY2(objects().object(I->ID_Parent)->m_bOnline, "Parent offline, item online...");
#endif
        return;
    }

    I->try_switch_offline();
    STOP_PROFILE
}

void CALifeSwitchManager::switch_object(CSE_ALifeDynamicObject* I)
{
    if (I->redundant())
    {
        release(I);
        return;
    }

    if (!synchronize_location(I))
        return;

    if (I->m_bOnline)
        try_switch_offline(I);
    else
        try_switch_online(I);

    if (I->redundant())
        release(I);
}
