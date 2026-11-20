#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "game_sv_single.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_time_manager.h"
#include "Core/xrCore/common/object_broker.h"
#include "level/GamePersistent.h"
#include "server/xrServer.h"
#include "level/Level.h"
#include "Game/xrGame/entities/xrMessages.h"
#include "Core/xrCore/net/NET_Messages.h"
#include "Game/xrGame/entities/xrServer_Objects_ALife_Items.h"
#include "alife/alife_spawn_registry.h"
#include "actor/player_profile.h" // net1431
#include "player_spawn_place.h" // net1435: выбор источника точки появления - без зависимостей, под тестами
#include <atomic> // net156

// net129: куда возрождать второго игрока - 0 рядом с хостом, 1 в стартовую
// точку уровня. Консольная переменная g_p2_respawn_at_start, регистрируется в
// console_commands.cpp; читается на хосте в момент респавна.
int g_p2_respawn_at_start = 0;

// net131: точка старта уровня. Её знает только серверная игра, а нужна она в
// CActor::try_coop_respawn - хост, умерев рядом со вторым игроком, встаёт
// здесь вместо загрузки сейва. game_sv_Single::m_start_* оттуда недостижим
// (xrServer::game защищён), поэтому выносим наружу.
bool g_level_start_known = false;
Fvector g_level_start_position{};
Fvector g_level_start_angle{};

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

// net156: передача A-Life-актёра клиенту. Серверный CLevel применяет её в
// своём OnFrame (главный поток): актёр #0 перестаёт быть CurrentControlEntity
// и ведётся импортами M_CL_UPDATE клиента - ровно так хост ведёт актёра
// второго игрока (CActor::shedule_Update, ветка make_Interpolation). Значения:
// id актёра - отдать клиенту; g_alife_actor_restore - вернуть серверу.
static void reown_entity_tree(xrServer& server, CSE_Abstract* E, xrClientData* owner); // ниже
extern XRGAMEPLAY_DATA std::atomic<u16> g_alife_actor_handed; // net1242: определены в game_sv_base.cpp (механизм) - их читает CLevel
extern XRGAMEPLAY_DATA std::atomic<u16> g_alife_actor_restore;

bool game_sv_Single::hand_alife_actor(xrClientData* CL)
{
    // Только бесголовый сервер: у него нет живого игрока, #0 - призрак,
    // стоящий на точке спавна (шаг 1b в roadmap). На listen-хосте #0 - сам
    // хост, отдавать нечего.
    if (!g_headless || !CL || CL == m_server->GetServerClient() || !ai().get_alife())
        return false;
    if (m_alife_actor_client.value() != 0)
        return false; // уже отдан другому клиенту - этот получит своего актёра

    CSE_ALifeCreatureActor* actor = ai().alife().graph().actor();
    xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
    if (!actor || !host || actor->owner != host)
    {
        Msg("! net156: alife actor is not available for handover (actor=%s owner=%s)", actor ? "yes" : "no",
            actor && actor->owner ? (actor->owner == host ? "server" : "other") : "none");
        return false;
    }

    reown_entity_tree(*m_server, actor, CL);
    CL->owner = actor;
    if (CL->ps)
        CL->ps->SetGameID(actor->ID);
    m_alife_actor_client = CL->ID;
    g_alife_actor_restore = u16(-1);
    g_alife_actor_handed = actor->ID;
    Msg("* net156: alife actor #%u [%s] handed to client 0x%08x (children=%u) - it is db.actor now",
        u32(actor->ID), actor->name_replace(), CL->ID.value(), u32(actor->children.size()));
    return true;
}

void game_sv_Single::OnPlayerConnect(ClientID id_who)
{
    inherited::OnPlayerConnect(id_who);
    m_physics_resync_at[0] = Device.dwTimeGlobal + 5000;  // net170
    m_physics_resync_at[1] = Device.dwTimeGlobal + 15000; // net170
    // net156: клиенту, получившему A-Life-актёра, свой актёр не нужен.
    if (m_alife_actor_client.value() != 0 && m_alife_actor_client == id_who)
        return;
    // net1415: хост без симуляции получает тело не здесь, а в Update(), когда уровень готов и клиент подключён:
    // серверный клиент «подключается» ещё до загрузки уровня.
    if (m_server->ID_to_client(id_who) == m_server->GetServerClient())
        return;
    spawn_player_actor(id_who, true);
}

