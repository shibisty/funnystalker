#include "pch_script.h"
#include "xrGame.h"
#include "xrEngine/FDemoRecord.h"
#include "xrEngine/FDemoPlay.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "ParticlesObject.h"
#include "Level.h"
#include "HUDManager.h"
#include "xrServer.h"
#include "NET_Queue.h"
#include "game_cl_base.h"
#include "entity_alive.h"
#include "ai_space.h"
#include "ai_debug.h"
#include "ShootingObject.h"
#include "GametaskManager.h"
#include "Level_Bullet_Manager.h"
#include "xrScriptEngine/script_process.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "team_base_zone.h"
#include "InfoPortion.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "date_time.h"
#include "space_restriction_manager.h"
#include "seniority_hierarchy_holder.h"
#include "space_restrictor.h"
#include "client_spawn_manager.h"
#include "autosave_manager.h"
#include "alife_host_notify.h"
#include "ClimableObject.h"
#include "xrAICore/Navigation/level_graph.h"
#include "mt_config.h"
#include "map_manager.h"
#include "xrEngine/CameraManager.h"
#include "level_sounds.h"
#include "sound_collection_storage.h"
#include "Car.h"
#include "trade_parameters.h"
#include "game_cl_base_weapon_usage_statistic.h"
#include "MainMenu.h"
#include "xrEngine/XR_IOConsole.h"
#include "Actor.h"
#include "Inventory.h" // net153
#include "game_type.h" // net153: OnServer()
#include "PDA.h" // net154
#include "map_manager.h" // net154
#include "map_location.h" // net154
#include <atomic> // net156
#include "pda_projection.h"
#include "player_db_actor.h" // net172 // net163
#include "xrCore/Debug/StackTrace.h" // net165: BuildStackTrace(PCONTEXT)
#include <thread> // net165
#include "xrMessages.h" // net153
#include "player_hud.h"
#include "ui/UIGameTutorial.h"
#include "file_transfer.h"
#include "Message_Filter.h"
#include "DemoPlay_Control.h"
#include "DemoInfo.h"
#include "CustomDetector.h"
#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/PHCommander.h"
#include "xrPhysics/console_vars.h"
#include "xrNetServer/NET_Messages.h"
#include "xrEngine/GameFont.h"

#ifdef DEBUG
#include "level_debug.h"
#include "ai/stalker/ai_stalker.h"
#include "debug_renderer.h"
#include "PhysicObject.h"
#include "PHDebug.h"
#include "debug_text_tree.h"
#include "LevelGraphDebugRender.hpp"
#endif

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

float g_cl_lvInterp = 0.1;
u32 lvInterpSteps = 0;

// Шаг 5. Симуляция больше не зовёт уровень по имени - уровень подписывается сам.
// Проверка g_pGameLevel никуда не делась, но переехала на принимающую сторону:
// раньше её делала A-Life, то есть знала о существовании уровня, чтобы решить,
// стоит ли ему что-то сообщать. Теперь она стоит там, где ей место, а симуляция
// просто объявляет событие в никуда, если слушателя нет.
//
// Снятие обработчиков стоит последней строкой деструктора, а не первой:
// ~CALifeSimulatorBase выполняется внутри разрушения уровня, и раннее снятие
// проглотило бы уведомление, которое сегодня доходит.
// Все три обработчика трогают то, что конструктор создаёт только при
// !GEnv.isDedicatedServer. У m_autosave_manager аксессор защищён `VERIFY`,
// которого в релизе нет, а у MapManager() и GameTaskManager() нет и его -
// голое `return *m_map_manager`. Условие здесь то же, что в конструкторе, и
// стоит один раз на всех.
static bool level_receives_alife_events()
{
    return g_pGameLevel && !GEnv.isDedicatedServer;
}

static void level_on_alife_simulator_loaded()
{
    if (level_receives_alife_events())
        Level().OnAlifeSimulatorLoaded();
}

static void level_on_alife_simulator_unloaded()
{
    if (level_receives_alife_events())
        Level().OnAlifeSimulatorUnLoaded();
}

static void level_on_alife_game_loaded()
{
    if (level_receives_alife_events())
        Level().autosave_manager().on_game_loaded();
}

namespace net165
{
static void start(); // ниже, у стоп-крана прогрева
}

// net171: менеджер апгрейдов клиента-марионетки (inventory_upgrade_manager.h)
// и кэш видов окна апгрейда (remote_upgrade.h) - отпускаются в ~CLevel.
namespace inventory
{
namespace upgrade
{
void destroy_client_manager();
}
} // namespace inventory
namespace remote_upgrade
{
void reset();
}

CLevel::CLevel()
    : IPureClient(Device.GetTimerGlobal())
#ifdef CONFIG_PROFILE_LOCKS
      ,
      DemoCS(MUTEX_PROFILE_ID(DemoCS))
#endif
{
    net165::start(); // net165: сторож зависаний (один на процесс)

    // net161: новый уровень - прогрев голосов снова разрешён (стоп-кран
    // поднимает ~CLevel и оставляет поднятым до этой строки).
    {
        extern std::atomic<bool> g_stalker_voice_warm_cancel;
        g_stalker_voice_warm_cancel.store(false, std::memory_order_release);
    }
    ZoneScoped;

    g_bDebugEvents = strstr(Core.Params, "-debug_ge") != nullptr;
    game_events = xr_new<NET_Queue_Event>();
    eChangeRP = Engine.Event.Handler_Attach("LEVEL:ChangeRP", this);
    eDemoPlay = Engine.Event.Handler_Attach("LEVEL:PlayDEMO", this);
    eChangeTrack = Engine.Event.Handler_Attach("LEVEL:PlayMusic", this);
    eEnvironment = Engine.Event.Handler_Attach("LEVEL:Environment", this);
    eEntitySpawn = Engine.Event.Handler_Attach("LEVEL:spawn", this);
    m_pBulletManager = xr_new<CBulletManager>();
    if (!GEnv.isDedicatedServer)
    {
        m_map_manager = xr_new<CMapManager>();
        m_game_task_manager = xr_new<CGameTaskManager>();
    }
    m_dwDeltaUpdate = u32(fixed_step * 1000);
    m_seniority_hierarchy_holder = xr_new<CSeniorityHierarchyHolder>();
    if (!GEnv.isDedicatedServer)
    {
        m_level_sound_manager = xr_new<CLevelSoundManager>();
        m_space_restriction_manager = xr_new<CSpaceRestrictionManager>();
        m_client_spawn_manager = xr_new<CClientSpawnManager>();
        m_autosave_manager = xr_new<CAutosaveManager>();
#ifdef DEBUG
        m_debug_renderer = xr_new<CDebugRenderer>();
        levelGraphDebugRender = xr_new<LevelGraphDebugRender>();
        m_level_debug = xr_new<CLevelDebug>();
#endif
    }
    m_ph_commander = xr_new<CPHCommander>();
    m_ph_commander_scripts = xr_new<CPHCommander>();
    pObjects4CrPr.clear();
    pActors4CrPr.clear();
    pHUD = xr_new<CHUDManager>();
    g_player_hud = xr_new<player_hud>();
    g_player_hud->load_default();

    g_alife_on_simulator_loaded = &level_on_alife_simulator_loaded;
    g_alife_on_simulator_unloaded = &level_on_alife_simulator_unloaded;
    g_alife_on_game_loaded = &level_on_alife_game_loaded;
}

