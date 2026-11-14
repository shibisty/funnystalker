// net1212 (G3.1c-6): домен уровня - тела функций level_game.h (DOMAIN: знает актёра, карту, задания, меню, mp).
#include "StdAfx.h"
#include "level_game.h"
#include "Level.h"
#include "xrGame.h" // экспорт для SDK
#include "ai/mt_config.h"
#include "ui/hud/HUDManager.h"
#include "gameplay/map/map_manager.h"
#include "gameplay/map/map_location.h"
#include "gameplay/tasks/GametaskManager.h"
#include "trade/trade_parameters.h"
#include "ui/MainMenu.h"
#include "ui/UIGameTutorial.h"
#include "ui/UIPdaWnd.h"
#include "ui/game/UIGameSP.h"
#include "ui/UITalkWnd.h"
#include "ui/UIDialogWnd.h"
#include "ui/UIInventoryUtilities.h"
#include "level/GamePersistent.h"
#include "items/artefacts/Artefact.h"
#include "ui/game/UIGameCustom.h"
#include "actor/Actor.h"
#include "actor/player_db_actor.h"
#include "mp/core/role.h"
#include "mp/client/upgrade.h"
#include "mp/client/world_sound.h"
#include "mp/server/pda.h"
#include "inventory/upgrades/inventory_upgrade_manager.h"
#include "objects/physics/PhysicObject.h"
#include "objects/physics/ClimableObject.h"
#include "zones/space_restrictor.h"
#include "zones/team_base_zone.h"
#include "zones/CustomZone.h"
#include "items/devices/CustomDetector.h"

extern CUISequencer* g_tutorial;
void SetActorVisibility_domain(u16 who, float value); // net1246: ui/UIMotionIcon.cpp
void sdk_observe_tick_domain(); // net1246: console/console_commands_net.cpp
void rebind_after_visual_change_domain(CGameObject* object); // net1246: xrGame.cpp
extern CUISequencer* g_tutorial2;

namespace level_game::impl // net1243: тела таблицы level_game::hooks (регистрация - ниже)
{
void create_managers(CMapManager*& map, CGameTaskManager*& tasks)
{
    map = xr_new<CMapManager>();
    tasks = xr_new<CGameTaskManager>();
}

void destroy_managers(CMapManager*& map, CGameTaskManager*& tasks)
{
    xr_delete(map);
    delete_data(tasks);
}

CCustomHUD* create_hud() { return xr_new<CHUDManager>(); }
void render_ui() { HUD().RenderUI(); }

void reset_storage(CMapManager* map, CGameTaskManager* tasks)
{
    map->ResetStorage();
    tasks->ResetStorage();
}

void update_map(CMapManager* map, bool parallel)
{
    R_ASSERT(map);
    if (parallel)
        Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(map, &CMapManager::Update));
    else
        map->Update();
}

void update_tasks(CGameTaskManager* tasks)
{
    if (tasks)
        tasks->UpdateTasks();
}

void on_destroy_begin()
{
    // net171: менеджер апгрейдов клиента держит luabind-функторы свойств -
    // отпустить, пока жив Lua (у хоста/сервера его менеджер - в A-Life).
    mp::client::upgrade::reset();
    mp::client::world_sound::reset(); // net197: звуки сервера - до сноса звуковой сцены
    inventory::upgrade::destroy_client_manager();
}

void on_destroy_end(IInputReceiver* level)
{
    // here we clean default trade params
    // because they should be new for each saved/loaded game
    // XXX nitrocaster: find better place for this clean()
    CTradeParameters::clean();
    if (g_tutorial && g_tutorial->m_pStoredInputReceiver == level)
        g_tutorial->m_pStoredInputReceiver = nullptr;
    if (g_tutorial2 && g_tutorial2->m_pStoredInputReceiver == level)
        g_tutorial2->m_pStoredInputReceiver = nullptr;
}

bool on_world_sound(u16 dest, NET_Packet& packet)
{
    if (const std::optional<mp::ClientView> client = mp::as_client())
        mp::client::world_sound::on_event(*client, dest, packet);
    return true;
}

void client_update()
{
    // net197: звуки сервера идут за костью марионетки.
    if (const std::optional<mp::ClientView> client = mp::as_client())
        mp::client::world_sound::update(*client);
}

void server_player_update()
{
    if (const std::optional<mp::ServerAuthority> server = mp::as_server()) // net187
        mp::server::pda::update(*server); // net163: ПДА игрока - проекция на его клиент
    player_db_actor::server_update(); // net172: db.actor - величина контекста игрока
}

