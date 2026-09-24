////////////////////////////////////////////////////////////////////////////
//	Module 		: level_script.cpp
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Level script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "Level.h"
#include "xrGame.h"
#include "Actor.h"
#include "player_context.h" // net158
#include "script_game_object.h"
#include "script_game_object_impl.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrServer.h"
#include "client_spawn_manager.h"
#include "xrEngine/IGame_Persistent.h"
#include "game_cl_base.h"
#include "UIGameCustom.h"
#include "ui/UIDialogWnd.h"
#include "date_time.h"
#include "ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrPhysics/PHCommander.h"
#include "xrPhysics/PHScriptCall.h"
#include "xrScriptEngine/script_engine.hpp"
#include "game_cl_single.h"
#include "game_sv_single.h"
#include "map_manager.h"
#include "map_spot.h"
#include "map_location.h"
#include "alife_simulator.h"
#include "alife_time_manager.h"
#include "ui/UIGameTutorial.h"
#include "ui/UIInventoryUtilities.h"
#include "alife_object_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "HUDManager.h"
#include "raypick.h"
#include "ui/UIMainIngameWnd.h"
#include "UIZoneMap.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrNetServer/NET_Messages.h"
#include "xrServer.h" // net169
#include "player_present.h" // net169
#include "xrEngine/CameraBase.h" // net169: cam_Active()->Set

LPCSTR command_line() { return Core.Params; }
bool IsDynamicMusic() { return !!psActorFlags.test(AF_DYNAMIC_MUSIC); }
bool IsImportantSave() { return !!psActorFlags.test(AF_IMPORTANT_SAVE); }
#ifdef DEBUG
void check_object(CScriptGameObject* object)
{
    try
    {
        Msg("check_object %s", object->Name());
    }
    catch (...)
    {
        object = object;
    }
}

CScriptGameObject* tpfGetActor()
{
    static bool first_time = true;
    if (first_time)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Do not use level.actor function!");
    first_time = false;

    CActor* l_tpActor = smart_cast<CActor*>(Level().CurrentEntity());
    if (l_tpActor)
        return (smart_cast<CGameObject*>(l_tpActor)->lua_game_object());
    else
        return (0);
}

CScriptGameObject* get_object_by_name(LPCSTR caObjectName)
{
    static bool first_time = true;
    if (first_time)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Do not use level.object function!");
    first_time = false;

    CGameObject* l_tpGameObject = smart_cast<CGameObject*>(Level().Objects.FindObjectByName(caObjectName));
    if (l_tpGameObject)
        return (l_tpGameObject->lua_game_object());
    else
        return (0);
}
#endif

// net158 (шаг 17.1): игроки для скриптов. Игрок - это тело-актёр в уровне:
// A-Life-актёр первого клиента и актёры остальных (у бесголового сервера
// без клиентов #0 - тоже актёр, призрак на точке старта). Порядок - по
// списку объектов, стабилен между вызовами одного кадра.
//
// net173: список id - один проход по объектам на кадр (xr_meet спрашивает
// игроков у каждого НПС со схемой встречи); указатели - через net_Find при
// каждом вызове, чтобы актёр, удалённый посреди кадра, не остался висеть.
static void collect_player_actors(xr_vector<CActor*>& out)
{
    static xr_vector<u16> s_ids;
    static u32 s_frame = u32(-1);
    if (s_frame != Device.dwFrame)
    {
        s_frame = Device.dwFrame;
        s_ids.clear();
        for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
            if (CActor* actor = smart_cast<CActor*>(Level().Objects.o_get_by_iterator(i)))
                s_ids.push_back(actor->ID());
    }
    out.clear();
    for (const u16 id : s_ids)
        if (CActor* actor = smart_cast<CActor*>(Level().Objects.net_Find(id)))
            out.push_back(actor);
}

static u32 player_count()
{
    xr_vector<CActor*> actors;
    collect_player_actors(actors);
    return u32(actors.size());
}

static CScriptGameObject* player_actor(u32 index)
{
    xr_vector<CActor*> actors;
    collect_player_actors(actors);
    return index < actors.size() ? actors[index]->lua_game_object() : nullptr;
}

// Актёр, от имени которого идёт вызов (намерение игрока); nil - код мира.
static CScriptGameObject* acting_actor()
{
    CActor* actor = player_context::acting();
    return actor ? actor->lua_game_object() : nullptr;
}

CScriptGameObject* get_object_by_id(u16 id)
{
    CGameObject* pGameObject = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
    if (!pGameObject)
        return NULL;

    return pGameObject->lua_game_object();
}

LPCSTR get_weather() { return g_pGamePersistent->Environment().GetWeather().c_str(); }
void set_weather(pcstr const weather_name, const bool forced)
{
    if (!Device.editor_mode())
        g_pGamePersistent->Environment().SetWeather(weather_name, forced);
}

bool set_weather_fx(pcstr const weather_name)
{
    if (!Device.editor_mode())
        return g_pGamePersistent->Environment().SetWeatherFX(weather_name);

    return false;
}

bool start_weather_fx_from_time(pcstr const weather_name, const float time)
{
    if (!Device.editor_mode())
        return g_pGamePersistent->Environment().StartWeatherFXFromTime(weather_name, time);

    return false;
}

bool is_wfx_playing() { return (g_pGamePersistent->Environment().IsWFXPlaying()); }
float get_wfx_time() { return (g_pGamePersistent->Environment().wfx_time); }
void stop_weather_fx() { g_pGamePersistent->Environment().StopWFX(); }
void set_time_factor(const float time_factor)
{
    if (!OnServer() || Device.editor_mode())
        return;

    Level().Server->GetGameState()->SetGameTimeFactor(time_factor);
}

float get_time_factor() { return (Level().GetGameTimeFactor()); }
void set_game_difficulty(ESingleGameDifficulty dif)
{
    g_SingleGameDifficulty = dif;
    game_cl_Single* game = smart_cast<game_cl_Single*>(Level().game);
    VERIFY(game);
    game->OnDifficultyChanged();
}
ESingleGameDifficulty get_game_difficulty() { return g_SingleGameDifficulty; }
u32 get_time_days()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    split_time((g_pGameLevel && Level().game) ? Level().GetGameTime() : ai().alife().time_manager().game_time(), year,
        month, day, hours, mins, secs, milisecs);
    return day;
}