// net165: сторож зависаний. Клиент 23.09 (18:32) завис с открытым ПДА - лог
// оборвался на полуслове, стека нет: зависание не падение, обработчик
// исключений не срабатывает. Сторож - отдельный поток: раз в секунду смотрит,
// идут ли кадры (Device.dwFrame); если кадр стоит дольше порога, снимает стек
// главного потока - так же, как xrSdk (xrsdk_dump_engine_stack): контекст при
// остановленном потоке, обход и лог уже после ResumeThread (главный поток
// может висеть внутри аллокатора или замка лога). Один снимок на каждый
// «застрявший» кадр; ещё один, если стоит втрое дольше. Порог - ключ
// -hang_ms <мс> (по умолчанию 5000), выключить - -no_hang_watchdog.
namespace net165
{
static std::atomic<bool> s_started{false};
// net170: сторож взводится только после первых кадров уровня - загрузка
// (prefetch, спавн мира) держит главный поток секундами законно, и три
// снимка прогона 18:49 были именно такими.
static std::atomic<u32> s_arm_frame{0};

static void dump_main_thread(HANDLE thread, u32 frame, u32 stuck_ms)
{
#if defined(XR_PLATFORM_WINDOWS)
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(thread) == DWORD(-1))
        return;
    const BOOL got = GetThreadContext(thread, &ctx);
    ResumeThread(thread);
    if (!got)
        return;
    xr_vector<xr_string> frames = BuildStackTrace(&ctx, 256);
    Msg("! net165 hang: main thread stuck on frame %u for %u ms, stack:", frame, stuck_ms);
    for (const auto& f : frames)
        Msg("%s", f.c_str());
    FlushLog();
#endif
}

static void start()
{
#if defined(XR_PLATFORM_WINDOWS)
    s_arm_frame = Device.dwFrame + 300; // каждый новый уровень
    if (strstr(Core.Params, "-no_hang_watchdog") || s_started.exchange(true))
        return;
    u32 threshold = 5000;
    if (pcstr p = strstr(Core.Params, "-hang_ms "))
        threshold = std::max<u32>(1000, u32(atoi(p + 9)));
    HANDLE main_thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
        GetCurrentThreadId());
    if (!main_thread)
        return;
    std::thread([main_thread, threshold] {
        u32 last_frame = Device.dwFrame;
        u32 stuck_since = GetTickCount();
        u32 dumps_for_frame = 0;
        for (;;)
        {
            Sleep(1000);
            const u32 frame = Device.dwFrame;
            const u32 now = GetTickCount();
            if (frame != last_frame || !g_pGameLevel || frame < s_arm_frame.load())
            {
                last_frame = frame;
                stuck_since = now;
                dumps_for_frame = 0;
                continue;
            }
            const u32 stuck = now - stuck_since;
            // net168: главный поток в обработчике падения (окно ошибки) - не
            // зависание, и dbghelp сейчас занят его же стеком (в логе клиента
            // 19:26 снимок сторожа влез в отчёт о падении: «SymInitialize
            // failed with error: 0x87»).
            if (xrDebug::ProcessingFailure())
                continue;
            if ((dumps_for_frame == 0 && stuck >= threshold) || (dumps_for_frame == 1 && stuck >= 3 * threshold))
            {
                ++dumps_for_frame;
                dump_main_thread(main_thread, frame, stuck);
            }
        }
    }).detach();
    Msg("* net165 hang watchdog: on, threshold %u ms", threshold);
#endif
}
} // namespace net165

// net157: стоп-кран прогрева голосов сталкеров (ai_stalker.cpp).
std::atomic<bool> g_stalker_voice_warm_cancel{false};
// net161: перепись прогрева - поставлено / завершено / вышло по стоп-крану.
std::atomic<u32> g_stalker_voice_warm_queued{0};
std::atomic<u32> g_stalker_voice_warm_finished{0};
std::atomic<u32> g_stalker_voice_warm_cancelled{0};

CLevel::~CLevel()
{
    ZoneScoped;

    // net157: сначала - дождаться задач прогрева звука на воркерах. Они ходят
    // в FS (CSoundCollection::enumerate -> CLocatorAPI::exist/update_path), а
    // снос уровня и рендера ниже меняет таблицу путей: сервер 23.09 упал при
    // выходе на R_ASSERT "Failed to find FS path" в воркере. Очередь
    // сериализована замком и после выхода стаи в онлайн бывает длинной, поэтому
    // сначала флаг - оставшиеся задачи выходят сразу, - потом ожидание.
    //
    // net161: стоп-кран больше НЕ опускается здесь - только в конструкторе
    // следующего уровня. Клиент 23.09 упал тем же R_ASSERT "Failed to find FS
    // path" после строки "! net157: sound warm-up tasks still running after
    // 10 s": очередь не успела разойтись за 10 с (клиент-марионетка получает
    // сразу всех онлайн-сталкеров уровня, у каждого десятки звуковых
    // коллекций по ~100 проверок FS), флаг сразу опускали, и задачи,
    // стартовавшие позже, - вплоть до выхода из игры, когда FS уже снесена, -
    // шли в enumerate. С поднятым флагом любая поздняя задача выходит, не
    // тронув FS.
    g_stalker_voice_warm_cancel.store(true, std::memory_order_release);
    const bool drained = sound_prefetch_drain(10.f);
    Msg("%s net161 voice warm-up at level destroy: queued=%u finished=%u cancelled=%u drained=%d",
        drained ? "~" : "!", g_stalker_voice_warm_queued.load(), g_stalker_voice_warm_finished.load(),
        g_stalker_voice_warm_cancelled.load(), drained ? 1 : 0);

    // net171: менеджер апгрейдов клиента держит luabind-функторы свойств -
    // отпустить, пока жив Lua (у хоста/сервера его менеджер - в A-Life).
    remote_upgrade::reset();
    inventory::upgrade::destroy_client_manager();

    xr_delete(g_player_hud);
    xr_delete(pHUD);
    delete_data(hud_zones_list);
    hud_zones_list = nullptr;
    Msg("- Destroying level");
    Engine.Event.Handler_Detach(eEntitySpawn, this);
    Engine.Event.Handler_Detach(eEnvironment, this);
    Engine.Event.Handler_Detach(eChangeTrack, this);
    Engine.Event.Handler_Detach(eDemoPlay, this);
    Engine.Event.Handler_Detach(eChangeRP, this);
    if (physics_world())
    {
        destroy_physics_world();
    }
    // destroy PSs
    for (auto& ps : m_StaticParticles)
        CParticlesObject::Destroy(ps);
    m_StaticParticles.clear();
    // Unload sounds
    // unload prefetched sounds
    sound_registry.clear();
    // unload static sounds
    for (auto& sound : static_Sounds)
    {
        sound->destroy();
        xr_delete(sound);
    }
    static_Sounds.clear();
    xr_delete(m_level_sound_manager);
    xr_delete(m_space_restriction_manager);
    xr_delete(m_seniority_hierarchy_holder);
    xr_delete(m_client_spawn_manager);
    xr_delete(m_autosave_manager);
#ifdef DEBUG
    xr_delete(levelGraphDebugRender);
    xr_delete(m_debug_renderer);
#endif
    if (!GEnv.isDedicatedServer)
        GEnv.ScriptEngine->remove_script_process(ScriptProcessor::Level);
    xr_delete(game);
    xr_delete(game_events);
    xr_delete(m_pBulletManager);
    xr_delete(pStatGraphR);
    xr_delete(pStatGraphS);
    xr_delete(m_ph_commander);
    xr_delete(m_ph_commander_scripts);
    pObjects4CrPr.clear();
    pActors4CrPr.clear();
    ai().unload();
#ifdef DEBUG
    xr_delete(m_level_debug);
#endif
    xr_delete(m_map_manager);
    delete_data(m_game_task_manager);
    // here we clean default trade params
    // because they should be new for each saved/loaded game
    // and I didn't find better place to put this code in
    // XXX nitrocaster: find better place for this clean()
    CTradeParameters::clean();
    if (g_tutorial && g_tutorial->m_pStoredInputReceiver == this)
        g_tutorial->m_pStoredInputReceiver = nullptr;
    if (g_tutorial2 && g_tutorial2->m_pStoredInputReceiver == this)
        g_tutorial2->m_pStoredInputReceiver = nullptr;
    if (IsDemoPlay())
    {
        StopPlayDemo();
        if (m_reader)
        {
            FS.r_close(m_reader);
            m_reader = nullptr;
        }
    }
    xr_delete(m_msg_filter);
    xr_delete(m_demoplay_control);
    xr_delete(m_demo_info);
    if (IsDemoSave())
    {
        StopSaveDemo();
    }
    deinit_compression();

    if (g_alife_on_simulator_loaded == &level_on_alife_simulator_loaded)
        g_alife_on_simulator_loaded = nullptr;
    if (g_alife_on_simulator_unloaded == &level_on_alife_simulator_unloaded)
        g_alife_on_simulator_unloaded = nullptr;
    if (g_alife_on_game_loaded == &level_on_alife_game_loaded)
        g_alife_on_game_loaded = nullptr;
}

