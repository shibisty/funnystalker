////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_update_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator update manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "Core/xrCore/frame_census.h" // net224
#include "alife_update_manager.h"
#include "debug/ai/ai_trace.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_graph_registry.h"
#include "alife_schedule_registry.h"
#include "alife_host_notify.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "ai/eval/ef_storage.h"
#include "server/xrServer.h"
#include "level/Level.h"
#include "Game/xrAICore/Navigation/graph_engine.h"
#include "restriction_space.h"
#include "Engine/xrEngine/profiler.h"
#include "ai/mt_config.h"
#include "Core/xrCore/net/NET_Messages.h"
#include "Engine/xrEngine/SdkCamera.h" // net492: свободная камера SDK - якорь A-Life

// net492: где летает свободная камера SDK, мир тоже выходит в онлайн (якорь, как у второго игрока net114) -
// NPC можно смотреть в любой точке уровня, не перенося туда актёра. 0 - только актёр(ы)
XRGAMEPLAY_DATA int g_alife_freecam = 1;

using namespace ALife;

extern XRGAMEPLAY_DATA string_path g_last_saved_game;

class CSwitchPredicate
{
private:
    CALifeSwitchManager* m_switch_manager;

public:
    IC CSwitchPredicate(CALifeSwitchManager* switch_manager) { m_switch_manager = switch_manager; }
    IC bool operator()(CALifeLevelRegistry::_iterator& i, u64 cycle_count, bool) const
    {
        if ((*i).second->m_switch_counter == cycle_count)
            return (false);

        (*i).second->m_switch_counter = cycle_count;
        return (true);
    }

    IC void operator()(CALifeLevelRegistry::_iterator& i, u64 cycle_count) const
    {
        m_switch_manager->switch_object((*i).second);
    }
};

CALifeUpdateManager::CALifeUpdateManager(IPureServer* server, LPCSTR section)
    : CALifeSimulatorBase(server, section), CALifeSwitchManager(server, section),
      CALifeSurgeManager(server, section), CALifeStorageManager(server, section)
{
    shedule.t_min = pSettings->r_s32(section, "schedule_min");
    shedule.t_max = pSettings->r_s32(section, "schedule_max");
    shedule_register();

    m_max_process_time = pSettings->r_s32(section, "process_time");
    m_update_monster_factor = pSettings->r_float(section, "update_monster_factor");
    m_objects_per_update = pSettings->r_u32(section, "objects_per_update");
    m_changing_level = false;
    m_first_time = true;
}

CALifeUpdateManager::~CALifeUpdateManager()
{
    shedule_unregister();
    Device.remove_from_seq_parallel(fastdelegate::FastDelegate0<>(this, &CALifeUpdateManager::update));
}

float CALifeUpdateManager::shedule_Scale() const
{
    return (.5f); // (schedule_min + schedule_max)*0.5f
}

void CALifeUpdateManager::update_switch()
{
    init_ef_storage();

    START_PROFILE("ALife/switch");
    graph().level().update(CSwitchPredicate(this), Device.dwPrecacheFrame > 0);
    STOP_PROFILE
}

