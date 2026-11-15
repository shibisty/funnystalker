#include "pch_script.h"
#include "objects/base/bp_check.h" // net1301
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "objects/base/component.h" // net1228: bp_info
#include "objects/base/GameObject.h"
#include "ui/rml_game.h" // net971
#include "effects/event_particles.h" // net409
#include "effects/world_fire.h" // net412
#include "effects/EffectorBobbing.h" // net461
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"
#include "Engine/xrEngine/CustomHUD.h"
#include "Engine/xrEngine/FDemoRecord.h"
#include "Engine/xrEngine/FDemoPlay.h"
#include "xrMessages.h"
#include "server/xrServer.h"
#include "level/Level.h"
#include "Engine/xrEngine/script/script_debugger.hpp"
#include "debug/ai/ai_debug.h"
#include "alife/alife_simulator.h"
#include "xrServer_Objects_ALife.h"
#include "game/game_cl_base.h"
#include "game/game_cl_single.h"
#include "game/game_sv_single.h"
#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "actor/Actor.h"
#include "actor/Actor_Flags.h"
#include "zones/CustomZone.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "Engine/xrEngine/script/script_profiler.hpp"
#include "Engine/xrEngine/script/script_process.hpp"
#include "xrServer_Objects.h"
#include "ui/UIMainIngameWnd.h"
#include "Engine/Physics/xrPhysics/IPHWorld.h"
#include "level/save/autosave_manager.h"
#include "ai/ai_space.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "utils/date_time.h"
#include "ai/mt_config.h"
#include "ui/UIOptConCom.h"
#include "ui/game/UIGameSP.h"
#include "ui/UIActorMenu.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Engine/UI/xrUI/ui_styles.h"
#include "effects/zone_effector.h"
#include "gameplay/tasks/GameTask.h"
#include "ui/MainMenu.h"
#include "alife/saved_game_wrapper.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Core/xrCore/net/NET_Messages.h"

#include "effects/CameraLook.h"
#include "physics/character/character_hit_animations_params.h"
#include "inventory/upgrades/inventory_upgrade_manager.h"

#include "debug/ai/ai_debug_variables.h"
#include "Engine/Physics/xrPhysics/console_vars.h"
#include "gameplay/tasks/GametaskManager.h"

#ifdef DEBUG
#include "debug/PHDebug.h"
#include "ui/UIDebugFonts.h"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "debug/ai/LevelGraphDebugRender.hpp"
#include "physics/character/CharacterPhysicsSupport.h"
#endif // DEBUG

#include "Engine/xrEngine/world/World.h" // net372
extern int g_jump_buffer_ms;         // net374 (actor/Actor_Movement.cpp)
extern int g_air_crouch;             // net375 (actor/Actor_Movement.cpp)
extern XRGAMEPLAY_DATA int g_alife_freecam;          // net492 (alife/alife_update_manager.cpp)
#include "mp/core/role.h"          // net372
#include "mp/client/intents.h"     // net372
#include "alife/alife_online_prefetch.h" // net918: res_prefetch_ahead
extern XRGAMEPLAY_DATA int g_snd_defer; // net919: ai/sound/sound_player.cpp
extern XRGAMEPLAY_DATA int g_hud_precache; // net921: items/hud/player_hud.cpp

extern XRGAMEPLAY_DATA string_path g_last_saved_game; // net1241 (G1b): определение - console/console_vars.cpp (механизм)

#ifdef DEBUG
extern XRGAMEPLAY_DATA float air_resistance_epsilon;
#endif // #ifdef DEBUG

extern void show_smart_cast_stats();
extern void clear_smart_cast_stats();
extern void release_smart_cast_stats();

extern XRGAMEPLAY_DATA u64 g_qwStartGameTime;
extern u64 g_qwEStartGameTime;

ENGINE_API
extern float psHUD_FOV;
extern float psSqueezeVelocity;
extern XRGAMEPLAY_DATA int psLUA_GCSTEP;
extern XRGAMEPLAY_DATA int psLUA_GCTIMEOUT;
extern XRGAMEPLAY_DATA u32 ps_lua_gc_method;
extern XRGAMEPLAY_DATA int g_auto_ammo_unload;
extern int g_p2_respawn_at_start; // net129, game_sv_single.cpp
extern float g_sdk_throw_speed;   // net130, xrGame.cpp
extern XRGAMEPLAY_DATA float g_hud_switch_speed;  // net258, player_hud.cpp
extern int g_cam_trace; // net676, ActorCameras.cpp
extern XRGAMEPLAY_DATA float g_hud_reload_speed;  // net651, player_hud.cpp
extern XRGAMEPLAY_DATA int g_hud_fast_switch;     // net258, player_hud.cpp
extern int g_net_car_delay;       // net262, Car.cpp

extern int x_m_x;
extern int x_m_z;
extern BOOL net_cl_inputguaranteed;
extern BOOL net_sv_control_hit;
extern int g_dwInputUpdateDelta;
#ifdef DEBUG
extern BOOL g_ShowAnimationInfo;
#endif // DEBUG
extern BOOL g_bShowHitSectors;
// extern	BOOL	g_bDebugDumpPhysicsStep	;
extern XRGAMEPLAY_DATA ESingleGameDifficulty g_SingleGameDifficulty;
//-----------------------------------------------------------
extern XRGAMEPLAY_DATA float g_fTimeFactor;
extern BOOL b_toggle_weapon_aim;

extern XRGAMEPLAY_DATA float g_smart_cover_factor;
extern XRGAMEPLAY_DATA int g_upgrades_log;
extern XRGAMEPLAY_DATA float g_smart_cover_animation_speed_factor;

extern XRGAMEPLAY_DATA BOOL g_ai_use_old_vision;
extern XRGAMEPLAY_DATA float g_aim_predict_time; // net1241 (G1b): определение - console/console_vars.cpp (механизм)
int g_keypress_on_start = 1;

ENGINE_API extern float g_console_sensitive;

//Alundaio
extern BOOL g_ai_die_in_anomaly;
int g_inv_highlight_equipped = 0;
//-Alundaio

int g_first_person_death = 0;
extern XRGAMEPLAY_DATA int g_normalize_mouse_sens; // net1241 (G1b): определение - console/console_vars.cpp (механизм)
extern XRGAMEPLAY_DATA int g_normalize_upgrade_mouse_sens;

void register_net_console_commands(); // console_commands_net.cpp
//-----------------------------------------------------------

BOOL g_bCheckTime = FALSE;
int net_cl_inputupdaterate = 50;
extern XRGAMEPLAY_DATA Flags32 g_mt_config; // net1241 (G1b): определение - console/console_vars.cpp (механизм)
#ifdef DEBUG
extern XRGAMEPLAY_DATA Flags32 dbg_net_Draw_Flags;
#endif

#ifdef DEBUG
extern XRGAMEPLAY_DATA BOOL g_bDebugNode; // net1241 (G1b): определение - console/console_vars.cpp (механизм)
extern XRGAMEPLAY_DATA u32 g_dwDebugNodeSource;
extern XRGAMEPLAY_DATA u32 g_dwDebugNodeDest;
extern XRGAMEPLAY_DATA BOOL g_bDrawBulletHit;
extern BOOL g_bDrawFirstBulletCrosshair;

float debug_on_frame_gather_stats_frequency = 0.f;
#endif
#ifdef DEBUG
extern XRGAMEPLAY_DATA pstr dbg_stalker_death_anim;
extern XRGAMEPLAY_DATA BOOL b_death_anim_velocity;
extern XRGAMEPLAY_DATA BOOL death_anim_debug;
extern XRGAMEPLAY_DATA BOOL dbg_imotion_draw_skeleton;
extern XRGAMEPLAY_DATA BOOL dbg_imotion_draw_velocity;
extern XRGAMEPLAY_DATA BOOL dbg_imotion_collide_debug;
extern XRGAMEPLAY_DATA float dbg_imotion_draw_velocity_scale;
#endif
extern XRGAMEPLAY_DATA int g_AI_inactive_time; // net1241 (G1b): определение - console/console_vars.cpp (механизм)
extern XRGAMEPLAY_DATA Flags32 g_uCommonFlags;
enum E_COMMON_FLAGS
{
    flAiUseTorchDynamicLights = 1
};

const xr_token lua_gc_method_token[] =
{
    { "gc_disable", 0 },
    { "gc_step", 1 },
    { "gc_timeout", 2 },
    { "gc_full", 3 },
    { nullptr, -1 }
};

CUIOptConCom g_OptConCom;

static void full_memory_stats()
{
    Memory.mem_compact();
    u32 m_base = 0, c_base = 0, m_lmaps = 0, c_lmaps = 0;
    GEnv.Render->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);
    log_vminfo();
    size_t _process_heap = ::Memory.mem_usage();
    const auto [_eco_strings_bytes, _eco_strings_count] = g_pStringContainer->stat_economy();
    int _eco_smem = (int)g_pSharedMemoryContainer->stat_economy();
    Msg("* [ render ]: textures[%d K]", (m_base + m_lmaps) / 1024);
    Msg("* [ x-ray  ]: process heap[%u K]", _process_heap / 1024);
    Msg("* [ x-ray  ]: shared strings: memory[%ld K], count[%lu]", _eco_strings_bytes / 1024, _eco_strings_count);
    Msg("* [ x-ray  ]: shared memory[%ld K]", _eco_smem);
#ifdef FS_DEBUG
    Msg("* [ x-ray  ]: file mapping: memory[%d K], count[%d]", g_file_mapped_memory / 1024, g_file_mapped_count);
    dump_file_mappings();
#endif
}

// net1301: сводка bp_check (objects/base/bp_check.h)
class CCC_BpCheckReport : public IConsole_Command
{
public:
    CCC_BpCheckReport(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override { gameplay::bp_check::report(); }
};

class CCC_MemStats : public IConsole_Command
{
public:
    CCC_MemStats(LPCSTR N) : IConsole_Command(N)
    {
        bEmptyArgsHandled = TRUE;
        xrDebug::SetOutOfMemoryCallback(full_memory_stats);
    };
    virtual void Execute(LPCSTR args) { full_memory_stats(); }
};

class CCC_GameDifficulty : public CCC_Token
{
public:
    CCC_GameDifficulty(LPCSTR N) : CCC_Token(N, (u32*)&g_SingleGameDifficulty, difficulty_type_token){};
    virtual void Execute(LPCSTR args)
    {
        CCC_Token::Execute(args);
        if (g_pGameLevel && Level().game)
        {
            //#ifndef	DEBUG
            if (GameID() != eGameIDSingle)
            {
                Msg("For this game type difficulty level is disabled.");
                return;
            };
            //#endif

            game_cl_Single* game = smart_cast<game_cl_Single*>(Level().game);
            VERIFY(game);
            game->OnDifficultyChanged();
        }
    }
    virtual void Info(TInfo& I) { xr_strcpy(I, "game difficulty"); }
};

class CCC_GameLanguage : public CCC_Token
{
public:
    CCC_GameLanguage(pcstr N) : CCC_Token(N, (u32*)&CStringTable::LanguageID, nullptr) {}

    void Execute(pcstr args) override
    {
        CCC_Token::Execute(args);
        StringTable().ReloadLanguage();

        Device.seqUIReset.Process();

        if (!g_pGameLevel)
            return;

        for (u16 id = 0; id < 0xffff; id++)
        {
            IGameObject* gameObj = Level().Objects.net_Find(id);
            if (gameObj)
            {
                if (CInventoryItem* invItem = gameObj->cast_inventory_item())
                    invItem->ReloadNames();
            }
        }
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = StringTable().GetLanguagesToken();
        if(!tokens) // Prevent failure without usage Nifty counters
        {
            Msg("GetToken: token missing");
            StringTable().Destroy();
            StringTable().Init();

            tokens = StringTable().GetLanguagesToken();
        }
        return CCC_Token::GetToken();
    }
};

#ifdef DEBUG
class CCC_ALifePath : public IConsole_Command
{
public:
    CCC_ALifePath(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if (!ai().get_level_graph())
            Msg("! there is no graph!");
        else
        {
            int id1 = -1, id2 = -1;
            sscanf(args, "%d %d", &id1, &id2);
            if ((-1 != id1) && (-1 != id2))
                if (_max(id1, id2) > (int)ai().game_graph().header().vertex_count() - 1)
                    Msg("! there are only %d vertexes!", ai().game_graph().header().vertex_count());
                else if (_min(id1, id2) < 0)
                    Msg("! invalid vertex number (%d)!", _min(id1, id2));
                else
                {
                    //						Sleep				(1);
                    //						CTimer				timer;
                    //						timer.Start			();
                    //						float				fValue = ai().m_tpAStar->ffFindMinimalPath(id1,id2);
                    //						Msg					("* %7.2f[%d] : %11I64u cycles (%.3f
                    // microseconds)",fValue,ai().m_tpAStar->m_tpaNodes.size(),timer.GetElapsed_ticks(),timer.GetElapsed_ms()*1000.f);
                }
            else
                Msg("! not enough parameters!");
        }
    }
};
#endif // DEBUG

// net372 (W3): ветер вручную для проверок - как он влияет на обломки, траву, звук.
// world_wind <м/с> [куда дует, град] [порывы 0..1] - поле -1 или auto - от погоды;
// world_wind auto - всё от погоды. У сервера (и listen-хоста) - сразу в мир, у
// клиента - намерение серверу (мир у сервера; назад приходит в пакете времени).
// net415 (F7): огонь для проверок. fire_ignite [радиус, м] - поджечь траву там, куда смотришь (луч по статике до
// 60 м; не попал - под ногами), радиус 0,5..4 (по умолчанию 2); fire_clear - погасить всё. У сервера и хоста -
// сразу, у клиента - намерение серверу (огонь живёт у сервера)
class CCC_FireIgnite : public IConsole_Command
{
public:
    CCC_FireIgnite(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(LPCSTR args) override
    {
        if (!g_pGameLevel)
            return;
        float radius = 2.f;
        if (args && *args)
            sscanf(args, "%f", &radius);
        radius = std::clamp(radius, 0.5f, 4.f);
        Fvector point;
        collide::rq_result r;
        if (Level().ObjectSpace.RayPick(
                Device.vCameraPosition, Device.vCameraDirection, 60.f, collide::rqtStatic, r, nullptr))
            point.mad(Device.vCameraPosition, Device.vCameraDirection, r.range);
        else if (CActor* actor = Actor())
            point = actor->Position();
        else
            return;
        if (OnServer())
        {
            fire_world::ignite(point, radius);
            Msg("- fire_ignite: [%.1f,%.1f,%.1f] r=%.1f", point.x, point.y, point.z, radius);
            return;
        }
        if (const std::optional<mp::ClientView> client = mp::as_client())
            if (CActor* actor = Actor())
                mp::client::world_fire(
                    *client, *actor, mp::protocol::WorldFireIntent{mp::protocol::FireOp::ignite, point, radius});
    }
    void Info(TInfo& I) override { xr_strcpy(I, "[radius m 0.5..4] - set grass on fire where you look (tests)"); }
};

class CCC_FireClear : public IConsole_Command
{
public:
    CCC_FireClear(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(LPCSTR) override
    {
        if (!g_pGameLevel)
            return;
        if (OnServer())
        {
            fire_world::clear();
            return;
        }
        if (const std::optional<mp::ClientView> client = mp::as_client())
            if (CActor* actor = Actor())
                mp::client::world_fire(*client, *actor, mp::protocol::WorldFireIntent{mp::protocol::FireOp::clear});
    }
    void Info(TInfo& I) override { xr_strcpy(I, "put out all world fire (tests)"); }
};

class CCC_WorldWind : public IConsole_Command
{
public:
    CCC_WorldWind(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(LPCSTR args) override
    {
        world::WindOverride ov;
        if (args && *args && !strstr(args, "auto"))
        {
            float v[3] = { -1.f, -1.f, -1.f };
            sscanf(args, "%f %f %f", &v[0], &v[1], &v[2]);
            ov.speed = v[0] >= 0.f ? std::min(v[0], 60.f) : -1.f;
            ov.heading_deg = v[1] >= 0.f ? std::fmod(v[1], 360.f) : -1.f;
            ov.gust = v[2] >= 0.f ? std::min(v[2], 1.f) : -1.f;
        }
        else if (!args || !*args)
        {
            TStatus s;
            GetStatus(s);
            Msg("- world_wind: %s", s);
            return;
        }
        world::instance().set_wind_override(ov); // у клиента - сразу, сервер подтвердит пакетом времени
        if (const std::optional<mp::ClientView> client = mp::as_client())
            if (CActor* actor = Actor())
                mp::client::world_wind(*client, *actor, mp::protocol::WorldWindIntent{ ov.speed, ov.heading_deg, ov.gust });
        Msg("- world_wind: speed=%.1f heading=%.0f gust=%.2f (-1 - от погоды)", ov.speed, ov.heading_deg, ov.gust);
    }
    void Save(IWriter*) override {} // только на время проверки
    void GetStatus(TStatus& S) override
    {
        const world::WindOverride& ov = world::instance().wind_override();
        const world::State& st = world::instance().state();
        xr_sprintf(S, "%s: now %.1f m/s (mean %.1f) heading %.0f", ov.active() ? "manual" : "auto", st.wind_speed,
            st.wind_mean, std::fmod(st.wind_direction * 57.2958f + 360.f, 360.f));
    }
    void Info(TInfo& I) override
    {
        xr_strcpy(I, "<m/s> [heading deg] [gust 0..1] | auto - wind for tests (-1 field = from weather)");
    }
};

class CCC_ALifeTimeFactor : public IConsole_Command
{
public:
    CCC_ALifeTimeFactor(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        float id1 = 0.0f;
        sscanf(args, "%f", &id1);
        if (id1 < EPS_L)
            Msg("Invalid time factor! (%.4f)", id1);
        else
        {
            if (!OnServer())
                return;

            Level().SetGameTimeFactor(id1);
        }
    }

