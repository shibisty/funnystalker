#include "StdAfx.h"
#include "game_sv_single.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_time_manager.h"
#include "Common/object_broker.h"
#include "GamePersistent.h"
#include "xrServer.h"
#include "Level.h"
#include "xrServerEntities/xrMessages.h"
#include "xrNetServer/NET_Messages.h"
#include "xrServerEntities/xrServer_Objects_ALife_Items.h"
#include "alife_spawn_registry.h"

game_sv_Single::game_sv_Single()
{
    m_alife_simulator = NULL;
    m_type = eGameIDSingle;
};

game_sv_Single::~game_sv_Single() { delete_data(m_alife_simulator); }
void game_sv_Single::Create(shared_str& options)
{
    inherited::Create(options);
    if (strstr(options.c_str(), "/alife"))
        m_alife_simulator = xr_new<CALifeSimulator>(&server(), &options);
    switch_Phase(GAME_PHASE_INPROGRESS);
}

/**
CSE_Abstract*		game_sv_Single::get_entity_from_eid		(u16 id)
{
    if (!ai().get_alife())
        return			(inherited::get_entity_from_eid(id));

    CSE_Abstract		*object = ai().alife().objects().object(id,true);
    if (!object)
        return			(inherited::get_entity_from_eid(id));

    return				(object);
}
**/

void game_sv_Single::OnPlayerConnect(ClientID id_who)
{
    inherited::OnPlayerConnect(id_who);

    xrClientData* CL = m_server->ID_to_client(id_who);
    if (!CL || CL == m_server->GetServerClient())
        return;

    // Второй игрок получает собственного актёра, а не наблюдателя: своё тело,
    // камеру и инвентарь; влияет на мир как хост. Встаёт рядом с актёром хоста
    // (тот - owner серверного клиента) на его же вершинах графов: серверная
    // сущность актёра требует валидных m_tNodeID/m_tGraphID.
    CSE_Abstract* E = spawn_begin("actor");
    E->set_name_replace(CL->ps ? CL->ps->getName() : "player2");
    E->s_flags.assign(M_SPAWN_OBJECT_LOCAL | M_SPAWN_OBJECT_ASPLAYER);

    // Стартовая позиция игры (см. OnCreate); пока она не известна - рядом с
    // актёром хоста.
    xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
    CSE_ALifeObject* player = smart_cast<CSE_ALifeObject*>(E);

    // OnCreate для актёра хоста не вызывается: A-Life поднимает его online как
    // уже существующую сущность (tpExistedEntity в Process_spawn). Поэтому
    // стартовую точку берём из реестра спавна - это позиция актёра из all.spawn,
    // с которой начинается игра.
    if (!m_start_known && ai().get_alife())
    {
        // spawns() без const - protected, берём const-перегрузку.
        const CALifeSimulator& alife = ai().alife();
        const CALifeSpawnRegistry::SPAWN_GRAPH& graph = alife.spawns().spawns();
        CALifeSpawnRegistry::SPAWN_GRAPH::const_vertex_iterator I = graph.vertices().begin();
        CALifeSpawnRegistry::SPAWN_GRAPH::const_vertex_iterator I_E = graph.vertices().end();
        for (; I != I_E; ++I)
        {
            CSE_ALifeCreatureActor* start_actor = smart_cast<CSE_ALifeCreatureActor*>(&(*I).second->data()->object());
            if (!start_actor)
                continue;
            m_start_known = true;
            m_start_position.set(start_actor->o_Position);
            m_start_angle.set(start_actor->o_Angle);
            m_start_node = start_actor->m_tNodeID;
            m_start_graph = start_actor->m_tGraphID;
            Msg("* single/listen: start position [%f,%f,%f] from spawn registry (node %u, graph %u)",
                m_start_position.x, m_start_position.y, m_start_position.z, u32(m_start_node), u32(m_start_graph));
            break;
        }
        if (!m_start_known)
            Msg("! single/listen: no actor in the spawn registry, start position unknown");
    }

    if (m_start_known && player)
    {
        E->o_Position.set(m_start_position);
        E->o_Angle.set(m_start_angle);
        player->m_tNodeID = m_start_node;
        player->m_tGraphID = m_start_graph;
    }
    else if (host && host->owner)
    {
        E->o_Position.set(host->owner->o_Position);
        E->o_Position.x += 1.5f;
        E->o_Angle.set(host->owner->o_Angle);
        CSE_ALifeObject* host_actor = smart_cast<CSE_ALifeObject*>(host->owner);
        if (host_actor && player)
        {
            player->m_tNodeID = host_actor->m_tNodeID;
            player->m_tGraphID = host_actor->m_tGraphID;
        }
    }

    Msg("* single/listen: actor for client 0x%08x at [%f,%f,%f]%s", id_who.value(), E->o_Position.x,
        E->o_Position.y, E->o_Position.z, m_start_known ? " (start position)" : "");
    CSE_Abstract* N = spawn_end(E, id_who);
    if (!N)
        return;
    if (CL->ps)
        CL->ps->SetGameID(N->ID);

    // Стартовый набор второго игрока (решение 10 сентября): ПМ с полным
    // магазином, 60 патронов 9x18 и костюм новичка - дети актёра, спавнятся
    // через тот же Process_spawn, владелец - клиент. Инвентарь заполняется у
    // обеих сторон событием GE_OWNERSHIP_TAKE, костюм по OnMoveToSlot меняет
    // визуал. A-Life их не видит: родитель вне A-Life (OnCreate).
    const auto spawn_child = [&](pcstr section, u16 elapsed) -> CSE_Abstract* {
        CSE_Abstract* item = spawn_begin(section);
        item->ID_Parent = N->ID;
        item->o_Position.set(N->o_Position);
        if (CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(item))
            weapon->a_elapsed = weapon->get_ammo_magsize();
        if (CSE_ALifeItemAmmo* ammo = smart_cast<CSE_ALifeItemAmmo*>(item))
            ammo->a_elapsed = elapsed;
        return spawn_end(item, id_who);
    };
    spawn_child("novice_outfit", 0);
    spawn_child("wpn_pm", 0);
    // net82: фонарик. Механика переключения у второго игрока работает целиком
    // (kTORCH -> GE_INV_ACTION -> IR_OnKeyboardPress на хосте -> CTorch::Switch
    // -> флаг в net_Export -> net_Import у клиента), не хватало самого предмета:
    // актёр клиента спавнится пустым, а фонарь в ЧН - обычный предмет слота 9
    // (device_torch, slot=9, default_to_ruck=false), и только из слота он
    // цепляется к костяку (CTorch::can_be_attached -> inventory().InSlot).
    spawn_child("device_torch", 0);
    const u16 box_size = pSettings->r_u16("ammo_9x18_fmj", "box_size");
    for (u16 left = 60; left; )
    {
        const u16 in_box = std::min(left, box_size);
        spawn_child("ammo_9x18_fmj", in_box);
        left -= in_box;
    }
    Msg("* single/listen: start kit for client 0x%08x: novice_outfit, wpn_pm, device_torch, 60 x ammo_9x18_fmj",
        id_who.value());
}