void CALifeUpdateManager::update_scheduled(bool init_ef)
{
    if (init_ef)
        init_ef_storage();

    // Ключ alife_online_update переключили. Пересобирать реестр надо здесь, а не
    // в консольной команде: объект попадает в него только в момент смены
    // онлайн/офлайн, и те, кто уже в онлайне, эту точку прошли - без пересборки
    // переключение подействовало бы лишь на будущих, а замер сравнивал бы не то,
    // что кажется. Плюс отсюда доступен неконстантный scheduled(), а из консоли
    // нет, и это правильно.
    if (g_alife_online_update_dirty)
    {
        g_alife_online_update_dirty = false;

        u32 changed = 0;
        for (const auto& it : objects().objects())
        {
            CSE_ALifeDynamicObject* const object = it.second;
            if (!object || !object->m_bOnline)
                continue;

            const bool present = scheduled().object(object->ID, true) != nullptr;
            if (g_alife_online_update == present)
                continue;

            if (g_alife_online_update)
                scheduled().add(object);
            else
                scheduled().remove(object, true);

            // Считать надо следствие, а не попытку: scheduled().add() сам
            // делает smart_cast и need_update и молча выходит для тех, кто не
            // подходит. Первая версия увеличивала счётчик до проверки и
            // напечатала 1785 при реально добавленных 57 - ровно правило 13,
            // написанное двумя часами раньше.
            if ((scheduled().object(object->ID, true) != nullptr) != present)
                ++changed;
        }

        Msg("* alife_online_update=%d: %u online object(s) %s the schedule registry, %u scheduled now",
            g_alife_online_update ? 1 : 0, changed, g_alife_online_update ? "added to" : "removed from",
            u32(scheduled().objects().size()));
    }

    // Измерение для шага 4a, поведение не меняется.
    //
    // CSE_ALifeSchedulable::need_update() требует !m_bOnline, поэтому объект,
    // ушедший в онлайн, выпадает из реестра расписания и его мозг больше не
    // обновляется. Это не недосмотр: brain().update() в конце зовёт
    // movement().update(), то есть тащит объект по графу игры, а позицию
    // онлайнового объекта уже ведёт клиент - было бы два хозяина у одной
    // координаты.
    //
    // Прежде чем менять контракт, надо знать цену: сколько объектов добавится в
    // расписание, если снять это условие. Считаем обе стороны - сколько сейчас
    // в реестре и сколько всего живых объектов, из которых онлайновые и есть
    // разница.
    if (ai_trace::enabled())
    {
        static u32 s_ticks = 0;
        ++s_ticks;
        if (s_ticks == 1 || (s_ticks % 200) == 0)
        {
            // Считаем не всех онлайновых, а тех, кто попал бы в расписание, если
            // снять !m_bOnline: CSE_ALifeSchedulable::need_update() требует ещё
            // m_bDirectControl и used_ai_locations(), то есть существ, а не
            // патроны и аптечки. Первая версия счётчика мерила всех подряд и
            // завысила добавку почти на порядок.
            // Первая версия этого счётчика считала только m_bDirectControl и
            // used_ai_locations() и давала завышенное число: scheduled().add()
            // перед этим делает smart_cast<CSE_ALifeSchedulable*> и молча
            // выходит, если объект не расписуемый. Предметы в онлайне проходили
            // первую проверку и попадали в would_add, хотя в реестр не попали бы
            // никогда. Здесь воспроизведён весь путь add(), а need_update()
            // разложен вручную - вызвать его нельзя, он вернёт false по m_bOnline.
            size_t online = 0;
            size_t online_schedulable = 0;
            size_t online_creatures = 0;
            size_t online_humans = 0;
            for (const auto& it : objects().objects())
            {
                CSE_ALifeDynamicObject* const object = it.second;
                if (!object || !object->m_bOnline)
                    continue;

                ++online;

                CSE_ALifeSchedulable* const schedulable = smart_cast<CSE_ALifeSchedulable*>(object);
                if (!schedulable)
                    continue;

                if (!object->m_bDirectControl || !object->used_ai_locations())
                    continue;

                ++online_schedulable;

                CSE_ALifeMonsterAbstract* const monster = smart_cast<CSE_ALifeMonsterAbstract*>(object);
                if (!monster || monster->get_health() <= EPS_L)
                    continue;

                ++online_creatures;

                if (smart_cast<CSE_ALifeHumanAbstract*>(object))
                    ++online_humans;
            }

            // budget - бюджет обхода на тик. Добавка в реестр не стоит процессора,
            // она разрежает ротацию: цикл удлиняется в (scheduled+add)/scheduled раз.
            ai_trace::note(nullptr, "alife_sched",
                "tick=%u;scheduled=%u;budget=%u;objects=%u;online=%u;would_add=%u;creatures=%u;humans=%u",
                s_ticks, u32(scheduled().objects().size()), scheduled().objects_per_update(),
                u32(objects().objects().size()), u32(online), u32(online_schedulable),
                u32(online_creatures), u32(online_humans));
        }
    }

    START_PROFILE("ALife/scheduled");
    scheduled().update();
    STOP_PROFILE
}

void CALifeUpdateManager::update()
{
    frame_census::Scope census_scope("ai", "alife"); // net224
    update_switch();
    update_scheduled(false);
}