shared_str CLevel::name() const { return map_data.m_name; }
void CLevel::GetLevelInfo(CServerInfo* si)
{
    if (Server && game)
    {
        Server->GetServerInfo(si);
    }
}

void CLevel::PrefetchSound(LPCSTR name)
{
    // preprocess sound name
    string_path tmp;
    xr_strcpy(tmp, name);
    xr_strlwr(tmp);
    if (strext(tmp))
        *strext(tmp) = 0;
    shared_str snd_name = tmp;
    // find in registry
    auto it = sound_registry.find(snd_name);
    // if find failed - preload sound
    if (it == sound_registry.end())
        sound_registry[snd_name].create(snd_name.c_str(), st_Effect, sg_SourceType);
}

void CLevel::PrefetchSoundCollection(const char* sound_prefix, const char* player_prefix, u32 max_count, u32 type)
{
    // Building the collection through the shared storage caches it in
    // g_sound_collection_storage AND warms each source in s_sources, so the
    // first NPC's add_sound becomes a cache hit instead of a mid-frame build.
    CSoundPlayer::CSoundCollectionParams params;
    params.m_sound_prefix = sound_prefix;
    params.m_sound_player_prefix = player_prefix;
    params.m_max_count = max_count;
    params.m_type = (ESoundTypes)type;
    sound_collection_storage().object(params);
}

// Game interface ////////////////////////////////////////////////////
int CLevel::get_RPID(LPCSTR /**name**/)
{
    /*
    // Gain access to string
    LPCSTR	params = pLevel->r_string("respawn_point",name);
    if (0==params)	return -1;

    // Read data
    Fvector4	pos;
    int			team;
    sscanf		(params,"%f,%f,%f,%d,%f",&pos.x,&pos.y,&pos.z,&team,&pos.w); pos.y += 0.1f;

    // Search respawn point
    svector<Fvector4,maxRP>	&rp = Level().get_team(team).RespawnPoints;
    for (int i=0; i<(int)(rp.size()); ++i)
    if (pos.similar(rp[i],EPS_L))	return i;
    */
    return -1;
}

bool g_bDebugEvents = false;

// net153 (зонд): перепись игровых событий M_EVENT у клиента - сколько и каких
// он ОТПРАВИЛ серверу (CLevel::Send) и сколько каких ПОЛУЧИЛ
// (cl_Process_Event), плюс события, пришедшие на неизвестный объект (их
// молча роняли - Msg только под DEBUG). Раз в секунду, только если что-то
// изменилось. Рядом - содержимое инвентаря актёра, чтобы видеть, дошёл ли
// подбор/выброс/покупка до предметов, а не только до пакетов. Шаг 17:
// протокол инвентаря (GE_OWNERSHIP_*, GE_INV_ACTION, GE_TRADE_*, GEG_PLAYER_*)
// в движке есть, вопрос - работает ли он у клиента-марионетки. Снять вместе
// с остальными зондами net5x-15x.
pcstr net153_event_name(u16 type)
{
    switch (type)
    {
    case GE_RESPAWN: return "respawn";
    case GE_OWNERSHIP_TAKE: return "take";
    case GE_OWNERSHIP_TAKE_MP_FORCED: return "take_forced";
    case GE_OWNERSHIP_REJECT: return "reject";
    case GE_TRANSFER_AMMO: return "transfer_ammo";
    case GE_HIT: return "hit";
    case GE_DIE: return "die";
    case GE_ASSIGN_KILLER: return "assign_killer";
    case GE_DESTROY: return "destroy";
    case GE_DESTROY_REJECT: return "destroy_reject";
    case GE_TELEPORT_OBJECT: return "teleport";
    case GE_BUY: return "buy";
    case GE_INFO_TRANSFER: return "info";
    case GE_TRADE_SELL: return "trade_sell";
    case GE_TRADE_BUY: return "trade_buy";
    case GE_WPN_AMMO_ADD: return "wpn_ammo_add";
    case GE_WPN_STATE_CHANGE: return "wpn_state";
    case GE_ADDON_ATTACH: return "addon_attach";
    case GE_ADDON_DETACH: return "addon_detach";
    case GE_ADDON_CHANGE: return "addon_change";
    case GE_INSTALL_UPGRADE: return "upgrade";
    case GE_GRENADE_EXPLODE: return "grenade";
    case GE_INV_ACTION: return "inv_action";
    case GE_INV_BOX_STATUS: return "inv_box";
    case GE_INV_OWNER_STATUS: return "inv_owner";
    case GE_ZONE_STATE_CHANGE: return "zone_state";
    case GE_MOVE_ACTOR: return "move_actor";
    case GE_ACTOR_JUMPING: return "jump";
    case GE_ACTOR_MAX_POWER: return "max_power";
    case GE_ACTOR_MAX_HEALTH: return "max_health";
    case GE_CHANGE_POS: return "change_pos";
    case GE_GAME_EVENT: return "game_event";
    case GE_CHANGE_VISUAL: return "visual";
    case GE_MONEY: return "money";
    case GEG_PLAYER_ACTIVATE_SLOT: return "p_slot";
    case GEG_PLAYER_ITEM2SLOT: return "p_item2slot";
    case GEG_PLAYER_ITEM2BELT: return "p_item2belt";
    case GEG_PLAYER_ITEM2RUCK: return "p_item2ruck";
    case GEG_PLAYER_ITEM_EAT: return "p_eat";
    case GEG_PLAYER_ITEM_SELL: return "p_sell";
    case GEG_PLAYER_ACTIVATEARTEFACT: return "p_artefact";
    case GEG_PLAYER_WEAPON_HIDE_STATE: return "p_wpn_hide";
    case GEG_PLAYER_DISABLE_SPRINT: return "p_no_sprint";
    case GEG_PLAYER_ATTACH_HOLDER: return "p_attach";
    case GEG_PLAYER_DETACH_HOLDER: return "p_detach";
    case GEG_PLAYER_USE_BOOSTER: return "p_booster";
    case GE_HIT_STATISTIC: return "hit_stat";
    case GE_KILL_SOMEONE: return "kill";
    case GE_FREEZE_OBJECT: return "freeze";
    case GE_LAUNCH_ROCKET: return "rocket";
    case GE_PLAYER_USE_OBJECT: return "use"; // net158
    case GE_PLAYER_DIALOG_SELECT: return "talk_select"; // net162
    case GE_PLAYER_DIALOG_CLOSE: return "talk_close"; // net162
    case GE_PLAYER_DIALOG_VIEW: return "talk_view"; // net162
    case GE_PLAYER_PDA_STATE: return "pda_state"; // net163
    case GE_PLAYER_TRADE: return "trade"; // net166
    case GE_PLAYER_PRESENT: return "present"; // net169
    case GE_PLAYER_UPGRADE: return "upgrade_intent"; // net171
    default: return nullptr;
    }
}