// net128: создание актёра для клиента вынесено из OnPlayerConnect, чтобы тем же
// кодом пользовался респавн после смерти. at_start = true - подключение, игрок
// встаёт в стартовую точку игры; false - респавн, игрок встаёт рядом с актёром
// хоста.
//
// net1415 (P1a, «игрок первичен»): это единственное место, где сервер создаёт тело игрока, - для любого
// клиента, включая хоста. Откуда у игрока тело:
//   - симуляция есть, игрок - хост: тело уже лежит в A-Life (all.spawn или сейв), она поднимает его сама;
//     сервер его не создаёт (усыновление существующей записи). Это последний случай, когда игрока
//     приводит симуляция, - он уйдёт на шаге P1b;
//   - во всех остальных случаях (второй игрок, респавн, хост на уровне без симуляции) - здесь.
// Точка появления: стартовая точка игры -> рядом с хостом -> точка возрождения уровня (level.game) -> начало
// координат. Стартовый набор один для всех, кого создаёт сервер.
CSE_Abstract* game_sv_Single::spawn_player_actor(ClientID id_who, bool at_start, bool entering)
{
    xrClientData* CL = m_server->ID_to_client(id_who);
    if (!CL)
        return nullptr;
    const bool is_host = CL == m_server->GetServerClient();
    if (is_host && ai().get_alife())
        return nullptr; // тело хоста приводит симуляция

    // Второй игрок получает собственного актёра, а не наблюдателя: своё тело,
    // камеру и инвентарь; влияет на мир как хост. Встаёт рядом с актёром хоста
    // (тот - owner серверного клиента) на его же вершинах графов: серверная
    // сущность актёра требует валидных m_tNodeID/m_tGraphID.
    CSE_Abstract* E = spawn_begin("actor");
    const shared_str player_name = is_host ? "actor" : (CL->ps ? CL->ps->getName() : "player2");
    E->set_name_replace(player_name.c_str());
    E->s_flags.assign(M_SPAWN_OBJECT_LOCAL | M_SPAWN_OBJECT_ASPLAYER);

    // Стартовая позиция игры (см. OnCreate); пока она не известна - рядом с
    // актёром хоста.
    xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
    CSE_ALifeObject* player = smart_cast<CSE_ALifeObject*>(E);

    // OnCreate для актёра хоста не вызывается: A-Life поднимает его online как
    // уже существующую сущность (tpExistedEntity в Process_spawn). Поэтому
    // стартовую точку берём из реестра спавна - это позиция актёра из all.spawn,
    // с которой начинается игра.
    if (at_start && !m_start_known && ai().get_alife())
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
            g_level_start_known = true; // net131
            g_level_start_position.set(m_start_position);
            g_level_start_angle.set(m_start_angle);
            Msg("* single/listen: start position [%f,%f,%f] from spawn registry (node %u, graph %u)",
                m_start_position.x, m_start_position.y, m_start_position.z, u32(m_start_node), u32(m_start_graph));
            break;
        }
        if (!m_start_known)
            Msg("! single/listen: no actor in the spawn registry, start position unknown");
    }

    // net128: при респавне стартовая точка не годится - игрок должен вернуться
    // к хосту, а не на другой конец уровня. Берём положение актёра хоста; если
    // его почему-то нет - откатываемся на стартовую точку.
    CSE_ALifeObject* host_actor = (host && !is_host) ? smart_cast<CSE_ALifeObject*>(host->owner) : nullptr;
    // net1435: выбор источника - player_spawn::choose (проверяется тестами); здесь - только заполнение сущности.
    // net1415: ни стартовой точки, ни хоста рядом (уровень без симуляции) - точка возрождения уровня. У сетевых
    // карт они есть всегда; вершин графов там нет вовсе, базовый код объектов это допускает.
    bool has_respawn_point = false;
    for (const auto& team : rpoints)
        has_respawn_point = has_respawn_point || !team.empty();
    const player_spawn::place spawn_place =
        player_spawn::choose(at_start, host_actor != nullptr, m_start_known && player != nullptr, has_respawn_point);
    switch (spawn_place)
    {
    case player_spawn::place::next_to_host:
        E->o_Position.set(host_actor->o_Position);
        E->o_Position.x += 1.5f;
        E->o_Angle.set(host_actor->o_Angle);
        if (player)
        {
            player->m_tNodeID = host_actor->m_tNodeID;
            player->m_tGraphID = host_actor->m_tGraphID;
        }
        break;
    case player_spawn::place::start_position:
        E->o_Position.set(m_start_position);
        E->o_Angle.set(m_start_angle);
        player->m_tNodeID = m_start_node;
        player->m_tGraphID = m_start_graph;
        break;
    case player_spawn::place::respawn_point:
        for (const auto& team : rpoints)
        {
            if (team.empty())
                continue;
            E->o_Position.set(team.front().P);
            E->o_Angle.set(team.front().A);
            break;
        }
        break;
    case player_spawn::place::level_origin:
        E->o_Position.set(0.f, 0.f, 0.f);
        E->o_Angle.set(0.f, 0.f, 0.f);
        break;
    }
    pcstr where = player_spawn::describe(spawn_place);

    // net1431 (doc/world_layers_plan.md, шаг 4): игрок помнит своё место сам. Входит в мир на том же уровне, где
    // сохранялся, - встаёт туда, откуда ушёл.
    if (entering)
    {
        Fvector saved;
        if (player_profile::saved_place(player_name.c_str(), Level().name().c_str(), saved))
        {
            E->o_Position.set(saved);
            where = " (player profile)";
        }
    }

    Msg("* single/listen: actor for client 0x%08x at [%f,%f,%f]%s", id_who.value(), E->o_Position.x,
        E->o_Position.y, E->o_Position.z, where);
    CSE_Abstract* N = spawn_end(E, id_who);
    if (!N)
        return nullptr;
    if (CL->ps)
        CL->ps->SetGameID(N->ID);

    // net1431: вещи и состояние - из профиля игрока, если он есть; стартовый набор - только новому игроку и
    // после смерти.
    if (entering && player_profile::enter_from_profile(player_name.c_str(), N->ID,
            [&](pcstr section, const std::function<void(CSE_Abstract&)>& fill) -> u16 {
                CSE_Abstract* item = spawn_begin(section);
                item->ID_Parent = N->ID;
                item->o_Position.set(N->o_Position);
                fill(*item);
                CSE_Abstract* made = spawn_end(item, id_who);
                return made ? made->ID : u16(-1);
            }))
        return N;

    // Стартовый набор второго игрока (решение 10 сентября): ПМ с полным
    // магазином, 60 патронов 9x18 и костюм новичка - дети актёра, спавнятся
    // через тот же Process_spawn, владелец - клиент. Инвентарь заполняется у
    // обеих сторон событием GE_OWNERSHIP_TAKE, костюм по OnMoveToSlot меняет
    // визуал. A-Life их не видит: родитель вне A-Life (OnCreate).
    const auto spawn_child = [&](pcstr section, u16 elapsed) -> CSE_Abstract* {
        if (!pSettings->section_exist(section))
        {
            Msg("! single/listen: start kit - no section [%s] in this resource set", section);
            return nullptr;
        }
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
    // net155: ПДА. В одиночной игре он приходит актёру из all.spawn, у актёра
    // клиента его не было вовсе: перепись net153/154 показала
    // `pda_contacts=0 rel_locs=0` при сталкерах в упор - CPda::shedule_Update
    // (feel_touch по radius=68) просто некому исполнять, а без него нет
    // ни контактов, ни меток отношений на миникарте. ПДА включается только
    // у первого владельца (CPda::OnH_A_Chield: H_Parent()->ID() ==
    // m_idOriginalOwner), поэтому m_original_owner = актёр, как в
    // CInventoryOwner::spawn_supplies.
    if (pSettings->section_exist("device_pda"))
    {
        CSE_Abstract* pda = spawn_begin("device_pda");
        pda->ID_Parent = N->ID;
        pda->o_Position.set(N->o_Position);
        if (CSE_ALifeItemPDA* se_pda = smart_cast<CSE_ALifeItemPDA*>(pda))
            se_pda->m_original_owner = N->ID;
        spawn_end(pda, id_who);
    }
    const u16 box_size =
        pSettings->section_exist("ammo_9x18_fmj") && pSettings->line_exist("ammo_9x18_fmj", "box_size") ?
        pSettings->r_u16("ammo_9x18_fmj", "box_size") : 0;
    for (u16 left = box_size ? 60 : 0; left;)
    {
        const u16 in_box = std::min(left, box_size);
        spawn_child("ammo_9x18_fmj", in_box);
        left -= in_box;
    }
    Msg("* single/listen: start kit for client 0x%08x: novice_outfit, wpn_pm, device_torch, device_pda, 60 x ammo_9x18_fmj",
        id_who.value());

    return N;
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

    // net156: ушёл клиент, которому был отдан A-Life-актёр, - возвращаем его
    // серверу вместе с инвентарём. Актёр остаётся в мире (он в A-Life), сервер
    // снова им управляет (стоит на месте), следующий клиент получит его же.
    if (m_alife_actor_client.value() != 0 && m_alife_actor_client == id_who)
    {
        CSE_ALifeCreatureActor* actor = ai().get_alife() ? ai().alife().graph().actor() : nullptr;
        if (actor && host)
        {
            reown_entity_tree(*m_server, actor, host);
            g_alife_actor_handed = u16(-1);
            g_alife_actor_restore = actor->ID;
            Msg("* net156: alife actor #%u returned to server (client 0x%08x left)", u32(actor->ID),
                id_who.value());
        }
        m_alife_actor_client = ClientID();
        inherited::OnPlayerDisconnect(id_who, Name, GameID);
        return;
    }

    if (E && host && smart_cast<CSE_ALifeCreatureActor*>(E) && E != host->owner && !E->m_bALifeControl)
    {
        // net1432 (doc/world_layers_plan.md, шаг 4): игрок сохраняет себя сам - при выходе, без сохранения мира.
        // Тело ещё на уровне (сносится ниже), профиль пишется с него; мёртвый игрок прежний профиль не затирает.
        const bool saved = player_profile::save_player(GameID);
        Msg("* single/listen: actor #%u of client 0x%08x destroyed (profile %s)", u32(GameID), id_who.value(),
            saved ? "saved" : "not saved");
        reown_entity_tree(*m_server, E, host);
        NET_Packet P;
        u_EventGen(P, GE_DESTROY, GameID);
        Level().Send(P, net_flags(TRUE, TRUE));
    }

    // net128: если клиент ушёл, пока ждал респавна - снимаем заявку.
    for (u32 i = 0; i < m_pending_respawn.size();)
    {
        if (m_pending_respawn[i].client == id_who)
            m_pending_respawn.erase(m_pending_respawn.begin() + int(i));
        else
            ++i;
    }

    inherited::OnPlayerDisconnect(id_who, Name, GameID);
}