// net114: пересборка якорей.
//
// Собирать надо на ГЛАВНОМ потоке: при mtALife сам update() уезжает в
// seqParallel, а перебирать там список клиентов нельзя - в этом месте у нас и
// так живёт гонка с уничтожением объектов (purecall). Поэтому позиции
// снимаются здесь, до раздачи, а проход переключения читает уже готовый
// список.
static void alife_refresh_anchors(CALifeGraphRegistry& registry, IPureServer& srv)
{
    registry.anchors_clear();

    struct collector
    {
        CALifeGraphRegistry* registry;
        u16 simulator_actor;

        void operator()(IClient* client)
        {
            xrClientData* data = static_cast<xrClientData*>(client);
            if (!data || !data->owner)
                return;

            CSE_ALifeCreatureActor* actor = smart_cast<CSE_ALifeCreatureActor*>(data->owner);
            if (!actor)
                return;

            // Актёр симулятора учитывается отдельно и всегда - в списке он был
            // бы вторым экземпляром той же точки.
            if (actor->ID == simulator_actor)
                return;

            registry->anchor_add(actor->o_Position);
        }
    };

    collector functor;
    functor.registry = &registry;
    functor.simulator_actor = registry.actor() ? registry.actor()->ID : u16(-1);
    srv.ForEachClientDo(functor);

    // net492: свободная камера SDK (CSdkCamera прикреплена) - ещё один якорь; камера - на уровне актёра
    if (g_alife_freecam)
    {
        Fvector position, hpb;
        float fov = 0.f;
        if (SdkCameraGet(position, hpb, fov))
            registry.anchor_add(position);
    }

    // Пока механизм молодой - говорим вслух, сколько якорей нашлось и где они.
    // Ноль лишних якорей при подключённом втором игроке означает, что его
    // серверная сущность до нас не доходит, и искать надо там, а не в
    // расстояниях.
    static u32 s_report = 0;
    if (Device.dwTimeGlobal - s_report >= 1000)
    {
        s_report = Device.dwTimeGlobal;
        // net115: к каждому якорю печатаем расстояние до актёра симулятора.
        // Без него строка говорит только "якорь есть", но не отвечает на
        // главное: покрывают ли якоря РАЗНЫЕ куски мира. Если игроки стоят
        // рядом, второй якорь ничего не меняет, и такой прогон ничего не
        // доказывает - расстояние это сразу показывает.
        const CSE_ALifeCreatureActor* simulator = registry.actor();
        string512 where;
        where[0] = 0;
        for (const Fvector& anchor : registry.anchors())
        {
            string128 one;
            if (simulator)
                xr_sprintf(one, " (%.0f,%.0f,%.0f d=%.0f)", anchor.x, anchor.y, anchor.z,
                    simulator->o_Position.distance_to(anchor));
            else
                xr_sprintf(one, " (%.0f,%.0f,%.0f)", anchor.x, anchor.y, anchor.z);
            xr_strcat(where, one);
        }
        if (simulator)
            DiagMsg("~ alife anchors: extra=%u actor=(%.0f,%.0f,%.0f) online=%.0f offline=%.0f |%s",
                registry.anchor_count(), simulator->o_Position.x, simulator->o_Position.y,
                simulator->o_Position.z, ai().alife().online_distance(), ai().alife().offline_distance(),
                where[0] ? where : " -");
        else
            DiagMsg("~ alife anchors: extra=%u actor=no |%s", registry.anchor_count(), where[0] ? where : " -");
    }
}

void CALifeUpdateManager::shedule_Update(u32 dt)
{
    ScheduledBase::shedule_Update(dt);

    if (!initialized())
        return;

    alife_refresh_anchors(graph(), server()); // net114

    if (!m_first_time && g_mt_config.test(mtALife))
    {
        Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(this, &CALifeUpdateManager::update));
        return;
    }

    m_first_time = false;

    START_PROFILE("ALife/update")
    update();
    STOP_PROFILE
}

void CALifeUpdateManager::set_process_time(int microseconds)
{
    graph().set_process_time(float(microseconds) - float(microseconds) * update_monster_factor() / 1000000.f);
}