    virtual void Save(IWriter* F){};
    void GetStatus(TStatus& S) override
    {
        if (!g_pGameLevel)
            return;

        float v = Level().GetGameTimeFactor();
        xr_sprintf(S, sizeof(S), "%3.5f", v);
        while (xr_strlen(S) && ('0' == S[xr_strlen(S) - 1]))
            S[xr_strlen(S) - 1] = 0;
    }
    virtual void Info(TInfo& I)
    {
        if (!OnServer())
            return;
        float v = Level().GetGameTimeFactor();
        xr_sprintf(I, sizeof(I), " value = %3.5f", v);
    }
    virtual void fill_tips(vecTips& tips, u32 mode)
    {
        if (!OnServer())
            return;
        float v = Level().GetGameTimeFactor();

        TStatus str;
        xr_sprintf(str, sizeof(str), "%3.5f  (current)  [0.0,1000.0]", v);
        tips.push_back(str);
        IConsole_Command::fill_tips(tips, mode);
    }
};

class CCC_ALifeSwitchDistance : public IConsole_Command
{
public:
    CCC_ALifeSwitchDistance(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if ((GameID() == eGameIDSingle) && ai().get_alife())
        {
            float id1 = 0.0f;
            sscanf(args, "%f", &id1);
            if (id1 < 2.0f)
                Msg("Invalid online distance! (%.4f)", id1);
            else
            {
                NET_Packet P;
                P.w_begin(M_SWITCH_DISTANCE);
                P.w_float(id1);
                Level().Send(P, net_flags(TRUE, TRUE));
            }
        }
        else
            Log("!Not a single player game!");
    }
};

class CCC_ALifeProcessTime : public IConsole_Command
{
public:
    CCC_ALifeProcessTime(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if ((GameID() == eGameIDSingle) && ai().get_alife())
        {
            game_sv_Single* tpGame = smart_cast<game_sv_Single*>(Level().Server->GetGameState());
            VERIFY(tpGame);
            int id1 = 0;
            sscanf(args, "%d", &id1);
            if (id1 < 1)
                Msg("Invalid process time! (%d)", id1);
            else
                tpGame->alife().set_process_time(id1);
        }
        else
            Log("!Not a single player game!");
    }
};

class CCC_ALifeObjectsPerUpdate : public IConsole_Command
{
public:
    CCC_ALifeObjectsPerUpdate(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if ((GameID() == eGameIDSingle) && ai().get_alife())
        {
            game_sv_Single* tpGame = smart_cast<game_sv_Single*>(Level().Server->GetGameState());
            VERIFY(tpGame);
            int id1 = 0;
            sscanf(args, "%d", &id1);
            tpGame->alife().objects_per_update(id1);
        }
        else
            Log("!Not a single player game!");
    }
};

class CCC_ALifeSwitchFactor : public IConsole_Command
{
public:
    CCC_ALifeSwitchFactor(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if ((GameID() == eGameIDSingle) && ai().get_alife())
        {
            game_sv_Single* tpGame = smart_cast<game_sv_Single*>(Level().Server->GetGameState());
            VERIFY(tpGame);
            float id1 = 0;
            sscanf(args, "%f", &id1);
            clamp(id1, .1f, 1.f);
            tpGame->alife().set_switch_factor(id1);
        }
        else
            Log("!Not a single player game!");
    }
};

//-----------------------------------------------------------------------
class CCC_DemoRecord : public IConsole_Command
{
public:
    CCC_DemoRecord(LPCSTR N) : IConsole_Command(N) {}
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel) // level not loaded
        {
            Log("Demo Record is disabled when level is not loaded.");
            return;
        }

        Console->Hide();

        // close main menu if it is open
        if (MainMenu()->IsActive())
            MainMenu()->Activate(false);

        pstr fn_;
        STRCONCAT(fn_, args, ".xrdemo");
        string_path fn;
        FS.update_path(fn, "$game_saves$", fn_);

        g_pGameLevel->Cameras().AddCamEffector(xr_new<CDemoRecord>(fn));
    }
};

class CCC_DemoRecordSetPos : public CCC_Vector3
{
    static Fvector p;

public:
    CCC_DemoRecordSetPos(LPCSTR N)
        : CCC_Vector3(N, &p, Fvector().set(-FLT_MAX, -FLT_MAX, -FLT_MAX), Fvector().set(FLT_MAX, FLT_MAX, FLT_MAX)){};
    virtual void Execute(LPCSTR args)
    {
#ifndef DEBUG
// if (GameID() != eGameIDSingle)
//{
//	Msg("For this game type Demo Record is disabled.");
//	return;
//};
#endif
        CDemoRecord::GetGlobalPosition(p);
        CCC_Vector3::Execute(args);
        CDemoRecord::SetGlobalPosition(p);
    }
    virtual void Save(IWriter* F) { ; }
};
Fvector CCC_DemoRecordSetPos::p = {0, 0, 0};

class CCC_DemoPlay : public IConsole_Command
{
public:
    CCC_DemoPlay(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args)
    {
#ifndef DEBUG
// if (GameID() != eGameIDSingle)
//{
//	Msg("For this game type Demo Play is disabled.");
//	return;
//};
#endif
        if (0 == g_pGameLevel)
        {
            Msg("! There are no level(s) started");
        }
        else
        {
            Console->Hide();
            string_path fn;
            u32 loops = 0;
            pstr comma = strchr(const_cast<pstr>(args), ',');
            if (comma)
            {
                loops = atoi(comma + 1);
                *comma = 0; //. :)
            }
            strconcat(sizeof(fn), fn, args, ".xrdemo");
            FS.update_path(fn, "$game_saves$", fn);
            g_pGameLevel->Cameras().AddCamEffector(xr_new<CDemoPlay>(fn, 1.0f, loops));
        }
    }
};

// net1267: предмет с онлайновым родителем - как alife():create (alife/alife_simulator_script.cpp)
CSE_Abstract* CALifeSimulator__spawn_item2(CALifeSimulator* self, LPCSTR section, const Fvector& position,
    u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id, ALife::_OBJECT_ID id_parent);

class CCC_Spawn : public IConsole_Command
{
public:
    CCC_Spawn(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        if (!g_pGameLevel)
            return;

        if (!IsGameTypeSingle())
        {
            Log("Spawn command is available only in singleplayer mode.");
            return;
        }

        if (!pSettings->section_exist(args))
        {
            Msg("! Section [%s] doesn't exist...", args);
            return;
        }

        Fvector pos = Actor()->Position();
        // net1266: предмет инвентаря - сразу в инвентарь актёра через A-Life (как alife():create(..., actor:id())):
        // раньше ложился актёру под ноги локальным объектом - не видно, и после загрузки сейва пропадал
        if (pSettings->line_exist(args, "inv_weight") && OnServer() && ai().get_alife())
        {
            u32 lvid = Actor()->ai_location().level_vertex_id();
            if (!ai().level_graph().valid_vertex_id(lvid))
                lvid = ai().level_graph().vertex_id(pos);
            if (ai().level_graph().valid_vertex_id(lvid))
            {
                const GameGraph::_GRAPH_ID gvid = ai().cross_table().vertex(lvid).game_vertex_id();
                auto& alife = *const_cast<CALifeSimulator*>(ai().get_alife());
                // net1267: путь alife():create - у онлайнового родителя spawn_item только завёл бы ребёнка в A-Life, а сервер
                // о нём не узнал (verify_entity: ребёнок актёра не найден в карте сервера); нужен Process_spawn пакетом
                CSE_Abstract* e = CALifeSimulator__spawn_item2(&alife, args, pos, lvid, gvid, Actor()->ID());
                Msg("* g_spawn: [%s] -> actor inventory, id %u", args, e ? u32(e->ID) : u32(-1));
                return;
            }
        }
        Level().g_cl_Spawn(args, 0xff, M_SPAWN_OBJECT_LOCAL, pos);
    }

    void Info(TInfo& I) override
    {
        xr_strcpy(I, "valid name of an entity or item that can be spawned");
    }
};

// net253: транспорт рядом с актёром - перед ним, на земле (g_spawn ставит в актёра и есть
// только вне MASTER_GOLD). net254: спавн - на сервере через ALife (сервер не принимает
// M_SPAWN от удалённого клиента - прогон 26.09 с -headless: команда клиента ушла в никуда);
// у удалённого клиента команда только сообщает, что делать.
bool dev_spawn_vehicle(CActor& actor, pcstr section, float dist, float side, const Fvector& look)
{
    if (!pSettings->section_exist(section))
    {
        Msg("! g_spawn_vehicle: section [%s] doesn't exist", section);
        return false;
    }
    if (!OnServer() || !ai().get_alife())
    {
        Msg("! g_spawn_vehicle: this process is a client of a remote server - spawn on the server: "
            "-spawn_vehicle %s in its command line", section);
        return false;
    }
    clamp(dist, 2.f, 50.f);
    Fvector dir = look;
    dir.y = 0.f;
    if (dir.square_magnitude() < EPS)
        dir.set(0.f, 0.f, 1.f);
    dir.normalize();
    Fvector right;
    right.crossproduct(Fvector().set(0.f, 1.f, 0.f), dir);
    Fvector pos = actor.Position();
    pos.mad(dir, dist).mad(right, side);
    // земля под точкой: луч сверху по статике
    Fvector from = pos;
    from.y += 5.f;
    collide::rq_result R;
    if (Level().ObjectSpace.RayPick(from, Fvector().set(0.f, -1.f, 0.f), 20.f, collide::rqtStatic, R, nullptr))
        pos.y = from.y - R.range;
    pos.y += 0.5f;
    u32 lvid = actor.ai_location().level_vertex_id();
    if (!ai().level_graph().valid_vertex_id(lvid))
        lvid = ai().level_graph().vertex_id(actor.Position());
    if (!ai().level_graph().valid_vertex_id(lvid))
    {
        Msg("! g_spawn_vehicle: actor is off the level graph");
        return false;
    }
    const GameGraph::_GRAPH_ID gvid = ai().cross_table().vertex(lvid).game_vertex_id();
    auto& alife = *const_cast<CALifeSimulator*>(ai().get_alife());
    CSE_Abstract* e = alife.spawn_item(section, pos, lvid, gvid, u16(-1));
    Msg("* g_spawn_vehicle: [%s] at [%.1f,%.1f,%.1f], id %u", section, pos.x, pos.y, pos.z, e ? u32(e->ID) : u32(-1));
    return e != nullptr;
}

class CCC_SpawnVehicle : public IConsole_Command
{
public:
    CCC_SpawnVehicle(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        if (!g_pGameLevel || !Actor())
            return;
        string256 section{};
        float dist = 6.f;
        if (sscanf(args, "%255s %f", section, &dist) < 1)
        {
            Msg("! g_spawn_vehicle: section required");
            return;
        }
        dev_spawn_vehicle(*Actor(), section, dist, 0.f, Device.vCameraDirection);
    }

    void Info(TInfo& I) override { xr_strcpy(I, "vehicle section [distance, m] - spawn in front of the actor"); }
};

class CCC_SpawnToInventory : public IConsole_Command
{
public:
    CCC_SpawnToInventory(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        if (!g_pGameLevel)
            return;

        if (!IsGameTypeSingle())
        {
            Log("Spawn command is available only in singleplayer mode.");
            return;
        }

        if (!pSettings->section_exist(args))
        {
            Msg("! Section [%s] doesn't exist...", args);
            return;
        }

        Level().spawn_item(args, Actor()->Position(), false, Actor()->ID());
    }

    void Info(TInfo& I) override
    {
        xr_strcpy(I, "valid name of an item that can be spawned");
    }
};
// helper functions --------------------------------------------

bool valid_saved_game_name(LPCSTR file_name)
{
    LPCSTR I = file_name;
    LPCSTR E = file_name + xr_strlen(file_name);
    for (; I != E; ++I)
    {
        if (!strchr("/" DELIMITER ":*?\"<>|^()[]%", *I))
            continue;

        return (false);
    };

    return (true);
}

void get_files_list(xr_vector<shared_str>& files, LPCSTR dir, LPCSTR file_ext)
{
    VERIFY(dir && file_ext);
    files.clear();

    FS_Path* P = FS.get_path(dir);
    P->m_Flags.set(FS_Path::flNeedRescan, TRUE);
    FS.m_Flags.set(CLocatorAPI::flNeedCheck, TRUE);
    FS.rescan_pathes();

    LPCSTR fext;
    STRCONCAT(fext, "*", file_ext);

    FS_FileSet files_set;
    FS.file_list(files_set, dir, FS_ListFiles, fext);
    u32 len_str_ext = xr_strlen(file_ext);

    auto itb = files_set.begin();
    auto ite = files_set.end();

    for (; itb != ite; ++itb)
    {
        LPCSTR fn_ext = (*itb).name.c_str();
        VERIFY(xr_strlen(fn_ext) > len_str_ext);
        string_path fn;
        strncpy_s(fn, sizeof(fn), fn_ext, xr_strlen(fn_ext) - len_str_ext);
        files.push_back(fn);
    }
    FS.m_Flags.set(CLocatorAPI::flNeedCheck, FALSE);
}

#include "ui/game/UIGameCustom.h"
#include "debug/ai/ai_trace.h"

class CCC_ALifeSave : public IConsole_Command
{
public:
    CCC_ALifeSave(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
#if 0
        if (!Level().autosave_manager().ready_for_autosave()) {
            Msg		("! Cannot save the game right now!");
            return;
        }
#endif
        if (!IsGameTypeSingle())
        {
            Msg("for single-mode only");
            return;
        }
        if (!g_actor || !Actor()->g_Alive())
        {
            Msg("cannot make saved game because actor is dead :(");
            return;
        }

        // net925/926: stat_memory (чистка строк, обход текстур, сброс реестра, ~80 мс) при сохранении убран -
        // это сводка в лог, сохранению она не нужна (по запросу - команда stat_memory)

        string_path S, S1;
        S[0] = 0;
        strncpy_s(S, sizeof(S), args, MAX_PATH - 1);

#ifdef DEBUG
        CTimer timer;
        timer.Start();
#endif
        if (!xr_strlen(S))
        {
            strconcat(sizeof(S), S, Core.UserName, " - ", "quicksave");
            NET_Packet net_packet;
            net_packet.w_begin(M_SAVE_GAME);
            net_packet.w_stringZ(S);
            net_packet.w_u8(0);
            Level().Send(net_packet, net_flags(TRUE));
        }
        else
        {
            if (!valid_saved_game_name(S))
            {
                Msg("! Save failed: invalid file name - %s", S);
                return;
            }

            NET_Packet net_packet;
            net_packet.w_begin(M_SAVE_GAME);
            net_packet.w_stringZ(S);
            net_packet.w_u8(1);
            Level().Send(net_packet, net_flags(TRUE));
        }
#ifdef DEBUG
        Msg("Game save overhead  : %f milliseconds", timer.GetElapsed_sec() * 1000.f);
#endif
        const bool compat = ClearSkyMode || ShadowOfChernobylMode;
        StaticDrawableWrapper* _s = CurrentGameUI()->AddCustomStatic("game_saved", true, compat ? 3.0f : -1.0f);

        pstr save_name;
        STRCONCAT(save_name, StringTable().translate("st_game_saved").c_str(), ": ", S);
        _s->wnd()->TextItemControl()->SetText(save_name);

        xr_strcat(S, ".dds");
        FS.update_path(S1, "$game_saves$", S);

#ifdef DEBUG
        timer.Start();
#endif
        MainMenu()->Screenshot(IRender::SM_FOR_GAMESAVE, S1); // снимок - через кадр (CMainMenu, net925: замер там)

#ifdef DEBUG
        Msg("Screenshot overhead : %f milliseconds", timer.GetElapsed_sec() * 1000.f);
#endif
    } // virtual void Execute