u32 get_time_hours()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    split_time((g_pGameLevel && Level().game) ? Level().GetGameTime() : ai().alife().time_manager().game_time(), year,
        month, day, hours, mins, secs, milisecs);
    return hours;
}

u32 get_time_minutes()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    split_time((g_pGameLevel && Level().game) ? Level().GetGameTime() : ai().alife().time_manager().game_time(), year,
        month, day, hours, mins, secs, milisecs);
    return mins;
}

void change_game_time(u32 days, u32 hours, u32 mins)
{
    game_sv_Single* tpGame = smart_cast<game_sv_Single*>(Level().Server->GetGameState());
    if (tpGame && ai().get_alife())
    {
        u32 value = days * 86400 + hours * 3600 + mins * 60;
        float fValue = static_cast<float>(value);
        value *= 1000; // msec
        g_pGamePersistent->Environment().ChangeGameTime(fValue);
        tpGame->alife().time_manager().change_game_time(value);
    }
}

float high_cover_in_direction(u32 level_vertex_id, const Fvector& direction)
{
    float y, p;
    direction.getHP(y, p);
    return (ai().level_graph().high_cover_in_direction(y, level_vertex_id));
}

float low_cover_in_direction(u32 level_vertex_id, const Fvector& direction)
{
    float y, p;
    direction.getHP(y, p);
    return (ai().level_graph().low_cover_in_direction(y, level_vertex_id));
}

float rain_factor() { return (g_pGamePersistent->Environment().CurrentEnv.rain_density); }
u32 vertex_in_direction(u32 level_vertex_id, Fvector direction, float max_distance)
{
    direction.normalize_safe();
    direction.mul(max_distance);
    Fvector start_position = ai().level_graph().vertex_position(level_vertex_id);
    Fvector finish_position = Fvector(start_position).add(direction);
    u32 result = u32(-1);
    ai().level_graph().farthest_vertex_in_direction(level_vertex_id, start_position, finish_position, result, 0);
    return (ai().level_graph().valid_vertex_id(result) ? result : level_vertex_id);
}

Fvector vertex_position(u32 level_vertex_id) { return (ai().level_graph().vertex_position(level_vertex_id)); }
void map_add_object_spot(u16 id, LPCSTR spot_type, LPCSTR text)
{
    CMapLocation* ml = Level().MapManager().AddMapLocation(spot_type, id);
    if (xr_strlen(text))
    {
        ml->SetHint(text);
    }
}

void map_add_object_spot_ser(u16 id, LPCSTR spot_type, LPCSTR text)
{
    CMapLocation* ml = Level().MapManager().AddMapLocation(spot_type, id);
    if (xr_strlen(text))
        ml->SetHint(text);

    ml->SetSerializable(true);
}

void map_change_spot_hint(u16 id, LPCSTR spot_type, LPCSTR text)
{
    CMapLocation* ml = Level().MapManager().GetMapLocation(spot_type, id);
    if (!ml)
        return;
    ml->SetHint(text);
}

void map_remove_object_spot(u16 id, LPCSTR spot_type) { Level().MapManager().RemoveMapLocation(spot_type, id); }
u16 map_has_object_spot(u16 id, LPCSTR spot_type) { return Level().MapManager().HasMapLocation(spot_type, id); }
bool patrol_path_exists(LPCSTR patrol_path) { return (!!ai().patrol_paths().path(patrol_path, true)); }
void prefetch_sound(LPCSTR name) { Level().PrefetchSound(name); }
void prefetch_sound_collection(LPCSTR sound_prefix, LPCSTR player_prefix, u32 max_count, u32 type) { Level().PrefetchSoundCollection(sound_prefix, player_prefix, max_count, type); }
// Deprecated: stalker voices are warmed per stalker on a worker thread now
// (CAI_Stalker::shedule_Update), for every section and voice prefix, so no
// script-side warming is needed. Kept so existing gamedata keeps working:
// it reports "warming finished" immediately.
bool warm_stalker_sounds_step(u32 /*budget_ms*/) { return true; }
CClientSpawnManager& get_client_spawn_manager() { return (Level().client_spawn_manager()); }

void start_stop_menu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    if (pDialog->IsShown())
        pDialog->HideDialog();
    else
        pDialog->ShowDialog(bDoHideIndicators);
}

void add_dialog_to_render(CUIDialogWnd* pDialog) { CurrentGameUI()->AddDialogToRender(pDialog); }
void remove_dialog_to_render(CUIDialogWnd* pDialog) { CurrentGameUI()->RemoveDialogToRender(pDialog); }

CUIDialogWnd* main_input_receiver()
{
    return HUD().GetGameUI()->TopInputReceiver();
}

// net169 (шаг 17.3): пересылка «вида игрока» владельцу актёра - см.
// player_present.h. Операции - по порядку функций ниже.
namespace player_present
{
enum EOp : u8
{
    opHideIndicators = 1,
    opHideIndicatorsSafe,
    opShowIndicators,
    opShowWeapon,
    opDisableInput,
    opEnableInput,
    opSetSndVolume,
    opAddCamEffector,
    opAddCamEffector2,
    opRemoveCamEffector,
    opAddPPEffector,
    opSetPPEffectorFactor,
    opSetPPEffectorFactor2,
    opRemovePPEffector,
    opAddComplexEffector,
    opRemoveComplexEffector,
    opSetActorPosition,
    opSetActorDirection,
};

static xrClientData* remote_owner(CActor* actor)
{
    if (!actor || !OnServer() || !Level().Server)
        return nullptr;
    CSE_Abstract* e = Level().Server->ID_to_entity(actor->ID());
    if (!e || !e->owner || e->owner == Level().Server->GetServerClient())
        return nullptr;
    return e->owner;
}

// Готовит пакет, если есть кому слать; target == nullptr - актёр контекста
// игрока, без контекста - A-Life-актёр.
static bool begin(NET_Packet& P, u8 op, CActor*& target)
{
    if (!OnServer())
        return false;
    if (!target)
        target = player_context::acting();
    if (!target)
        target = Actor();
    if (!remote_owner(target))
        return false;
    CGameObject::u_EventGen(P, GE_PLAYER_PRESENT, target->ID());
    P.w_u8(op);
    return true;
}

static void send(NET_Packet& P, CActor* target)
{
    if (xrClientData* cl = remote_owner(target))
        Level().Server->SendTo(cl->ID, P, net_flags(TRUE, TRUE));
}

static void forward0(u8 op)
{
    NET_Packet P;
    CActor* t = nullptr;
    if (begin(P, op, t))
        send(P, t);
}
} // namespace player_present