void CALifeUpdateManager::objects_per_update(const u32& objects_per_update)
{
    scheduled().objects_per_update(objects_per_update);
}

void CALifeUpdateManager::init_ef_storage() const { ai().ef_storage().alife_evaluation(true); }
bool CALifeUpdateManager::change_level(NET_Packet& net_packet)
{
    if (m_changing_level)
        return (false);

    luabind::functor<void> funct;
    if (GEnv.ScriptEngine->functor("_G.CALifeUpdateManager__on_before_change_level", funct))
        funct(&net_packet);

    //	prepare_objects_for_save		();
    // we couldn't use prepare_objects_for_save since we need
    // get updates from client
    // then change actor server entity
    // then call client net_Save
    // then restore actor server entity
    Level().ClientSend();

    m_changing_level = true;

    GameGraph::_GRAPH_ID safe_graph_vertex_id = graph().actor()->m_tGraphID;
    u32 safe_level_vertex_id = graph().actor()->m_tNodeID;
    Fvector safe_position = graph().actor()->o_Position;
    Fvector safe_angles = graph().actor()->o_Angle;
    SRotation safe_torso = graph().actor()->o_torso;

    GameGraph::_GRAPH_ID holder_safe_graph_vertex_id = GameGraph::_GRAPH_ID(-1);
    u32 holder_safe_level_vertex_id = u32(-1);
    Fvector holder_safe_position = Fvector().set(flt_max, flt_max, flt_max);
    Fvector holder_safe_angles = Fvector().set(flt_max, flt_max, flt_max);
    CSE_ALifeObject* holder = 0;

    net_packet.r(&graph().actor()->m_tGraphID, sizeof(graph().actor()->m_tGraphID));
    net_packet.r(&graph().actor()->m_tNodeID, sizeof(graph().actor()->m_tNodeID));
    net_packet.r_vec3(graph().actor()->o_Position);
    net_packet.r_vec3(graph().actor()->o_Angle);

    Level().ClientSave();

    graph().actor()->o_torso.yaw = graph().actor()->o_Angle.y;
    graph().actor()->o_torso.pitch = graph().actor()->o_Angle.x;
    graph().actor()->o_torso.roll = 0.f;

    if (graph().actor()->m_holderID != ALife::INVALID_OBJECT_ID)
    {
        holder = objects().object(graph().actor()->m_holderID);

        holder_safe_graph_vertex_id = holder->m_tGraphID;
        holder_safe_level_vertex_id = holder->m_tNodeID;
        holder_safe_position = holder->o_Position;
        holder_safe_angles = holder->o_Angle;

        holder->m_tGraphID = graph().actor()->m_tGraphID;
        holder->m_tNodeID = graph().actor()->m_tNodeID;
        holder->o_Position = graph().actor()->o_Position;
        holder->o_Angle = graph().actor()->o_Angle;
    }

    string256 autoave_name;
    strconcat(sizeof(autoave_name), autoave_name, Core.UserName, " - ", "autosave");
    LPCSTR temp0 = strchr(m_server_command_line->c_str(), '/');
    VERIFY(temp0);
    string256 temp;
    *m_server_command_line = strconcat(sizeof(temp), temp, autoave_name, temp0);

    save(autoave_name);

    graph().actor()->m_tGraphID = safe_graph_vertex_id;
    graph().actor()->m_tNodeID = safe_level_vertex_id;
    graph().actor()->o_Position = safe_position;
    graph().actor()->o_Angle = safe_angles;
    graph().actor()->o_torso = safe_torso;

    if (graph().actor()->m_holderID != ALife::INVALID_OBJECT_ID)
    {
        VERIFY(holder);
        holder->m_tGraphID = holder_safe_graph_vertex_id;
        holder->m_tNodeID = holder_safe_level_vertex_id;
        holder->o_Position = holder_safe_position;
        holder->o_Angle = holder_safe_angles;
    }

    return (true);
}