    virtual void fill_tips(vecTips& tips, u32 mode)
    {
        if (ShadowOfChernobylMode || ClearSkyMode)
            get_files_list(tips, "$game_saves$", SAVE_EXTENSION_LEGACY);
        else
            get_files_list(tips, "$game_saves$", SAVE_EXTENSION);
    }
}; // CCC_ALifeSave

class CCC_ALifeLoadFrom : public IConsole_Command
{
public:
    CCC_ALifeLoadFrom(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        string_path saved_game;
        strncpy_s(saved_game, sizeof(saved_game), args, MAX_PATH - 1);

        if (!ai().get_alife())
        {
            Log("! ALife simulator has not been started yet");
            return;
        }

        if (!xr_strlen(saved_game))
        {
            Log("! Specify file name!");
            return;
        }

        if (!CSavedGameWrapper::saved_game_exist(saved_game))
        {
            Msg("! Cannot find saved game %s", saved_game);
            return;
        }

        if (!CSavedGameWrapper::valid_saved_game(saved_game))
        {
            Msg("! Cannot load saved game %s, version mismatch or saved game is corrupted", saved_game);
            return;
        }

        if (!valid_saved_game_name(saved_game))
        {
            Msg("! Cannot load saved game %s, invalid file name", saved_game);
            return;
        }

        /*     moved to level_network_messages.cpp
                CSavedGameWrapper			wrapper(args);
                if (wrapper.level_id() == ai().level_graph().level_id()) {
                    if (Device.Paused())
                        Device.Pause		(FALSE, TRUE, TRUE, "CCC_ALifeLoadFrom");

                    Level().remove_objects	();

                    game_sv_Single			*game = smart_cast<game_sv_Single*>(Level().Server->game);
                    R_ASSERT				(game);
                    game->restart_simulator	(saved_game);

                    return;
                }
        */

        if (MainMenu()->IsActive())
            MainMenu()->Activate(false);

        Console->Execute("stat_memory");

        if (Device.Paused())
            Device.Pause(FALSE, TRUE, TRUE, "CCC_ALifeLoadFrom");

        NET_Packet net_packet;
        net_packet.w_begin(M_LOAD_GAME);
        net_packet.w_stringZ(saved_game);
        Level().Send(net_packet, net_flags(TRUE));
    }

    virtual void fill_tips(vecTips& tips, u32 mode)
    {
        if (ShadowOfChernobylMode || ClearSkyMode)
            get_files_list(tips, "$game_saves$", SAVE_EXTENSION_LEGACY);
        else
            get_files_list(tips, "$game_saves$", SAVE_EXTENSION);
    }
}; // CCC_ALifeLoadFrom

class CCC_LoadLastSave : public IConsole_Command
{
public:
    CCC_LoadLastSave(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR args)
    {
        string_path saved_game = "";
        if (args)
        {
            strncpy_s(saved_game, sizeof(saved_game), args, MAX_PATH - 1);
        }

        if (*saved_game)
        {
            xr_strcpy(g_last_saved_game, saved_game);
            return;
        }

        if (!*g_last_saved_game)
        {
            Msg("! cannot load last saved game since it hasn't been specified");
            return;
        }

        if (!CSavedGameWrapper::saved_game_exist(g_last_saved_game))
        {
            Msg("! Cannot find saved game %s", g_last_saved_game);
            return;
        }

        if (!CSavedGameWrapper::valid_saved_game(g_last_saved_game))
        {
            Msg("! Cannot load saved game %s, version mismatch or saved game is corrupted", g_last_saved_game);
            return;
        }

        if (!valid_saved_game_name(g_last_saved_game))
        {
            Msg("! Cannot load saved game %s, invalid file name", g_last_saved_game);
            return;
        }

        pstr command;
        if (ai().get_alife())
        {
            STRCONCAT(command, "load ", g_last_saved_game);
            Console->Execute(command);
            return;
        }

        STRCONCAT(command, "start server(", g_last_saved_game, "/single/alife/load)");
        Console->Execute(command);
    }

    virtual void Save(IWriter* F)
    {
        if (!*g_last_saved_game)
            return;

        F->w_printf("%s %s\r\n", cName, g_last_saved_game);
    }
};

class CCC_FlushLog : public IConsole_Command
{
public:
    CCC_FlushLog(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR /**args**/)
    {
        FlushLog();
        Msg("* Log file has been saved successfully!");
    }
};

class CCC_ClearLog : public IConsole_Command
{
public:
    CCC_ClearLog(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR)
    {
        LogFile.clear();
        FlushLog();
        Msg("* Log file has been cleaned successfully!");
    }
};

class CCC_FloatBlock : public CCC_Float
{
public:
    CCC_FloatBlock(LPCSTR N, float* V, float _min = 0, float _max = 1) : CCC_Float(N, V, _min, _max){};

    virtual void Execute(LPCSTR args)
    {
#ifdef _DEBUG
        CCC_Float::Execute(args);
#else
        if (!g_pGameLevel || GameID() == eGameIDSingle)
            CCC_Float::Execute(args);
        else
        {
            Msg("! Command disabled for this type of game");
        }
#endif
    }
};

class CCC_Net_CL_InputUpdateRate : public CCC_Integer
{
protected:
    int* value_blin;

public:
    CCC_Net_CL_InputUpdateRate(LPCSTR N, int* V, int _min = 0, int _max = 999)
        : CCC_Integer(N, V, _min, _max), value_blin(V){};

    virtual void Execute(LPCSTR args)
    {
        CCC_Integer::Execute(args);
        if ((*value_blin > 0) && g_pGameLevel)
        {
            g_dwInputUpdateDelta = 1000 / (*value_blin);
        };
    }
};

#ifdef DEBUG

class CCC_DrawGameGraphAll : public IConsole_Command
{
public:
    CCC_DrawGameGraphAll(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR args)
    {
        if (!ai().get_level_graph())
            return;

        Level().GetLevelGraphDebugRender()->SetupCurrentLevel(-1);
    }
};

class CCC_DrawGameGraphCurrent : public IConsole_Command
{
public:
    CCC_DrawGameGraphCurrent(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR args)
    {
        if (!ai().get_level_graph())
            return;

        Level().GetLevelGraphDebugRender()->SetupCurrentLevel(ai().level_graph().level_id());
    }
};

class CCC_DrawGameGraphLevel : public IConsole_Command
{
public:
    CCC_DrawGameGraphLevel(LPCSTR N) : IConsole_Command(N) {}
    virtual void Execute(LPCSTR args)
    {
        if (!ai().get_level_graph())
            return;

        if (!*args)
        {
            Level().GetLevelGraphDebugRender()->SetupCurrentLevel(-1);
            return;
        }

        const GameGraph::SLevel* level = ai().game_graph().header().level(args, true);
        if (!level)
        {
            Msg("! There is no level %s in the game graph", args);
            return;
        }

        Level().GetLevelGraphDebugRender()->SetupCurrentLevel(level->id());
    }
};

#if defined(USE_DEBUGGER)
class CCC_ScriptDbg : public IConsole_Command
{
public:
    CCC_ScriptDbg(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        if (strstr(cName, "script_debug_break") == cName)
        {
            CScriptDebugger* d = GEnv.ScriptEngine->debugger();
            if (d)
            {
                if (d->Active())
                    d->initiateDebugBreak();
                else
                    Msg("Script debugger not active.");
            }
            else
                Msg("Script debugger not present.");
        }
        else if (strstr(cName, "script_debug_stop") == cName)
        {
            GEnv.ScriptEngine->stopDebugger();
        }
        else if (strstr(cName, "script_debug_restart") == cName)
        {
            GEnv.ScriptEngine->restartDebugger();
        };
    };

    virtual void Info(TInfo& I)
    {
        if (strstr(cName, "script_debug_break") == cName)
            xr_strcpy(I, "initiate script debugger [DebugBreak] command");

        else if (strstr(cName, "script_debug_stop") == cName)
            xr_strcpy(I, "stop script debugger activity");

        else if (strstr(cName, "script_debug_restart") == cName)
            xr_strcpy(I, "restarts script debugger or start if no script debugger presents");
    }
};
#endif // #if defined(USE_DEBUGGER)

class CCC_DumpInfos : public IConsole_Command
{
public:
    CCC_DumpInfos(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        CActor* A = smart_cast<CActor*>(Level().CurrentEntity());
        if (A)
            A->DumpInfo();
    }
    virtual void Info(TInfo& I) { xr_strcpy(I, "dumps all infoportions that actor have"); }
};
class CCC_DumpTasks : public IConsole_Command
{
public:
    CCC_DumpTasks(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        CActor* A = smart_cast<CActor*>(Level().CurrentEntity());
        if (A)
            A->DumpTasks();
    }
    virtual void Info(TInfo& I) { xr_strcpy(I, "dumps all tasks that actor have"); }
};
#include "gameplay/map/map_manager.h"
class CCC_DumpMap : public IConsole_Command
{
public:
    CCC_DumpMap(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { Level().MapManager().Dump(); }
    virtual void Info(TInfo& I) { xr_strcpy(I, "dumps all currentmap locations"); }
};

#include "alife/alife_graph_registry.h"
class CCC_DumpCreatures : public IConsole_Command
{
public:
    CCC_DumpCreatures(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        typedef CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeDynamicObject>::_REGISTRY::const_iterator const_iterator;

        const_iterator I = ai().alife().graph().level().objects().begin();
        const_iterator E = ai().alife().graph().level().objects().end();
        for (; I != E; ++I)
        {
            CSE_ALifeCreatureAbstract* obj = smart_cast<CSE_ALifeCreatureAbstract*>(I->second);
            if (obj)
            {
                Msg("\"%s\",", obj->name_replace());
            }
        }
    }
    virtual void Info(TInfo& I) { xr_strcpy(I, "dumps all creature names"); }
};

class CCC_DebugFonts : public IConsole_Command
{
public:
    CCC_DebugFonts(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }

    ~CCC_DebugFonts()
    {
        xr_free(m_ui);
    }

    virtual void Execute(LPCSTR args)
    {
        if (!m_ui)
            m_ui = xr_new<CUIDebugFonts>();

        m_ui->ShowDialog(true);
    }

private:
    CUIDebugFonts* m_ui;
};

class CCC_DebugNode : public IConsole_Command
{
public:
    CCC_DebugNode(LPCSTR N) : IConsole_Command(N){};

    virtual void Execute(LPCSTR args)
    {
        string128 param1, param2;
        VERIFY(xr_strlen(args) < sizeof(string128));

        _GetItem(args, 0, param1, ' ');
        _GetItem(args, 1, param2, ' ');

        u32 value1;
        u32 value2;

        sscanf(param1, "%u", &value1);
        sscanf(param2, "%u", &value2);

        if ((value1 > 0) && (value2 > 0))
        {
            g_bDebugNode = TRUE;
            g_dwDebugNodeSource = value1;
            g_dwDebugNodeDest = value2;
        }
        else
        {
            g_bDebugNode = FALSE;
        }
    }
};

#endif // DEBUG (net1362: bp_info нужен и в Release)

// net1228/1229 (G2): компоненты объектов. `bp_info` - все онлайн-объекты с компонентами (до 40),
// `bp_info <имя или секция>` - совпадения по имени объекта или по секции (до 40), с компонентами
class CCC_BlueprintInfo : public IConsole_Command
{
public:
    CCC_BlueprintInfo(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    static void print(CGameObject* obj, bool details)
    {
        const gameplay::component_list* list = obj->components();
        Msg("bp_info [%s] #%u section [%s] blueprint [%s] components %u", obj->cName().c_str(), u32(obj->ID()),
            obj->cNameSect().c_str(), list && list->blueprint().size() ? list->blueprint().c_str() : "-",
            list ? u32(list->items().size()) : 0);
        if (details && list)
            for (const gameplay::IComponent* c : list->items())
            {
                Msg("  %s v%u%s%s", c->name(), u32(c->version()), c->wants_update() ? " update" : "",
                    c->save_relevant() ? " save" : "");
                xr_vector<gameplay::component_field> fields; // net1231: поля
                c->get_fields(fields);
                for (const auto& f : fields)
                    Msg("    %s = %s%s", f.name.c_str(), f.value.c_str(), f.writable ? "" : "  (read-only)");
            }
    }
    // net1230: без аргумента - объекты с компонентами из данных (фасады item/hud_item есть у всех предметов)
    static bool has_data_components(CGameObject* obj)
    {
        const gameplay::component_list* list = obj->components();
        if (!list)
            return false;
        for (const gameplay::IComponent* c : list->items())
            if (xr_strcmp(c->name(), "item") && xr_strcmp(c->name(), "hud_item"))
                return true;
        return false;
    }
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel)
            return;
        string256 key{};
        if (args && *args)
            _GetItem(args, 0, key, ' ');
        u32 shown = 0, total = 0;
        for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
        {
            CGameObject* obj = smart_cast<CGameObject*>(Level().Objects.o_get_by_iterator(i));
            if (!obj)
                continue;
            const bool match = *key ? (!xr_strcmp(obj->cName().c_str(), key) || !xr_strcmp(obj->cNameSect().c_str(), key))
                                    : has_data_components(obj);
            if (!match)
                continue;
            ++total;
            if (shown < 40)
            {
                print(obj, true);
                ++shown;
            }
        }
        Msg("bp_info: %u object(s)%s%s%s", total, *key ? " matching [" : " with data components", *key ? key : "",
            *key ? "]" : "");
    }
};

#ifdef DEBUG

class CCC_ShowMonsterInfo : public IConsole_Command
{
public:
    CCC_ShowMonsterInfo(LPCSTR N) : IConsole_Command(N){};