namespace net153
{
struct SCounts
{
    xr_map<u16, u32> by_type;
    u32 total{0};
    void add(u16 type)
    {
        ++by_type[type];
        ++total;
    }
};
static SCounts s_sent, s_recv;
static u32 s_unknown_dest{0}, s_last_report{0}, s_reported_total{0};

static void append(string2048& out, pcstr label, const SCounts& c)
{
    string64 tmp;
    xr_strcat(out, label);
    xr_strcat(out, "{");
    for (const auto& [type, count] : c.by_type)
    {
        pcstr name = net153_event_name(type);
        if (name)
            xr_sprintf(tmp, "%s=%u ", name, count);
        else
            xr_sprintf(tmp, "#%u=%u ", u32(type), count);
        xr_strcat(out, tmp);
    }
    xr_strcat(out, "} ");
}

// Вызывается из cl_Process_Event и CLevel::Send; отчёт - не чаще раза в
// секунду и только при изменении суммы.
static void report(CLevel& level)
{
    const u32 now = Device.dwTimeGlobal;
    if (now - s_last_report < 1000)
        return;
    const u32 total = s_sent.total + s_recv.total + s_unknown_dest;
    if (total == s_reported_total)
        return;
    s_last_report = now;
    s_reported_total = total;

    string2048 out;
    out[0] = 0;
    append(out, "sent", s_sent);
    append(out, "recv", s_recv);

    string256 inv;
    inv[0] = 0;
    if (g_actor)
    {
        const CInventory& I = Actor()->inventory();
        u32 slots = 0;
        for (u16 i = I.FirstSlot(); i <= I.LastSlot(); ++i)
            if (I.ItemFromSlot(i))
                ++slots;
        // ПДА актёра: сколько контактов чувствует, сколько меток отношений
        // заведено и сколько из них актуальны (рисуются) - net154.
        u32 contacts = 0, rel_locs = 0, rel_actual = 0;
        if (CPda* pda = smart_cast<CPda*>(I.ItemFromSlot(PDA_SLOT)))
            contacts = pda->ActiveContactsNum();
        for (const SLocationKey& key : level.MapManager().Locations())
            if (smart_cast<CRelationMapLocation*>(key.location))
            {
                ++rel_locs;
                if (key.actual) // результат последнего CMapManager::Update
                    ++rel_actual;
            }
        xr_sprintf(inv, "items=%u ruck=%u belt=%u slots=%u money=%u pda_contacts=%u rel_locs=%u rel_actual=%u",
            u32(I.m_all.size()), u32(I.m_ruck.size()), u32(I.m_belt.size()), slots, Actor()->get_money(), contacts,
            rel_locs, rel_actual);
    }
    Msg("~ net153 inv census [%s]: %sunknown_dest=%u %s", OnServer() ? "host" : "client", out, s_unknown_dest, inv);
}

// Пакет собран u_EventGen: [u16 M_EVENT][u32 time][u16 type][u16 dest].
void on_send(CLevel& level, const NET_Packet& P)
{
    if (P.B.count < 10)
        return;
    u16 msg, type;
    CopyMemory(&msg, P.B.data, sizeof(msg));
    if (msg != M_EVENT)
        return;
    CopyMemory(&type, P.B.data + 6, sizeof(type));
    s_sent.add(type);
    report(level);
}
} // namespace net153

void CLevel::cl_Process_Event(u16 dest, u16 type, NET_Packet& P)
{
    ZoneScoped;

    net153::s_recv.add(type);
    net153::report(*this);

    // Msg("--- event[%d] for [%d]",type,dest);
    IGameObject* O = Objects.net_Find(dest);
    if (0 == O)
    {
        ++net153::s_unknown_dest; // net153
#ifdef DEBUG
        Msg("* WARNING: c_EVENT[%d] to [%d]: unknown dest", type, dest);
#endif
        return;
    }
    CGameObject* GO = smart_cast<CGameObject*>(O);
    if (!GO)
    {
#ifndef MASTER_GOLD
        Msg("! ERROR: c_EVENT[%d] : non-game-object", dest);
#endif
        return;
    }
    if (type != GE_DESTROY_REJECT)
    {
        if (type == GE_DESTROY)
        {
            Game().OnDestroy(GO);
        }
        GO->OnEvent(P, type);
    }
    else
    {
        // handle GE_DESTROY_REJECT here
        u32 pos = P.r_tell();
        u16 id = P.r_u16();
        P.r_seek(pos);
        bool ok = true;
        IGameObject* D = Objects.net_Find(id);
        if (0 == D)
        {
#ifndef MASTER_GOLD
            Msg("! ERROR: c_EVENT[%d] : unknown dest", id);
#endif
            ok = false;
        }
        CGameObject* GD = smart_cast<CGameObject*>(D);
        if (!GD)
        {
#ifndef MASTER_GOLD
            Msg("! ERROR: c_EVENT[%d] : non-game-object", id);
#endif
            ok = false;
        }
        GO->OnEvent(P, GE_OWNERSHIP_REJECT);
        if (ok)
        {
            Game().OnDestroy(GD);
            GD->OnEvent(P, GE_DESTROY);
        }
    }
}

// Бюджет на разбор спавнов в игровом кадре, мс. 0 - вычерпывать всё за кадр,
// как в оригинале. По умолчанию 8: выход лагеря в онлайн (лог: 24 объекта,
// 908 мс, почти всё - инициализация биндеров и физики, не загрузка моделей)
// иначе встаёт одним фризом. Размазываем по кадрам; порядок спавн/событие
// сохраняется - мы просто останавливаем разбор и продолжаем с того же места
// следующим кадром.
int ps_sdk_spawn_budget = 8;

void CLevel::ProcessGameEvents(bool budgeted)
{
    ZoneScoped;

    // Бюджет - только в игре и только когда прекэш кончился: под загрузочным
    // экраном мир населяется весь разом намеренно, там фриза не видно.
    const bool limit = budgeted && ps_sdk_spawn_budget > 0 && Device.dwPrecacheFrame == 0;
    const u32 deadline = limit ? (Device.TimerAsync() + u32(ps_sdk_spawn_budget)) : 0;

    // Game events
    {
        NET_Packet P;
        u32 svT = timeServer() - NET_Latency;
        while (game_events->available(svT))
        {
            // Проверка ПЕРЕД чтением пакета: если бюджет исчерпан, оставляем
            // очередь как есть - следующий кадр продолжит с этого места. Рвём
            // только на границе пакета, никогда посреди, поэтому ни спавн, ни
            // событие не теряются и порядок между ними цел.
            if (limit && Device.TimerAsync() >= deadline)
                break;
            u16 ID, dest, type;
            game_events->get(ID, dest, type, P);
            switch (ID)
            {
            case M_SPAWN:
            {
                u16 dummy16;
                P.r_begin(dummy16);
                cl_Process_Spawn(P);
                break;
            }
            case M_EVENT:
            {
                cl_Process_Event(dest, type, P);
                break;
            }
            case M_MOVE_PLAYERS:
            {
                u8 Count = P.r_u8();
                for (u8 i = 0; i < Count; i++)
                {
                    u16 ID = P.r_u16();
                    Fvector NewPos, NewDir;
                    P.r_vec3(NewPos);
                    P.r_vec3(NewDir);
                    CActor* OActor = smart_cast<CActor*>(Objects.net_Find(ID));
                    if (0 == OActor)
                        break;
                    OActor->MoveActor(NewPos, NewDir);
                }
                NET_Packet PRespond;
                PRespond.w_begin(M_MOVE_PLAYERS_RESPOND);
                Send(PRespond, net_flags(TRUE, TRUE));
                break;
            }
            case M_STATISTIC_UPDATE:
            {
                if (GameID() != eGameIDSingle)
                    Game().m_WeaponUsageStatistic->OnUpdateRequest(&P);
                break;
            }
            case M_FILE_TRANSFER:
            {
                if (m_file_transfer) // in case of net_Stop
                    m_file_transfer->on_message(&P);
                break;
            }
            case M_GAMEMESSAGE:
            {
                Game().OnGameMessage(P);
                break;
            }
            default:
            {
                VERIFY(0);
                break;
            }
            }
        }
    }
    if (OnServer() && GameID() != eGameIDSingle)
        Game().m_WeaponUsageStatistic->Send_Check_Respond();
}

void CLevel::MakeReconnect()
{
    // net127: сюда приходят по M_RELOAD_GAME / M_LOAD_GAME / M_CHANGE_LEVEL,
    // а сервер рассылает их всем клиентам сразу (xrServer::OnMessage,
    // SendBroadcast). Если игра завершается у обоих игроков одновременно -
    // эта строка будет в обоих логах.
    Msg("~ net127 MakeReconnect: server=%d client=%d puppet=%d already_pending=%d", OnServer() ? 1 : 0,
        OnClient() ? 1 : 0, IsPuppetClient() ? 1 : 0, Engine.Event.Peek("KERNEL:disconnect") ? 1 : 0);

    if (!Engine.Event.Peek("KERNEL:disconnect"))
    {
        Engine.Event.Defer("KERNEL:disconnect");
        char const* server_options = nullptr;
        char const* client_options = nullptr;
        if (m_caServerOptions.c_str())
        {
            server_options = xr_strdup(m_caServerOptions.c_str());
        }
        else
        {
            server_options = xr_strdup("");
        }
        if (m_caClientOptions.c_str())
        {
            client_options = xr_strdup(m_caClientOptions.c_str());
        }
        else
        {
            client_options = xr_strdup("");
        }
        Engine.Event.Defer("KERNEL:start", size_t(server_options), size_t(client_options));
    }
}