void hide_indicators()
{
    player_present::forward0(player_present::opHideIndicators);
    if (CurrentGameUI())
    {
        CurrentGameUI()->HideShownDialogs();
        CurrentGameUI()->ShowGameIndicators(false);
        CurrentGameUI()->ShowCrosshair(false);
    }
    psActorFlags.set(AF_GODMODE_RT, TRUE);
}

void hide_indicators_safe()
{
    player_present::forward0(player_present::opHideIndicatorsSafe);
    if (CurrentGameUI())
    {
        CurrentGameUI()->ShowGameIndicators(false);
        CurrentGameUI()->ShowCrosshair(false);

        CurrentGameUI()->OnExternalHideIndicators();
    }
    psActorFlags.set(AF_GODMODE_RT, TRUE);
}

void show_indicators()
{
    player_present::forward0(player_present::opShowIndicators);
    if (CurrentGameUI())
    {
        CurrentGameUI()->ShowGameIndicators(true);
        CurrentGameUI()->ShowCrosshair(true);
    }
    psActorFlags.set(AF_GODMODE_RT, FALSE);
}

void show_weapon(bool b)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opShowWeapon, t))
        {
            P.w_u8(b ? 1 : 0);
            player_present::send(P, t);
        }
    }
    if (psActorFlags.test(AF_GODMODE) && Actor())
        return;

    psHUD_Flags.set(HUD_WEAPON_RT2, b);
}
bool is_level_present() { return (!!g_pGameLevel); }
void add_call(const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    luabind::functor<bool> _condition = condition;
    luabind::functor<void> _action = action;
    CPHScriptCondition* c = xr_new<CPHScriptCondition>(_condition);
    CPHScriptAction* a = xr_new<CPHScriptAction>(_action);
    Level().ph_commander_scripts().add_call(c, a);
}

void remove_call(const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    CPHScriptCondition c(condition);
    CPHScriptAction a(action);
    Level().ph_commander_scripts().remove_call(&c, &a);
}

void add_call(const luabind::object& lua_object, LPCSTR condition, LPCSTR action)
{
    luabind::functor<bool> _condition = luabind::object_cast<luabind::functor<bool>>(lua_object[condition]);
    luabind::functor<void> _action = luabind::object_cast<luabind::functor<void>>(lua_object[action]);
    CPHScriptObjectConditionN* c = xr_new<CPHScriptObjectConditionN>(lua_object, _condition);
    CPHScriptObjectActionN* a = xr_new<CPHScriptObjectActionN>(lua_object, _action);
    Level().ph_commander_scripts().add_call_unique(c, c, a, a);
}

void remove_call(const luabind::object& lua_object, LPCSTR condition, LPCSTR action)
{
    CPHScriptObjectCondition c(lua_object, condition);
    CPHScriptObjectAction a(lua_object, action);
    Level().ph_commander_scripts().remove_call(&c, &a);
}

void add_call(
    const luabind::object& lua_object, const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    CPHScriptObjectConditionN* c = xr_new<CPHScriptObjectConditionN>(lua_object, condition);
    CPHScriptObjectActionN* a = xr_new<CPHScriptObjectActionN>(lua_object, action);
    Level().ph_commander_scripts().add_call(c, a);
}

void remove_call(
    const luabind::object& lua_object, const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    CPHScriptObjectConditionN c(lua_object, condition);
    CPHScriptObjectActionN a(lua_object, action);
    Level().ph_commander_scripts().remove_call(&c, &a);
}

void remove_calls_for_object(const luabind::object& lua_object)
{
    CPHSriptReqObjComparer c(lua_object);
    Level().ph_commander_scripts().remove_calls(&c);
}

CEnvironment* environment() { return (g_pGamePersistent->pEnvironment); }
CEnvDescriptor* current_environment(CEnvironment* self) { return &self->CurrentEnv; }
extern bool g_bDisableAllInput;
void disable_input()
{
    player_present::forward0(player_present::opDisableInput);
    if (psActorFlags.test(AF_GODMODE) && Actor())
        return;

    g_bDisableAllInput = true;
#ifdef DEBUG
    Msg("input disabled");
#endif // #ifdef DEBUG
}
void enable_input()
{
    player_present::forward0(player_present::opEnableInput);
    g_bDisableAllInput = false;
#ifdef DEBUG
    Msg("input enabled");
#endif // #ifdef DEBUG
}

void spawn_phantom(const Fvector& position) { Level().spawn_item("m_phantom", position, u32(-1), u16(-1), false); }
Fbox get_bounding_volume() { return Level().ObjectSpace.GetBoundingVolume(); }
void iterate_sounds(LPCSTR prefix, u32 max_count, const CScriptCallbackEx<void>& callback)
{
    for (int j = 0, N = _GetItemCount(prefix); j < N; ++j)
    {
        string_path fn, s;
        pstr S = (pstr)&s;
        _GetItem(prefix, j, s);
        if (FS.exist(fn, "$game_sounds$", S, ".ogg"))
            callback(prefix);

        for (u32 i = 0; i < max_count; ++i)
        {
            string_path name;
            xr_sprintf(name, "%s%d", S, i);
            if (FS.exist(fn, "$game_sounds$", name, ".ogg"))
                callback(name);
        }
    }
}

void iterate_sounds1(LPCSTR prefix, u32 max_count, luabind::functor<void> functor)
{
    CScriptCallbackEx<void> temp;
    temp.set(functor);
    iterate_sounds(prefix, max_count, temp);
}