    virtual void Execute(LPCSTR args)
    {
        string128 param1, param2;
        VERIFY(xr_strlen(args) < sizeof(string128));

        _GetItem(args, 0, param1, ' ');
        _GetItem(args, 1, param2, ' ');

        IGameObject* obj = Level().Objects.FindObjectByName(param1);
        CBaseMonster* monster = smart_cast<CBaseMonster*>(obj);
        if (!monster)
            return;

        u32 value2;

        sscanf(param2, "%u", &value2);
        monster->set_show_debug_info(u8(value2));
    }
};

void PH_DBG_SetTrackObject();
extern XRGAMEPLAY_DATA string64 s_dbg_trace_obj_name;
class CCC_DbgPhTrackObj : public CCC_String
{
public:
    CCC_DbgPhTrackObj(LPCSTR N) : CCC_String(N, s_dbg_trace_obj_name, sizeof(s_dbg_trace_obj_name)){};
    virtual void Execute(LPCSTR args)
    {
        CCC_String::Execute(args);
        if (!xr_strcmp(args, "none"))
        {
            ph_dbg_draw_mask1.set(ph_m1_DbgTrackObject, FALSE);
            return;
        }
        ph_dbg_draw_mask1.set(ph_m1_DbgTrackObject, TRUE);
        PH_DBG_SetTrackObject();
        // IGameObject* O= Level().Objects.FindObjectByName(args);
        // if(O)
        //{
        //	PH_DBG_SetTrackObject(*(O->cName()));
        //	ph_dbg_draw_mask1.set(ph_m1_DbgTrackObject,TRUE);
        //}
    }

    // virtual void	Info	(TInfo& I)
    //{
    //	xr_strcpy(I,"restart game fast");
    //}
};
#endif

class CCC_PHIterations : public CCC_Integer
{
public:
    CCC_PHIterations(LPCSTR N) : CCC_Integer(N, &phIterations, 15, 50){};
    virtual void Execute(LPCSTR args)
    {
        CCC_Integer::Execute(args);
        // dWorldSetQuickStepNumIterations(NULL,phIterations);
        if (physics_world())
            physics_world()->StepNumIterations(phIterations);
    }
};

#ifdef DEBUG
class CCC_PHGravity : public IConsole_Command
{
public:
    CCC_PHGravity(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if (!physics_world())
            return;
#ifndef DEBUG
        if (g_pGameLevel && Level().game && GameID() != eGameIDSingle)
        {
            Msg("Command is not available in Multiplayer");
            return;
        }
#endif
        physics_world()->SetGravity(float(atof(args)));
    }
    void GetStatus(TStatus& S) override
    {
        if (physics_world())
            xr_sprintf(S, "%3.5f", physics_world()->Gravity());
        else
            xr_sprintf(S, "%3.5f", default_world_gravity);
        while (xr_strlen(S) && ('0' == S[xr_strlen(S) - 1]))
            S[xr_strlen(S) - 1] = 0;
    }
};
#endif // DEBUG

class CCC_PHFps : public CCC_Float
{
#ifndef DEBUG
    static constexpr float MIN_FPS = 50;
    static constexpr float MAX_FPS = 200;
#else
    static constexpr float MIN_FPS = 1;
    static constexpr float MAX_FPS = 1000;
#endif

    float m_dummy = 1.f / ph_console::ph_step_time;

public:
    CCC_PHFps(pcstr name) : CCC_Float(name, &m_dummy, MIN_FPS, MAX_FPS) { }

    void Execute(pcstr args) override
    {
        CCC_Float::Execute(args);

        ph_console::ph_step_time = 1.f / m_dummy;
        if (physics_world())
            physics_world()->SetStep(ph_console::ph_step_time);
    }
};

#ifdef DEBUG

struct CCC_ShowSmartCastStats : public IConsole_Command
{
    CCC_ShowSmartCastStats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { show_smart_cast_stats(); }
};

struct CCC_ClearSmartCastStats : public IConsole_Command
{
    CCC_ClearSmartCastStats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { clear_smart_cast_stats(); }
};

#endif

#ifndef MASTER_GOLD
/*
struct CCC_NoClip : public CCC_Mask
{
public:
    CCC_NoClip(LPCSTR N, Flags32* V, u32 M):CCC_Mask(N,V,M){};
    virtual	void Execute(LPCSTR args)
    {
        CCC_Mask::Execute(args);
        if (EQ(args,"on") || EQ(args,"1"))
        {
            if(g_pGameLevel && Level().CurrentViewEntity())
            {
                CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
                actor->character_physics_support()->SetRemoved();
            }
        }
    };
};
*/

struct CCC_ToggleNoClip : public IConsole_Command
{
    CCC_ToggleNoClip(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; };

    void Execute(pcstr /*args*/) override
    {
        psActorFlags.invert(AF_NO_CLIP);

        if (!g_pGameLevel)
            return;

        CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
        if (!actor)
            return;

        // Workaround for actor has no physics at all until first move
        Fvector accel{};
        Actor()->g_Physics(accel, 0.0f, 0.0f);
    }
};

#include "Game/xrAICore/Navigation/game_graph.h"
struct CCC_JumpToLevel : public IConsole_Command
{
    CCC_JumpToLevel(LPCSTR N) : IConsole_Command(N){};

    virtual void Execute(LPCSTR level)
    {
        if (!ai().get_alife())
        {
            Msg("! ALife simulator is needed to perform specified command!");
            return;
        }

        GameGraph::LEVEL_MAP::const_iterator I = ai().game_graph().header().levels().begin();
        GameGraph::LEVEL_MAP::const_iterator E = ai().game_graph().header().levels().end();
        for (; I != E; ++I)
            if (!xr_strcmp((*I).second.name(), level))
            {
                ai().alife().jump_to_level(level);
                return;
            }
        Msg("! There is no level \"%s\" in the game graph!", level);
    }

    virtual void Save(IWriter* F){};
    virtual void fill_tips(vecTips& tips, u32 mode)
    {
        if (!ai().get_alife())
        {
            Msg("! ALife simulator is needed to perform specified command!");
            return;
        }

        GameGraph::LEVEL_MAP::const_iterator itb = ai().game_graph().header().levels().begin();
        GameGraph::LEVEL_MAP::const_iterator ite = ai().game_graph().header().levels().end();
        for (; itb != ite; ++itb)
        {
            tips.push_back((*itb).second.name());
        }
    }
};

//#ifndef MASTER_GOLD
class CCC_Script : public IConsole_Command
{
public:
    CCC_Script(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = false; };
    virtual void Execute(LPCSTR args)
    {
        if (!xr_strlen(args))
        {
            Log("* Specify script name!");
        }
        else
        {
            // rescan pathes
            FS_Path* P = FS.get_path("$game_scripts$");
            P->m_Flags.set(FS_Path::flNeedRescan, TRUE);
            FS.rescan_pathes();
            // run script
            if (GEnv.ScriptEngine->script_process(ScriptProcessor::Level))
                GEnv.ScriptEngine->script_process(ScriptProcessor::Level)->add_script(args, false, true);
        }
    }

    void GetStatus(TStatus& S) override { xr_strcpy(S, "<script_name> (Specify script name!)"); }
    virtual void Save(IWriter* F) {}
    virtual void fill_tips(vecTips& tips, u32 mode) { get_files_list(tips, "$game_scripts$", ".script"); }
};

class CCC_ScriptCommand : public IConsole_Command
{
public:
    CCC_ScriptCommand(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = false; bLowerCaseArgs = false; }
    virtual void Execute(LPCSTR args)
    {
        if (!xr_strlen(args))
            Log("* Specify string to run!");
        else
        {
            if (GEnv.ScriptEngine->script_process(ScriptProcessor::Level))
            {
                GEnv.ScriptEngine->script_process(ScriptProcessor::Level)->add_script(args, true, true);
                return;
            }

            string4096 S;
            shared_str m_script_name = "console command";
            xr_sprintf(S, "%s\n", args);
            int l_iErrorCode = luaL_loadbuffer(GEnv.ScriptEngine->lua(), S, xr_strlen(S), "@console_command");
            if (!l_iErrorCode)
            {
                l_iErrorCode = lua_pcall(GEnv.ScriptEngine->lua(), 0, 0, 0);
                if (l_iErrorCode)
                {
                    GEnv.ScriptEngine->print_output(GEnv.ScriptEngine->lua(), m_script_name.c_str(), l_iErrorCode);
                    GEnv.ScriptEngine->on_error(GEnv.ScriptEngine->lua());
                    return;
                }
            }

            GEnv.ScriptEngine->print_output(GEnv.ScriptEngine->lua(), m_script_name.c_str(), l_iErrorCode);
        }
    } // void	Execute

    void GetStatus(TStatus& S) override { xr_strcpy(S, "<script_name.function()> (Specify script and function name!)"); }
    virtual void Save(IWriter* F) {}
    virtual void fill_tips(vecTips& tips, u32 mode)
    {
        if (mode == 1)
        {
            get_files_list(tips, "$game_scripts$", ".script");
            return;
        }

        IConsole_Command::fill_tips(tips, mode);
    }
};

class CCC_TimeFactor : public IConsole_Command
{
public:
    CCC_TimeFactor(LPCSTR N) : IConsole_Command(N) {}
    virtual void Execute(LPCSTR args)
    {
        float time_factor = (float)atof(args);
        clamp(time_factor, EPS, 1000.f);
        Device.time_factor(time_factor);
    }
    void GetStatus(TStatus& S) override { xr_sprintf(S, sizeof(S), "%f", Device.time_factor()); }
    virtual void Info(TInfo& I) { xr_strcpy(I, "[0.001 - 1000.0]"); }
    virtual void fill_tips(vecTips& tips, u32 mode)
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%3.3f  (current)  [0.001 - 1000.0]", Device.time_factor());
        tips.push_back(str);
        IConsole_Command::fill_tips(tips, mode);
    }
};

#endif // MASTER_GOLD

class CCC_LuaGCMethod : public CCC_Token
{
public:
    CCC_LuaGCMethod(pcstr name) : CCC_Token(name, &ps_lua_gc_method, lua_gc_method_token) {}

    void Execute(pcstr args) override
    {
        const auto prev = *value;
        CCC_Token::Execute(args);

        // This command is saved to user.ltx and replayed at startup, long
        // before the script engine exists - dereferencing it here faulted the
        // whole engine start. Stopping and restarting the collector is now owned
        // by CLevel::script_gc(), which runs only when there is a VM; all this
        // has to do is store the mode.
        lua_State* const L = GEnv.ScriptEngine ? GEnv.ScriptEngine->lua() : nullptr;
        if (!L)
            return;

        if (*value == 3)
        {
            // Perform a full garbage collection cycle and return to previous strategy.
            lua_gc(L, LUA_GCCOLLECT, 0);
            *value = prev;
        }
    }
};

#include "level/GamePersistent.h"

class CCC_MainMenu : public IConsole_Command
{
public:
    CCC_MainMenu(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        bool bWhatToDo = TRUE;
        if (0 == xr_strlen(args))
        {
            bWhatToDo = !MainMenu()->IsActive();
        };

        if (EQ(args, "on") || EQ(args, "1"))
            bWhatToDo = TRUE;

        if (EQ(args, "off") || EQ(args, "0"))
            bWhatToDo = FALSE;

        MainMenu()->Activate(bWhatToDo);
    }
};

class CCC_AiTrace : public IConsole_Command
{
public:
    CCC_AiTrace(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR args)
    {
        // Echo the invocation: the console does not log what was typed, so
        // "no output" is ambiguous between "not typed" and "typed, parsed as
        // off". This line removes the ambiguity.
        const bool on = args && args[0] && atoi(args) != 0;
        Msg("* ai_trace: command received, args='%s' -> %s", args ? args : "", on ? "on" : "off");
        ai_trace::set_enabled(on);
    }
    virtual void Info(TInfo& I)
    {
        xr_strcpy(I, "1/0 - record AI decisions into logs/xray_ai_trace.txt for before/after comparison");
    }
    // Persist through user.ltx. Without this the flag lives only until the next
    // restart, and a before/after comparison needs the same flag set on both
    // runs without anyone remembering to type it into a console that is not
    // always reachable from the SDK host.
    virtual void GetStatus(TStatus& S) { xr_strcpy(S, ai_trace::enabled() ? "1" : "0"); }
};

// Шаг 4a под ключом. Правка меняет то, как ALife обновляет всё живое, поэтому
// сравнение "до/после" должно делаться в одной сессии переключением, а не двумя
// сборками: две сборки различаются не только ключом.
class CCC_ALifeOnlineUpdate : public IConsole_Command
{
public:
    CCC_ALifeOnlineUpdate(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR args)
    {
        const bool on = args && args[0] && atoi(args) != 0;
        Msg("* alife_online_update: args='%s' -> %s", args ? args : "", on ? "on" : "off");
        g_alife_online_update = on;

        // Одного флага мало. Объект попадает в реестр только в момент смены
        // онлайн/офлайн, а те, кто уже в онлайне, эту точку прошли. Без
        // пересборки переключение подействовало бы лишь на тех, кто выйдет в
        // онлайн потом, и замер сравнивал бы не то, что кажется.
        //
        // Пересобирает не эта команда, а сам симулятор в начале своего апдейта:
        // отсюда доступен только константный ai().alife(), и это правильно -
        // реестр не место, куда лезут из консоли посреди кадра.
        g_alife_online_update_dirty = true;
    }
    virtual void Info(TInfo& I)
    {
        xr_strcpy(I, "1/0 - keep online objects in the ALife schedule registry (job selection without offline movement)");
    }
    virtual void GetStatus(TStatus& S) { xr_strcpy(S, g_alife_online_update ? "1" : "0"); }
};

// Шаг 8a. Все сталкеры на клиенте - марионетки: Think() не зовётся, биндер
// схем приостановлен. Первое состояние шага, нужно для переписи сторон (см.
// CAI_Stalker::report_side_census), а не для игры: думать за них пока некому.
extern XRGAMEPLAY_DATA u32 g_ai_stalker_remote;
class CCC_AiStalkerRemote : public IConsole_Command
{
public:
    CCC_AiStalkerRemote(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR args)
    {
        int mode = (args && args[0]) ? atoi(args) : 0;
        if (mode < 0)
            mode = 0;
        if (mode > 2)
            mode = 2;
        Msg("* ai_stalker_remote: args='%s' -> %d", args ? args : "", mode);
        g_ai_stalker_remote = u32(mode);
    }
    virtual void Info(TInfo& I)
    {
        xr_strcpy(I, "0 - as is; 1 - every stalker on the client is a puppet, nobody thinks for it; 2 - puppet, the simulation side thinks (in-process seam). Step 8a");
    }
    virtual void GetStatus(TStatus& S) { xr_sprintf(S, "%u", g_ai_stalker_remote); }
};

class CCC_UIStyle : public CCC_Token
{
    u32 m_id = 0;

public:
    CCC_UIStyle(pcstr name) : CCC_Token(name, &m_id, nullptr) { }

    void Execute(pcstr args) override
    {
        CCC_Token::Execute(args);
        UIStyles->SetupStyle(m_id);
    }

    const xr_token* GetToken() noexcept override // may throw exceptions!
    {
        return UIStyles->GetToken().data();
    }
};

class CCC_UIRestart : public IConsole_Command
{
public:
    CCC_UIRestart(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr /*args*/) override
    {
        UIStyles->Reset();
    }
};

struct CCC_StartTimeSingle : public IConsole_Command
{
    CCC_StartTimeSingle(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        u32 year = 1, month = 1, day = 1, hours = 0, mins = 0, secs = 0, milisecs = 0;
        sscanf(args, "%d.%d.%d %d:%d:%d.%d", &year, &month, &day, &hours, &mins, &secs, &milisecs);
        year = _max(year, 1);
        month = _max(month, 1);
        day = _max(day, 1);
        g_qwStartGameTime = generate_time(year, month, day, hours, mins, secs, milisecs);

        if (!g_pGameLevel)
            return;

        if (!Level().Server)
            return;

        if (!Level().Server->GetGameState())
            return;

        Level().SetGameTimeFactor(g_qwStartGameTime, g_fTimeFactor);
    }

    void GetStatus(TStatus& S) override
    {
        u32 year = 1, month = 1, day = 1, hours = 0, mins = 0, secs = 0, milisecs = 0;
        split_time(g_qwStartGameTime, year, month, day, hours, mins, secs, milisecs);
        xr_sprintf(S, "%d.%d.%d %d:%d:%d.%d", year, month, day, hours, mins, secs, milisecs);
    }
};

struct CCC_TimeFactorSingle : public CCC_Float
{
    CCC_TimeFactorSingle(LPCSTR N, float* V, float _min = 0.f, float _max = 1.f) : CCC_Float(N, V, _min, _max){};