void CLevel::OnFrame()
{
    ZoneScoped;

#ifdef DEBUG
    DBG_RenderUpdate();
#endif
    Fvector temp_vector;
    m_feel_deny.feel_touch_update(temp_vector, 0.f);

    // net156 (шаг 1b): A-Life-актёр отдан клиенту / возвращён серверу
    // (game_sv_Single::hand_alife_actor, OnPlayerDisconnect). Меняем
    // управляемую сущность здесь, в главном потоке кадра: не управляемый
    // актёр в CActor::shedule_Update идёт веткой make_Interpolation - по
    // импортам M_CL_UPDATE от клиента, как актёр второго игрока. Вид (камера,
    // CurrentEntity) остаётся на нём: у бесголового сервера смотреть не на кого.
    if (Server)
    {
        extern std::atomic<u16> g_alife_actor_handed;
        extern std::atomic<u16> g_alife_actor_restore;
        const u16 handed = g_alife_actor_handed.load();
        if (handed != u16(-1) && CurrentControlEntity() && CurrentControlEntity()->ID() == handed)
        {
            SetControlEntity(nullptr);
            // net160: вещи актёра на сервере остаются Local - так устроена
            // власть над HUD-предметами (CHudItem::SwitchState: клиент
            // выходит сразу, событие состояния шлёт только Local-копия на
            // сервере). net159 делал их Remote - и оружие перестало
            // доставаться. См. Process_event_destroy.
            Msg("* net156: server level released control of actor #%u", u32(handed));
        }
        pda_projection::server_update(); // net163: ПДА игрока - проекция на его клиент
        player_db_actor::server_update(); // net172: db.actor - величина контекста игрока
        const u16 restore = g_alife_actor_restore.exchange(u16(-1));
        if (restore != u16(-1) && !CurrentControlEntity())
        {
            if (IGameObject* O = Objects.net_Find(restore))
            {
                SetControlEntity(O);
                Msg("* net156: server level took control of actor #%u back", u32(restore));
            }
        }
    }

    // net150: "вороны" - объекты, получающие UpdateCL каждый кадр, - это те,
    // кого рендер нарисовал в прошлом кадре (MakeMeCrow из renderable_Render)
    // или кто стоит рядом с камерой. У бесголового сервера рендера нет и
    // камера - у призрака хоста, поэтому все NPC и монстры вокруг клиента
    // получали UpdateCL только из shedule_Update, 5-10 раз в секунду: замер
    // на клиенте - "calls=7 miss=133" у видимого кабана как тень серверного
    // такта. Отсюда и остаток рваности, и "бег то задом, то боком": поворот
    // (control_direction, angle_lerp по client_update_fdelta, а он обрезан
    // 100 мс) и позиция (move_along_path в UpdateCL) на сервере шагали
    // 5-10 раз в секунду, а провод честно нёс эти ступени. Мультиплеер эту
    // же проблему решает давно - все активные объекты каждый кадр (ветка
    // GameID() != eGameIDSingle). Бесголовый сервер - та же ситуация: код
    // спрашивал режим игры вместо роли (семейство #1). Ключ -net150_crows
    // возвращает старое поведение для сравнения тем же билдом.
    static const bool headless_all_objects = !strstr(Core.Params, "-net150_crows");
    if (GameID() != eGameIDSingle || (g_headless && headless_all_objects))
        psDeviceFlags.set(rsDisableObjectsAsCrows, true);
    else
        psDeviceFlags.set(rsDisableObjectsAsCrows, false);
    // commit events from bullet manager from prev-frame
    stats.BulletManagerCommit.Begin();
    BulletManager().CommitEvents();
    stats.BulletManagerCommit.End();
    // Client receive
    if (net_isDisconnected())
    {
        if (OnClient() && GameID() != eGameIDSingle)
        {
#ifdef DEBUG
            Msg("--- I'm disconnected, so clear all objects...");
#endif
            ClearAllObjects();
        }
        Engine.Event.Defer("kernel:disconnect");
        return;
    }
    else
    {
        stats.ClientRecv.Begin();
        ClientReceive();
        stats.ClientRecv.End();
    }
    ProcessGameEvents(true);
    if (m_bNeed_CrPr)
        make_NetCorrectionPrediction();
    if (!GEnv.isDedicatedServer)
    {
        if (g_mt_config.test(mtMap))
        {
            R_ASSERT(m_map_manager);
            Device.seqParallel.push_back(
                fastdelegate::FastDelegate0<>(m_map_manager, &CMapManager::Update));
        }
        else
            MapManager().Update();
        if (IsGameTypeSingle() && Device.dwPrecacheFrame == 0)
        {
            // XXX nitrocaster: was enabled in x-ray 1.5; to be restored or removed
            // if (g_mt_config.test(mtMap))
            //{
            //    Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(
            //    m_game_task_manager,&CGameTaskManager::UpdateTasks));
            //}
            // else
            GameTaskManager().UpdateTasks();
        }
    }

    // Inherited update
    inherited::OnFrame();

    // После обновления объектов: XFORM к этому моменту уже переписан физикой и
    // анимацией, и наложить редакторский масштаб можно только теперь.
    xrGameSdkFrame();

    // Draw client/server stats
    if (!GEnv.isDedicatedServer && psDeviceFlags.test(rsStatistic))
    {
        CGameFont* F = UI().Font().pFontDI;
        if (!psNET_direct_connect)
        {
            if (IsServer())
            {
                const IServerStatistic* S = Server->GetStatistic();
                F->SetHeightI(0.015f);
                F->OutSetI(0.0f, 0.5f);
                F->SetColor(color_xrgb(0, 255, 0));
                F->OutNext("IN:  %4d/%4d (%2.1f%%)", S->bytes_in_real, S->bytes_in,
                    100.f * float(S->bytes_in_real) / float(S->bytes_in));
                F->OutNext("OUT: %4d/%4d (%2.1f%%)", S->bytes_out_real, S->bytes_out,
                    100.f * float(S->bytes_out_real) / float(S->bytes_out));
                F->OutNext("client_2_sever ping: %d", net_Statistic.getPing());
                F->OutNext("SPS/Sended : %4d/%4d", S->dwBytesPerSec, S->dwBytesSended);
                F->OutNext("sv_urate/cl_urate : %4d/%4d", psNET_ServerUpdate, psNET_ClientUpdate);
                F->SetColor(color_xrgb(255, 255, 255));
                struct net_stats_functor
                {
                    xrServer* m_server;
                    CGameFont* F;
                    void operator()(IClient* C)
                    {
                        m_server->UpdateClientStatistic(C);
                        F->OutNext("0x%08x: P(%d), BPS(%2.1fK), MRR(%2d), MSR(%2d), Retried(%2d), Blocked(%2d)",
                            // Server->game->get_option_s(*C->Name,"name",*C->Name),
                            C->ID.value(), C->stats.getPing(),
                            float(C->stats.getBPS()), // /1024,
                            C->stats.getMPS_Receive(), C->stats.getMPS_Send(), C->stats.getRetriedCount(),
                            C->stats.dwTimesBlocked);
                    }
                };
                net_stats_functor tmp_functor;
                tmp_functor.m_server = Server;
                tmp_functor.F = F;
                Server->ForEachClientDo(tmp_functor);
            }
            if (IsClient())
            {
                IPureClient::UpdateStatistic();
                F->SetHeightI(0.015f);
                F->OutSetI(0.0f, 0.5f);
                F->SetColor(color_xrgb(0, 255, 0));
                F->OutNext("client_2_sever ping: %d", net_Statistic.getPing());
                F->OutNext("sv_urate/cl_urate : %4d/%4d", psNET_ServerUpdate, psNET_ClientUpdate);
                F->SetColor(color_xrgb(255, 255, 255));
                F->OutNext("BReceivedPs(%2d), BSendedPs(%2d), Retried(%2d), Blocked(%2d)",
                    net_Statistic.getReceivedPerSec(), net_Statistic.getSendedPerSec(), net_Statistic.getRetriedCount(),
                    net_Statistic.dwTimesBlocked);
#ifdef DEBUG
                if (!pStatGraphR)
                {
                    pStatGraphR = xr_new<CStatGraph>();
                    pStatGraphR->SetRect(50, 700, 300, 68, 0xff000000, 0xff000000);
                    // m_stat_graph->SetGrid(0, 0.0f, 10, 1.0f, 0xff808080, 0xffffffff);
                    pStatGraphR->SetMinMax(0.0f, 65536.0f, 1000);
                    pStatGraphR->SetStyle(CStatGraph::stBarLine);
                    pStatGraphR->AppendSubGraph(CStatGraph::stBarLine);
                }
                pStatGraphR->AppendItem(float(net_Statistic.getBPS()), 0xff00ff00, 0);
                F->OutSet(20.f, 700.f);
                F->OutNext("64 KBS");
#endif
            }
        }
    }
    else
    {
#ifdef DEBUG
        if (pStatGraphR)
            xr_delete(pStatGraphR);
#endif
    }
    g_pGamePersistent->Environment().SetGameTime(GetEnvironmentGameDayTimeSec(), game->GetEnvironmentGameTimeFactor());
    if (!GEnv.isDedicatedServer)
        GEnv.ScriptEngine->script_process(ScriptProcessor::Level)->update();
    m_ph_commander->update();
    m_ph_commander_scripts->update();
    stats.BulletManagerCommit.Begin();
    BulletManager().CommitRenderSet();
    stats.BulletManagerCommit.End();
    // update static sounds
    if (!GEnv.isDedicatedServer)
    {
        if (g_mt_config.test(mtLevelSounds))
        {
            R_ASSERT(m_level_sound_manager);
            Device.seqParallel.push_back(
                fastdelegate::FastDelegate0<>(m_level_sound_manager, &CLevelSoundManager::Update));
        }
        else
            m_level_sound_manager->Update();

        // defer LUA-GC-STEP
        if (g_mt_config.test(mtLUA_GC))
        {
            Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(this, &CLevel::script_gc));
        }
        else
            script_gc();
    }
    if (pStatGraphR)
    {
        static float fRPC_Mult = 10.0f;
        static float fRPS_Mult = 1.0f;
        pStatGraphR->AppendItem(float(m_dwRPC) * fRPC_Mult, 0xffff0000, 1);
        pStatGraphR->AppendItem(float(m_dwRPS) * fRPS_Mult, 0xff00ff00, 0);
    }
}