void iterate_sounds2(LPCSTR prefix, u32 max_count, luabind::object object, luabind::functor<void> functor)
{
    CScriptCallbackEx<void> temp;
    temp.set(functor, object);
    iterate_sounds(prefix, max_count, temp);
}

#include "ActorEffector.h"
float add_cam_effector(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func)
{
    // net169: у клиента - без обратного вызова (сцена ждёт его на сервере).
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opAddCamEffector, t))
        {
            P.w_stringZ(fn);
            P.w_s32(id);
            P.w_u8(cyclic ? 1 : 0);
            player_present::send(P, t);
        }
    }
    CAnimatorCamEffectorScriptCB* e = xr_new<CAnimatorCamEffectorScriptCB>(cb_func);
    e->SetType((ECamEffectorType)id);
    e->SetCyclic(cyclic);
    e->Start(fn);
    Actor()->Cameras().AddCamEffector(e);
    return e->GetAnimatorLength();
}

float add_cam_effector2(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func, float cam_fov)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opAddCamEffector2, t))
        {
            P.w_stringZ(fn);
            P.w_s32(id);
            P.w_u8(cyclic ? 1 : 0);
            P.w_float(cam_fov);
            player_present::send(P, t);
        }
    }
    CAnimatorCamEffectorScriptCB* e = xr_new<CAnimatorCamEffectorScriptCB>(cb_func);
    e->m_bAbsolutePositioning = true;
    e->m_fov = cam_fov;
    e->SetType((ECamEffectorType)id);
    e->SetCyclic(cyclic);
    e->Start(fn);
    Actor()->Cameras().AddCamEffector(e);
    return e->GetAnimatorLength();
}

void remove_cam_effector(int id)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opRemoveCamEffector, t))
        {
            P.w_s32(id);
            player_present::send(P, t);
        }
    }
    Actor()->Cameras().RemoveCamEffector((ECamEffectorType)id);
}
float get_snd_volume() { return psSoundVFactor; }
void set_snd_volume(float v)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opSetSndVolume, t))
        {
            P.w_float(v);
            player_present::send(P, t);
        }
    }
    psSoundVFactor = v;
    clamp(psSoundVFactor, 0.0f, 1.0f);
}
#include "actor_statistic_mgr.h"
void add_actor_points(LPCSTR sect, LPCSTR detail_key, int cnt, int pts)
{
    return Actor()->StatisticMgr().AddPoints(sect, detail_key, cnt, pts);
}

void add_actor_points_str(LPCSTR sect, LPCSTR detail_key, LPCSTR str_value)
{
    return Actor()->StatisticMgr().AddPoints(sect, detail_key, str_value);
}

int get_actor_points(LPCSTR sect) { return Actor()->StatisticMgr().GetSectionPoints(sect); }
#include "ActorEffector.h"
void add_complex_effector(LPCSTR section, int id)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opAddComplexEffector, t))
        {
            P.w_stringZ(section);
            P.w_s32(id);
            player_present::send(P, t);
        }
    }
    AddEffector(Actor(), id, section);
}
void remove_complex_effector(int id)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opRemoveComplexEffector, t))
        {
            P.w_s32(id);
            player_present::send(P, t);
        }
    }
    RemoveEffector(Actor(), id);
}
#include "PostprocessAnimator.h"
void add_pp_effector(LPCSTR fn, int id, bool cyclic)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opAddPPEffector, t))
        {
            P.w_stringZ(fn);
            P.w_s32(id);
            P.w_u8(cyclic ? 1 : 0);
            player_present::send(P, t);
        }
    }
    CPostprocessAnimator* pp = xr_new<CPostprocessAnimator>(id, cyclic);
    pp->Load(fn);
    Actor()->Cameras().AddPPEffector(pp);
}

void remove_pp_effector(int id)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opRemovePPEffector, t))
        {
            P.w_s32(id);
            player_present::send(P, t);
        }
    }
    CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(Actor()->Cameras().GetPPEffector((EEffectorPPType)id));

    if (pp)
        pp->Stop(1.0f);
}

void set_pp_effector_factor(int id, float f, float f_sp)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opSetPPEffectorFactor, t))
        {
            P.w_s32(id);
            P.w_float(f);
            P.w_float(f_sp);
            player_present::send(P, t);
        }
    }
    CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(Actor()->Cameras().GetPPEffector((EEffectorPPType)id));

    if (pp)
        pp->SetDesiredFactor(f, f_sp);
}

void set_pp_effector_factor2(int id, float f)
{
    {
        NET_Packet P;
        CActor* t = nullptr;
        if (player_present::begin(P, player_present::opSetPPEffectorFactor2, t))
        {
            P.w_s32(id);
            P.w_float(f);
            player_present::send(P, t);
        }
    }
    CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(Actor()->Cameras().GetPPEffector((EEffectorPPType)id));

    if (pp)
        pp->SetCurrentFactor(f);
}