    virtual void Execute(LPCSTR args)
    {
        CCC_Float::Execute(args);

        if (!g_pGameLevel)
            return;

        if (!Level().Server)
            return;

        if (!Level().Server->GetGameState())
            return;

        Level().SetGameTimeFactor(g_fTimeFactor);
    }
};

#ifdef DEBUG
class CCC_RadioGroupMask2;
class CCC_RadioMask : public CCC_Mask
{
    CCC_RadioGroupMask2* group;

public:
    CCC_RadioMask(LPCSTR N, Flags32* V, u32 M) : CCC_Mask(N, V, M) { group = NULL; }
    void SetGroup(CCC_RadioGroupMask2* G) { group = G; }
    virtual void Execute(LPCSTR args);

    IC void Set(BOOL V) { value->set(mask, V); }
};

class CCC_RadioGroupMask2
{
    CCC_RadioMask* mask0;
    CCC_RadioMask* mask1;

public:
    CCC_RadioGroupMask2(CCC_RadioMask* m0, CCC_RadioMask* m1)
    {
        mask0 = m0;
        mask1 = m1;
        mask0->SetGroup(this);
        mask1->SetGroup(this);
    }
    void Execute(CCC_RadioMask& m, LPCSTR args)
    {
        BOOL value = m.GetValue();
        if (value)
        {
            mask0->Set(!value);
            mask1->Set(!value);
        }
        m.Set(value);
    }
};

void CCC_RadioMask::Execute(LPCSTR args)
{
    CCC_Mask::Execute(args);
    VERIFY2(group, "CCC_RadioMask: group not set");
    group->Execute(*this, args);
}

#define CMD_RADIOGROUPMASK2(p1, p2, p3, p4, p5, p6)                                        \
    \
{                                                                                   \
        \
static CCC_RadioMask x##CCC_RadioMask1(p1, p2, p3);                                        \
        Console->AddCommand(&x##CCC_RadioMask1);                                           \
        \
static CCC_RadioMask x##CCC_RadioMask2(p4, p5, p6);                                        \
        Console->AddCommand(&x##CCC_RadioMask2);                                           \
        \
static CCC_RadioGroupMask2 x##CCC_RadioGroupMask2(&x##CCC_RadioMask1, &x##CCC_RadioMask2); \
    \
}

struct CCC_DbgBullets : public CCC_Integer
{
    CCC_DbgBullets(LPCSTR N, int* V, int _min = 0, int _max = 999) : CCC_Integer(N, V, _min, _max){};

    virtual void Execute(LPCSTR args)
    {
        extern XRGAMEPLAY_DATA xr_vector<Fvector> g_hit[];
        g_hit[0].clear();
        g_hit[1].clear();
        g_hit[2].clear();
        CCC_Integer::Execute(args);
    }
};

#include "inventory/attachable_item.h"
#include "inventory/attachment_owner.h"
#include "inventory/InventoryOwner.h"
#include "inventory/Inventory.h"
class CCC_TuneAttachableItem : public IConsole_Command
{
public:
    CCC_TuneAttachableItem(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args)
    {
        if (CAttachableItem::m_dbgItem)
        {
            CAttachableItem::m_dbgItem = NULL;
            Msg("CCC_TuneAttachableItem switched to off");
            return;
        };

        IGameObject* obj = Level().CurrentViewEntity();
        VERIFY(obj);
        shared_str ssss = args;

        CAttachmentOwner* owner = smart_cast<CAttachmentOwner*>(obj);
        CAttachableItem* itm = owner->attachedItem(ssss);
        if (itm)
        {
            CAttachableItem::m_dbgItem = itm;
        }
        else
        {
            CInventoryOwner* iowner = smart_cast<CInventoryOwner*>(obj);
            PIItem active_item = iowner->m_inventory->ActiveItem();
            if (active_item && active_item->object().cNameSect() == ssss)
                CAttachableItem::m_dbgItem = active_item->cast_attachable_item();
        }

        if (CAttachableItem::m_dbgItem)
            Msg("CCC_TuneAttachableItem switched to ON for [%s]", args);
        else
            Msg("CCC_TuneAttachableItem cannot find attached item [%s]", args);
    }

    virtual void Info(TInfo& I)
    {
        xr_sprintf(I,
            "allows to change bind rotation and position offsets for attached item, <section_name> given as arguments");
    }
};

class CCC_Crash : public IConsole_Command
{
public:
    CCC_Crash(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR /**args**/)
    {
        VERIFY3(false, "This is a test crash", "Do not post it as a bug");
        int* pointer = 0;
        *pointer = 0; //-V522
    }
};

class CCC_DumpModelBones : public IConsole_Command
{
public:
    CCC_DumpModelBones(LPCSTR N) : IConsole_Command(N) {}
    virtual void Execute(LPCSTR arguments)
    {
        if (!arguments || !*arguments)
        {
            Msg("! no arguments passed");
            return;
        }

        LPCSTR name;

        if (0 == strext(arguments))
            STRCONCAT(name, arguments, ".ogf");
        else
            STRCONCAT(name, arguments);

        string_path fn;

        if (!FS.exist(arguments) && !FS.exist(fn, "$level$", name) && !FS.exist(fn, "$game_meshes$", name))
        {
            Msg("! Cannot find visual \"%s\"", arguments);
            return;
        }

        IRenderVisual* visual = GEnv.Render->model_Create(arguments);
        IKinematics* kinematics = smart_cast<IKinematics*>(visual);
        if (!kinematics)
        {
            GEnv.Render->model_Delete(visual);
            Msg("! Invalid visual type \"%s\" (not a IKinematics)", arguments);
            return;
        }

        Msg("bones for model \"%s\"", arguments);
        for (u16 i = 0, n = kinematics->LL_BoneCount(); i < n; ++i)
            Msg("%s", kinematics->LL_GetData(i).name.c_str());

        GEnv.Render->model_Delete(visual);
    }
};

extern void show_animation_stats();

class CCC_ShowAnimationStats : public IConsole_Command
{
public:
    CCC_ShowAnimationStats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR) { show_animation_stats(); }
};

class CCC_InvUpgradesHierarchy : public IConsole_Command
{
public:
    CCC_InvUpgradesHierarchy(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args)
    {
        if (ai().get_alife())
        {
            ai().alife().inventory_upgrade_manager().log_hierarchy();
        }
    }
};

class CCC_InvUpgradesCurItem : public IConsole_Command
{
public:
    CCC_InvUpgradesCurItem(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel)
        {
            return;
        }
        CUIGameSP* ui_game_sp = smart_cast<CUIGameSP*>(CurrentGameUI());
        if (!ui_game_sp)
        {
            return;
        }
        PIItem item = ui_game_sp->GetActorMenu().get_upgrade_item();
        if (item)
        {
            item->log_upgrades();
        }
        else
        {
            Msg("- Current item in ActorMenu is unknown!");
        }
    }
};

class CCC_InvDropAllItems : public IConsole_Command
{
public:
    CCC_InvDropAllItems(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel)
        {
            return;
        }
        CUIGameSP* ui_game_sp = smart_cast<CUIGameSP*>(CurrentGameUI());
        if (!ui_game_sp)
        {
            return;
        }
        int d = 0;
        sscanf(args, "%d", &d);
        if (ui_game_sp->GetActorMenu().DropAllItemsFromRuck(d == 1))
        {
            Msg("- All items from ruck of Actor is dropping now.");
        }
        else
        {
            Msg("! ActorMenu is not in state `Inventory`");
        }
    }
}; // CCC_InvDropAllItems

#endif // DEBUG

class CCC_DumpObjects : public IConsole_Command
{
public:
    CCC_DumpObjects(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR) { Level().Objects.dump_all_objects(); }
};

class CCC_Net_SV_GuaranteedPacketMode : public CCC_Integer
{
protected:
    int* value_blin;

public:
    CCC_Net_SV_GuaranteedPacketMode(LPCSTR N, int* V, int _min = 0, int _max = 2)
        : CCC_Integer(N, V, _min, _max), value_blin(V){};

    virtual void Execute(LPCSTR args) { CCC_Integer::Execute(args); }
};
#ifdef DEBUG
void DBG_CashedClear();
class CCC_DBGDrawCashedClear : public IConsole_Command
{
public:
    CCC_DBGDrawCashedClear(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
private:
    virtual void Execute(LPCSTR args) { DBG_CashedClear(); }
};

#endif

class CCC_DbgVar : public IConsole_Command
{
public:
    CCC_DbgVar(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = false; };
    virtual void Execute(LPCSTR arguments)
    {
        if (!arguments || !*arguments)
        {
            return;
        }

        if (_GetItemCount(arguments, ' ') == 1)
        {
            ai_dbg::show_var(arguments);
        }
        else
        {
            char name[1024];
            float f;
            sscanf(arguments, "%s %f", name, &f);
            ai_dbg::set_var(name, f);
        }
    }
};

class CCC_CleanupTasks : public IConsole_Command
{
public:
    CCC_CleanupTasks(pcstr name) : IConsole_Command(name) {}
    void Execute(pcstr /*args*/) override
    {
        Level().GameTaskManager().CleanupTasks();
    }
};

class CCC_UI_Time_Dilation_Mode : public IConsole_Command
{
    UITimeDilator::UIMode mode;
    bool isEnable;

public:
    CCC_UI_Time_Dilation_Mode(pcstr name, UITimeDilator::UIMode mode) : IConsole_Command(name), mode(mode) {};

    void Execute(pcstr args) override
    {
        if (EQ(args, "on") || EQ(args, "1"))
        {
            TimeDilator()->SetModeEnability(mode, true);
            isEnable = true;
        }
        else if (EQ(args, "off") || EQ(args, "0"))
        {
            TimeDilator()->SetModeEnability(mode, false);
            isEnable = false;
        }
        else
            InvalidSyntax();
    }

    void GetStatus(TStatus& status) override
    {
        xr_strcpy(status, isEnable ? "on" : "off");
    }

    void Info(TInfo& info) override
    {
        xr_strcpy(info, "'on/off' or '1/0'");
    }

    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%s (current) [on/off]", isEnable ? "on" : "off");
        tips.push_back(str);
    }
};

class CCC_UI_Time_Factor : public IConsole_Command
{
    float uiTimeFactor = 1.0;

public:
    CCC_UI_Time_Factor(pcstr name) : IConsole_Command(name){};

    void Execute(pcstr args) override
    {
        float time_factor = (float)atof(args);
        clamp(time_factor, EPS, 1.f);
        TimeDilator()->SetUiTimeFactor(time_factor);
        uiTimeFactor = time_factor;
    }

    void Info(TInfo& info) override
    {
        xr_strcpy(info, "[0.001 - 1.0]");
    }

    void fill_tips(vecTips& tips, u32 mode) override
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%3.3f (current) [0.001 - 1.0]", uiTimeFactor);
        tips.push_back(str);
    }

    void GetStatus(TStatus& status) override
    {
        xr_sprintf(status, sizeof(status), "%f", uiTimeFactor);
    }
};

class CCC_LuaProfiler : public IConsole_Command
{
public:
    constexpr static cpcstr COMMAND_LUA_PROFILER_STATUS = "lua_profiler_status";
    constexpr static cpcstr COMMAND_LUA_PROFILER_START = "lua_profiler_start";
    constexpr static cpcstr COMMAND_LUA_PROFILER_START_HOOK_MODE = "lua_profiler_start_hook_mode";
    constexpr static cpcstr COMMAND_LUA_PROFILER_START_SAMPLING_MODE = "lua_profiler_start_sampling_mode";
    constexpr static cpcstr COMMAND_LUA_PROFILER_STOP = "lua_profiler_stop";
    constexpr static cpcstr COMMAND_LUA_PROFILER_RESET = "lua_profiler_reset";
    constexpr static cpcstr COMMAND_LUA_PROFILER_LOG = "lua_profiler_log";
    constexpr static cpcstr COMMAND_LUA_PROFILER_SAVE = "lua_profiler_save";

    CCC_LuaProfiler(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        CScriptProfiler* profiler = GEnv.ScriptEngine->m_profiler;

        if (strstr(cName, COMMAND_LUA_PROFILER_STATUS) == cName)
        {
            Msg("[P] Profiler status: %s, type - %s", profiler->IsActive() ? "on" : "off",
                profiler->GetTypeString().c_str());
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_START_HOOK_MODE) == cName)
        {
            profiler->StartHookMode();
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_START_SAMPLING_MODE) == cName)
        {
            u32 interval = atoi(args);

            profiler->StartSamplingMode(interval ? interval : CScriptProfiler::PROFILE_SAMPLING_INTERVAL_DEFAULT);
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_START) == cName)
        {
            u32 profiler_type = atoi(args);

            profiler->Start(profiler_type ? (CScriptProfilerType)profiler_type : CScriptProfiler::PROFILE_TYPE_DEFAULT);
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_STOP) == cName)
        {
            profiler->Stop();
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_RESET) == cName)
        {
            profiler->Reset();
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_LOG) == cName)
        {
            u32 limit = atoi(args);

            profiler->LogReport(limit ? limit : CScriptProfiler::PROFILE_ENTRIES_LOG_LIMIT_DEFAULT);
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_SAVE) == cName)
        {
            profiler->SaveReport();
        }
    }

    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus status_buffer;

        if (strstr(cName, COMMAND_LUA_PROFILER_STATUS) == cName)
        {
            // No arguments.
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_START_HOOK_MODE) == cName)
        {
            // No arguments.
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_START_SAMPLING_MODE) == cName)
        {
            xr_sprintf(status_buffer, "%d (default) [1-%d] - sampling interval",
                CScriptProfiler::PROFILE_SAMPLING_INTERVAL_DEFAULT, CScriptProfiler::PROFILE_SAMPLING_INTERVAL_MAX);
            tips.emplace_back(status_buffer);
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_START) == cName)
        {
            xr_sprintf(status_buffer, "%d - hooks based profiler", CScriptProfilerType::Hook);
            tips.emplace_back(status_buffer);

            xr_sprintf(status_buffer, "%d - sampling based profiler", CScriptProfilerType::Sampling);
            tips.emplace_back(status_buffer);
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_STOP) == cName)
        {
            // No arguments.
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_RESET) == cName)
        {
            // No arguments.
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_LOG) == cName)
        {
            xr_sprintf(status_buffer, "%d (default) - count of profiling entries to print",
                CScriptProfiler::PROFILE_ENTRIES_LOG_LIMIT_DEFAULT, CScriptProfiler::PROFILE_SAMPLING_INTERVAL_MAX);
            tips.emplace_back(status_buffer);
        }
        else if (strstr(cName, COMMAND_LUA_PROFILER_SAVE) == cName)
        {
            // No arguments.
        }
    }

    void Info(TInfo& info) override
    {
        if (strstr(cName, COMMAND_LUA_PROFILER_STATUS) == cName)
            xr_strcpy(info, "no arguments : print lua profiler status");
        else if (strstr(cName, COMMAND_LUA_PROFILER_START_HOOK_MODE) == cName)
            xr_strcpy(info, "no arguments : start lua script profiling in hook mode");
        else if (strstr(cName, COMMAND_LUA_PROFILER_START_SAMPLING_MODE) == cName)
            xr_strcpy(info,
                "integer value in range [1,1000] : start lua script profiling in sampling mode with provided sampling "
                "interval");
        else if (strstr(cName, COMMAND_LUA_PROFILER_START) == cName)
            xr_strcpy(info, "integer value in range [0,2] : start lua script profiling in provided mode");
        else if (strstr(cName, COMMAND_LUA_PROFILER_STOP) == cName)
            xr_strcpy(info, "no arguments : stop lua script profiling");
        else if (strstr(cName, COMMAND_LUA_PROFILER_RESET) == cName)
            xr_strcpy(info, "no arguments : reset lua script profiling stats");
        else if (strstr(cName, COMMAND_LUA_PROFILER_LOG) == cName)
            xr_strcpy(info, "integer value : log lua script profiling stats, limit entries with argument");
        else if (strstr(cName, COMMAND_LUA_PROFILER_SAVE) == cName)
            xr_strcpy(info, "no arguments : save lua script profiling stats in a file");
    }
};

