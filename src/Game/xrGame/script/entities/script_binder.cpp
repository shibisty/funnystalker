////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder.cpp
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "Core/xrCore/frame_census.h" // net224
#include "ai/ai_space.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "Engine/xrEngine/script/script_profiler.hpp" // net923
#include "script_binder.h"
#include "xrServer_Objects_ALife.h"
#include "script/script_binder_object.h"
#include "script/game_object/script_game_object.h"
#include "objects/base/GameObject.h"
#include "level/Level.h"
#include "ai/monsters/common/CustomMonster.h"
#include "ai/movement/movement_manager.h"
#include "ai/movement/patrol_path_manager.h"
#include "binder_player.h" // net1213: контекст игрока (net172) - за швом
#include <optional>

// net172 (шаг 17.6): биндер актёра (actor_binder) - игроковый код: его
// net_spawn/update/net_destroy идут в контексте игрока-владельца, и db.actor
// в них - этот актёр (player_db_actor.h). Для A-Life-актёра это то же, что
// раньше; для второго и следующих игроков - раньше они в db.actor не
// попадали вовсе, а их net_spawn/net_destroy переписывали db.actor мира.
// (net1213: открывает binder_player_scope - binder_player.h)

// comment next string when commiting
//#define DBG_DISABLE_SCRIPTS

CScriptBinder::CScriptBinder(CGameObject* owner)
{
    this->owner = owner;
    init();
}

CScriptBinder::~CScriptBinder() { VERIFY(!m_object); }
void CScriptBinder::init() { m_object = 0; }
// The Lua binder table survives in the registry as long as some engine-side
// callback still references it, but its C++ half is gone the moment the binder
// object is deleted. Invoking such a callback makes luabind cast a dangling
// pointer ('Access violation - no RTTI data!') on every single call, which floods
// the log forever without ever crashing. Drop the references here instead.
void CScriptBinder::drop_dangling_callbacks()
{
    if (!owner)
        return;

    owner->clear_callbacks();

    if (CCustomMonster* monster = smart_cast<CCustomMonster*>(owner))
        monster->movement().patrol().extrapolate_callback().clear();
}

void CScriptBinder::clear()
{
    try
    {
        xr_delete(m_object);
    }
    catch (...)
    {
        m_object = 0;
    }
    drop_dangling_callbacks();
    init();
}

void CScriptBinder::reinit()
{
    if (m_object)
    {
        try
        {
            m_object->reinit();
        }
        catch (...)
        {
            clear();
        }
    }
}

void CScriptBinder::reload(LPCSTR section)
{
#ifndef DBG_DISABLE_SCRIPTS
    VERIFY(!m_object);
    if (!pSettings->line_exist(section, "script_binding"))
        return;

    // У клиента-марионетки биндеры не создаются вовсе: скрипты CS рассчитаны
    // на хост с A-Life (alife(), db.actor, sim_board) и падают на первом же
    // объекте. Без m_object все остальные вызовы биндера - пустые.
    if (Level().IsPuppetClient())
    {
        static bool reported = false;
        if (!reported)
        {
            reported = true;
            Msg("* puppet client: script binders are not created (first: %s)", section);
        }
        return;
    }

    // net1414: одиночная игра без симуляции (уровень, открытый без /alife - сетевые карты из SDK). Биндеры игры
    // написаны под A-Life (alife(), sim_board, db.actor с сюжетом) и без него падают в net_spawn; объект живёт
    // без биндера - как у клиента-марионетки выше.
    if (IsGameTypeSingle() && !ai().get_alife())
    {
        static bool reported = false;
        if (!reported)
        {
            reported = true;
            Msg("* single without alife: script binders are not created (first: %s)", section);
        }
        return;
    }

    // Второй актёр (игрок-клиент) на хосте: bind_stalker написан под одного
    // актёра - его net_spawn пишет db.actor = self.object, net_destroy
    // обнуляет db.actor, update гонит on_actor_update и sim_board. Пока
    // клиент был в игре, db.actor смотрел на его актёра; когда он вышел и
    // актёр был уничтожен, db.actor стал nil - вылет в xrs_dyn_music (10
    // сентября). Биндер актёра получает только Actor() - тот, кем управляет
    // этот процесс; остальные актёры для скриптов невидимы.
    if (IsGameTypeSingle() && binder_player::is_foreign_actor(owner))
    {
        Msg("* single/listen: script binder is not created for actor #%u [%s] - not the local player", owner->ID(),
            owner->cName().c_str());
        return;
    }

    luabind::functor<void> lua_function;
    if (!GEnv.ScriptEngine->functor(pSettings->r_string(section, "script_binding"), lua_function))
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "function %s is not loaded!", pSettings->r_string(section, "script_binding"));
        return;
    }

    try
    {
        lua_function(owner->lua_game_object());
    }
    catch (...)
    {
        clear();
        return;
    }

    if (m_object)
    {
        try
        {
            m_object->reload(section);
        }
        catch (...)
        {
            clear();
        }
    }
#endif
}

BOOL CScriptBinder::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* abstract = (CSE_Abstract*)DC;
    CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(abstract);
    if (object && m_object)
    {
        binder_player_scope ctx(owner); // net172
        // net225: Lua-биндер при появлении объекта
        frame_census::SlowScope census_scope("script", "binder_spawn",
            [name = frame_census::enabled() ? owner->cName() : shared_str()] { return xr_string(name.c_str() ? name.c_str() : "?"); });
        try
        {
            return ((BOOL)m_object->net_Spawn(object));
        }
        catch (...)
        {
            clear();
        }
    }

    return (TRUE);
}