// net169: актёр и клиентская сторона «вида игрока» - см. player_present.h.
namespace player_present
{
void set_actor_position(CActor& actor, const Fvector& pos)
{
    NET_Packet P;
    CActor* t = &actor;
    if (begin(P, opSetActorPosition, t))
    {
        P.w_vec3(pos);
        send(P, t);
    }
}

void set_actor_direction(CActor& actor, float dir)
{
    NET_Packet P;
    CActor* t = &actor;
    if (begin(P, opSetActorDirection, t))
    {
        P.w_float(dir);
        send(P, t);
    }
}

void client_apply(CActor& actor, NET_Packet& P)
{
    const u8 op = P.r_u8();
    shared_str name;
    switch (op)
    {
    case opHideIndicators: hide_indicators(); break;
    case opHideIndicatorsSafe: hide_indicators_safe(); break;
    case opShowIndicators: show_indicators(); break;
    case opShowWeapon: show_weapon(P.r_u8() != 0); break;
    case opDisableInput: disable_input(); break;
    case opEnableInput: enable_input(); break;
    case opSetSndVolume: set_snd_volume(P.r_float()); break;
    case opAddCamEffector:
    {
        P.r_stringZ(name);
        const int id = P.r_s32();
        const bool cyclic = P.r_u8() != 0;
        add_cam_effector(name.c_str(), id, cyclic, "");
        break;
    }
    case opAddCamEffector2:
    {
        P.r_stringZ(name);
        const int id = P.r_s32();
        const bool cyclic = P.r_u8() != 0;
        const float fov = P.r_float();
        add_cam_effector2(name.c_str(), id, cyclic, "", fov);
        break;
    }
    case opRemoveCamEffector: remove_cam_effector(P.r_s32()); break;
    case opAddPPEffector:
    {
        P.r_stringZ(name);
        const int id = P.r_s32();
        const bool cyclic = P.r_u8() != 0;
        add_pp_effector(name.c_str(), id, cyclic);
        break;
    }
    case opSetPPEffectorFactor:
    {
        const int id = P.r_s32();
        const float f = P.r_float();
        const float sp = P.r_float();
        set_pp_effector_factor(id, f, sp);
        break;
    }
    case opSetPPEffectorFactor2:
    {
        const int id = P.r_s32();
        set_pp_effector_factor2(id, P.r_float());
        break;
    }
    case opRemovePPEffector: remove_pp_effector(P.r_s32()); break;
    case opAddComplexEffector:
    {
        P.r_stringZ(name);
        add_complex_effector(name.c_str(), P.r_s32());
        break;
    }
    case opRemoveComplexEffector: remove_complex_effector(P.r_s32()); break;
    case opSetActorPosition:
    {
        Fvector pos;
        P.r_vec3(pos);
        Fmatrix F = actor.XFORM();
        F.c = pos;
        actor.ForceTransform(F);
        break;
    }
    case opSetActorDirection: actor.cam_Active()->Set(P.r_float(), 0, 0); break;
    default: Msg("! net169 present: unknown op %u", u32(op)); return;
    }
    Msg("~ net169 present <- op %u", u32(op));
}
} // namespace player_present

#include "relation_registry.h"

int g_community_goodwill(LPCSTR _community, int _entity_id)
{
    CHARACTER_COMMUNITY c;
    c.set(_community);

    return RELATION_REGISTRY().GetCommunityGoodwill(c.index(), u16(_entity_id));
}

void g_set_community_goodwill(LPCSTR _community, int _entity_id, int val)
{
    CHARACTER_COMMUNITY c;
    c.set(_community);
    RELATION_REGISTRY().SetCommunityGoodwill(c.index(), u16(_entity_id), val);
}

void g_change_community_goodwill(LPCSTR _community, int _entity_id, int val)
{
    CHARACTER_COMMUNITY c;
    c.set(_community);
    RELATION_REGISTRY().ChangeCommunityGoodwill(c.index(), u16(_entity_id), val);
}

int g_get_community_relation(LPCSTR comm_from, LPCSTR comm_to)
{
    CHARACTER_COMMUNITY community_from;
    community_from.set(comm_from);
    CHARACTER_COMMUNITY community_to;
    community_to.set(comm_to);

    return RELATION_REGISTRY().GetCommunityRelation(community_from.index(), community_to.index());
}

void g_set_community_relation(LPCSTR comm_from, LPCSTR comm_to, int value)
{
    CHARACTER_COMMUNITY community_from;
    community_from.set(comm_from);
    CHARACTER_COMMUNITY community_to;
    community_to.set(comm_to);

    RELATION_REGISTRY().SetCommunityRelation(community_from.index(), community_to.index(), value);
}

int g_get_general_goodwill_between(u16 from, u16 to)
{
    CHARACTER_GOODWILL presonal_goodwill = RELATION_REGISTRY().GetGoodwill(from, to);
    VERIFY(presonal_goodwill != NO_GOODWILL);

    CSE_ALifeTraderAbstract* from_obj = smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(from));
    CSE_ALifeTraderAbstract* to_obj = smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(to));

    if (!from_obj || !to_obj)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "RELATION_REGISTRY::get_general_goodwill_between  : cannot convert obj to CSE_ALifeTraderAbstract!");
        return (0);
    }
    CHARACTER_GOODWILL community_to_obj_goodwill = RELATION_REGISTRY().GetCommunityGoodwill(from_obj->Community(), to);
    CHARACTER_GOODWILL community_to_community_goodwill =
        RELATION_REGISTRY().GetCommunityRelation(from_obj->Community(), to_obj->Community());

    return presonal_goodwill + community_to_obj_goodwill + community_to_community_goodwill;
}

u32 render_get_dx_level() { return GEnv.Render->get_dx_level(); }
CUISequencer* g_tutorial = NULL;
CUISequencer* g_tutorial2 = NULL;

void start_tutorial(LPCSTR name)
{
    // Skip any game tutorial on load screen
    if (load_screen_renderer.IsActive())
        return;

    if (g_tutorial)
    {
        VERIFY(!g_tutorial2);
        g_tutorial2 = g_tutorial;
    };

    g_tutorial = xr_new<CUISequencer>();
    g_tutorial->Start(name);
    if (g_tutorial2)
        g_tutorial->m_pStoredInputReceiver = g_tutorial2->m_pStoredInputReceiver;
}

void stop_tutorial()
{
    if (g_tutorial)
        g_tutorial->Stop();
}

LPCSTR translate_string(LPCSTR str) { return StringTable().translate(str).c_str(); }
bool has_active_tutotial() { return (g_tutorial != NULL); }

// Alundaio: namespace level exports extension
// ability to update level netpacket
void g_send(NET_Packet& P, bool bReliable = false, bool bSequential = true, bool bHighPriority = false, bool bSendImmediately = false)
{
    Level().Send(P, net_flags(bReliable, bSequential, bHighPriority, bSendImmediately));
}

//can spawn entities like bolts, phantoms, ammo, etc. which normally crash when using alife():create()
void spawn_section(pcstr sSection, Fvector3 vPosition, u32 LevelVertexID, u16 ParentID, bool bReturnItem = false)
{
    Level().spawn_item(sSection, vPosition, LevelVertexID, ParentID, bReturnItem);
}

//ability to get the target game_object at crosshair
CScriptGameObject* g_get_target_obj()
{
    collide::rq_result& RQ = HUD().GetCurrentRayQuery();
    if (RQ.O)
    {
        CGameObject* game_object = smart_cast<CGameObject*>(RQ.O);
        if (game_object)
            return game_object->lua_game_object();
    }
    return nullptr;
}