// Переписать владельца сущности и всех её детей (предметов в инвентаре) на
// клиента `owner`. Нужно перед GE_DESTROY от имени хоста: Process_event_destroy
// проверяет R_ASSERT(c_dest == c_from) по owner каждой уничтожаемой сущности.
static void reown_entity_tree(xrServer& server, CSE_Abstract* E, xrClientData* owner)
{
    E->owner = owner;
    for (const u16 child_id : E->children)
    {
        if (CSE_Abstract* child = server.ID_to_entity(child_id))
            reown_entity_tree(server, child, owner);
    }
}

void game_sv_Single::OnPlayerDisconnect(ClientID id_who, pstr Name, u16 GameID)
{
    // Актёр второго игрока в A-Life не числится, и после ухода клиента его
    // никто не уберёт: тело остаётся стоять для всех. Убираем его как труп в
    // мультиплеере - событием GE_DESTROY от клиента хоста; предметы уходят
    // вместе с ним, Process_event_destroy обходит детей.
    //
    // Владельца переписываем на хоста сами: PerformMigration в
    // OnCL_Disconnected - заглушка (return первой строкой), owner так и
    // указывает на xrClientData ушедшего клиента, который к отложенному
    // GAME_EVENT_PLAYER_DISCONNECTED уже уничтожен, а Process_event_destroy
    // сравнивает его с отправителем (R_ASSERT(c_dest == c_from) - вылет 10
    // сентября). В мультиплеере то же делает AllowDeadBodyRemove.
    CSE_Abstract* E = get_entity_from_eid(GameID);
    xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
    if (E && host && smart_cast<CSE_ALifeCreatureActor*>(E) && E != host->owner && !E->m_bALifeControl)
    {
        Msg("* single/listen: actor #%u of client 0x%08x destroyed", u32(GameID), id_who.value());
        reown_entity_tree(*m_server, E, host);
        NET_Packet P;
        u_EventGen(P, GE_DESTROY, GameID);
        Level().Send(P, net_flags(TRUE, TRUE));
    }

    inherited::OnPlayerDisconnect(id_who, Name, GameID);
}