bool move_actor(IGameObject* object, const Fvector& pos, const Fvector& dir)
{
    CActor* actor = smart_cast<CActor*>(object);
    if (!actor)
        return false;
    actor->MoveActor(pos, dir);
    return true;
}

void debug_render_object(IGameObject* object)
{
#ifdef DEBUG
    if (CPhysicObject* physic_object = smart_cast<CPhysicObject*>(object))
        physic_object->OnRender();
    if (CSpaceRestrictor* space_restrictor = smart_cast<CSpaceRestrictor*>(object))
        space_restrictor->OnRender();
    if (CClimableObject* climable = smart_cast<CClimableObject*>(object))
        climable->OnRender();
    if (CTeamBaseZone* team_base_zone = smart_cast<CTeamBaseZone*>(object))
        team_base_zone->OnRender();
#else
    (void)object;
#endif
}

void sdk_frame() { xrGameSdkFrame(); }
bool sdk_held(u16 id) { return xrGameSdkHeld(id); }
bool talk_sound_playing(const CInventoryOwner* partner)
{
    CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
    return pGameSP && pGameSP->TalkMenu->IsShown() && pGameSP->TalkMenu->OthersInvOwner() == partner &&
        pGameSP->TalkMenu->playing_sound();
}
void debug_map_location(u16 id, pcstr hint)
{
    if (!Level().MapManager().HasMapLocation("debug_stalker", id))
        Level().MapManager().AddMapLocation("debug_stalker", id)->SetHint(hint);
}
void sdk_selection_render() { xrGameSelectionRender(); }

void session_terminate(pcstr reason) { MainMenu()->OnSessionTerminate(reason); }

void menu_set_error(menu_error e, bool only_if_none)
{
    if (only_if_none && MainMenu()->GetErrorDialogType() != CMainMenu::ErrNoError)
        return;
    switch (e)
    {
    case menu_error::different_version: MainMenu()->SetErrorDialog(CMainMenu::ErrDifferentVersion); break;
    case menu_error::invalid_password: MainMenu()->SetErrorDialog(CMainMenu::ErrInvalidPassword); break;
    case menu_error::invalid_host: MainMenu()->SetErrorDialog(CMainMenu::ErrInvalidHost); break;
    case menu_error::session_full: MainMenu()->SetErrorDialog(CMainMenu::ErrSessionFull); break;
    }
}

void on_net_stop_ui()
{
    // net91: лампы, заведённые по сети, гасим до того, как уедет рендер.
    xrGameSdkNetLightsReset();
    if (CurrentGameUI())
    {
        CurrentGameUI()->HideShownDialogs();
        CurrentGameUI()->GetPdaMenu().Reset();
    }
    if (g_tutorial && !g_tutorial->Persistent())
        g_tutorial->Stop();
    if (g_tutorial2 && !g_tutorial->Persistent())
        g_tutorial2->Stop();
}

void hide_top_dialog()
{
    if (CurrentGameUI() && CurrentGameUI()->TopInputReceiver())
        CurrentGameUI()->TopInputReceiver()->HideDialog();
}
void menu_screenshot_for_save(pcstr path) { MainMenu()->Screenshot(IRender::SM_FOR_GAMESAVE, path); }
bool sdk_apply_remote_edit(u32 id, const Fvector& position, const Fvector& angles, const Fvector& scale, bool del,
    bool hide, pcstr visual)
{
    return xrGameSdkApplyRemoteEdit(id, position, angles, scale, del, hide, visual);
}
bool sdk_apply_remote_light(u32 id, bool present, bool active, bool shadow, int type, float r, float g, float b,
    float brightness, float range, float cone, const Fvector& position, const Fvector& direction)
{
    return xrGameSdkApplyRemoteLight(
        id, present, active, shadow, type, r, g, b, brightness, range, cone, position, direction);
}
bool move_artefact(IGameObject* object, const Fvector& pos)
{
    CArtefact* artefact = smart_cast<CArtefact*>(object);
    if (!artefact)
        return false;
    artefact->MoveTo(pos);
    return true;
}
void set_effector_dof(const Fvector& dof) { GamePersistent().SetEffectorDOF(dof); }
void restore_effector_dof() { GamePersistent().RestoreEffectorDOF(); }
bool hud_tuner_active() { return GamePersistent().GetHudTuner().is_active(); }
bool debug_render_team_base(IGameObject* object)
{
    CTeamBaseZone* zone = smart_cast<CTeamBaseZone*>(object);
    if (!zone)
        return false;
#ifdef DEBUG
    zone->OnRender();
#endif
    return true;
}
shared_str time_string(u64 time, int precision)
{
    return InventoryUtilities::GetTimeAsString(time, (InventoryUtilities::ETimePrecision)precision);
}
shared_str date_string(u64 time, int precision)
{
    return InventoryUtilities::GetDateAsString(time, (InventoryUtilities::EDatePrecision)precision);
}
shared_str game_time_string_minutes() { return InventoryUtilities::GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes); }
shared_str uptime_string(u32 ms) { return InventoryUtilities::GetTimeAsString(ms, InventoryUtilities::etpTimeToSecondsAndDay); }
collide::rq_result& hud_ray_query() { return HUD().GetCurrentRayQuery(); }