float g_get_target_dist()
{
    collide::rq_result& RQ = HUD().GetCurrentRayQuery();
    return RQ.range;
}

u32 g_get_target_element()
{
	collide::rq_result& RQ = HUD().GetCurrentRayQuery();
	if (RQ.element)
		return RQ.element;

	return 0;
}

u8 get_active_cam()
{
    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (actor)
        return (u8)actor->active_cam();

    return 255;
}

void set_active_cam(u8 mode)
{
    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (actor && mode <= eacMaxCam)
        actor->cam_Set((EActorCameras)mode);
}
//-Alundaio

void iterate_online_objects(luabind::functor<bool> functor)
{
    for (u16 i = 0; i < 0xffff; ++i)
    {
        CGameObject* pGameObject = smart_cast<CGameObject*>(Level().Objects.net_Find(i));
        if (pGameObject && functor(pGameObject->lua_game_object()))
            return;
    }
}

// KD: raypick
bool ray_pick(const Fvector& start, const Fvector& dir, float range,
              collide::rq_target tgt, script_rq_result& script_R,
              CScriptGameObject* ignore_object)
{
    collide::rq_result R;
    IGameObject* ignore = nullptr;
    if (ignore_object)
        ignore = smart_cast<IGameObject*>(&(ignore_object->object()));
    if (Level().ObjectSpace.RayPick(start, dir, range, tgt, R, ignore))
    {
        script_R.set(R);
        return true;
    }
    return false;
}

// Graff46
void jump_to_level(const Fvector& m_position, u32 m_level_vertex_id, GameGraph::_GRAPH_ID m_game_vertex_id, const Fvector& m_angles)
{
    NET_Packet p;
    p.w_begin(M_CHANGE_LEVEL);
    p.w(&m_game_vertex_id, sizeof(m_game_vertex_id));
    p.w(&m_level_vertex_id, sizeof(m_level_vertex_id));
    p.w_vec3(m_position);
    p.w_vec3(m_angles);
    Level().Send(p, net_flags(TRUE));
}

// XXX nitrocaster: one can export enum like class, without defining dummy type
template<typename T>
struct EnumCallbackType {};