void CScriptBinder::net_Destroy()
{
    if (m_object)
    {
#ifdef _DEBUG
        Msg("* Core object %s is UNbinded from the script object", owner->cName().c_str());
#endif // _DEBUG
        binder_player_scope ctx(owner); // net172
        // net225: Lua-биндер при уходе объекта
        frame_census::SlowScope census_scope("script", "binder_destroy",
            [name = frame_census::enabled() ? owner->cName() : shared_str()] { return xr_string(name.c_str() ? name.c_str() : "?"); });
        try
        {
            m_object->net_Destroy();
        }
        catch (...)
        {
            clear();
        }
    }
    xr_delete(m_object);
    drop_dangling_callbacks();
}

void CScriptBinder::set_object(CScriptBinderObject* object)
{
    if (IsGameTypeSingle())
    {
        VERIFY2(!m_object, "Cannot bind to the object twice!");
#ifdef _DEBUG
        Msg("* Core object %s is binded with the script object", owner->cName().c_str());
#endif // _DEBUG
        m_object = object;
    }
    else
    {
        xr_delete(object);
    }
}

// net226: медленные обновления Lua-биндеров (> 15 мс) за окно переписи -
// повод напечатать выборочный профиль Lua этого окна (CLevel::OnFrame).
namespace
{
u32 s_spike_count = 0;
u64 s_spike_worst_ns = 0;
shared_str s_spike_owner;
} // namespace

void script_spike_note(const CGameObject* owner, u64 ns)
{
    if (ns < frame_census::slow_threshold_ns())
        return;
    ++s_spike_count;
    if (ns > s_spike_worst_ns)
    {
        s_spike_worst_ns = ns;
        s_spike_owner = owner ? owner->cName() : shared_str("?");
    }
}

bool script_spike_take(u32& count, float& worst_ms, shared_str& owner)
{
    count = s_spike_count;
    worst_ms = float(double(s_spike_worst_ns) / 1e6);
    owner = s_spike_owner;
    s_spike_count = 0;
    s_spike_worst_ns = 0;
    s_spike_owner = nullptr;
    return count != 0;
}

void CScriptBinder::shedule_Update(u32 time_delta)
{
    // Единственное место, откуда схема каждый апдейт выдаёт свои команды. Пока
    // персонаж у SDK, её здесь и глушим: не удаляя, а просто не давая слова.
    if (m_object && !m_suspended)
    {
        // net208: мир не обновляется, пока на сервере нет A-Life-актёра.
        if (!owner->cast_actor() && binder_player::hold_world_update())
            return;
        binder_player_scope ctx(owner); // net172
        if (ctx.active())
            binder_player::note_update(owner);
        // net225: Lua-биндер (actor_binder, схемы НПС, смарты) - по классу владельца
        frame_census::SlowScope census_scope("script", typeid(*owner).name(),
            [name = frame_census::enabled() ? owner->cName() : shared_str()] { return xr_string(name.c_str() ? name.c_str() : "?"); });
        const u64 spike_start = frame_census::enabled() ? frame_census::now_ns() : 0; // net226
        // net923: метка выборок профайлера Lua - рывок дольше 50 мс печатается сам по себе, полными стеками
        CScriptProfiler* spike_prof = spike_start && GEnv.ScriptEngine && GEnv.ScriptEngine->m_profiler &&
                GEnv.ScriptEngine->m_profiler->IsActive() ? GEnv.ScriptEngine->m_profiler : nullptr;
        const size_t spike_mark = spike_prof ? spike_prof->SampleMark() : 0;
        try
        {
            m_object->shedule_Update(time_delta);
        }
        catch (...)
        {
            Msg("! net157: script binder of [%s] #%u threw in update - binder cleared, its scripts stop",
                owner ? owner->cName().c_str() : "?", owner ? u32(owner->ID()) : 0u);
            clear();
        }
        if (spike_start)
        {
            const u64 spike_ns = frame_census::now_ns() - spike_start;
            script_spike_note(owner, spike_ns);
            if (spike_prof && spike_ns >= 50'000'000ull && spike_prof == GEnv.ScriptEngine->m_profiler)
            {
                static u32 s_spike_logs = 0; // не больше 40 за запуск
                if (s_spike_logs < 40)
                {
                    ++s_spike_logs;
                    string256 title;
                    xr_sprintf(title, "net923 binder spike %.1f ms [%s] frame %u", double(spike_ns) / 1e6,
                        owner ? owner->cName().c_str() : "?", Device.dwFrame);
                    spike_prof->LogSamplesSince(spike_mark, 8, title);
                }
            }
        }
    }
}

void CScriptBinder::update_from_simulation(u32 time_delta)
{
    if (!m_object)
        return;
    try
    {
        m_object->shedule_Update(time_delta);
    }
    catch (...)
    {
        clear();
    }
}

void CScriptBinder::save(NET_Packet& output_packet)
{
    if (m_object)
    {
        try
        {
            m_object->save(&output_packet);
        }
        catch (...)
        {
            clear();
        }
    }
}

void CScriptBinder::load(IReader& input_packet)
{
    if (m_object)
    {
        try
        {
            m_object->load(&input_packet);
        }
        catch (...)
        {
            clear();
        }
    }
}

BOOL CScriptBinder::net_SaveRelevant()
{
    if (m_object)
    {
        try
        {
            return (m_object->net_SaveRelevant());
        }
        catch (...)
        {
            clear();
        }
    }
    return (FALSE);
}

void CScriptBinder::net_Relcase(IGameObject* object)
{
    CGameObject* game_object = smart_cast<CGameObject*>(object);
    if (m_object && game_object)
    {
        try
        {
            m_object->net_Relcase(game_object->lua_game_object());
        }
        catch (...)
        {
            clear();
        }
    }
}