#include "Engine/xrEngine/IGame_Persistent.h"
void CALifeUpdateManager::new_game(LPCSTR save_name)
{
    g_pGamePersistent->LoadTitle("st_creating_new_game");
    Msg("* Creating new game...");

    unload();
    reload(m_section);
    spawns().load(save_name);
    graph().on_load();
    server().PerformIDgen(0x0000);
    time_manager().init(m_section);
    VERIFY(can_register_objects());

    can_register_objects(false);
    spawn_new_objects();
    can_register_objects(true);

    CALifeObjectRegistry::OBJECT_REGISTRY::iterator I = objects().objects().begin();
    CALifeObjectRegistry::OBJECT_REGISTRY::iterator E = objects().objects().end();
    for (; I != E; ++I)
        (*I).second->on_register();

#ifdef DEBUG
    save(save_name);
#endif // #ifdef DEBUG

    Msg("* New game is successfully created!");
}

void CALifeUpdateManager::load(LPCSTR game_name, bool no_assert, bool new_only)
{
    g_pGamePersistent->LoadTitle("st_loading_alife_simulator");

#ifdef DEBUG
    Memory.mem_compact();
    u32 memory_usage = Memory.mem_usage();
#endif

    xr_strcpy(g_last_saved_game, game_name);

    if (new_only || !CALifeStorageManager::load(game_name))
    {
        R_ASSERT3(new_only || (no_assert && xr_strlen(game_name)), "Cannot find the specified saved game ", game_name);
        new_game(game_name);
    }

    if (g_alife_on_simulator_loaded)
        g_alife_on_simulator_loaded();

#ifdef DEBUG
    Msg("* Loading alife simulator is successfully completed (%7.3f Mb)",
        float(Memory.mem_usage() - memory_usage) / 1048576.0);
#endif
    g_pGamePersistent->LoadTitle("st_server_connecting", true, g_pGameLevel->name());
}

void CALifeUpdateManager::reload(LPCSTR section)
{
    CALifeSimulatorBase::reload(section);
    set_process_time((int)m_max_process_time);
    objects_per_update(m_objects_per_update);
}

bool CALifeUpdateManager::load_game(LPCSTR game_name, bool no_assert)
{
    {
        string_path temp, file_name;
        strconcat(sizeof(temp), temp, game_name, SAVE_EXTENSION);
        FS.update_path(file_name, "$game_saves$", temp);
        if (!FS.exist(file_name))
        {
            strconcat(sizeof(temp), temp, game_name, SAVE_EXTENSION_LEGACY);
            FS.update_path(file_name, "$game_saves$", temp);
            if (!FS.exist(file_name))
            {
                R_ASSERT3(no_assert, "There is no saved game ", game_name);
                return (false);
            }
        }
    }

    string512 S, S1;
    xr_strcpy(S, m_server_command_line->c_str());
    pstr temp = strchr(S, '/');
    R_ASSERT2(temp, "Invalid server options!");
    strconcat(sizeof(S1), S1, game_name, temp);
    *m_server_command_line = S1;
    return (true);
}

void CALifeUpdateManager::set_switch_online(ALife::_OBJECT_ID id, bool value)
{
    CSE_ALifeDynamicObject* object = objects().object(id);
    VERIFY(object);
    object->can_switch_online(value);
}

void CALifeUpdateManager::set_switch_offline(ALife::_OBJECT_ID id, bool value)
{
    CSE_ALifeDynamicObject* object = objects().object(id);
    VERIFY(object);
    object->can_switch_offline(value);
}

void CALifeUpdateManager::set_interactive(ALife::_OBJECT_ID id, bool value)
{
    CSE_ALifeDynamicObject* object = objects().object(id);
    VERIFY(object);
    object->interactive(value);
}