void CLevel::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace luabind::policy;

    class_<CEnvDescriptor>("CEnvDescriptor")
        .def_readonly("fog_density", &CEnvDescriptor::fog_density)
        .def_readonly("far_plane", &CEnvDescriptor::far_plane),

    class_<CEnvironment>("CEnvironment")
        .def("current", current_environment);

    module(luaState)
    [
        class_<CRayPick>("ray_pick")
            .def(constructor<>())
            .def(constructor<Fvector&, Fvector&, float, collide::rq_target, CScriptGameObject*>())
            .def("set_position", &CRayPick::set_position)
            .def("set_direction", &CRayPick::set_direction)
            .def("set_range", &CRayPick::set_range)
            .def("set_flags", &CRayPick::set_flags)
            .def("set_ignore_object", &CRayPick::set_ignore_object)
            .def("query", &CRayPick::query)
            .def("get_result", &CRayPick::get_result)
            .def("get_object", &CRayPick::get_object)
            .def("get_distance", &CRayPick::get_distance)
            .def("get_element", &CRayPick::get_element),
        class_<script_rq_result>("rq_result")
            .def_readonly("object", &script_rq_result::O)
            .def_readonly("range", &script_rq_result::range)
            .def_readonly("element", &script_rq_result::element)
            .def(constructor<>()),
        class_<EnumCallbackType<collide::rq_target>>("rq_target")
            .enum_("targets")
            [
                value("rqtNone", int(collide::rqtNone)),
                value("rqtObject", int(collide::rqtObject)),
                value("rqtStatic", int(collide::rqtStatic)),
                value("rqtShape", int(collide::rqtShape)),
                value("rqtObstacle", int(collide::rqtObstacle)),
                value("rqtBoth", int(collide::rqtBoth)),
                value("rqtDyn", int(collide::rqtDyn))
            ],
        class_<ESingleGameDifficulty>("game_difficulty")
            .enum_("game_difficulty")
            [
                value("novice",  int(egdNovice)),
                value("stalker", int(egdStalker)),
                value("veteran", int(egdVeteran)),
                value("master",  int(egdMaster))
            ]
    ];

    module(luaState, "level")
    [
        // X-Ray Extensions:
        def("get_target_obj", &g_get_target_obj),
        // net158 (шаг 17.1): игроки и контекст игрока
        def("player_count", &player_count),
        def("player_actor", &player_actor),
        def("acting_actor", &acting_actor),
        def("get_target_dist", &g_get_target_dist),
        def("get_target_element", &g_get_target_element), // Can get bone cursor is targeting
        def("get_actor_body_state", +[]() -> u32
        {
            if (!g_actor)
                return 0;
            return g_actor->GetBodyState();
        }),
        def("get_actor_body_state_wishful", +[]() -> u32
        {
            if (!g_actor)
                return 0;
            return g_actor->GetWishfulBodyState();
        }),
        def("get_fov", +[]
        {
            return g_fov;
        }),
        def("set_fov", +[](float fov)
        {
            g_fov = fov;
        }),
        def("show_minimap", +[]
        {
            CurrentGameUI()->UIMainIngameWnd->ShowZoneMap(true);
        }),
        def("hide_minimap", +[]
        {
            CurrentGameUI()->UIMainIngameWnd->ShowZoneMap(false);
        }),
        def("minimap_shown", +[]
        {
            return CurrentGameUI()->UIMainIngameWnd->IsZoneMapShown();
        }),

        //Alundaio: Extend level namespace exports
        def("send", &g_send) , //allow the ability to send netpacket to level
        def("spawn_item", &spawn_section),
        def("get_active_cam", &get_active_cam),
        def("set_active_cam", &set_active_cam),
        def("get_start_time", +[]() -> xrTime { return xrTime(Level().GetStartGameTime()); }),
        def("valid_vertex", +[](u32 level_vertex_id)
        {
            return ai().level_graph().valid_vertex_id(level_vertex_id);
        }),
        //Alundaio: END

        def("iterate_online_objects", &iterate_online_objects),
        // obsolete\deprecated
        def("object_by_id", get_object_by_id),
#ifdef DEBUG
        def("debug_object", get_object_by_name),
        def("debug_actor", tpfGetActor),
        def("check_object", check_object),
#endif

        def("get_weather", get_weather),
        def("set_weather", set_weather),
        def("set_weather_fx", set_weather_fx),
        def("start_weather_fx_from_time", start_weather_fx_from_time),
        def("is_wfx_playing", is_wfx_playing),
        def("get_wfx_time", get_wfx_time),
        def("stop_weather_fx", stop_weather_fx),

        def("environment", environment),

        def("set_time_factor", set_time_factor),
        def("get_time_factor", get_time_factor),

        def("set_game_difficulty", set_game_difficulty),
        def("get_game_difficulty", get_game_difficulty),

        def("get_time_days", get_time_days),
        def("get_time_hours", get_time_hours),
        def("get_time_minutes", get_time_minutes),
        def("change_game_time", change_game_time),

        def("high_cover_in_direction", high_cover_in_direction),
        def("low_cover_in_direction", low_cover_in_direction),
        def("vertex_in_direction", vertex_in_direction),
        def("rain_factor", rain_factor),
        def("patrol_path_exists", patrol_path_exists),
        def("vertex_position", vertex_position),
        def("name", +[]() { return Level().name().c_str(); }),
        def("prefetch_sound", prefetch_sound),
        def("prefetch_sound_collection", prefetch_sound_collection),
        def("warm_stalker_sounds_step", warm_stalker_sounds_step),

        def("client_spawn_manager", get_client_spawn_manager),

        def("map_add_object_spot_ser", map_add_object_spot_ser),
        def("map_add_object_spot", map_add_object_spot),
        // def("map_add_object_spot_complex", map_add_object_spot_complex),
        def("map_remove_object_spot", map_remove_object_spot),
        def("map_has_object_spot", map_has_object_spot),
        def("map_change_spot_hint", map_change_spot_hint),

        def("start_stop_menu", start_stop_menu),
        def("add_dialog_to_render", add_dialog_to_render),
        def("remove_dialog_to_render", remove_dialog_to_render),
        def("main_input_receiver", main_input_receiver),
        def("hide_indicators", hide_indicators),
        def("hide_indicators_safe", hide_indicators_safe),

        def("show_indicators", show_indicators),
        def("show_weapon", show_weapon),
        def("add_call", ((void (*)(const luabind::functor<bool>&, const luabind::functor<void>&)) & add_call)),
        def("add_call",
            ((void (*)(const luabind::object&, const luabind::functor<bool>&, const luabind::functor<void>&)) &
                add_call)),
        def("add_call", ((void (*)(const luabind::object&, LPCSTR, LPCSTR)) & add_call)),
        def("remove_call", ((void (*)(const luabind::functor<bool>&, const luabind::functor<void>&)) & remove_call)),
        def("remove_call",
            ((void (*)(const luabind::object&, const luabind::functor<bool>&, const luabind::functor<void>&)) &
                remove_call)),
        def("remove_call", ((void (*)(const luabind::object&, LPCSTR, LPCSTR)) & remove_call)),
        def("remove_calls_for_object", remove_calls_for_object),
        def("present", is_level_present),
        def("disable_input", disable_input),
        def("enable_input", enable_input),
        def("spawn_phantom", spawn_phantom),

        def("get_bounding_volume", get_bounding_volume),

        def("iterate_sounds", &iterate_sounds1),
        def("iterate_sounds", &iterate_sounds2),
        def("get_snd_volume", &get_snd_volume),
        def("set_snd_volume", &set_snd_volume),

        def("add_cam_effector", &add_cam_effector),
        def("add_cam_effector2", &add_cam_effector2),
        def("add_cam_effector2", +[](pcstr fn, int id, bool cyclic, pcstr cb_func)
        {
            add_cam_effector2(fn, id, cyclic, cb_func, 0.0f);
        }),

        def("remove_cam_effector", &remove_cam_effector),
        def("add_pp_effector", &add_pp_effector),
        def("set_pp_effector_factor", &set_pp_effector_factor),
        def("set_pp_effector_factor", &set_pp_effector_factor2),
        def("remove_pp_effector", &remove_pp_effector),

        def("add_complex_effector", &add_complex_effector),
        def("remove_complex_effector", &remove_complex_effector),

        def("vertex_id", +[](Fvector position) -> u64
        {
            // Original luabind converts 4294967295 (which is u32(-1)) to 4294967296
            const u32 id = ai().level_graph().vertex_id(position);
            return id == u32(-1) ? id + 1 : id; // reproduce original behaviour
        }),
        def("game_id", &GameID),
        def("ray_pick", &ray_pick)
    ];

    module(luaState, "actor_stats")
    [
        def("add_points", &add_actor_points),
        def("add_points_str", &add_actor_points_str),
        def("get_points", &get_actor_points)
    ];

    module(luaState)
    [
        def("command_line", &command_line),
        def("IsGameTypeSingle", (bool (*)())&IsGameTypeSingle),
        def("IsDynamicMusic", &IsDynamicMusic),
        def("render_get_dx_level", &render_get_dx_level),
        def("IsImportantSave", &IsImportantSave)
    ];

    module(luaState, "relation_registry")
    [
        def("community_goodwill", &g_community_goodwill),
        def("set_community_goodwill", &g_set_community_goodwill),
        def("change_community_goodwill", &g_change_community_goodwill),

        def("community_relation", &g_get_community_relation),
        def("set_community_relation", &g_set_community_relation),
        def("get_general_goodwill_between", &g_get_general_goodwill_between)
    ];

    module(luaState, "game")
    [
        class_<xrTime>("CTime")
            .enum_("date_format")
            [
                value("DateToDay", int(InventoryUtilities::edpDateToDay)),
                value("DateToMonth", int(InventoryUtilities::edpDateToMonth)),
                value("DateToYear", int(InventoryUtilities::edpDateToYear))
            ]
            .enum_("time_format")
            [
                value("TimeToHours", int(InventoryUtilities::etpTimeToHours)),
                value("TimeToMinutes", int(InventoryUtilities::etpTimeToMinutes)),
                value("TimeToSeconds", int(InventoryUtilities::etpTimeToSeconds)),
                value("TimeToMilisecs", int(InventoryUtilities::etpTimeToMilisecs))
            ]
            .def(constructor<>())
            .def(constructor<const xrTime&>())
            .def(const_self < xrTime())
            .def(const_self <= xrTime())
            .def(const_self > xrTime())
            .def(const_self >= xrTime())
            .def(const_self == xrTime())
            .def(self + xrTime())
            .def(self - xrTime())

            .def("diffSec", &xrTime::diffSec_script)
            .def("add", &xrTime::add_script)
            .def("sub", &xrTime::sub_script)

            .def("setHMS", &xrTime::setHMS)
            .def("setHMSms", &xrTime::setHMSms)
            .def("set", &xrTime::set)
            .def("get", &xrTime::get, policy_list<out_value<2>, out_value<3>, out_value<4>,
                                          out_value<5>, out_value<6>, out_value<7>, out_value<8>>())
            .def("dateToString", &xrTime::dateToString)
            .def("timeToString", &xrTime::timeToString),

        // declarations
        def("time", get_time),
        def("get_game_time", get_time_struct),
        // def("get_surge_time",	Game::get_surge_time),
        // def("get_object_by_name",Game::get_object_by_name),

        def("start_tutorial", &start_tutorial),
        def("stop_tutorial", &stop_tutorial),
        def("has_active_tutorial", &has_active_tutotial),
        def("active_tutorial_name", +[](){ return g_tutorial->GetTutorName(); }),
        def("translate_string", &translate_string),
        def("reload_language", +[]() { StringTable().ReloadLanguage(); }),
        def("log_stack_trace", &xrDebug::LogStackTrace),
        def("jump_to_level", +[](pcstr level_name)
        {
            if (!ai().game_graph().header().level_exist(level_name))
            {
                GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                    "game.jump_to_level: cannot jump to level '%s' – it doesn't exist", level_name);
                return;
            }
            ai().alife().jump_to_level(level_name);
        }),
        def("jump_to_level", &jump_to_level),
        def("jump_to_level", +[](const Fvector& m_position, u32 m_level_vertex_id, GameGraph::_GRAPH_ID m_game_vertex_id)
        {
            jump_to_level(m_position, m_level_vertex_id, m_game_vertex_id, {});
        })
    ];
}