int psLUA_GCSTEP = 100; // 10
int psLUA_GCTIMEOUT = 1000;

u32 ps_lua_gc_method = 1;

void CLevel::script_gc()
{
    ZoneScoped;
    AIStats.LuaGC.Begin();

    // Owner of LUA_GCSTOP/LUA_GCRESTART: the console command only stores the
    // mode (it can run with no VM at all, see CCC_LuaGCMethod), so the switch
    // has to be applied here, the first frame after it changes.
    lua_State* const L = GEnv.ScriptEngine->lua();
    static u32 applied_method = u32(-1);
    static lua_State* applied_state = nullptr; // a restarted VM starts running again
    if (applied_method != ps_lua_gc_method || applied_state != L)
    {
        applied_method = ps_lua_gc_method;
        applied_state = L;
        lua_gc(L, ps_lua_gc_method == 0 ? LUA_GCSTOP : LUA_GCRESTART, 0);
    }

    switch (ps_lua_gc_method)
    {
    case 0:
        break;

    case 2:
        if (lua_gc(L, LUA_GCTIMEOUT, psLUA_GCTIMEOUT) >= 0)
            break;
        // LUA_GCTIMEOUT is unsupported, fallback to LUA_GCSTEP
        [[fallthrough]];

    default:
        ps_lua_gc_method = 1;

    case 1:
        lua_gc(L, LUA_GCSTEP, psLUA_GCSTEP);
        break;
    }

    AIStats.LuaGC.End();
}

#ifdef DEBUG_PRECISE_PATH
void test_precise_path();
#endif

#ifdef DEBUG
extern Flags32 dbg_net_Draw_Flags;
#endif

void CLevel::OnRender()
{
    ZoneScoped;

    GEnv.Render->BeforeWorldRender();	//--#SM+#-- +SecondVP+

#ifdef DEBUG
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(Level().CurrentEntity());
    if (stalker)
        stalker->ShouldProcessOnRender(true);
#endif

    inherited::OnRender();
    if (!game)
        return;
    Game().OnRender();
    // Device.Statistic->TEST1.Begin();
    BulletManager().Render();
    // Device.Statistic->TEST1.End();

    // Подсветка выбранного объекта. Не под #ifdef DEBUG: редактор работает в
    // той же сборке, что и съёмка, а рисуется это только когда выделение есть.
    xrGameSelectionRender();

    GEnv.Render->AfterWorldRender(); //--#SM+#-- +SecondVP+
    WorldRendered(true);

    if (!Device.IsAnselActive)
        HUD().RenderUI();

#ifdef DEBUG
    physics_world()->OnRender();
#endif
#ifdef DEBUG
    if (ai().get_level_graph())
        levelGraphDebugRender->Render(ai().game_graph(), ai().level_graph());
#ifdef DEBUG_PRECISE_PATH
    test_precise_path();
#endif
    if (stalker)
    {
        stalker->OnRender();
        stalker->ShouldProcessOnRender(false);
    }
    if (bDebug)
    {
        for (u32 I = 0; I < Level().Objects.o_count(); I++)
        {
            IGameObject* _O = Level().Objects.o_get_by_iterator(I);
            CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(_O);
            if (stalker)
                stalker->OnRender();
            CCustomMonster* monster = smart_cast<CCustomMonster*>(_O);
            if (monster)
                monster->OnRender();
            CPhysicObject* physic_object = smart_cast<CPhysicObject*>(_O);
            if (physic_object)
                physic_object->OnRender();
            CSpaceRestrictor* space_restrictor = smart_cast<CSpaceRestrictor*>(_O);
            if (space_restrictor)
                space_restrictor->OnRender();
            CClimableObject* climable = smart_cast<CClimableObject*>(_O);
            if (climable)
                climable->OnRender();
            CTeamBaseZone* team_base_zone = smart_cast<CTeamBaseZone*>(_O);
            if (team_base_zone)
                team_base_zone->OnRender();
            if (GameID() != eGameIDSingle)
            {
                CInventoryItem* pIItem = smart_cast<CInventoryItem*>(_O);
                if (pIItem)
                    pIItem->OnRender();
            }
            if (dbg_net_Draw_Flags.test(dbg_draw_skeleton)) // draw skeleton
            {
                CGameObject* pGO = smart_cast<CGameObject*>(_O);
                if (pGO && pGO != Level().CurrentViewEntity() && !pGO->H_Parent())
                {
                    if (pGO->Position().distance_to_sqr(Device.vCameraPosition) < 400.0f)
                    {
                        pGO->dbg_DrawSkeleton();
                    }
                }
            }
        }
        //  [7/5/2005]
        if (Server && Server->GetGameState())
            Server->GetGameState()->OnRender();
        //  [7/5/2005]
        ObjectSpace.dbgRender();
        UI().Font().pFontStat->OutSet(170, 630);
        UI().Font().pFontStat->SetHeight(16.0f);
        UI().Font().pFontStat->SetColor(0xffff0000);
        if (Server)
            UI().Font().pFontStat->OutNext("Client Objects:      [%d]", Server->GetEntitiesNum());
        UI().Font().pFontStat->OutNext("Server Objects:      [%d]", Objects.o_count());
        UI().Font().pFontStat->OutNext("Interpolation Steps: [%d]", Level().GetInterpolationSteps());
        if (Server)
        {
            UI().Font().pFontStat->OutNext("Server updates size: [%d]", Server->GetLastUpdatesSize());
        }
        UI().Font().pFontStat->SetHeight(8.0f);
    }
#endif

#ifdef DEBUG
    if (bDebug)
    {
        DBG().draw_object_info();
        DBG().draw_text();
        DBG().draw_level_info();
    }
    debug_renderer().render();
    DBG().draw_debug_text();
    if (psAI_Flags.is(aiVision))
    {
        for (u32 I = 0; I < Level().Objects.o_count(); I++)
        {
            IGameObject* object = Objects.o_get_by_iterator(I);
            CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object);
            if (!stalker)
                continue;
            stalker->dbg_draw_vision();
        }
    }

    if (psAI_Flags.test(aiDrawVisibilityRays))
    {
        for (u32 I = 0; I < Level().Objects.o_count(); I++)
        {
            IGameObject* object = Objects.o_get_by_iterator(I);
            CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object);
            if (!stalker)
                continue;
            stalker->dbg_draw_visibility_rays();
        }
    }