// net128: смерть актёра второго игрока. До этого исхода не было вовсе - клиент
// оставался лежать трупом, и сессию приходилось закрывать руками (логи от
// 20 сентября: обе стороны после смерти жили дальше на полном fps, игру
// закрывал человек). Ставим респавн в очередь.
//
// Именно в очередь, а не сразу: сюда мы попадаем из xrServer::Process_event,
// который вызван из CLevel::Send по петле loopback (psNET_direct_connect), то
// есть прямо внутри CEntity::KillEntity умирающего актёра. Трогать сущности в
// этот момент - ровно тот сценарий, которым хост падал в net124.
void game_sv_Single::schedule_client_respawn(CSE_Abstract* e_dest)
{
    CSE_ALifeCreatureActor* actor = smart_cast<CSE_ALifeCreatureActor*>(e_dest);
    if (!actor)
        return;

    xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
    // net1420: без симуляции правило одно для всех игроков, включая хоста, - возрождение в точке уровня.
    // «Game over» одиночной игры предлагает загрузить сейв, а сейвов без A-Life не бывает.
    const bool simulation = ai().get_alife() != nullptr;
    if (!actor->owner)
        return;
    if (simulation && actor->owner == host)
        return; // актёр хоста: его смерть - обычный game over одиночной игры
    if (simulation && actor->m_bALifeControl)
        return; // актёр второго игрока живёт вне A-Life (см. OnCreate)

    for (const SPendingRespawn& p : m_pending_respawn)
        if (p.dead_id == actor->ID)
            return;

    SPendingRespawn pending;
    pending.client = actor->owner->ID;
    pending.dead_id = actor->ID;
    pending.at_time = Device.dwTimeGlobal + s_respawn_delay_ms;
    m_pending_respawn.push_back(pending);

    Msg("* single/listen: actor #%u of client 0x%08x died, respawn in %u ms", u32(actor->ID),
        pending.client.value(), s_respawn_delay_ms);
}