void game_sv_Single::OnCreate(u16 id_who)
{
    if (!ai().get_alife())
        return;

    CSE_Abstract* e_who = get_entity_from_eid(id_who);
    VERIFY(e_who);
    if (!e_who->m_bALifeControl)
        return;

    CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(e_who);
    if (!alife_object)
        return;

    // Стартовая позиция: положение актёра хоста при его создании.
    if (!m_start_known && smart_cast<CSE_ALifeCreatureActor*>(e_who) &&
        (!ai().alife().graph().actor() || ai().alife().graph().actor()->ID == id_who))
    {
        m_start_known = true;
        m_start_position.set(alife_object->o_Position);
        m_start_angle.set(alife_object->o_Angle);
        m_start_node = alife_object->m_tNodeID;
        m_start_graph = alife_object->m_tGraphID;
        Msg("* single/listen: start position [%f,%f,%f] from actor #%u", m_start_position.x, m_start_position.y,
            m_start_position.z, u32(id_who));
    }

    // Актёр второго игрока живёт только online и в A-Life не регистрируется:
    // у симулятора один актёр - хостовый (graph().actor()), вокруг него
    // крутится переключение online/offline и сохранение.
    if (smart_cast<CSE_ALifeCreatureActor*>(e_who) && ai().alife().graph().actor() &&
        ai().alife().graph().actor()->ID != id_who)
    {
        alife_object->m_bALifeControl = false;
        Msg("* single/listen: actor #%u stays outside alife", u32(id_who));
        return;
    }

    alife_object->m_bOnline = true;

    if (alife_object->ID_Parent != 0xffff)
    {
        CSE_ALifeDynamicObject* parent = ai().alife().objects().object(alife_object->ID_Parent, true);
        if (parent)
        {
            CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(parent);
            if (trader)
                alife().create(alife_object);
            else
            {
                CSE_ALifeInventoryBox* const box = smart_cast<CSE_ALifeInventoryBox*>(parent);
                if (box)
                    alife().create(alife_object);
                else
                    alife_object->m_bALifeControl = false;
            }
        }
        else
            alife_object->m_bALifeControl = false;
    }
    else
        alife().create(alife_object);
}

BOOL game_sv_Single::OnTouch(u16 eid_who, u16 eid_what, BOOL bForced)
{
    CSE_Abstract* e_who = get_entity_from_eid(eid_who);
    VERIFY(e_who);
    CSE_Abstract* e_what = get_entity_from_eid(eid_what);
    VERIFY(e_what);

    if (ai().get_alife())
    {
        CSE_ALifeInventoryItem* l_tpALifeInventoryItem = smart_cast<CSE_ALifeInventoryItem*>(e_what);
        CSE_ALifeDynamicObject* l_tpDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(e_who);

        if (l_tpALifeInventoryItem && l_tpDynamicObject &&
            ai().alife().graph().level().object(l_tpALifeInventoryItem->base()->ID, true) &&
            ai().alife().objects().object(e_who->ID, true) && ai().alife().objects().object(e_what->ID, true))
            alife().graph().attach(*e_who, l_tpALifeInventoryItem, l_tpDynamicObject->m_tGraphID, false, false);
#ifdef DEBUG
        else if (psAI_Flags.test(aiALife))
        {
            Msg("Cannot attach object [%s][%s][%d] to object [%s][%s][%d]", e_what->name_replace(), e_what->s_name.c_str(),
                e_what->ID, e_who->name_replace(), e_who->s_name.c_str(), e_who->ID);
        }
#endif
    }
    return TRUE;
}