void CALifeUpdateManager::jump_to_level(LPCSTR level_name) const
{
    const CGameGraph::SLevel& level = ai().game_graph().header().level(level_name);
    GameGraph::_GRAPH_ID dest = GameGraph::_GRAPH_ID(-1);
    GraphEngineSpace::CGameLevelParams evaluator(level.id());
    bool failed = !ai().graph_engine().search(
        ai().game_graph(), graph().actor()->m_tGraphID, GameGraph::_GRAPH_ID(-1), 0, evaluator);
    if (failed)
    {
#ifndef MASTER_GOLD
        Msg("! Cannot build path via game graph from the current level to the level %s!", level_name);
#endif // #ifndef MASTER_GOLD
        float min_dist = flt_max;
        Fvector current = ai().game_graph().vertex(graph().actor()->m_tGraphID)->game_point();
        GameGraph::_GRAPH_ID n = ai().game_graph().header().vertex_count();
        for (GameGraph::_GRAPH_ID i = 0; i < n; ++i)
            if (ai().game_graph().vertex(i)->level_id() == level.id())
            {
                float distance = ai().game_graph().vertex(i)->game_point().distance_to_sqr(current);
                if (distance < min_dist)
                {
                    min_dist = distance;
                    dest = i;
                }
            }
        if (!ai().game_graph().vertex(dest))
        {
            Msg("! There is no game vertices on the level %s, cannot jump to the specified level", level_name);
            return;
        }
    }
    else
        dest = (GameGraph::_GRAPH_ID)evaluator.selected_vertex_id();
    NET_Packet net_packet;
    net_packet.w_begin(M_CHANGE_LEVEL);
    net_packet.w(&dest, sizeof(dest));

    u32 vertex_id = ai().game_graph().vertex(dest)->level_vertex_id();
    net_packet.w(&vertex_id, sizeof(vertex_id));

    Fvector level_point = ai().game_graph().vertex(dest)->level_point();
    net_packet.w(&level_point, sizeof(level_point));
    net_packet.w_vec3(Fvector().set(0.f, 0.f, 0.f));
    Level().Send(net_packet, net_flags(TRUE));
}

void CALifeUpdateManager::teleport_object(
    ALife::_OBJECT_ID id, GameGraph::_GRAPH_ID game_vertex_id, u32 level_vertex_id, const Fvector& position)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot teleport entity with id %d", id);
        return;
    }

#ifdef DEBUG
    if (psAI_Flags.test(aiALife))
    {
        Msg("[LSS] teleporting object [%s][%s][%d] from level [%s], position [%f][%f][%f] to level [%s], position "
            "[%f][%f][%f]",
            object->name_replace(), object->s_name.c_str(), object->ID,
            ai().game_graph().header().level(ai().game_graph().vertex(object->m_tGraphID)->level_id()).name().c_str(),
            VPUSH(ai().game_graph().vertex(object->m_tGraphID)->level_point()),
            ai().game_graph().header().level(ai().game_graph().vertex(game_vertex_id)->level_id()).name().c_str(),
            VPUSH(ai().game_graph().vertex(game_vertex_id)->level_point()));
    }
#endif

    if (object->m_bOnline)
        switch_offline(object);
    graph().change(object, object->m_tGraphID, game_vertex_id);
    object->m_tNodeID = level_vertex_id;
    object->o_Position = position;
    CSE_ALifeMonsterAbstract* monster_abstract = smart_cast<CSE_ALifeMonsterAbstract*>(object);
    if (monster_abstract)
        monster_abstract->m_tNextGraphID = object->m_tGraphID;
}

void CALifeUpdateManager::add_restriction(
    ALife::_OBJECT_ID id, ALife::_OBJECT_ID restriction_id, const RestrictionSpace::ERestrictorTypes& restriction_type)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is no creature with the "
            "specified "
            "id",
            restriction_id, id);
        return;
    }

    CSE_ALifeDynamicObject* object_restrictor = objects().object(restriction_id, true);
    if (!object_restrictor)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is no space restrictor with "
            "the "
            "specified id",
            restriction_id, id);
        return;
    }

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    if (!creature)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is an object with the "
            "specified "
            "id, but it is not a creature",
            restriction_id, id);
        return;
    }

    CSE_ALifeSpaceRestrictor* restrictor = smart_cast<CSE_ALifeSpaceRestrictor*>(object_restrictor);
    if (!restrictor)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is an object with the "
            "specified "
            "id, but it is not a space restrictor",
            restriction_id, id);
        return;
    }

    switch (restriction_type)
    {
    case RestrictionSpace::eRestrictorTypeOut: {
#ifdef DEBUG
        if (std::find(creature->m_dynamic_out_restrictions.begin(), creature->m_dynamic_out_restrictions.end(),
                restriction_id) != creature->m_dynamic_out_restrictions.end())
        {
            Msg("! cannot add out-restriction with id %d, name %s to the entity with id %d, name %s, because it is "
                "already "
                "added",
                restriction_id, restrictor->name_replace(), id, creature->name_replace());
            return;
        }
#endif

        creature->m_dynamic_out_restrictions.push_back(restriction_id);

        break;
    }
    case RestrictionSpace::eRestrictorTypeIn: {
#ifdef DEBUG
        if (std::find(creature->m_dynamic_in_restrictions.begin(), creature->m_dynamic_in_restrictions.end(),
                restriction_id) != creature->m_dynamic_in_restrictions.end())
        {
            xrDebug::LogStackTrace("cannot add in-restriction stack trace");
            Msg("! cannot add in-restriction with id %d, name %s to the entity with id %d, name %s, because it is "
                "already "
                "added",
                restriction_id, restrictor->name_replace(), id, creature->name_replace());
            Msg("! Please report this log file to Lain");
            return;
        }
#endif

        creature->m_dynamic_in_restrictions.push_back(restriction_id);

        break;
    }
    default:
    {
        Msg("! Invalid restriction type!");
        return;
    }
    }
}