void CCC_RegisterCommands()
{
    ZoneScoped;

    // options
    g_OptConCom.Init();

    CMD1(CCC_MemStats, "stat_memory");

    // game
    CMD3(CCC_Mask, "g_crouch_toggle", &psActorFlags, AF_CROUCH_TOGGLE);
    CMD1(CCC_GameDifficulty, "g_game_difficulty");
    CMD1(CCC_GameLanguage, "g_language");
    CMD3(CCC_String, "g_language_ltx", CStringTable::LanguageIDInLTX, std::size(CStringTable::LanguageIDInLTX));

    CMD3(CCC_Mask, "g_backrun", &psActorFlags, AF_RUN_BACKWARD);
    CMD3(CCC_Mask, "g_actor_body", &psActorFlags, AF_FIRST_PERSON_BODY); // net451
    CMD4(CCC_Float, "g_actor_body_shift", &g_actor_body_shift, -0.3f, 1.f); // net451, net462: шире
    // net991: переключатели ui_rml_menu/hud/pda/talk/inventory/trade/msgbox/loading сняты - перехода в старый интерфейс
    // нет (старые окна показываются, только если рендер не рисует RmlUi: GL, -noui_rml - до U7.3)
    CMD4(CCC_Integer, "ui_rml_lua", &rml_game::g_ui_rml_lua, 0, 1); // net988 (U6.3): окна Lua с портом на JS
    CMD4(CCC_Integer, "g_actor_body_show", &g_actor_body_show, 0, 100); // net462: % тела снизу вверх
    CMD4(CCC_Integer, "bp_check", &gameplay::bp_check::g_mode, 0, 2); // net1301: проверка блюпринтов в игре
    CMD1(CCC_BpCheckReport, "bp_check_report"); // net1301: сводка проверки
    CMD4(CCC_Integer, "alife_freecam", &g_alife_freecam, 0, 1); // net492: свободная камера SDK - якорь A-Life
    CMD4(CCC_Float, "g_actor_body_upright", &g_actor_body_upright, 0.f, 1.f); // net462: корпус прямо
    CMD4(CCC_Integer, "g_actor_body_cut", &g_actor_body_cut, 0, 1); // net464: ровный срез тела
    CMD4(CCC_Integer, "g_actor_tfp", &g_actor_tfp, 0, 1); // net916: вид из головы своей модели вместо худа
    CMD4(CCC_Float, "g_actor_tfp_fwd", &g_actor_tfp_fwd, -0.3f, 0.5f);
    CMD4(CCC_Float, "g_actor_tfp_side", &g_actor_tfp_side, -0.5f, 0.5f);
    CMD4(CCC_Float, "g_actor_tfp_up", &g_actor_tfp_up, -0.3f, 0.3f);
    CMD4(CCC_Float, "g_actor_tfp_smooth", &g_actor_tfp_smooth, 0.f, 0.5f);
    CMD4(CCC_Integer, "g_actor_tfp_show", &g_actor_tfp_show, 1, 100);
    CMD4(CCC_Float, "res_prefetch_ahead", &g_res_prefetch_ahead, 0.f, 4.f);
    CMD4(CCC_Integer, "snd_defer_load", &g_snd_defer, 0, 1);
    CMD4(CCC_Integer, "hud_precache", &g_hud_precache, 0, 1); // net921: худ-модели вещей актёра заранее // net919 (RS2): звуки монстров - после прогрева, не в кадре // net918 (RS2): прогрев к онлайну, доля online_distance

    CMD3(CCC_Mask, "g_multi_item_pickup", &psActorFlags, AF_MULTI_ITEM_PICKUP);

    // alife
#ifdef DEBUG
    CMD1(CCC_ALifePath, "al_path"); // build path

#endif // DEBUG

    CMD1(CCC_ALifeSave, "save"); // save game
    CMD1(CCC_ALifeLoadFrom, "load"); // load game from ...
    CMD1(CCC_LoadLastSave, "load_last_save"); // load last saved game from ...

    CMD1(CCC_FlushLog, "flush"); // flush log
    CMD1(CCC_ClearLog, "clear_log");

#ifndef MASTER_GOLD
    CMD1(CCC_ALifeTimeFactor, "al_time_factor"); // set time factor
    CMD1(CCC_WorldWind, "world_wind"); // net372 (W3): ветер вручную для проверок
    CMD1(CCC_ALifeSwitchDistance, "al_switch_distance"); // set switch distance
    CMD1(CCC_ALifeProcessTime, "al_process_time"); // set process time
    CMD1(CCC_ALifeObjectsPerUpdate, "al_objects_per_update"); // set process time
    CMD1(CCC_ALifeSwitchFactor, "al_switch_factor"); // set switch factor
#endif // #ifndef MASTER_GOLD

    CMD3(CCC_Mask, "hud_weapon", &psHUD_Flags, HUD_WEAPON);
    CMD3(CCC_Mask, "hud_info", &psHUD_Flags, HUD_INFO);
    CMD3(CCC_Mask, "hud_draw", &psHUD_Flags, HUD_DRAW);

    // hud
    psHUD_Flags.set(HUD_CROSSHAIR, true);
    psHUD_Flags.set(HUD_WEAPON, true);
    psHUD_Flags.set(HUD_DRAW, true);
    psHUD_Flags.set(HUD_INFO, true);

    CMD3(CCC_Mask, "hud_crosshair", &psHUD_Flags, HUD_CROSSHAIR);
    CMD3(CCC_Mask, "hud_crosshair_dist", &psHUD_Flags, HUD_CROSSHAIR_DIST);
    CMD3(CCC_Mask, "hud_left_handed", &psHUD_Flags, HUD_LEFT_HANDED);

    CMD4(CCC_Float, "hud_fov", &psHUD_FOV, 0.1f, 1.0f);
    CMD4(CCC_Float, "fov", &g_fov, 5.0f, 180.0f);

    // Demo
    CMD1(CCC_DemoPlay, "demo_play");
    CMD1(CCC_DemoRecord, "demo_record");
    CMD1(CCC_DemoRecordSetPos, "demo_set_cam_position");

#ifndef MASTER_GOLD
    // ai
    CMD3(CCC_Mask, "mt_ai_vision", &g_mt_config, mtAiVision);
    CMD3(CCC_Mask, "mt_level_path", &g_mt_config, mtLevelPath);
    CMD3(CCC_Mask, "mt_detail_path", &g_mt_config, mtDetailPath);
    CMD3(CCC_Mask, "mt_object_handler", &g_mt_config, mtObjectHandler);
    CMD3(CCC_Mask, "mt_sound_player", &g_mt_config, mtSoundPlayer);
    CMD3(CCC_Mask, "mt_bullets", &g_mt_config, mtBullets);
    CMD3(CCC_Mask, "mt_script_gc", &g_mt_config, mtLUA_GC);
    CMD3(CCC_Mask, "mt_level_sounds", &g_mt_config, mtLevelSounds);
    CMD3(CCC_Mask, "mt_alife", &g_mt_config, mtALife);
    CMD3(CCC_Mask, "mt_map", &g_mt_config, mtMap);
#endif // MASTER_GOLD

#ifndef MASTER_GOLD
    CMD3(CCC_Mask, "ai_obstacles_avoiding", &psAI_Flags, aiObstaclesAvoiding);
    CMD3(CCC_Mask, "ai_obstacles_avoiding_static", &psAI_Flags, aiObstaclesAvoidingStatic);
    CMD3(CCC_Mask, "ai_use_smart_covers", &psAI_Flags, aiUseSmartCovers);
    CMD3(CCC_Mask, "ai_use_smart_covers_animation_slots", &psAI_Flags, (u32)aiUseSmartCoversAnimationSlot);
    CMD4(CCC_Float, "ai_smart_factor", &g_smart_cover_factor, 0.f, 1000000.f);
#endif // MASTER_GOLD

    CMD3(CCC_Mask, "lua_debug", &g_LuaDebug, 1);
    CMD4(CCC_Integer, "lua_dump_depth", &g_LuaDumpDepth, 0, 16);

    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_STATUS);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_START);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_START_SAMPLING_MODE);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_START_HOOK_MODE);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_STOP);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_RESET);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_LOG);
    CMD1(CCC_LuaProfiler, CCC_LuaProfiler::COMMAND_LUA_PROFILER_SAVE);

    CMD1(CCC_LuaGCMethod, "lua_gc_method");
    CMD4(CCC_Integer, "lua_gcstep", &psLUA_GCSTEP, 1, 1000);
    extern XRGAMEPLAY_DATA int ps_sdk_spawn_budget; // SDK: бюджет разбора спавнов в кадре, мс (0 - как в оригинале)
    CMD4(CCC_Integer, "sdk_spawn_budget", &ps_sdk_spawn_budget, 0, 200);
    CMD4(CCC_Integer, "lua_gc_timeout", &psLUA_GCTIMEOUT, 1000, 16000);

#ifdef DEBUG
    CMD3(CCC_Mask, "ai_debug", &psAI_Flags, aiDebug);
    CMD3(CCC_Mask, "ai_dbg_brain", &psAI_Flags, aiBrain);
    CMD3(CCC_Mask, "ai_dbg_motion", &psAI_Flags, aiMotion);
    CMD3(CCC_Mask, "ai_dbg_frustum", &psAI_Flags, aiFrustum);
    CMD3(CCC_Mask, "ai_dbg_funcs", &psAI_Flags, aiFuncs);
    CMD3(CCC_Mask, "ai_dbg_alife", &psAI_Flags, aiALife);
    CMD3(CCC_Mask, "ai_dbg_goap", &psAI_Flags, aiGOAP);
    CMD3(CCC_Mask, "ai_dbg_goap_script", &psAI_Flags, aiGOAPScript);
    CMD3(CCC_Mask, "ai_dbg_goap_object", &psAI_Flags, aiGOAPObject);
    CMD3(CCC_Mask, "ai_dbg_cover", &psAI_Flags, aiCover);
    CMD3(CCC_Mask, "ai_dbg_anim", &psAI_Flags, aiAnimation);
    CMD3(CCC_Mask, "ai_dbg_vision", &psAI_Flags, aiVision);
    CMD3(CCC_Mask, "ai_dbg_monster", &psAI_Flags, aiMonsterDebug);
    CMD3(CCC_Mask, "ai_dbg_stalker", &psAI_Flags, aiStalker);
    CMD3(CCC_Mask, "ai_stats", &psAI_Flags, aiStats);
    CMD3(CCC_Mask, "ai_dbg_destroy", &psAI_Flags, aiDestroy);
    CMD3(CCC_Mask, "ai_dbg_serialize", &psAI_Flags, aiSerialize);
    CMD3(CCC_Mask, "ai_dbg_dialogs", &psAI_Flags, aiDialogs);
    CMD3(CCC_Mask, "ai_dbg_infoportion", &psAI_Flags, aiInfoPortion);

    CMD3(CCC_Mask, "ai_draw_game_graph", &psAI_Flags, aiDrawGameGraph);
    CMD3(CCC_Mask, "ai_draw_game_graph_stalkers", &psAI_Flags, aiDrawGameGraphStalkers);
    CMD3(CCC_Mask, "ai_draw_game_graph_objects", &psAI_Flags, aiDrawGameGraphObjects);
    CMD3(CCC_Mask, "ai_draw_game_graph_real_pos", &psAI_Flags, aiDrawGameGraphRealPos);

    // XXX: register from script engine
    // CMD3(CCC_Mask,				"lua_nil_object_access",	&psAI_Flags,	aiNilObjectAccess);

    CMD3(CCC_Mask, "ai_draw_visibility_rays", &psAI_Flags, aiDrawVisibilityRays);
    CMD3(CCC_Mask, "ai_animation_stats", &psAI_Flags, aiAnimationStats);

    /////////////////////////////////////////////HIT ANIMATION////////////////////////////////////////////////////
    // float						power_factor				= 2.f;
    // float						rotational_power_factor		= 3.f;
    // float						side_sensitivity_threshold	= 0.2f;
    // float						anim_channel_factor			= 3.f;

    CMD4(CCC_Float, "hit_anims_power", &ghit_anims_params.power_factor, 0.0f, 100.0f);
    CMD4(CCC_Float, "hit_anims_rotational_power", &ghit_anims_params.rotational_power_factor, 0.0f, 100.0f);
    CMD4(CCC_Float, "hit_anims_side_sensitivity_threshold", &ghit_anims_params.side_sensitivity_threshold, 0.0f, 10.0f);
    CMD4(CCC_Float, "hit_anims_channel_factor", &ghit_anims_params.anim_channel_factor, 0.0f, 100.0f);
    // float	block_blend					= 0.1f;
    // float	reduce_blend				= 0.5f;
    // float	reduce_power_factor			= 0.5f;
    CMD4(CCC_Float, "hit_anims_block_blend", &ghit_anims_params.block_blend, 0.f, 1.f);
    CMD4(CCC_Float, "hit_anims_reduce_blend", &ghit_anims_params.reduce_blend, 0.f, 1.f);
    CMD4(CCC_Float, "hit_anims_reduce_blend_factor", &ghit_anims_params.reduce_power_factor, 0.0f, 1.0f);
    CMD4(CCC_Integer, "hit_anims_tune", &tune_hit_anims, 0, 1);
/////////////////////////////////////////////HIT ANIMATION END////////////////////////////////////////////////////

    CMD1(CCC_DumpModelBones, "debug_dump_model_bones");

    CMD1(CCC_DrawGameGraphAll, "ai_draw_game_graph_all");
    CMD1(CCC_DrawGameGraphCurrent, "ai_draw_game_graph_current_level");
    CMD1(CCC_DrawGameGraphLevel, "ai_draw_game_graph_level");

    CMD4(CCC_Integer, "ai_dbg_inactive_time", &g_AI_inactive_time, 0, 1000000);

    CMD1(CCC_DebugNode, "ai_dbg_node");
#if defined(USE_DEBUGGER)
    CMD1(CCC_ScriptDbg, "script_debug_break");
    CMD1(CCC_ScriptDbg, "script_debug_stop");
    CMD1(CCC_ScriptDbg, "script_debug_restart");
#endif // #if defined(USE_DEBUGGER)

    CMD1(CCC_ShowMonsterInfo, "ai_monster_info");
    CMD1(CCC_DebugFonts, "debug_fonts");
    CMD1(CCC_TuneAttachableItem, "dbg_adjust_attachable_item");

    CMD1(CCC_ShowAnimationStats, "ai_show_animation_stats");
#endif // DEBUG

#ifndef MASTER_GOLD
    CMD3(CCC_Mask, "ai_ignore_actor", &psAI_Flags, aiIgnoreActor);
