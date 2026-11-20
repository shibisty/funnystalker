// net172 (шаг 17.6): db.actor - величина контекста игрока, см. player_db_actor.h
#include "pch_script.h"
#include "player_db_actor.h"
#include "mp/core/player_context.h"
#include "Actor.h"
#include "level/Level.h"
#include "game/game_type.h"
#include "ai/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_graph_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "Engine/xrEngine/script/script_engine.hpp"

namespace player_db_actor
{
u32 g_player_binder_updates = 0;

static constexpr u16 no_actor = u16(-1);

u16 world_actor_id()
{
    if (!ai().get_alife())
        return no_actor;
    const CSE_ALifeCreatureActor* actor = ai().alife().graph().actor();
    return actor ? actor->ID : no_actor;
}

bool world_actor_spawned()
{
    const u16 id = world_actor_id();
    if (id == no_actor || !g_pGameLevel)
        return true;
    return Level().Objects.net_Find(id) != nullptr;
}

// net208: гонка на сервере (прогон 26.09, -headless, новая игра): смарт
// zaton обновился раньше, чем на уровень пришёл актёр, и
// smart_terrain_control.script:65 упал на db.actor == nil. Скрипты ЗП
// (как и ТЧ/ЧН) предполагают, что пока идут апдейты мира, актёр есть: в
// одиночной игре актёр спавнится первым. Порядок спавна на сервере с
// подключением клиента не гарантирован - держим апдейты биндеров мировых
// объектов, пока A-Life-актёр не заспавнен (net_spawn биндеров идёт как
// раньше). Нет актёра на уровне (ушёл последний игрок) - мир тоже стоит,
// вместо падения на первом db.actor.
static u32 s_held_updates = 0;
static bool s_holding = false;

bool hold_world_binder_update()
{
    if (!OnServer() || world_actor_spawned())
    {
        if (s_holding)
        {
            DiagMsg("~ net208: world actor #%d is on the level - world script updates resumed (%u held)",
                int(world_actor_id()), s_held_updates);
            s_holding = false;
            s_held_updates = 0;
        }
        return false;
    }
    if (!s_holding)
    {
        DiagMsg("~ net208: world actor #%d is not on the level - world script updates held", int(world_actor_id()));
        s_holding = true;
    }
    ++s_held_updates;
    return true;
}

// Сырые C-функции, не luabind: db.actor читается тысячи раз за кадр.
static int lua_acting_id(lua_State* L)
{
    const CActor* actor = player_context::acting();
    lua_pushinteger(L, actor ? actor->ID() : no_actor);
    return 1;
}

static int lua_world_id(lua_State* L)
{
    lua_pushinteger(L, world_actor_id());
    return 1;
}

// net1418 («игрок первичен», P5): симуляции нет - «мирового» актёра у скриптов тоже нет, db.actor был nil, и всё,
// что интерфейс игрока спрашивает у скриптов (ПДА, инвентарь, параметры оружия), падало на первом обращении.
// Без A-Life db.actor вне контекста - игрок этого процесса. При живой симуляции ответ прежний (актёр A-Life).
static int lua_local_id(lua_State* L)
{
    lua_pushinteger(L, (!ai().get_alife() && g_actor) ? g_actor->ID() : no_actor);
    return 1;
}

// Выполняется в глобальном окружении. `db` - обращение к _G, автозагрузка
// подтянет db.script, если он ещё не загружен. Модули движка создают
// окружение файла с метатаблицей {__index = _G} - её __index сохраняется
// для всех ключей, кроме actor.
static const char* hook_source = R"lua(
local db = db
if type(db) ~= "table" then return "no db" end
if rawget(db, "__net172") then return "ok" end
local acting_id, world_id_of = net172_acting_id, net172_world_id
local local_id = net1418_local_id
local object_by_id = level.object_by_id
local probe = string.find(command_line(), "-dbactor_probe", 1, true) ~= nil
local getinfo = debug and debug.getinfo
local NONE = 65535

local mt = getmetatable(db)
if mt == nil then mt = {} setmetatable(db, mt) end
local base_index, base_newindex = mt.__index, mt.__newindex

local world, world_id = rawget(db, "actor"), NONE
local players = {}
local n_ctx, n_world, sites, events = 0, 0, {}, {}
rawset(db, "actor", nil)
if world ~= nil then
    local id = world:id()
    if id ~= world_id_of() then
        players[id] = world
        world = nil
        events[#events + 1] = "db.actor was player actor #" .. id .. " at install - moved to players"
    else
        world_id = id
    end
end

mt.__index = function(t, k)
    if k == "actor" then
        local id = acting_id()
        if id ~= NONE then
            if id == world_id then
                n_ctx = n_ctx + 1
                return world
            end
            local p = players[id]
            if p == nil then
                p = object_by_id(id)
                if p ~= nil then players[id] = p end
            end
            if p ~= nil then
                n_ctx = n_ctx + 1
                return p
            end
        end
        n_world = n_world + 1
        if probe and getinfo then
            local i = getinfo(2, "Sl")
            if i then
                local key = i.short_src .. ":" .. (i.currentline or 0)
                sites[key] = (sites[key] or 0) + 1
            end
        end
        if world == nil and local_id ~= nil then
            -- net1418: симуляции нет - игрок этого процесса. Не кешируем: биндера у него нет,
            -- del_actor не придёт, и запись пережила бы объект.
            local lid = local_id()
            if lid ~= NONE then return object_by_id(lid) end
        end
        return world
    end
    if base_index == nil then return nil end
    if type(base_index) == "function" then return base_index(t, k) end
    return base_index[k]
end

mt.__newindex = function(t, k, v)
    if k == "actor" then
        world = v
        world_id = v ~= nil and v:id() or NONE
        return
    end
    if base_newindex ~= nil then return base_newindex(t, k, v) end
    rawset(t, k, v)
end

local orig_add, orig_del = rawget(db, "add_actor"), rawget(db, "del_actor")
rawset(db, "add_actor", function(obj)
    local wid = world_id_of()
    if obj ~= nil and wid ~= NONE and obj:id() ~= wid then
        players[obj:id()] = obj
        db.add_obj(obj)
        events[#events + 1] = "player actor #" .. obj:id() .. " bound, db.actor stays #" .. wid
        return
    end
    return orig_add(obj)
end)
rawset(db, "del_actor", function(obj)
    if obj ~= nil and obj:id() ~= world_id then
        players[obj:id()] = nil
        db.del_obj(obj)
        events[#events + 1] = "player actor #" .. obj:id() .. " unbound"
        return
    end
    return orig_del()
end)

net172_db_actor_report = function(seconds)
    local np = 0
    for _ in pairs(players) do np = np + 1 end
    local out = {}
    out[#out + 1] = string.format("db.actor reads/s: context=%.0f world=%.0f; world actor #%d, player actors %d",
        n_ctx / seconds, n_world / seconds, world_id, np)
    for _, e in ipairs(events) do out[#out + 1] = "  " .. e end
    if probe then
        local list = {}
        for k, v in pairs(sites) do list[#list + 1] = {k, v} end
        table.sort(list, function(a, b) return a[2] > b[2] end)
        for i = 1, math.min(25, #list) do
            out[#out + 1] = string.format("  world %8d  %s", list[i][2], list[i][1])
        end
        out[#out + 1] = string.format("  (%d world call sites total)", #list)
    end
    n_ctx, n_world, sites, events = 0, 0, {}, {}
    return table.concat(out, "\n")
end

rawset(db, "__net172", true)
return "installed" .. (probe and " (probe)" or "")
)lua";

static u32 s_next_try = 0;
static u32 s_last_report = 0;

// Выполнить кусок Lua (с одним числовым аргументом, если has_arg), вернуть
// строку-результат (или текст ошибки); false - ошибка.
static bool run(lua_State* L, pcstr chunk_name, pcstr source, xr_string& result, bool has_arg = false, double arg = 0)
{
    const int top = lua_gettop(L);
    int err = luaL_loadbuffer(L, source, xr_strlen(source), chunk_name);
    if (!err)
    {
        if (has_arg)
            lua_pushnumber(L, arg);
        err = lua_pcall(L, has_arg ? 1 : 0, 1, 0);
    }
    pcstr s = lua_tostring(L, -1);
    result = s ? s : (err ? "error" : "nil");
    lua_settop(L, top);
    return err == 0;
}

static void log_lines(pcstr prefix, const xr_string& text)
{
    size_t pos = 0;
    while (pos <= text.size())
    {
        const size_t end = text.find('\n', pos);
        const xr_string line = text.substr(pos, end == xr_string::npos ? xr_string::npos : end - pos);
        Msg("%s%s", prefix, line.c_str());
        if (end == xr_string::npos)
            break;
        pos = end + 1;
    }
}

void server_update()
{
    // net1418: без A-Life крючок тоже ставится - он отдаёт скриптам игрока этого процесса (lua_local_id).
    if (!OnServer() || !GEnv.ScriptEngine)
        return;
    lua_State* L = GEnv.ScriptEngine->lua();
    if (!L)
        return;
    const u32 now = Device.dwTimeGlobal;

    // net1427 (doc/world_layers_plan.md, шаг 2): такт слоя «мир». Погоду раньше обновлял только биндер актёра
    // (bind_stalker: weather_manager:update) - без игрока на уровне она стояла. Раз в секунду сервер зовёт
    // world_layer.update() (gamedata/scripts/world_layer.script); нет скрипта или он упал - такт выключается до
    // следующей загрузки скриптов, погоду по-прежнему ведёт биндер актёра.
    {
        static u32 s_world_next = 0;
        static lua_State* s_world_state = nullptr;
        static bool s_world_off = false;
        if (L != s_world_state)
        {
            s_world_state = L;
            s_world_off = false;
        }
        if (!s_world_off && g_pGameLevel && g_pGameLevel->bReady && now >= s_world_next)
        {
            s_world_next = now + 1000;
            xr_string res;
            const bool ok = run(L, "@net1427_world_layer",
                "local w = world_layer\n"
                "if type(w) == 'table' and type(w.update) == 'function' then w.update() return 'ok' end\n"
                "return 'missing'", res);
            if (!ok || res != "ok")
            {
                s_world_off = true;
                Msg("%s world layer: update is off (%s) - weather is driven by the actor binder only", ok ? "*" : "!",
                    res.c_str());
            }
        }
    }

    // Метка установки - в реестре этого состояния Lua: A-Life перезапускает
    // скриптовый движок (новая игра), и адрес нового состояния может совпасть.
    lua_getfield(L, LUA_REGISTRYINDEX, "net172");
    const bool installed = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    if (!installed)
    {
        if (now < s_next_try)
            return;
        s_next_try = now + 10000;
        lua_pushcfunction(L, lua_acting_id);
        lua_setglobal(L, "net172_acting_id");
        lua_pushcfunction(L, lua_world_id);
        lua_setglobal(L, "net172_world_id");
        lua_pushcfunction(L, lua_local_id);
        lua_setglobal(L, "net1418_local_id");
        xr_string res;
        if (!run(L, "@net172_db_actor", hook_source, res))
        {
            Msg("! net172 db.actor context hook failed, retry in 10 s: %s", res.c_str());
            return;
        }
        DiagMsg("~ net172 db.actor context hook: %s (world actor #%d)", res.c_str(), int(world_actor_id()));
        if (res != "installed" && res != "installed (probe)" && res != "ok")
            return; // нет таблицы db - повторим позже
        lua_pushboolean(L, 1);
        lua_setfield(L, LUA_REGISTRYINDEX, "net172");
        s_last_report = now;
        return;
    }
    if (now - s_last_report < 60000)
        return;
    const float seconds = float(now - s_last_report) / 1000.f;
    s_last_report = now;
    xr_string res;
    if (run(L, "@net172_report", "return net172_db_actor_report(...)", res, true, seconds))
        log_lines("~ net172 ", res);
    else
        Msg("! net172 report failed: %s", res.c_str());
    DiagMsg("~ net172 player actor binder updates/s: %.1f", g_player_binder_updates / seconds);
    g_player_binder_updates = 0;
}
} // namespace player_db_actor
