////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_brain.cpp
//	Created 	: 06.10.2005
//  Modified 	: 22.11.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife monster brain class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_monster_brain.h"
#include "debug/ai/ai_trace.h"
#include "Core/xrCore/common/object_broker.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include "alife/objects/alife_monster_movement_manager.h"
#include "alife/objects/alife_monster_detail_path_manager.h"
#include "alife/objects/alife_monster_patrol_path_manager.h"
#include "ai/ai_space.h"
#include "ai/eval/ef_storage.h"
#include "ai/eval/ef_primary.h"
#include "alife/alife_simulator.h"
#include "alife/alife_graph_registry.h"
#include "ai/movement/movement_manager_space.h"
#include "alife/alife_smart_terrain_registry.h"
#include "alife/alife_time_manager.h"
#include "utils/date_time.h"

CALifeMonsterBrain::CALifeMonsterBrain(object_type* object)
{
    VERIFY(object);
    m_object = object;
    m_last_search_time = 0;
    m_smart_terrain = nullptr;

    m_movement_manager = xr_new<CALifeMonsterMovementManager>(object);

    u32 hours, minutes, seconds;
    sscanf(pSettings->r_string(this->object().name(), "smart_terrain_choose_interval"), "%d:%d:%d", &hours, &minutes,
        &seconds);
    m_time_interval = (u32)generate_time(1, 1, 1, hours, minutes, seconds);

    m_can_choose_alife_tasks = true;
}

CALifeMonsterBrain::~CALifeMonsterBrain()
{
    xr_delete(m_movement_manager);
}

void CALifeMonsterBrain::on_state_write(NET_Packet& /*packet*/) {}
void CALifeMonsterBrain::on_state_read(NET_Packet& /*packet*/) {}

bool CALifeMonsterBrain::perform_attack() { return (false); }
ALife::EMeetActionType CALifeMonsterBrain::action_type(
    CSE_ALifeSchedulable* tpALifeSchedulable, const int& iGroupIndex, const bool& bMutualDetection)
{
    return (ALife::eMeetActionTypeIgnore);
}

void CALifeMonsterBrain::on_register() {}
void CALifeMonsterBrain::on_unregister() {}
void CALifeMonsterBrain::on_location_change() {}
CSE_ALifeSmartZone& CALifeMonsterBrain::smart_terrain()
{
    VERIFY(object().m_smart_terrain_id != ALife::INVALID_TERRAIN_ID);
    if (m_smart_terrain && (object().m_smart_terrain_id == m_smart_terrain->ID))
        return (*m_smart_terrain);

    m_smart_terrain = ai().alife().smart_terrains().object(object().m_smart_terrain_id);
    VERIFY(m_smart_terrain);
    return (*m_smart_terrain);
}

void CALifeMonsterBrain::process_task()
{
    CALifeSmartTerrainTask* task = smart_terrain().task(&object());
    THROW3(task, "smart terrain returned nil task, while npc is registered in it", smart_terrain().name_replace());
    movement().path_type(MovementManager::ePathTypeGamePath);
    movement().detail().target(*task);
}

// Замер 4a, вторая попытка. Первая считала следствие - сменился ли
// смарт-террейн, - и получила ноль, у которого два разных смысла: «правка
// безобидна» и «правка ничего не делает». Различает их только то, какой из
// ранних выходов сработал, поэтому считаются они, а не результат.
//
// has_terrain - работа уже есть, поиск не нужен (первая строка функции);
// cant_choose - объекту запрещено выбирать работу;
// too_soon    - интервал поиска ещё не вышел;
// searched    - поиск действительно выполнен; assigned - и нашёл.
namespace
{
struct select_task_stats
{
    u32 total{};
    u32 has_terrain{};
    u32 cant_choose{};
    u32 too_soon{};
    u32 searched{};
    u32 assigned{};

    void note(pcstr kind)
    {
        if (total == 1 || (total % 20) == 0)
            ai_trace::note(nullptr, "alife_online_select",
                "kind=%s;total=%u;has_terrain=%u;cant_choose=%u;too_soon=%u;searched=%u;assigned=%u", kind, total,
                has_terrain, cant_choose, too_soon, searched, assigned);
    }
};

select_task_stats s_online_select;
} // namespace

void CALifeMonsterBrain::select_task(const bool forced)
{
    const bool traced = ai_trace::enabled() && object().m_bOnline;
    if (traced)
        ++s_online_select.total;

    if (object().m_smart_terrain_id != ALife::INVALID_TERRAIN_ID)
    {
        if (traced)
        {
            ++s_online_select.has_terrain;
            s_online_select.note("any");
        }
        return;
    }

    if (!can_choose_alife_tasks())
    {
        if (traced)
        {
            ++s_online_select.cant_choose;
            s_online_select.note("any");
        }
        return;
    }

    ALife::_TIME_ID current_time = ai().alife().time_manager().game_time();

    if (!forced && m_last_search_time + m_time_interval > current_time)
    {
        if (traced)
        {
            ++s_online_select.too_soon;
            s_online_select.note("any");
        }
        return;
    }

    if (traced)
    {
        ++s_online_select.searched;
        s_online_select.note("any");
    }

    m_last_search_time = current_time;

    float best_value = flt_min;
    CALifeSmartTerrainRegistry::OBJECTS::const_iterator I = ai().alife().smart_terrains().objects().begin();
    CALifeSmartTerrainRegistry::OBJECTS::const_iterator E = ai().alife().smart_terrains().objects().end();
    for (; I != E; ++I)
    {
        if (!(*I).second->enabled(&object()))
            continue;

        float value = (*I).second->suitable(&object());
        if (value > best_value)
        {
            best_value = value;
            object().m_smart_terrain_id = (*I).second->ID;
        }
    }

    if (object().m_smart_terrain_id != ALife::INVALID_TERRAIN_ID)
    {
        smart_terrain().register_npc(&object());
        m_last_search_time = 0;

        // Поиск для онлайнового объекта закончился назначением - единственное
        // событие шага, которое действительно что-то меняет. Пишется каждое.
        if (traced)
        {
            ++s_online_select.assigned;
            ai_trace::note(nullptr, "alife_online_assign", "id=%u;terrain=%u;total=%u", u32(object().ID),
                u32(object().m_smart_terrain_id), s_online_select.assigned);
        }
    }
}

void CALifeMonsterBrain::update(const bool forced)
{
    select_task(forced);

    if (object().m_smart_terrain_id != ALife::INVALID_TERRAIN_ID)
        process_task();
    else
        default_behaviour();

    // Онлайновому объекту офлайновая локомоция противопоказана:
    // movement().update() ведёт к detail().update() -> follow_path(), который
    // двигает o_Position серверного объекта по игровому графу, тогда как у
    // онлайнового позиция приходит с клиента. Двое тянут её в разные стороны.
    //
    // Выбор работы при этом остаётся: process_task() только ставит цель пути,
    // и когда объект уйдёт в офлайн, локомоция подхватит её с места.
    //
    // До включения ключа alife_online_update сюда не приходят онлайновые
    // объекты вовсе - ветка мертва и ничего не меняет.
    if (object().m_bOnline)
        return;

    movement().update();
}

void CALifeMonsterBrain::default_behaviour() { movement().path_type(MovementManager::ePathTypeNoPath); }
void CALifeMonsterBrain::on_switch_online() { movement().on_switch_online(); }
void CALifeMonsterBrain::on_switch_offline() { movement().on_switch_offline(); }