#endif
}

void CLevel::OnEvent(EVENT E, u64 P1, u64 /**P2**/)
{
    ZoneScoped;

    if (E == eEntitySpawn)
    {
        char Name[128];
        Name[0] = 0;
        sscanf(LPCSTR(P1), "%s", Name);
        Level().g_cl_Spawn(Name, 0xff, M_SPAWN_OBJECT_LOCAL, Fvector().set(0, 0, 0));
    }
    else if (E == eChangeRP && P1)
    {
    }
    else if (E == eDemoPlay && P1)
    {
        char* name = (char*)P1;
        string_path RealName;
        xr_strcpy(RealName, name);
        xr_strcat(RealName, ".xrdemo");
        Cameras().AddCamEffector(xr_new<CDemoPlay>(RealName, 1.3f, 0));
    }
    else if (E == eChangeTrack && P1)
    {
        // int id = atoi((char*)P1);
        // Environment->Music_Play(id);
    }
    else if (E == eEnvironment)
    {
        // int id=0; float s=1;
        // sscanf((char*)P1,"%d,%f",&id,&s);
        // Environment->set_EnvMode(id,s);
    }
}

void CLevel::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    inherited::DumpStatistics(font, alert);
    stats.FrameEnd();
    font.OutNext("Client:");
    font.OutNext("- receive:    %2.2fms, %d", stats.ClientRecv.result, stats.ClientRecv.count);
    font.OutNext("- send:       %2.2fms, %d", stats.ClientSend.result, stats.ClientSend.count);
    font.OutNext("- compress:   %2.2fms", stats.ClientCompressor.result);
    font.OutNext("- int send:   %2.2fms, %d", stats.ClientSendInternal.result, stats.ClientSendInternal.count);
    font.OutNext("- bmcommit:   %2.2fms, %d", stats.BulletManagerCommit.result, stats.BulletManagerCommit.count);
    stats.FrameStart();
    if (Server)
        Server->DumpStatistics(font, alert);
    AIStats.FrameEnd();
    font.OutNext("AI think:     %2.2fms, %d", AIStats.Think.result, AIStats.Think.count);
    font.OutNext("- range:      %2.2fms, %d", AIStats.Range.result, AIStats.Range.count);
    font.OutNext("- path:       %2.2fms, %d", AIStats.Path.result, AIStats.Path.count);
    font.OutNext("- node:       %2.2fms, %d", AIStats.Node.result, AIStats.Node.count);
    font.OutNext("AI vision:    %2.2fms, %d", AIStats.Vis.result, AIStats.Vis.count);
    font.OutNext("- query:      %2.2fms", AIStats.VisQuery.result);
    font.OutNext("- rayCast:    %2.2fms", AIStats.VisRayTests.result);
    font.OutNext("LUA GC:       %d Kb, %2.2fms", lua_gc(GEnv.ScriptEngine->lua(), LUA_GCCOUNT, 0), AIStats.LuaGC.result);
    AIStats.FrameStart();
}

void CLevel::AddObject_To_Objects4CrPr(CGameObject* pObj)
{
    if (!pObj)
        return;
    for (CGameObject* obj : pObjects4CrPr)
    {
        if (obj == pObj)
            return;
    }
    pObjects4CrPr.push_back(pObj);
}
void CLevel::AddActor_To_Actors4CrPr(CGameObject* pActor)
{
    if (!pActor)
        return;
    if (!smart_cast<CActor*>(pActor))
        return;
    for (CGameObject* act : pActors4CrPr)
    {
        if (act == pActor)
            return;
    }
    pActors4CrPr.push_back(pActor);
}

void CLevel::RemoveObject_From_4CrPr(CGameObject* pObj)
{
    if (!pObj)
        return;
    auto objIt = std::find(pObjects4CrPr.begin(), pObjects4CrPr.end(), pObj);
    if (objIt != pObjects4CrPr.end())
    {
        pObjects4CrPr.erase(objIt);
    }
    auto aIt = std::find(pActors4CrPr.begin(), pActors4CrPr.end(), pObj);
    if (aIt != pActors4CrPr.end())
    {
        pActors4CrPr.erase(aIt);
    }
}

void CLevel::make_NetCorrectionPrediction()
{
    ZoneScoped;

    m_bNeed_CrPr = false;
    m_bIn_CrPr = true;
    u64 NumPhSteps = physics_world()->StepsNum();
    physics_world()->StepsNum() -= m_dwNumSteps;
    if (ph_console::g_bDebugDumpPhysicsStep && m_dwNumSteps > 10)
    {
        Msg("!!! TOO MANY PHYSICS STEPS FOR CORRECTION PREDICTION = %d !!!", m_dwNumSteps);
        m_dwNumSteps = 10;
    }
    physics_world()->Freeze();
    // setting UpdateData and determining number of PH steps from last received update
    for (CGameObject* obj : pObjects4CrPr)
    {
        if (!obj)
            continue;
        obj->PH_B_CrPr();
    }
    // first prediction from "delivered" to "real current" position
    // making enought PH steps to calculate current objects position based on their updated state
    for (u32 i = 0; i < m_dwNumSteps; i++)
    {
        physics_world()->Step();

        for (CGameObject* act : pActors4CrPr)
        {
            if (!act || act->CrPr_IsActivated())
                continue;
            act->PH_B_CrPr();
        }
    }
    for (CGameObject* obj : pObjects4CrPr)
    {
        if (!obj)
            continue;
        obj->PH_I_CrPr();
    }
    if (!InterpolationDisabled())
    {
        for (u32 i = 0; i < lvInterpSteps; i++) // second prediction "real current" to "future" position
        {
            physics_world()->Step();
        }
        for (CGameObject* obj : pObjects4CrPr)
        {
            if (!obj)
                continue;
            obj->PH_A_CrPr();
        }
    }
    physics_world()->UnFreeze();
    physics_world()->StepsNum() = NumPhSteps;

    // Перепись коррекции-предсказания у второго игрока: этот механизм писался
    // под мультиплеер и запускается каждым M_UPDATE_OBJECTS (SetNumCrSteps),
    // то есть 25 раз в секунду; каждый вызов замораживает мир физики и
    // прогоняет его на m_dwNumSteps + lvInterpSteps шагов вперёд. Сколько
    // вызовов и шагов в секунду - здесь; подозреваемый в дрожании физических
    // предметов на клиенте.
    {
        static u32 s_report_time = 0;
        static u32 s_calls = 0;
        static u32 s_steps = 0;
        ++s_calls;
        s_steps += m_dwNumSteps + (InterpolationDisabled() ? 0 : lvInterpSteps);
        if (Device.dwTimeGlobal - s_report_time >= 1000)
        {
            // ping - то, что уходит в dTime при расчёте числа шагов (M_UPDATE_OBJECTS
            // берёт GetStatistic().getPing()); wpn_events - GE_WPN_STATE_CHANGE,
            // принятых оружием за секунду (подозреваемый в дрожании HUD).
            extern u32 g_wpn_state_events;
            // ping - то, что уходит в dTime при расчёте числа шагов (M_UPDATE_OBJECTS
            // берёт GetStatistic().getPing()); wpn_events - GE_WPN_STATE_CHANGE,
            // принятых оружием за секунду (подозреваемый в дрожании HUD).
            // ObjectsNumber() в IPHWorld доступен только в DEBUG - без общего
            // счётчика активных физ. объектов, оставляем то, что есть.
            // net50: кто именно в pObjects4CrPr (на клиенте стабильно objects=1).
            Msg("~ crpr: calls=%u steps=%u in %u ms, objects=%u actors=%u ping=%u wpn_events=%u first=%s", s_calls,
                s_steps, Device.dwTimeGlobal - s_report_time, u32(pObjects4CrPr.size()), u32(pActors4CrPr.size()),
                GetStatistic().getPing(), g_wpn_state_events,
                (!pObjects4CrPr.empty() && pObjects4CrPr[0]) ? pObjects4CrPr[0]->cName().c_str() : "-");
            g_wpn_state_events = 0;
            s_report_time = Device.dwTimeGlobal;
            s_calls = 0;
            s_steps = 0;
        }
    }

    m_dwNumSteps = 0;
    m_bIn_CrPr = false;
    pObjects4CrPr.clear();
    pActors4CrPr.clear();
}

