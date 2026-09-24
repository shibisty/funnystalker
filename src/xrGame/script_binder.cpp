////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder.cpp
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "script_binder.h"
#include "xrServer_Objects_ALife.h"
#include "script_binder_object.h"
#include "script_game_object.h"
#include "GameObject.h"
#include "Level.h"
#include "CustomMonster.h"
#include "movement_manager.h"
#include "patrol_path_manager.h"
#include "Actor.h"
#include "player_context.h" // net172
#include "player_db_actor.h" // net172
#include <optional>

// net172 (шаг 17.6): биндер актёра (actor_binder) - игроковый код: его
// net_spawn/update/net_destroy идут в контексте игрока-владельца, и db.actor
// в них - этот актёр (player_db_actor.h). Для A-Life-актёра это то же, что
// раньше; для второго и следующих игроков - раньше они в db.actor не
// попадали вовсе, а их net_spawn/net_destroy переписывали db.actor мира.
static void open_player_context(std::optional<player_context>& ctx, CGameObject* owner)
{
    if (CActor* actor = owner ? owner->cast_actor() : nullptr)
        ctx.emplace(actor);
}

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

    // Второй актёр (игрок-клиент) на хосте: bind_stalker написан под одного
    // актёра - его net_spawn пишет db.actor = self.object, net_destroy
    // обнуляет db.actor, update гонит on_actor_update и sim_board. Пока
    // клиент был в игре, db.actor смотрел на его актёра; когда он вышел и
    // актёр был уничтожен, db.actor стал nil - вылет в xrs_dyn_music (10
    // сентября). Биндер актёра получает только Actor() - тот, кем управляет
    // этот процесс; остальные актёры для скриптов невидимы.
    if (IsGameTypeSingle() && smart_cast<CActor*>(owner) && owner != Actor())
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
        std::optional<player_context> ctx; // net172
        open_player_context(ctx, owner);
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
        std::optional<player_context> ctx; // net172
        open_player_context(ctx, owner);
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

// net157 (зонд, шаг 1b): после передачи A-Life-актёра клиенту (net156)
// серверный db.actor идёт за игроком (alife anchors это показали), а сцены,
// двери и реплики «без изменений». Первый подозреваемый - сам Lua: любое
// исключение из update биндера молча стирает биндер (catch (...) { clear(); })
// и объект навсегда остаётся без скрипта, в логе - ничего. Считаем апдейты
// биндеров, отдельно - биндера актёра, и называем каждый стёртый. Раз в
// секунду при изменении.
namespace net157
{
static u32 s_updates{0}, s_actor_updates{0}, s_cleared{0}, s_last_report{0}, s_reported{0};
static void report()
{
    const u32 now = Device.dwTimeGlobal;
    if (now - s_last_report < 1000)
        return;
    s_last_report = now;
    const u32 sum = s_updates + s_cleared;
    if (sum == s_reported)
        return;
    s_reported = sum;
    Msg("~ net157 binder census: updates=%u actor_updates=%u cleared=%u actor=#%d binder=%d", s_updates,
        s_actor_updates, s_cleared, g_actor ? int(g_actor->ID()) : -1,
        g_actor ? (g_actor->GetScriptBinderObject() ? 1 : 0) : -1);
    s_updates = s_actor_updates = 0;
}
} // namespace net157

void CScriptBinder::shedule_Update(u32 time_delta)
{
    // Единственное место, откуда схема каждый апдейт выдаёт свои команды. Пока
    // персонаж у SDK, её здесь и глушим: не удаляя, а просто не давая слова.
    if (m_object && !m_suspended)
    {
        ++net157::s_updates;
        if (owner && owner == static_cast<CGameObject*>(g_actor))
            ++net157::s_actor_updates;
        std::optional<player_context> ctx; // net172
        open_player_context(ctx, owner);
        if (ctx && owner->ID() != player_db_actor::world_actor_id())
            ++player_db_actor::g_player_binder_updates;
        try
        {
            m_object->shedule_Update(time_delta);
        }
        catch (...)
        {
            ++net157::s_cleared;
            Msg("! net157: script binder of [%s] #%u threw in update - binder cleared, its scripts stop",
                owner ? owner->cName().c_str() : "?", owner ? u32(owner->ID()) : 0u);
            clear();
        }
    }
    net157::report();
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