#endif // MASTER_GOLD

    // Physics
    CMD1(CCC_PHFps, "ph_frequency");
    CMD1(CCC_SpawnVehicle, "g_spawn_vehicle"); // net253
    // net248 (P4.1): актёр на Jolt CharacterVirtual с правилами Source
    // net740 (P9.3): ph_actor_move, ph_npc_move, ph_car_jolt убраны - только Jolt
    CMD4(CCC_Float, "ph_mv_accel", &ph_console::ph_mv_accel, 0.f, 50.f);
    CMD4(CCC_Integer, "g_ocean", &xrOcean::on, 0, 1); // net957: мировой океан (тест) - вкл
    CMD4(CCC_Float, "g_ocean_level", &xrOcean::level, -500.f, 500.f); // высота поверхности, м
    CMD4(CCC_Float, "g_ocean_buoyancy", &xrOcean::buoyancy, 0.f, 10.f); // плавучесть (x 1000 / плотность)
    CMD4(CCC_Float, "ph_mv_friction", &ph_console::ph_mv_friction, 0.f, 50.f);
    CMD4(CCC_Float, "ph_mv_stopspeed", &ph_console::ph_mv_stopspeed, 0.f, 10.f);
    CMD4(CCC_Float, "ph_mv_airaccel", &ph_console::ph_mv_airaccel, 0.f, 200.f);
    CMD4(CCC_Float, "ph_mv_aircap", &ph_console::ph_mv_aircap, 0.f, 20.f);
    CMD4(CCC_Float, "ph_mv_step", &ph_console::ph_mv_step, 0.f, 1.f);
    CMD4(CCC_Float, "ph_mv_slope", &ph_console::ph_mv_slope, 30.f, 75.f); // net283
    CMD4(CCC_Float, "ph_rd_friction", &ph_console::ph_rd_friction, 0.f, 1.f); // net289
    CMD4(CCC_Float, "ph_knock_speed", &ph_console::ph_knock_speed, 0.f, 50.f); // net291
    CMD4(CCC_Float, "ph_rd_drive", &ph_console::ph_rd_drive, 0.f, 5.f); // net294
    CMD4(CCC_Float, "ph_knock_drop", &ph_console::ph_knock_drop, 0.f, 50.f); // net295
    CMD4(CCC_Float, "ph_knock_jump", &ph_console::ph_knock_jump, 0.f, 5.f); // net297
    CMD4(CCC_Integer, "ph_jolt_threads", &ph_console::ph_jolt_threads, 0, 64); // net402
    CMD4(CCC_Integer, "ph_jolt_mt_bodies", &ph_console::ph_jolt_mt_bodies, 0, 100000); // net402
    CMD4(CCC_Integer, "ph_jolt_ab", &ph_console::ph_jolt_ab, 0, 1); // net403
    CMD4(CCC_Integer, "fx_blood_drops", &fx::fx_blood_drops, 0, 1); // net409 (F3)
    CMD4(CCC_Integer, "fx_impact_particles", &fx::fx_impact_particles, 0, 1); // net410 (F3)
    CMD4(CCC_Integer, "fire_world_enable", &fire_world::fire_world_enable, 0, 1); // net412 (F7)
    CMD1(CCC_FireIgnite, "fire_ignite"); // net415 (F7): поджечь для проверок
    CMD1(CCC_FireClear, "fire_clear"); // net415 (F7): погасить всё
    CMD4(CCC_Float, "ph_wind", &ph_console::ph_wind, 0.f, 10.f); // net373 (W3): ветер по лёгким телам, множитель
    CMD4(CCC_Integer, "g_jump_buffer", &g_jump_buffer_ms, 0, 500); // net374: окно нажатия прыжка до приземления, мс
    CMD4(CCC_Integer, "g_air_crouch", &g_air_crouch, 0, 1); // net375: присед в воздухе - ноги вверх (как в CS2)
    CMD4(CCC_Float, "ph_wind_mass", &ph_console::ph_wind_mass, 0.f, 500.f); // net373: тяжелее, кг, ветер не двигает
    CMD4(CCC_Float, "ph_mv_stick", &ph_console::ph_mv_stick, 0.f, 1.f);
    CMD4(CCC_Float, "ph_mv_maxspeed", &ph_console::ph_mv_maxspeed, 1.f, 50.f);
    CMD4(CCC_Float, "ph_mv_smooth", &ph_console::ph_mv_smooth, 0.f, 0.5f);
    CMD4(CCC_Integer, "ph_mv_grace", &ph_console::ph_mv_grace, 0, 20);
    CMD4(CCC_Float, "ph_mv_water", &ph_console::ph_mv_water, 0.f, 1.f); // net249
    CMD4(CCC_Float, "ph_mv_radius", &ph_console::ph_mv_radius, 0.f, 0.35f); // net656
    CMD4(CCC_Integer, "ph_mv_fake", &ph_console::ph_mv_fake, 0, 4); // net662, net664
    CMD4(CCC_Integer, "ph_car_wheel_fix", &ph_console::ph_car_wheel_fix, 0, 1); // net253
    CMD1(CCC_PHIterations, "ph_iterations");

#ifdef DEBUG
    CMD1(CCC_PHGravity, "ph_gravity");
    CMD4(CCC_FloatBlock, "ph_timefactor", &phTimefactor, 0.000001f, 1000.f);
    CMD4(CCC_FloatBlock, "ph_break_common_factor", &ph_console::phBreakCommonFactor, 0.f, 1000000000.f);
    CMD4(CCC_FloatBlock, "ph_rigid_break_weapon_factor", &ph_console::phRigidBreakWeaponFactor, 0.f, 1000000000.f);
    CMD4(CCC_Integer, "ph_tri_clear_disable_count", &ph_console::ph_tri_clear_disable_count, 0, 255);
    CMD4(CCC_FloatBlock, "ph_tri_query_ex_aabb_rate", &ph_console::ph_tri_query_ex_aabb_rate, 1.01f, 3.f);
#endif // DEBUG

#ifndef MASTER_GOLD
    CMD1(CCC_JumpToLevel, "jump_to_level");
    CMD3(CCC_Mask, "g_god", &psActorFlags, AF_GODMODE);
    CMD1(CCC_ToggleNoClip, "g_no_clip");
    CMD3(CCC_Mask, "g_unlimitedammo", &psActorFlags, AF_UNLIMITEDAMMO);
    CMD1(CCC_Spawn, "g_spawn");
    CMD1(CCC_BlueprintInfo, "bp_info"); // net1228
    CMD1(CCC_SpawnToInventory, "g_spawn_to_inventory");
    CMD1(CCC_Script, "run_script");
    CMD1(CCC_ScriptCommand, "run_string");
    CMD1(CCC_TimeFactor, "time_factor");
#endif // MASTER_GOLD

    CMD3(CCC_Mask, "g_autopickup", &psActorFlags, AF_AUTOPICKUP);
    CMD3(CCC_Mask, "g_dynamic_music", &psActorFlags, AF_DYNAMIC_MUSIC);
    CMD3(CCC_Mask, "g_important_save", &psActorFlags, AF_IMPORTANT_SAVE);
    CMD3(CCC_Mask, "g_loading_stages", &psActorFlags, AF_LOADING_STAGES);
    CMD3(CCC_Mask, "g_always_use_attitude_sensors", &psActorFlags, AF_ALWAYS_USE_ATTITUDE_SENSORS);
    CMD3(CCC_Mask, "g_use_tracers", &psActorFlags, AF_USE_TRACERS);

    CMD4(CCC_Integer, "g_inv_highlight_equipped", &g_inv_highlight_equipped, 0, 1);
    CMD4(CCC_Integer, "g_first_person_death", &g_first_person_death, 0, 1);
    CMD4(CCC_Integer, "g_unload_ammo_after_pick_up", &g_auto_ammo_unload, 0, 1);
    CMD4(CCC_Integer, "g_normalize_mouse_sens", &g_normalize_mouse_sens, 0, 1);
    CMD4(CCC_Integer, "g_normalize_upgrade_mouse_sens", &g_normalize_upgrade_mouse_sens, 0, 1);

    // net129: куда возрождать второго игрока после смерти (game_sv_single.cpp).
    // 0 - рядом с актёром хоста, 1 - в стартовую точку уровня. Читается на
    // хосте в момент респавна, менять можно на лету.
    CMD4(CCC_Integer, "g_p2_respawn_at_start", &g_p2_respawn_at_start, 0, 1);

    // net130: скорость броска предмета из руки SDK, м/с. Одна для всех масс.
    CMD4(CCC_Float, "g_sdk_throw_speed", &g_sdk_throw_speed, 0.5f, 60.f);
    // net258: смена оружия как в CS2 - скорость достать/убрать и мгновенное убирание
    CMD4(CCC_Float, "hud_switch_speed", &g_hud_switch_speed, 1.f, 4.f);
    CMD4(CCC_Float, "hud_reload_speed", &g_hud_reload_speed, 0.5f, 3.f); // net651
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD4(CCC_Integer, "cam_trace", &g_cam_trace, 0, 3000); // net676: замер камеры на N кадров
#endif
    CMD4(CCC_Integer, "hud_fast_switch", &g_hud_fast_switch, 0, 1);
    // net461: покачивание камеры в ритм шагов (фаза - анимация ног, как у звука шагов) и оружие в том же ритме
    CMD4(CCC_Integer, "cam_bob", &g_cam_bob, 0, 1);
    CMD4(CCC_Float, "cam_bob_height", &g_cam_bob_height, 0.f, 0.15f);
    CMD4(CCC_Float, "cam_bob_roll", &g_cam_bob_roll, 0.f, 5.f);
    CMD4(CCC_Float, "cam_bob_kick", &g_cam_bob_kick, 0.f, 5.f);
    CMD4(CCC_Float, "hud_bob", &g_hud_bob, 0.f, 3.f);
    CMD4(CCC_Float, "cam_bob_smooth", &g_cam_bob_smooth, 0.f, 0.3f); // net463
    // net262: на сколько мс в прошлом клиент показывает машину сервера (между снимками)
    CMD4(CCC_Integer, "net_car_delay", &g_net_car_delay, 0, 500);

    CMD4(CCC_Float, "g_look_intensity_min", &psLookIntensityMin, 10.f, 100.f);
    CMD4(CCC_Float, "g_look_intensity_max", &psLookIntensityMax, 10.f, 100.f);
    CMD4(CCC_Float, "g_look_intensity_step", &psLookIntensityStep, 0.f, 10.f);

    CMD4(CCC_Float, "g_cursor_intensity_min", &psCursorIntensityMin, 1.f, 100.f);
    CMD4(CCC_Float, "g_cursor_intensity_max", &psCursorIntensityMax, 1.f, 100.f);
    CMD4(CCC_Float, "g_cursor_intensity_step", &psCursorIntensityStep, 0.f, 10.f);

#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD1(CCC_CleanupTasks, "dbg_cleanup_tasks");
#endif