void game_sv_Single::OnDetach(u16 eid_who, u16 eid_what)
{
    if (ai().get_alife())
    {
        CSE_Abstract* e_who = get_entity_from_eid(eid_who);
        VERIFY(e_who);
        CSE_Abstract* e_what = get_entity_from_eid(eid_what);
        VERIFY(e_what);

        CSE_ALifeInventoryItem* l_tpALifeInventoryItem = smart_cast<CSE_ALifeInventoryItem*>(e_what);
        if (!l_tpALifeInventoryItem)
            return;

        CSE_ALifeDynamicObject* l_tpDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(e_who);
        if (!l_tpDynamicObject)
            return;

        if (ai().alife().objects().object(e_who->ID, true) &&
            !ai().alife().graph().level().object(l_tpALifeInventoryItem->base()->ID, true) &&
            ai().alife().objects().object(e_what->ID, true))
            alife().graph().detach(*e_who, l_tpALifeInventoryItem, l_tpDynamicObject->m_tGraphID, false, false);
        else
        {
            if (!ai().alife().objects().object(e_what->ID, true))
            {
                u16 id = l_tpALifeInventoryItem->base()->ID_Parent;
                l_tpALifeInventoryItem->base()->ID_Parent = 0xffff;

                CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(e_what);
                VERIFY(dynamic_object);
                dynamic_object->m_tNodeID = l_tpDynamicObject->m_tNodeID;
                dynamic_object->m_tGraphID = l_tpDynamicObject->m_tGraphID;
                dynamic_object->m_bALifeControl = true;
                dynamic_object->m_bOnline = true;
                alife().create(dynamic_object);
                l_tpALifeInventoryItem->base()->ID_Parent = id;
            }
#ifdef DEBUG
            else if (psAI_Flags.test(aiALife))
            {
                Msg("Cannot detach object [%s][%s][%d] from object [%s][%s][%d]",
                    l_tpALifeInventoryItem->base()->name_replace(), l_tpALifeInventoryItem->base()->s_name.c_str(),
                    l_tpALifeInventoryItem->base()->ID, l_tpDynamicObject->base()->name_replace(),
                    l_tpDynamicObject->base()->s_name.c_str(), l_tpDynamicObject->ID);
            }
#endif
        }
    }
}

void game_sv_Single::Update()
{
    inherited::Update();

    // net44: net42 davala hostu startovyy nabor (PM + 60 patronov) v OnCreate,
    // no OnCreate dlya aktera hosta NE vyzyvaetsya - A-Life podnimaet ego online
    // kak uzhe suschestvuyuschuyu suschnost (tpExistedEntity v Process_spawn, sm.
    // kommentariy vyshe pro m_start_known). Log eto podtverdil: "start kit for
    // host" ni razu ne poyavilsya. Perenosim vydachu syuda i pollim kazhdyy kadr,
    // poka graph().actor() ne stanet validen (t.e. aktor hosta deystvitelno online).
    if (!m_host_kit_given && ai().get_alife() && ai().alife().graph().actor())
    {
        m_host_kit_given = true;
        CSE_ALifeCreatureActor* host_actor = ai().alife().graph().actor();
        xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
        if (host)
        {
            const ClientID host_client_id = host->ID;
            const u16 host_id = host_actor->ID;
            const auto spawn_child = [&](pcstr section, u16 elapsed) -> CSE_Abstract* {
                CSE_Abstract* item = spawn_begin(section);
                item->ID_Parent = host_id;
                item->o_Position.set(host_actor->o_Position);
                if (CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(item))
                    weapon->a_elapsed = weapon->get_ammo_magsize();
                if (CSE_ALifeItemAmmo* ammo = smart_cast<CSE_ALifeItemAmmo*>(item))
                    ammo->a_elapsed = elapsed;
                return spawn_end(item, host_client_id);
            };
            spawn_child("wpn_pm", 0);
            const u16 box_size = pSettings->r_u16("ammo_9x18_fmj", "box_size");
            for (u16 left = 60; left;)
            {
                const u16 in_box = std::min(left, box_size);
                spawn_child("ammo_9x18_fmj", in_box);
                left -= in_box;
            }
            Msg("* single/listen: start kit for host: wpn_pm, 60 x ammo_9x18_fmj");
        }
    }
    /*	switch(phase) 	{
            case GAME_PHASE_PENDING : {
                OnRoundStart();
                switch_Phase(GAME_PHASE_INPROGRESS);
                break;
            }
        }*/
}

ALife::_TIME_ID game_sv_Single::GetStartGameTime()
{
    if (ai().get_alife() && ai().alife().initialized())
        return (ai().alife().time_manager().start_game_time());
    else
        return (inherited::GetStartGameTime());
}

ALife::_TIME_ID game_sv_Single::GetGameTime()
{
    if (ai().get_alife() && ai().alife().initialized())
        return (ai().alife().time_manager().game_time());
    else
        return (inherited::GetGameTime());
}

float game_sv_Single::GetGameTimeFactor()
{
    if (ai().get_alife() && ai().alife().initialized())
        return (ai().alife().time_manager().time_factor());
    else
        return (inherited::GetGameTimeFactor());
}

void game_sv_Single::SetGameTimeFactor(const float fTimeFactor)
{
    if (ai().get_alife() && ai().alife().initialized())
        return (alife().time_manager().set_time_factor(fTimeFactor));
    else
        return (inherited::SetGameTimeFactor(fTimeFactor));
}