u32 CLevel::GetInterpolationSteps() { return lvInterpSteps; }
void CLevel::UpdateDeltaUpd(u32 LastTime)
{
    u32 CurrentDelta = LastTime - m_dwLastNetUpdateTime;
    if (CurrentDelta < m_dwDeltaUpdate)
        CurrentDelta = iFloor(float(m_dwDeltaUpdate * 10 + CurrentDelta) / 11);
    m_dwLastNetUpdateTime = LastTime;
    m_dwDeltaUpdate = CurrentDelta;
    if (0 == g_cl_lvInterp)
        ReculcInterpolationSteps();
    else if (g_cl_lvInterp > 0)
    {
        lvInterpSteps = iCeil(g_cl_lvInterp / fixed_step);
    }
}

void CLevel::ReculcInterpolationSteps()
{
    lvInterpSteps = iFloor(float(m_dwDeltaUpdate) / (fixed_step * 1000));
    if (lvInterpSteps > 60)
        lvInterpSteps = 60;
    if (lvInterpSteps < 3)
        lvInterpSteps = 3;
}

bool CLevel::InterpolationDisabled() { return g_cl_lvInterp < 0; }
void CLevel::PhisStepsCallback(u32 Time0, u32 Time1)
{
    if (!Level().game)
        return;
    if (GameID() == eGameIDSingle)
        return;
    //#pragma todo("Oles to all: highly inefficient and slow!!!")
    // fixed (Andy)
    /*
    for (xr_vector<IGameObject*>::iterator O=Level().Objects.objects.begin(); O!=Level().Objects.objects.end(); ++O)
    {
    if( smart_cast<CActor*>((*O)){
    CActor* pActor = smart_cast<CActor*>(*O);
    if (!pActor || pActor->Remote()) continue;
    pActor->UpdatePosStack(Time0, Time1);
    }
    };
    */
}

void CLevel::SetNumCrSteps(u32 NumSteps)
{
    m_bNeed_CrPr = true;

    // net85: число шагов коррекции считается из dTime = timeServer - timeReceive
    // + ping, то есть из оценки серверного времени. Стоит этой оценке дёрнуться
    // (а она дёргается: строки "clock reset" с дрейфом в 5-13 секунд), и dTime
    // превращается в секунды, а CalcNumSteps - в сотни ПОЛНЫХ шагов мира физики
    // внутри одного кадра. Замер у клиента сразу после броска гранаты:
    // "crpr: calls=1 steps=153 in 1514 ms" при обычных ~11 шагах на вызов, кадр
    // 1.5 с целиком в игровой логике, и следом второй такой же - длинный кадр
    // снова увеличивает дрейф. Это и есть "фриз на взрыве": взрыв лишь делает
    // первый кадр дорогим, а в секунды его растягивает эта петля.
    //
    // Ограничение в коде было и раньше, но только под ключом отладки
    // (g_bDebugDumpPhysicsStep в make_NetCorrectionPrediction), то есть в релизе
    // число шагов не ограничено ничем. Предсказание дальше 10 шагов (0.2 с) и
    // так бессмысленно: за ним придёт следующий апдейт.
    constexpr u32 max_correction_steps = 10;
    if (NumSteps > max_correction_steps)
    {
        static u32 s_last_report = 0;
        if (Device.dwTimeGlobal - s_last_report > 1000)
        {
            s_last_report = Device.dwTimeGlobal;
            Msg("~ crpr: %u correction steps requested, clamped to %u (server time estimate jumped?)", NumSteps,
                max_correction_steps);
        }
        NumSteps = max_correction_steps;
    }

    if (m_dwNumSteps > NumSteps)
        return;
    m_dwNumSteps = NumSteps;
}

ALife::_TIME_ID CLevel::GetStartGameTime() { return (game->GetStartGameTime()); }

ALife::_TIME_ID CLevel::GetGameTime() { return (game->GetGameTime()); }

ALife::_TIME_ID CLevel::GetEnvironmentGameTime() const
{
    if (!game)
        return 0;
    return (game->GetEnvironmentGameTime());
}

u8 CLevel::GetDayTime()
{
    u32 dummy32, hours;
    GetGameDateTime(dummy32, dummy32, dummy32, hours, dummy32, dummy32, dummy32);
    VERIFY(hours < 256);
    return u8(hours);
}

float CLevel::GetGameDayTimeSec() { return (float(s64(GetGameTime() % (24 * 60 * 60 * 1000))) / 1000.f); }

u32 CLevel::GetGameDayTimeMS() { return (u32(s64(GetGameTime() % (24 * 60 * 60 * 1000)))); }

float CLevel::GetEnvironmentGameDayTimeSec() const
{
    return (float(s64(GetEnvironmentGameTime() % (24 * 60 * 60 * 1000))) / 1000.f);
}

void CLevel::GetGameDateTime(u32& year, u32& month, u32& day, u32& hours, u32& mins, u32& secs, u32& milisecs)
{
    split_time(GetGameTime(), year, month, day, hours, mins, secs, milisecs);
}

float CLevel::GetGameTimeFactor()
{
    return game->GetGameTimeFactor();
}

void CLevel::SetGameTimeFactor(const float fTimeFactor)
{
    game->SetGameTimeFactor(fTimeFactor);
}

void CLevel::SetGameTimeFactor(ALife::_TIME_ID GameTime, const float fTimeFactor)
{
    game->SetGameTimeFactor(GameTime, fTimeFactor);
}

float CLevel::GetEnvironmentTimeFactor() const
{
    if (!game)
        return 0.0f;
    return game->GetEnvironmentGameTimeFactor();
}

void CLevel::SetEnvironmentTimeFactor(const float fTimeFactor)
{
    if (!game)
        return;
    game->SetEnvironmentGameTimeFactor(fTimeFactor);
}

void CLevel::SetEnvironmentGameTimeFactor(u64 const& GameTime, float const& fTimeFactor)
{
    if (!game)
        return;
    game->SetEnvironmentGameTimeFactor(GameTime, fTimeFactor);
}

bool CLevel::IsServer()
{
    if (!Server || IsDemoPlayStarted())
        return false;
    return true;
}

bool CLevel::IsClient()
{
    if (IsDemoPlayStarted())
        return true;
    if (Server)
        return false;
    return true;
}

void CLevel::OnAlifeSimulatorUnLoaded()
{
    MapManager().ResetStorage();
    GameTaskManager().ResetStorage();
}

void CLevel::OnAlifeSimulatorLoaded()
{
    MapManager().ResetStorage();
    GameTaskManager().ResetStorage();
}

void CLevel::OnSessionTerminate(pcstr reason) { MainMenu()->OnSessionTerminate(reason); }
u32 GameID() { return Game().Type(); }
CZoneList* CLevel::create_hud_zones_list()
{
    hud_zones_list = xr_new<CZoneList>();
    hud_zones_list->clear();
    return hud_zones_list;
}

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