void CALifeUpdateManager::remove_restriction(
    ALife::_OBJECT_ID id, ALife::_OBJECT_ID restriction_id, const RestrictionSpace::ERestrictorTypes& restriction_type)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is no creature with the "
            "specified id",
            restriction_id, id);
        return;
    }

    CSE_ALifeDynamicObject* object_restrictor = objects().object(restriction_id, true);
    if (!object_restrictor)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is no space restrictor "
            "with "
            "the specified id",
            restriction_id, id);
        return;
    }

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    if (!creature)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is an object with the "
            "specified id, but it is not a creature",
            restriction_id, id);
        return;
    }

    CSE_ALifeSpaceRestrictor* restrictor = smart_cast<CSE_ALifeSpaceRestrictor*>(object_restrictor);
    if (!restrictor)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is an object with the "
            "specified id, but it is not a space restrictor",
            restriction_id, id);
        return;
    }

    switch (restriction_type)
    {
    case RestrictionSpace::eRestrictorTypeOut:
    {
        xr_vector<ALife::_OBJECT_ID>::iterator I = std::find(
            creature->m_dynamic_out_restrictions.begin(), creature->m_dynamic_out_restrictions.end(), restriction_id);
        if (I == creature->m_dynamic_out_restrictions.end())
        {
            Msg("~ cannot remove restriction with id [%d][%s] to the entity with id [%d][%s], because it is not added",
                restriction_id, object_restrictor->name_replace(), id, object->name_replace());
            return;
        }

        creature->m_dynamic_out_restrictions.erase(I);

        break;
    }
    case RestrictionSpace::eRestrictorTypeIn:
    {
        xr_vector<ALife::_OBJECT_ID>::iterator I = std::find(
            creature->m_dynamic_in_restrictions.begin(), creature->m_dynamic_in_restrictions.end(), restriction_id);
        if (I == creature->m_dynamic_in_restrictions.end())
        {
            Msg("~ cannot remove restriction with id [%d][%s] to the entity with id [%d][%s], because it is not added",
                restriction_id, object_restrictor->name_replace(), id, object->name_replace());
            return;
        }

        creature->m_dynamic_in_restrictions.erase(I);

        break;
    }
    default:
    {
        Msg("! Invalid restriction type!");
        return;
    }
    }
}

void CALifeUpdateManager::remove_all_restrictions(
    ALife::_OBJECT_ID id, const RestrictionSpace::ERestrictorTypes& restriction_type)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot remove restrictions to the entity with id %d, because there is no creature with the specified id",
            id);
        return;
    }

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    if (!creature)
    {
        Msg("! cannot remove restriction to the entity with id %d, because there is an object with the specified id, "
            "but "
            "it is not a creature",
            id);
        return;
    }

    switch (restriction_type)
    {
    case RestrictionSpace::eRestrictorTypeOut:
    {
        creature->m_dynamic_out_restrictions.clear();
        break;
    }
    case RestrictionSpace::eRestrictorTypeIn:
    {
        creature->m_dynamic_in_restrictions.clear();
        break;
    }
    default: NODEFAULT;
    }
}