void game_sv_Single::SetGameTimeFactor(ALife::_TIME_ID GameTime, const float fTimeFactor)
{
    if (ai().get_alife() && ai().alife().initialized())
        return (alife().time_manager().set_game_time_factor(GameTime, fTimeFactor));
    else
        return (inherited::SetGameTimeFactor(GameTime, fTimeFactor));
}

ALife::_TIME_ID game_sv_Single::GetEnvironmentGameTime()
{
    if (ai().get_alife() && ai().alife().initialized())
        return (alife().time_manager().game_time());
    else
        return (inherited::GetGameTime());
}

float game_sv_Single::GetEnvironmentGameTimeFactor() { return (inherited::GetGameTimeFactor()); }
void game_sv_Single::SetEnvironmentGameTimeFactor(const float fTimeFactor)
{
    return (inherited::SetGameTimeFactor(fTimeFactor));
}

bool game_sv_Single::change_level(NET_Packet& net_packet, ClientID sender)
{
    if (ai().get_alife())
        return (alife().change_level(net_packet));
    else
        return (true);
}

void game_sv_Single::save_game(NET_Packet& net_packet, ClientID sender)
{
    if (!ai().get_alife())
        return;

    alife().save(net_packet);
}

bool game_sv_Single::load_game(NET_Packet& net_packet, ClientID sender)
{
    if (!ai().get_alife())
        return (inherited::load_game(net_packet, sender));
    shared_str game_name;
    net_packet.r_stringZ(game_name);
    return (alife().load_game(game_name.c_str(), true));
}

void game_sv_Single::reload_game(NET_Packet& net_packet, ClientID sender) {}
void game_sv_Single::switch_distance(NET_Packet& net_packet, ClientID sender)
{
    if (!ai().get_alife())
        return;

    alife().set_switch_distance(net_packet.r_float());
}

void game_sv_Single::teleport_object(NET_Packet& net_packet, u16 id)
{
    if (!ai().get_alife())
        return;

    GameGraph::_GRAPH_ID game_vertex_id;
    u32 level_vertex_id;
    Fvector position;

    net_packet.r(&game_vertex_id, sizeof(game_vertex_id));
    net_packet.r(&level_vertex_id, sizeof(level_vertex_id));
    net_packet.r_vec3(position);

    alife().teleport_object(id, game_vertex_id, level_vertex_id, position);
}

void game_sv_Single::add_restriction(NET_Packet& packet, u16 id)
{
    if (!ai().get_alife())
        return;

    ALife::_OBJECT_ID restriction_id;
    packet.r(&restriction_id, sizeof(restriction_id));

    RestrictionSpace::ERestrictorTypes restriction_type;
    packet.r(&restriction_type, sizeof(restriction_type));

    alife().add_restriction(id, restriction_id, restriction_type);
}

void game_sv_Single::remove_restriction(NET_Packet& packet, u16 id)
{
    if (!ai().get_alife())
        return;

    ALife::_OBJECT_ID restriction_id;
    packet.r(&restriction_id, sizeof(restriction_id));

    RestrictionSpace::ERestrictorTypes restriction_type;
    packet.r(&restriction_type, sizeof(restriction_type));

    alife().remove_restriction(id, restriction_id, restriction_type);
}

void game_sv_Single::remove_all_restrictions(NET_Packet& packet, u16 id)
{
    if (!ai().get_alife())
        return;

    RestrictionSpace::ERestrictorTypes restriction_type;
    packet.r(&restriction_type, sizeof(restriction_type));

    alife().remove_all_restrictions(id, restriction_type);
}

void game_sv_Single::sls_default() { alife().update_switch(); }
shared_str game_sv_Single::level_name(const shared_str& server_options) const
{
    if (!ai().get_alife())
        return (inherited::level_name(server_options));
    return (alife().level_name());
}

void game_sv_Single::on_death(CSE_Abstract* e_dest, CSE_Abstract* e_src)
{
    inherited::on_death(e_dest, e_src);

    if (!ai().get_alife())
        return;

    alife().on_death(e_dest, e_src);
}

void game_sv_Single::restart_simulator(LPCSTR saved_game_name)
{
    shared_str& options = *alife().server_command_line();

    delete_data(m_alife_simulator);
    server().clear_ids();

    xr_strcpy(g_pGamePersistent->m_game_params.m_game_or_spawn, saved_game_name);
    xr_strcpy(g_pGamePersistent->m_game_params.m_new_or_load, "load");

    g_pGamePersistent->LoadBegin();
    m_alife_simulator = xr_new<CALifeSimulator>(&server(), &options);
    g_pGamePersistent->LoadTitle("st_client_synchronising");
    Device.PreCache(60, true);
    g_pGamePersistent->LoadEnd();
}