#ifdef DEBUG
    CMD1(CCC_ShowSmartCastStats, "show_smart_cast_stats");
    CMD1(CCC_ClearSmartCastStats, "clear_smart_cast_stats");

    CMD3(CCC_Mask, "dbg_draw_actor_alive", &dbg_net_Draw_Flags, dbg_draw_actor_alive);
    CMD3(CCC_Mask, "dbg_draw_actor_dead", &dbg_net_Draw_Flags, dbg_draw_actor_dead);
    CMD3(CCC_Mask, "dbg_draw_customzone", &dbg_net_Draw_Flags, dbg_draw_customzone);
    CMD3(CCC_Mask, "dbg_draw_teamzone", &dbg_net_Draw_Flags, dbg_draw_teamzone);
    CMD3(CCC_Mask, "dbg_draw_invitem", &dbg_net_Draw_Flags, dbg_draw_invitem);
    CMD3(CCC_Mask, "dbg_draw_actor_phys", &dbg_net_Draw_Flags, dbg_draw_actor_phys);
    CMD3(CCC_Mask, "dbg_draw_customdetector", &dbg_net_Draw_Flags, dbg_draw_customdetector);
    CMD3(CCC_Mask, "dbg_destroy", &dbg_net_Draw_Flags, dbg_destroy);
    CMD3(CCC_Mask, "dbg_draw_autopickupbox", &dbg_net_Draw_Flags, dbg_draw_autopickupbox);
    CMD3(CCC_Mask, "dbg_draw_rp", &dbg_net_Draw_Flags, dbg_draw_rp);
    CMD3(CCC_Mask, "dbg_draw_climbable", &dbg_net_Draw_Flags, dbg_draw_climbable);
    CMD3(CCC_Mask, "dbg_draw_skeleton", &dbg_net_Draw_Flags, dbg_draw_skeleton);

    CMD3(CCC_Mask, "dbg_draw_ph_contacts", &ph_dbg_draw_mask, phDbgDrawContacts);
    CMD3(CCC_Mask, "dbg_draw_ph_enabled_aabbs", &ph_dbg_draw_mask, phDbgDrawEnabledAABBS);
    CMD3(CCC_Mask, "dbg_draw_ph_intersected_tries", &ph_dbg_draw_mask, phDBgDrawIntersectedTries);
    CMD3(CCC_Mask, "dbg_draw_ph_saved_tries", &ph_dbg_draw_mask, phDbgDrawSavedTries);
    CMD3(CCC_Mask, "dbg_draw_ph_tri_trace", &ph_dbg_draw_mask, phDbgDrawTriTrace);
    CMD3(CCC_Mask, "dbg_draw_ph_positive_tries", &ph_dbg_draw_mask, phDBgDrawPositiveTries);
    CMD3(CCC_Mask, "dbg_draw_ph_negative_tries", &ph_dbg_draw_mask, phDBgDrawNegativeTries);
    CMD3(CCC_Mask, "dbg_draw_ph_tri_test_aabb", &ph_dbg_draw_mask, phDbgDrawTriTestAABB);
    CMD3(CCC_Mask, "dbg_draw_ph_tries_changes_sign", &ph_dbg_draw_mask, phDBgDrawTriesChangesSign);
    CMD3(CCC_Mask, "dbg_draw_ph_tri_point", &ph_dbg_draw_mask, phDbgDrawTriPoint);
    CMD3(CCC_Mask, "dbg_draw_ph_explosion_position", &ph_dbg_draw_mask, phDbgDrawExplosionPos);
    CMD3(CCC_Mask, "dbg_draw_ph_statistics", &ph_dbg_draw_mask, phDbgDrawObjectStatistics);
    CMD3(CCC_Mask, "dbg_draw_ph_mass_centres", &ph_dbg_draw_mask, phDbgDrawMassCenters);
    CMD3(CCC_Mask, "dbg_draw_ph_death_boxes", &ph_dbg_draw_mask, phDbgDrawDeathActivationBox);
    CMD3(CCC_Mask, "dbg_draw_ph_hit_app_pos", &ph_dbg_draw_mask, phHitApplicationPoints);
    CMD3(CCC_Mask, "dbg_draw_ph_cashed_tries_stats", &ph_dbg_draw_mask, phDbgDrawCashedTriesStat);
    CMD3(CCC_Mask, "dbg_draw_ph_car_dynamics", &ph_dbg_draw_mask, phDbgDrawCarDynamics);
    CMD3(CCC_Mask, "dbg_draw_ph_car_plots", &ph_dbg_draw_mask, phDbgDrawCarPlots);
    CMD3(CCC_Mask, "dbg_ph_ladder", &ph_dbg_draw_mask, phDbgLadder);
    CMD3(CCC_Mask, "dbg_draw_ph_explosions", &ph_dbg_draw_mask, phDbgDrawExplosions);
    CMD3(CCC_Mask, "dbg_draw_car_plots_all_trans", &ph_dbg_draw_mask, phDbgDrawCarAllTrnsm);
    CMD3(CCC_Mask, "dbg_draw_ph_zbuffer_disable", &ph_dbg_draw_mask, phDbgDrawZDisable);
    CMD3(CCC_Mask, "dbg_ph_obj_collision_damage", &ph_dbg_draw_mask, phDbgDispObjCollisionDammage);
    CMD_RADIOGROUPMASK2("dbg_ph_ai_always_phmove", &ph_dbg_draw_mask, phDbgAlwaysUseAiPhMove, "dbg_ph_ai_never_phmove",
        &ph_dbg_draw_mask, phDbgNeverUseAiPhMove);
    CMD3(CCC_Mask, "dbg_ph_ik", &ph_dbg_draw_mask, phDbgIK);
    CMD3(CCC_Mask, "dbg_ph_ik_off", &ph_dbg_draw_mask1, phDbgIKOff);
    CMD3(CCC_Mask, "dbg_draw_ph_ik_goal", &ph_dbg_draw_mask, phDbgDrawIKGoal);
    CMD3(CCC_Mask, "dbg_ph_ik_limits", &ph_dbg_draw_mask, phDbgIKLimits);
    CMD3(CCC_Mask, "dbg_ph_character_control", &ph_dbg_draw_mask, phDbgCharacterControl);
    CMD3(CCC_Mask, "dbg_draw_ph_ray_motions", &ph_dbg_draw_mask, phDbgDrawRayMotions);
    CMD4(CCC_Float, "dbg_ph_vel_collid_damage_to_display", &dbg_vel_collid_damage_to_display, 0.f, 1000.f);
    CMD4(CCC_DbgBullets, "dbg_draw_bullet_hit", &g_bDrawBulletHit, 0, 1);
    CMD4(CCC_Integer, "dbg_draw_fb_crosshair", &g_bDrawFirstBulletCrosshair, 0, 1);
    CMD1(CCC_DbgPhTrackObj, "dbg_track_obj");
    CMD3(CCC_Mask, "dbg_ph_actor_restriction", &ph_dbg_draw_mask1, ph_m1_DbgActorRestriction);
    CMD3(CCC_Mask, "dbg_draw_ph_hit_anims", &ph_dbg_draw_mask1, phDbgHitAnims);
    CMD3(CCC_Mask, "dbg_draw_ph_ik_limits", &ph_dbg_draw_mask1, phDbgDrawIKLimits);
    CMD3(CCC_Mask, "dbg_draw_ph_ik_predict", &ph_dbg_draw_mask1, phDbgDrawIKPredict);
    CMD3(CCC_Mask, "dbg_draw_ph_ik_collision", &ph_dbg_draw_mask1, phDbgDrawIKCollision);
    CMD3(CCC_Mask, "dbg_draw_ph_ik_shift_object", &ph_dbg_draw_mask1, phDbgDrawIKSHiftObject);
    CMD3(CCC_Mask, "dbg_draw_ph_ik_blending", &ph_dbg_draw_mask1, phDbgDrawIKBlending);
    CMD1(CCC_DBGDrawCashedClear, "dbg_ph_cashed_clear");
    extern XRGAMEPLAY_DATA BOOL dbg_draw_character_bones;
    extern XRGAMEPLAY_DATA BOOL dbg_draw_character_physics;
    extern XRGAMEPLAY_DATA BOOL dbg_draw_character_binds;
    extern XRGAMEPLAY_DATA BOOL dbg_draw_character_physics_pones;
    extern BOOL ik_cam_shift;
    CMD4(CCC_Integer, "dbg_draw_character_bones", &dbg_draw_character_bones, FALSE, TRUE);
    CMD4(CCC_Integer, "dbg_draw_character_physics", &dbg_draw_character_physics, FALSE, TRUE);
    CMD4(CCC_Integer, "dbg_draw_character_binds", &dbg_draw_character_binds, FALSE, TRUE);
    CMD4(CCC_Integer, "dbg_draw_character_physics_pones", &dbg_draw_character_physics_pones, FALSE, TRUE);

    CMD4(CCC_Integer, "ik_cam_shift", &ik_cam_shift, FALSE, TRUE);

    extern float ik_cam_shift_tolerance;
    CMD4(CCC_Float, "ik_cam_shift_tolerance", &ik_cam_shift_tolerance, 0.f, 2.f);
    extern float ik_cam_shift_speed;
    CMD4(CCC_Float, "ik_cam_shift_speed", &ik_cam_shift_speed, 0.f, 1.f);
    extern float ik_cam_shift_interpolation;
    CMD4(CCC_Float, "ik_cam_shift_interpolation", &ik_cam_shift_interpolation, 1.f, 10.f);
    extern BOOL dbg_draw_doors;
    CMD4(CCC_Integer, "dbg_draw_doors", &dbg_draw_doors, FALSE, TRUE);

    /*
    extern int ik_allign_free_foot;
    extern int ik_local_blending;
    extern int ik_blend_free_foot;
    extern int ik_collide_blend;
        CMD4(CCC_Integer,	"ik_allign_free_foot"			,&ik_allign_free_foot,	0,	1);
        CMD4(CCC_Integer,	"ik_local_blending"				,&ik_local_blending,	0,	1);
        CMD4(CCC_Integer,	"ik_blend_free_foot"			,&ik_blend_free_foot,	0,	1);
        CMD4(CCC_Integer,	"ik_collide_blend"				,&ik_collide_blend,	0,	1);
    */
    extern XRGAMEPLAY_DATA BOOL dbg_draw_ragdoll_spawn;
    CMD4(CCC_Integer, "dbg_draw_ragdoll_spawn", &dbg_draw_ragdoll_spawn, FALSE, TRUE);
    extern XRGAMEPLAY_DATA BOOL debug_step_info;
    extern XRGAMEPLAY_DATA BOOL debug_step_info_load;
    CMD4(CCC_Integer, "debug_step_info", &debug_step_info, FALSE, TRUE);
    CMD4(CCC_Integer, "debug_step_info_load", &debug_step_info_load, FALSE, TRUE);
    extern XRGAMEPLAY_DATA BOOL debug_character_material_load;
    CMD4(CCC_Integer, "debug_character_material_load", &debug_character_material_load, FALSE, TRUE);
    extern XRPHYSICS_API BOOL dbg_draw_camera_collision;
    CMD4(CCC_Integer, "dbg_draw_camera_collision", &dbg_draw_camera_collision, FALSE, TRUE);
    extern XRPHYSICS_API float camera_collision_character_skin_depth;
    extern XRPHYSICS_API float camera_collision_character_shift_z;
    CMD4(CCC_FloatBlock, "camera_collision_character_shift_z", &camera_collision_character_shift_z, 0.f, 1.f);
    CMD4(CCC_FloatBlock, "camera_collision_character_skin_depth", &camera_collision_character_skin_depth, 0.f, 1.f);
    extern XRGAMEPLAY_DATA BOOL dbg_draw_animation_movement_controller;
    CMD4(CCC_Integer, "dbg_draw_animation_movement_controller", &dbg_draw_animation_movement_controller, FALSE, TRUE);

    /*
    enum
    {
        dbg_track_obj_blends_bp_0			= 1<< 0,
        dbg_track_obj_blends_bp_1			= 1<< 1,
        dbg_track_obj_blends_bp_2			= 1<< 2,
        dbg_track_obj_blends_bp_3			= 1<< 3,
        dbg_track_obj_blends_motion_name	= 1<< 4,
        dbg_track_obj_blends_time			= 1<< 5,
        dbg_track_obj_blends_ammount		= 1<< 6,
        dbg_track_obj_blends_mix_params		= 1<< 7,
        dbg_track_obj_blends_flags			= 1<< 8,
        dbg_track_obj_blends_state			= 1<< 9,
        dbg_track_obj_blends_dump			= 1<< 10
    };
    */
    extern XRGAMEPLAY_DATA Flags32 dbg_track_obj_flags;
    CMD3(CCC_Mask, "dbg_track_obj_blends_bp_0", &dbg_track_obj_flags, dbg_track_obj_blends_bp_0);
    CMD3(CCC_Mask, "dbg_track_obj_blends_bp_1", &dbg_track_obj_flags, dbg_track_obj_blends_bp_1);
    CMD3(CCC_Mask, "dbg_track_obj_blends_bp_2", &dbg_track_obj_flags, dbg_track_obj_blends_bp_2);
    CMD3(CCC_Mask, "dbg_track_obj_blends_bp_3", &dbg_track_obj_flags, dbg_track_obj_blends_bp_3);
    CMD3(CCC_Mask, "dbg_track_obj_blends_motion_name", &dbg_track_obj_flags, dbg_track_obj_blends_motion_name);
    CMD3(CCC_Mask, "dbg_track_obj_blends_time", &dbg_track_obj_flags, dbg_track_obj_blends_time);

    CMD3(CCC_Mask, "dbg_track_obj_blends_ammount", &dbg_track_obj_flags, dbg_track_obj_blends_ammount);
    CMD3(CCC_Mask, "dbg_track_obj_blends_mix_params", &dbg_track_obj_flags, dbg_track_obj_blends_mix_params);
    CMD3(CCC_Mask, "dbg_track_obj_blends_flags", &dbg_track_obj_flags, dbg_track_obj_blends_flags);
    CMD3(CCC_Mask, "dbg_track_obj_blends_state", &dbg_track_obj_flags, dbg_track_obj_blends_state);
    CMD3(CCC_Mask, "dbg_track_obj_blends_dump", &dbg_track_obj_flags, dbg_track_obj_blends_dump);

    CMD1(CCC_DbgVar, "dbg_var");

    extern XRGAMEPLAY_DATA float dbg_text_height_scale;
    CMD4(CCC_FloatBlock, "dbg_text_height_scale", &dbg_text_height_scale, 0.2f, 5.f);
#endif

#ifdef DEBUG
    CMD1(CCC_DumpInfos, "dump_infos");
    CMD1(CCC_DumpTasks, "dump_tasks");
    CMD1(CCC_DumpMap, "dump_map");
    CMD1(CCC_DumpCreatures, "dump_creatures");

#endif

    CMD3(CCC_Mask, "cl_dynamiccrosshair", &psHUD_Flags, HUD_CROSSHAIR_DYNAMIC);
    CMD1(CCC_MainMenu, "main_menu");

#ifndef MASTER_GOLD
    CMD1(CCC_StartTimeSingle, "start_time_single");
    CMD4(CCC_TimeFactorSingle, "time_factor_single", &g_fTimeFactor, 0.f, 1000.0f);
#endif // MASTER_GOLD

    g_uCommonFlags.zero();
    g_uCommonFlags.set(flAiUseTorchDynamicLights, TRUE);

    CMD3(CCC_Mask, "ai_use_torch_dynamic_lights", &g_uCommonFlags, flAiUseTorchDynamicLights);

#ifndef MASTER_GOLD
    CMD4(CCC_Vector3, "psp_cam_offset", &CCameraLook2::m_cam_offset, Fvector().set(-1000, -1000, -1000),
        Fvector().set(1000, 1000, 1000));
#endif // MASTER_GOLD

#ifdef DEBUG
    CMD1(CCC_Crash, "crash");
    CMD1(CCC_DumpObjects, "dump_all_objects");
    CMD3(CCC_String, "stalker_death_anim", dbg_stalker_death_anim, 32);
    CMD4(CCC_Integer, "death_anim_debug", &death_anim_debug, FALSE, TRUE);
    CMD4(CCC_Integer, "death_anim_velocity", &b_death_anim_velocity, FALSE, TRUE);
    CMD4(CCC_Integer, "dbg_imotion_draw_velocity", &dbg_imotion_draw_velocity, FALSE, TRUE);
    CMD4(CCC_Integer, "dbg_imotion_collide_debug", &dbg_imotion_collide_debug, FALSE, TRUE);

    CMD4(CCC_Integer, "dbg_imotion_draw_skeleton", &dbg_imotion_draw_skeleton, FALSE, TRUE);
    CMD4(CCC_Float, "dbg_imotion_draw_velocity_scale", &dbg_imotion_draw_velocity_scale, 0.0001f, 100.0f);

    CMD4(CCC_Integer, "dbg_show_ani_info", &g_ShowAnimationInfo, 0, 1);
    CMD4(CCC_Integer, "dbg_dump_physics_step", &ph_console::g_bDebugDumpPhysicsStep, 0, 1);
    CMD1(CCC_InvUpgradesHierarchy, "inv_upgrades_hierarchy");
    CMD1(CCC_InvUpgradesCurItem, "inv_upgrades_cur_item");
    CMD4(CCC_Integer, "inv_upgrades_log", &g_upgrades_log, 0, 1);
    CMD1(CCC_InvDropAllItems, "inv_drop_all_items");

    extern XRGAMEPLAY_DATA BOOL dbg_moving_bones_snd_player;
    CMD4(CCC_Integer, "dbg_bones_snd_player", &dbg_moving_bones_snd_player, FALSE, TRUE);
#endif
    CMD4(CCC_Float, "con_sensitive", &g_console_sensitive, 0.01f, 1.0f);
    CMD4(CCC_Integer, "wpn_aim_toggle", &b_toggle_weapon_aim, 0, 1);

#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD1(CCC_AiTrace, "ai_trace");
#endif
    CMD1(CCC_ALifeOnlineUpdate, "alife_online_update");
    CMD1(CCC_AiStalkerRemote, "ai_stalker_remote");
    CMD1(CCC_UIStyle, "ui_style");
    CMD1(CCC_UIRestart, "ui_restart");

#ifdef DEBUG
    CMD4(CCC_Float, "ai_smart_cover_animation_speed_factor", &g_smart_cover_animation_speed_factor, .1f, 10.f);
    CMD4(CCC_Float, "air_resistance_epsilon", &air_resistance_epsilon, .0f, 1.f);
#endif // #ifdef DEBUG

    CMD4(CCC_Integer, "g_sleep_time", &psActorSleepTime, 1, 24);

    CMD4(CCC_Integer, "ai_use_old_vision", &g_ai_use_old_vision, 0, 1);

    CMD4(CCC_Integer, "ai_die_in_anomaly", &g_ai_die_in_anomaly, 0, 1); //Alundaio

    CMD4(CCC_Float, "ai_aim_predict_time", &g_aim_predict_time, 0.f, 10.f);

#ifdef DEBUG
    // extern BOOL g_use_new_ballistics;
    // CMD4(CCC_Integer,	"use_new_ballistics",	&g_use_new_ballistics, 0, 1);
    extern XRGAMEPLAY_DATA float g_bullet_time_factor;
    CMD4(CCC_Float, "g_bullet_time_factor", &g_bullet_time_factor, 0.f, 10.f);
#endif

#ifdef DEBUG
    extern XRGAMEPLAY_DATA BOOL g_ai_dbg_sight;
    CMD4(CCC_Integer, "ai_dbg_sight", &g_ai_dbg_sight, 0, 1);
#endif // #ifdef DEBUG

    //Alundaio: Scoped outside DEBUG
    extern XRGAMEPLAY_DATA BOOL g_ai_aim_use_smooth_aim;
    CMD4(CCC_Integer, "ai_aim_use_smooth_aim", &g_ai_aim_use_smooth_aim, 0, 1);

    extern XRGAMEPLAY_DATA float g_ai_aim_min_speed;
    CMD4(CCC_Float, "ai_aim_min_speed", &g_ai_aim_min_speed, 0.f, 10.f * PI);

    // net700: прицеливание актёра - скорость подъёма к прицелу (x к zoom_rotate_time), первая пуля очереди в центр
    extern float g_wpn_aim_speed;
    CMD4(CCC_Float, "wpn_aim_speed", &g_wpn_aim_speed, 0.25f, 10.f);
    extern int g_wpn_first_shot_center;
    CMD4(CCC_Integer, "wpn_first_shot_center", &g_wpn_first_shot_center, 0, 1);
    extern int g_wpn_aim_diag;
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD4(CCC_Integer, "wpn_aim_diag", &g_wpn_aim_diag, 0, 1); // net701
#endif

    extern XRGAMEPLAY_DATA float g_ai_aim_min_angle;
    CMD4(CCC_Float, "ai_aim_min_angle", &g_ai_aim_min_angle, 0.f, 10.f * PI);

    extern XRGAMEPLAY_DATA float g_ai_aim_max_angle;
    CMD4(CCC_Float, "ai_aim_max_angle", &g_ai_aim_max_angle, 0.f, 10.f * PI);

#ifdef DEBUG
    extern XRGAMEPLAY_DATA BOOL g_debug_doors;
    CMD4(CCC_Integer, "ai_debug_doors", &g_debug_doors, 0, 1);
#endif // #ifdef DEBUG

    *g_last_saved_game = 0;

    CMD3(CCC_String, "slot_0", g_quick_use_slots[0], 32);
    CMD3(CCC_String, "slot_1", g_quick_use_slots[1], 32);
    CMD3(CCC_String, "slot_2", g_quick_use_slots[2], 32);
    CMD3(CCC_String, "slot_3", g_quick_use_slots[3], 32);

    CMD4(CCC_Integer, "keypress_on_start", &g_keypress_on_start, 0, 1);
    CMD1(CCC_UI_Time_Factor, "ui_time_factor");
    CMD2(CCC_UI_Time_Dilation_Mode, "time_dilation_inventory", UITimeDilator::Inventory);
    CMD2(CCC_UI_Time_Dilation_Mode, "time_dilation_pda", UITimeDilator::Pda);

    register_net_console_commands();
}