CZoneList* create_hud_zones()
{
    CZoneList* list = xr_new<CZoneList>();
    list->clear();
    return list;
}

void destroy_hud_zones(CZoneList*& list)
{
    delete_data(list);
    list = nullptr;
}
} // namespace level_game::impl

static const bool s_level_game_hooks = [] // net1243 (G1b.5): регистрация тел в таблице механизма
{
    level_game::hooks_t& h = level_game::hooks;
    h.create_managers = &level_game::impl::create_managers;
    h.destroy_managers = &level_game::impl::destroy_managers;
    h.create_hud = &level_game::impl::create_hud;
    h.render_ui = &level_game::impl::render_ui;
    h.reset_storage = &level_game::impl::reset_storage;
    h.update_map = &level_game::impl::update_map;
    h.update_tasks = &level_game::impl::update_tasks;
    h.on_destroy_begin = &level_game::impl::on_destroy_begin;
    h.on_destroy_end = &level_game::impl::on_destroy_end;
    h.on_world_sound = &level_game::impl::on_world_sound;
    h.client_update = &level_game::impl::client_update;
    h.server_player_update = &level_game::impl::server_player_update;
    h.move_actor = &level_game::impl::move_actor;
    h.debug_render_object = &level_game::impl::debug_render_object;
    h.session_terminate = &level_game::impl::session_terminate;
    h.sdk_frame = &level_game::impl::sdk_frame;
    h.talk_sound_playing = &level_game::impl::talk_sound_playing;
    h.sdk_held = &level_game::impl::sdk_held;
    h.debug_map_location = &level_game::impl::debug_map_location;
    h.sdk_selection_render = &level_game::impl::sdk_selection_render;
    h.menu_set_error = &level_game::impl::menu_set_error;
    h.on_net_stop_ui = &level_game::impl::on_net_stop_ui;
    h.hide_top_dialog = &level_game::impl::hide_top_dialog;
    h.menu_screenshot_for_save = &level_game::impl::menu_screenshot_for_save;
    h.sdk_apply_remote_edit = &level_game::impl::sdk_apply_remote_edit;
    h.sdk_apply_remote_light = &level_game::impl::sdk_apply_remote_light;
    h.move_artefact = &level_game::impl::move_artefact;
    h.set_effector_dof = &level_game::impl::set_effector_dof;
    h.restore_effector_dof = &level_game::impl::restore_effector_dof;
    h.debug_render_team_base = &level_game::impl::debug_render_team_base;
    h.time_string = &level_game::impl::time_string;
    h.date_string = &level_game::impl::date_string;
    h.game_time_string_minutes = &level_game::impl::game_time_string_minutes;
    h.uptime_string = &level_game::impl::uptime_string;
    h.hud_tuner_active = &level_game::impl::hud_tuner_active;
    h.hud_ray_query = &level_game::impl::hud_ray_query;
    h.create_hud_zones = &level_game::impl::create_hud_zones;
    h.destroy_hud_zones = &level_game::impl::destroy_hud_zones;
    // net1246 (G1b.12)
    h.current_game_ui = []() -> CUIGameCustom* { return HUD().GetGameUI(); };
    h.set_actor_visibility = &SetActorVisibility_domain;
    h.sdk_observe_tick = &sdk_observe_tick_domain;
    h.rebind_after_visual_change = &rebind_after_visual_change_domain;
    return true;
}();

// net1212: перенесено из Level.cpp - список зон для детекторов
bool CZoneList::feel_touch_contact(IGameObject* O)
{
    TypesMapIt it = m_TypesMap.find(O->cNameSect());
    bool res = (it != m_TypesMap.end());
    CCustomZone* pZone = smart_cast<CCustomZone*>(O);
    if (pZone && !pZone->IsEnabled())
    {
        res = false;
    }
    return res;
}

CZoneList::CZoneList() {}
CZoneList::~CZoneList()
{
    clear();
    destroy();
}
