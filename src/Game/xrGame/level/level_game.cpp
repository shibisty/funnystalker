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
extern CUISequencer* g_tutorial2;

namespace level_game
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
} // namespace level_game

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