// --- SDK C ABI ------------------------------------------------------------
//
// These live here and not next to the other xrGame exports because everything
// they need - the alife time manager, split_time(), the server game state - is
// already included by this translation unit, and re-including that chain into
// xrGame.cpp would drag half the game in for three functions.

bool __cdecl xrGameTimeGet(u32* days, u32* hours, u32* mins)
{
    if (!g_pGameLevel || !Level().game)
        return false;

    if (days)
        *days = get_time_days();
    if (hours)
        *hours = get_time_hours();
    if (mins)
        *mins = get_time_minutes();
    return true;
}

u32 __cdecl xrGameLevelList(pstr buffer, u32 size)
{
    // From the game graph, not from a directory listing: jump_to_level takes
    // exactly these names, and gamedata\levels also holds levels that never
    // made it into the graph.
    if (!ai().get_game_graph())
        return 0;

    xr_string out;
    for (const auto& [id, level] : ai().game_graph().header().levels())
    {
        out += level.name().c_str();
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = needed < (size - 1) ? needed : (size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}

// --- relations ------------------------------------------------------------
//
// The community-to-community table is the one the user means by "reputation":
// an NPC's attitude is personal goodwill + community goodwill + this table +
// reputation + rank, and this table is the only term that applies to a whole
// faction at once.
//
// It lives in two places with different lifetimes, and the panel edits both on
// purpose. CHARACTER_COMMUNITY::m_relation_table is a static loaded once from
// [communities_relations] in game_relations.ltx, so a live change takes effect
// immediately and lasts exactly as long as the process; the file is what the
// next start reads.

u32 __cdecl xrGameCommunityList(pstr buffer, u32 size)
{
    if (!pSettings->section_exist("game_relations") ||
        !pSettings->line_exist("game_relations", "communities"))
        return 0;

    // The list is "name, id, name, id, ..." - every other item is a number.
    xr_string out;
    pcstr line = pSettings->r_string("game_relations", "communities");
    string128 item;
    for (u32 i = 0, n = _GetItemCount(line); i < n; i += 2)
    {
        _GetItem(line, i, item);
        if (!item[0])
            continue;
        out += item;
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = needed < (size - 1) ? needed : (size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}

bool __cdecl xrGameCommunityRelationGet(pcstr from, pcstr to, int* out)
{
    if (!from || !to || !out || !g_pGameLevel)
        return false;

    CHARACTER_COMMUNITY community_from, community_to;
    community_from.set(from, true);
    community_to.set(to, true);
    if (community_from.index() == NO_COMMUNITY_INDEX || community_to.index() == NO_COMMUNITY_INDEX)
        return false;

    *out = RELATION_REGISTRY().GetCommunityRelation(community_from.index(), community_to.index());
    return true;
}

bool __cdecl xrGameCommunityRelationSet(pcstr from, pcstr to, int value)
{
    if (!from || !to || !g_pGameLevel)
        return false;

    CHARACTER_COMMUNITY community_from, community_to;
    community_from.set(from, true);
    community_to.set(to, true);
    if (community_from.index() == NO_COMMUNITY_INDEX || community_to.index() == NO_COMMUNITY_INDEX)
        return false;

    RELATION_REGISTRY().SetCommunityRelation(community_from.index(), community_to.index(), value);
    return true;
}

bool __cdecl xrGameTimeAdd(u32 days, u32 hours, u32 mins)
{
    // The game clock only moves forward: change_game_time() adds an interval,
    // it does not seek. Rewinding would mean rebuilding alife's schedule.
    if (!g_pGameLevel || !Level().Server || !ai().get_alife())
        return false;

    if (!days && !hours && !mins)
        return false;

    change_game_time(days, hours, mins);
    return true;
}