void game_sv_Single::respawn_client(ClientID id_who, u16 dead_id)
{
    // Сначала новый актёр, потом снос трупа. Process_spawn с флагом
    // M_SPAWN_OBJECT_ASPLAYER переключает у клиента CurrentEntity на нового
    // (Level_network_spawn.cpp:117), и к моменту GE_DESTROY труп уже не
    // является управляемой сущностью - клиент не остаётся без неё ни на кадр.
    CSE_Abstract* N = spawn_player_actor(id_who, g_p2_respawn_at_start != 0, false); // net1431: возрождение - не вход в мир
    if (!N)
    {
        Msg("! single/listen: respawn for client 0x%08x failed - no actor spawned", id_who.value());
        return;
    }

    CSE_Abstract* dead = get_entity_from_eid(dead_id);
    xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
    if (dead && host && smart_cast<CSE_ALifeCreatureActor*>(dead))
    {
        // Тот же путь, что и при отключении клиента: владельца трупа и всех его
        // вещей переписываем на хоста, иначе Process_event_destroy упрётся в
        // R_ASSERT(c_dest == c_from).
        reown_entity_tree(*m_server, dead, host);
        NET_Packet P;
        u_EventGen(P, GE_DESTROY, dead_id);
        Level().Send(P, net_flags(TRUE, TRUE));
    }

    Msg("* single/listen: client 0x%08x respawned as actor #%u (old body #%u removed)", id_who.value(),
        u32(N->ID), u32(dead_id));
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
        g_level_start_known = true; // net131
        g_level_start_position.set(m_start_position);
        g_level_start_angle.set(m_start_angle);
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

    // net1414: симуляции нет - актёра хосту даём сами, когда уровень готов и хост подключён. Если level.spawn
    // уже привёл своего актёра (host->owner), второй не нужен.
    if (!m_free_actor_done && !ai().get_alife() && !g_headless && g_pGameLevel && g_pGameLevel->bReady)
    {
        // net1416: не host->net_Ready - его ставят только сообщения клиента с телом (M_CL_UPDATE и т.п.), а тела
        // ещё нет: условие не выполнялось никогда, игрок на сетевой карте не появлялся. Признак готовности -
        // клиент получил конфигурацию игры и очередь загрузки пуста.
        xrClientData* host = static_cast<xrClientData*>(m_server->GetServerClient());
        if (host && Level().game_configured && g_loading_events.empty())
        {
            m_free_actor_done = true;
            if (!host->owner)
                spawn_player_actor(host->ID, true); // net1415: тот же путь, что у любого игрока
        }
    }

    // net1433 (doc/world_layers_plan.md, шаг 4): профили удалённых игроков - раз в пять минут, без сохранения
    // мира. Пока клиент один (сам хост), писать некого.
    {
        static u32 s_players_saved_at = 0;
        constexpr u32 period_ms = 5 * 60 * 1000;
        if (Device.dwTimeGlobal - s_players_saved_at >= period_ms)
        {
            s_players_saved_at = Device.dwTimeGlobal;
            if (m_server->GetClientsCount() > 1)
                if (const u32 saved = player_profile::save_remote_players())
                    Msg("* single/listen: %u remote player profile(s) saved", saved);
        }
    }

    // net128: отложенные респавны второго игрока. Здесь мы в обычном кадре
    // сервера, а не внутри обработки GE_KILL, поэтому сносить труп и заводить
    // нового актёра безопасно.
    for (u32 i = 0; i < m_pending_respawn.size();)
    {
        if (Device.dwTimeGlobal < m_pending_respawn[i].at_time)
        {
            ++i;
            continue;
        }
        const SPendingRespawn pending = m_pending_respawn[i];
        m_pending_respawn.erase(m_pending_respawn.begin() + int(i));
        respawn_client(pending.client, pending.dead_id);
    }

    // net170: пересылка позы всех физобъектов подключившемуся клиенту.
    for (u32& at : m_physics_resync_at)
    {
        if (at && Device.dwTimeGlobal >= at)
        {
            at = 0;
            extern std::atomic<u32> g_physics_resync_epoch;
            const u32 epoch = g_physics_resync_epoch.fetch_add(1) + 1;
            Msg("* net170 physics resync for late join: epoch %u", epoch);
        }
    }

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
            // net156: владелец набора - владелец актёра (актёр мог уже уйти
            // клиенту), иначе предметы в его руках окажутся чужими.
            const ClientID host_client_id = host_actor->owner ? host_actor->owner->ID : host->ID;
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
    {
        // net1420: сохранение - это сейв симуляции; состояние игрока отдельно пока не сохраняется (план P6).
        Msg("! save: no simulation on this level - nothing to save");
        return;
    }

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

    // net128: до обращения к A-Life - актёр второго игрока в ней не числится.
    schedule_client_respawn(e_dest);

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
