// net181 (I3): сетевые консольные команды, пережившие удаление console_commands_mp.cpp
// вместе с режимами DM/TDM/AHunt/CTA и GameSpy. Здесь только то, что относится к
// транспорту, интерполяции, отладке сети и управлению подключёнными игроками;
// голосования, баны по cd-key, скриншоты/дампы конфигов, демо MP, настройки
// режимов и gs_* ушли вместе с режимами.
#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"
#include "level/Level.h"
#include "server/xrServer.h"
#include "xrServer_Object_Base.h"
#include "Core/xrCore/net/NET_Messages.h"
#include "Core/xrCore/net/NET_Rights.h"
#include "actor/Actor.h"
#include "Engine/xrEngine/SdkCamera.h"

namespace detail::console_commands::net
{
static constexpr pcstr STRING_KICKED_BY_SERVER = "st_kicked_by_server";
}

extern XRGAMEPLAY_DATA float g_cl_lvInterp;
extern int g_cl_InterpolationType; // 0 - Linear, 1 - BSpline, 2 - HSpline
extern u32 g_cl_InterpolationMaxPoints;
extern BOOL g_b_COD_PickUpMode;
extern int g_iWeaponRemove;
extern int g_iCorpseRemove;
extern XRGAMEPLAY_DATA BOOL g_SV_Disable_Auth_Check;
extern XRGAMEPLAY_DATA BOOL g_sv_ignore_version_mismatch;
extern XRGAMEPLAY_DATA int g_Dump_Update_Write;
extern XRGAMEPLAY_DATA int g_Dump_Update_Read;
extern XRGAMEPLAY_DATA u32 g_sv_dwMaxClientPing;
extern XRGAMEPLAY_DATA u32 g_sv_Client_Reconnect_Time;
extern XRGAMEPLAY_DATA int g_dwEventDelay; // NET_Queue.h; // net1241 (G1b): определение - console/console_vars.cpp (механизм)

#ifdef DEBUG
extern XRGAMEPLAY_DATA s32 lag_simmulator_min_ping;
extern XRGAMEPLAY_DATA s32 lag_simmulator_max_ping;
#endif

extern XRGAMEPLAY_DATA BOOL g_sv_write_updates_bin;
extern XRGAMEPLAY_DATA Flags8 g_sv_traffic_optimization_level;
extern XRGAMEPLAY_DATA Flags8 g_sv_available_traffic_optimization_level;

void XRCORE_API DumpNetCompressorStats(bool brief);
extern BOOL XRCORE_API g_net_compressor_enabled;
extern BOOL XRCORE_API g_net_compressor_gather_stats;

class CCC_Net_CL_Resync : public IConsole_Command
{
public:
    CCC_Net_CL_Resync(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { Level().net_Syncronize(); }
    virtual void Info(TInfo& I) { xr_strcpy(I, "resyncronize client"); }
};

class CCC_Net_CL_ClearStats : public IConsole_Command
{
public:
    CCC_Net_CL_ClearStats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { Level().ClearStatistic(); }
    virtual void Info(TInfo& I) { xr_strcpy(I, "clear client net statistic"); }
};

class CCC_Net_SV_ClearStats : public IConsole_Command
{
public:
    CCC_Net_SV_ClearStats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { Level().Server->ClearStatistic(); }
    virtual void Info(TInfo& I) { xr_strcpy(I, "clear server net statistic"); }
};

#ifdef DEBUG
class CCC_Dbg_NumObjects : public IConsole_Command
{
public:
    CCC_Dbg_NumObjects(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        u32 SVObjNum = (OnServer()) ? Level().Server->GetEntitiesNum() : 0;
        xr_vector<u16> SObjID;
        for (u32 i = 0; i < SVObjNum; i++)
        {
            CSE_Abstract* pEntity = Level().Server->GetEntity(i);
            SObjID.push_back(pEntity->ID);
        };
        std::sort(SObjID.begin(), SObjID.end());

        u32 CLObjNum = Level().Objects.o_count();
        xr_vector<u16> CObjID;
        for (u32 i = 0; i < CLObjNum; i++)
        {
            CObjID.push_back(Level().Objects.o_get_by_iterator(i)->ID());
        };
        std::sort(CObjID.begin(), CObjID.end());

        Msg("Client Objects : %d", CLObjNum);
        Msg("Server Objects : %d", SVObjNum);

        for (u32 CO = 0; CO < _max(CLObjNum, SVObjNum); CO++)
        {
            if (CO < CLObjNum && CO < SVObjNum)
            {
                CSE_Abstract* pEntity = Level().Server->ID_to_entity(SObjID[CO]);
                IGameObject* pObj = Level().Objects.net_Find(CObjID[CO]);
                char color = (pObj->ID() == pEntity->ID) ? '-' : '!';

                Msg("%c %4d: Client - %20s[%5d] <===> Server - %s [%d]", color, CO + 1, pObj->cNameSect().c_str(), pObj->ID(),
                    pEntity->s_name.c_str(), pEntity->ID);
            }
            else
            {
                if (CO < CLObjNum)
                {
                    IGameObject* pObj = Level().Objects.net_Find(CObjID[CO]);
                    Msg("! %2d: Client - %s [%d] <===> Server - -----------------", CO + 1, pObj->cNameSect().c_str(),
                        pObj->ID());
                }
                else
                {
                    CSE_Abstract* pEntity = Level().Server->ID_to_entity(SObjID[CO]);
                    Msg("! %2d: Client - ----- <===> Server - %s [%d]", CO + 1, pEntity->s_name.c_str(), pEntity->ID);
                }
            }
        };

        Msg("Client Objects : %d", CLObjNum);
        Msg("Server Objects : %d", SVObjNum);
    }
    virtual void Info(TInfo& I) { xr_strcpy(I, "dbg Num Objects"); }
};
#endif // DEBUG

static ClientID last_printed_player;
#define LAST_PRINTED_PLAYER_STR "last_printed"

class CCC_KickPlayerByID : public IConsole_Command
{
public:
    CCC_KickPlayerByID(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = false; };
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel || !Level().Server || !Level().Server->GetGameState())
            return;

        u32 len = xr_strlen(args);
        if ((len == 0) || (len >= 128)) // one digit and raid:%u
            return;
        ClientID client_id(0);

        if (!strncmp(args, LAST_PRINTED_PLAYER_STR, sizeof(LAST_PRINTED_PLAYER_STR) - 1))
        {
            client_id = last_printed_player;
        }
        else
        {
            u32 tmp_client_id;
            if (sscanf(args, "%u", &tmp_client_id) != 1)
            {
                Msg("! ERROR: bad command parameters.");
                Msg("Kick player. Format: \"sv_kick_id <player session id | \'%s\'>\". To receive list of players ids "
                    "see "
                    "sv_listplayers",
                    LAST_PRINTED_PLAYER_STR);
                return;
            }
            client_id.set(tmp_client_id);
        }

        IClient* tmp_client = Level().Server->GetClientByID(client_id);

        if (tmp_client && (tmp_client != Level().Server->GetServerClient()))
        {
            Msg("Disconnecting : client %u", client_id.value());
            xrClientData* tmpxrclient = static_cast<xrClientData*>(tmp_client);
            if (!tmpxrclient->m_admin_rights.m_has_admin_rights)
            {
                Level().Server->DisconnectClient(tmp_client, ::detail::console_commands::net::STRING_KICKED_BY_SERVER);
            }
            else
            {
                Msg("! Can't disconnect client with admin rights %u", client_id.value());
            }
        }
        else
        {
            Msg("! Can't disconnect client %u", client_id.value());
        }
    };

    virtual void Info(TInfo& I) { xr_strcpy(I, "Kick player by ID."); }
};

#define RAPREFIX "raid:"
static char const* exclude_raid_from_args(LPCSTR args, pstr dest, size_t dest_size)
{
    strncpy_s(dest, dest_size, args, dest_size - 1);
    char* tmp_str = strrchr(dest, ' ');
    if (!tmp_str)
        tmp_str = dest;
    char* raidstr = strstr(tmp_str, RAPREFIX);
    if (raidstr)
    {
        if (raidstr <= tmp_str)
            *raidstr = 0;
        else
            *(raidstr - 1) = 0; // with ' '
    }
    dest[dest_size - 1] = 0;
    return dest;
}

// net1074 (RL1): sv_sdk_grant / sv_sdk_revoke <id | 'last'> - право SDK на лету (только сервер).
class CCC_SdkRight : public IConsole_Command
{
    bool m_grant;

public:
    CCC_SdkRight(LPCSTR N, bool grant) : IConsole_Command(N), m_grant(grant) { bEmptyArgsHandled = false; }
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel || !Level().Server)
        {
            Msg("! %s: нет сервера на этом процессе", cName);
            return;
        }
        ClientID client_id(0);
        if (!strncmp(args, LAST_PRINTED_PLAYER_STR, sizeof(LAST_PRINTED_PLAYER_STR) - 1))
            client_id = last_printed_player;
        else
        {
            u32 id;
            if (sscanf(args, "%u", &id) != 1)
            {
                Msg("! %s <player session id | '%s'> (см. sv_listplayers)", cName, LAST_PRINTED_PLAYER_STR);
                return;
            }
            client_id.set(id);
        }
        IClient* C = Level().Server->GetClientByID(client_id);
        if (!C)
        {
            Msg("! %s: клиент %u не найден", cName, client_id.value());
            return;
        }
        const u32 rights = m_grant ? (C->rights | netrights::right_sdk) : (C->rights & ~netrights::right_sdk);
        Level().Server->SetClientRights(C, rights);
    }
};

// net1074 (RL1b): наблюдение за игроками из SDK. Работает на любой стороне: актёры берутся из
// объектов уровня этого процесса (у клиента SDK это актёр хоста/другого клиента, у сервера - все).
namespace
{
u16 g_sdk_follow_id = 0; // 0 - не следим
bool g_sdk_follow_on = false;

CActor* sdk_find_actor(u16 id)
{
    return smart_cast<CActor*>(Level().Objects.net_Find(id));
}

// Камера SDK за спиной актёра, смотрит на него. smooth: 1 - сразу, <1 - догоняет.
bool sdk_camera_to_actor(CActor* A, float smooth)
{
    if (!A || !SdkCameraAttach())
        return false;
    Fvector eye = A->Position();
    eye.y += 1.6f;
    const Fvector back = A->XFORM().k;
    Fvector want;
    want.set(eye.x - back.x * 3.f, eye.y + 0.6f, eye.z - back.z * 3.f);
    Fvector cur, hpb;
    float fov = 0.f;
    SdkCameraGet(cur, hpb, fov);
    if (smooth < 1.f)
        want.lerp(cur, want, smooth);
    Fvector dir;
    dir.sub(eye, want);
    if (dir.magnitude() < 1e-3f)
        return true;
    dir.normalize();
    float h = atan2f(dir.x, dir.z);
    if (h < 0.f)
        h += PI_MUL_2;
    hpb.set(h, asinf(dir.y), 0.f);
    return SdkCameraSet(want, hpb, fov);
}
} // namespace

// Вызывается каждый кадр из CLevel::OnFrame.
void sdk_observe_tick_domain() // net1246 (G1b.12): CLevel зовёт sdk_observe_tick (domain_hooks.cpp)
{
    if (!g_sdk_follow_on)
        return;
    CActor* A = sdk_find_actor(g_sdk_follow_id);
    if (!A)
    {
        Msg("* sdk_follow: объект %u пропал - слежение выключено", g_sdk_follow_id);
        g_sdk_follow_on = false;
        return;
    }
    sdk_camera_to_actor(A, 0.2f);
}

void sdk_observe_reset()
{
    g_sdk_follow_on = false;
    g_sdk_follow_id = 0;
}

class CCC_SdkPlayers : public IConsole_Command
{
public:
    CCC_SdkPlayers(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR)
    {
        if (!g_pGameLevel)
        {
            Msg("! sdk_players: уровня нет");
            return;
        }
        Fvector cam;
        cam.set(0, 0, 0);
        Fvector dummy;
        SdkViewGet(cam, dummy);
        const u32 n = Level().Objects.o_count();
        u32 found = 0;
        Msg("- ----actors begin-----");
        for (u32 i = 0; i < n; ++i)
        {
            CActor* A = smart_cast<CActor*>(Level().Objects.o_get_by_iterator(i));
            if (!A)
                continue;
            ++found;
            const Fvector p = A->Position();
            Msg("- (id : %u), (name : %s), (%s%s%s), (pos : %.1f %.1f %.1f), (hp : %.2f), (dist : %.1f m)", A->ID(),
                A->cName().c_str(), A->Local() ? "local" : "remote",
                A == Level().CurrentViewEntity() ? ", view" : "", A->g_Alive() ? "" : ", dead", p.x, p.y, p.z,
                A->GetfHealth(), cam.distance_to(p));
        }
        Msg("- ----actors end: %u-----", found);
        if (g_sdk_follow_on)
            Msg("- следим за объектом %u (sdk_follow 0 - выключить)", g_sdk_follow_id);
    }
};

// sdk_goto <id>: камера SDK к актёру (один раз). sdk_follow <id|0>: следовать за ним.
class CCC_SdkGoto : public IConsole_Command
{
    bool m_follow;

public:
    CCC_SdkGoto(LPCSTR N, bool follow) : IConsole_Command(N), m_follow(follow) { bEmptyArgsHandled = false; }
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel)
        {
            Msg("! %s: уровня нет", cName);
            return;
        }
        u32 id = 0;
        if (sscanf(args, "%u", &id) != 1)
        {
            Msg("! %s <id актёра> (список - sdk_players)%s", cName, m_follow ? "; 0 - выключить" : "");
            return;
        }
        if (m_follow && id == 0)
        {
            sdk_observe_reset();
            Msg("- sdk_follow: выключено");
            return;
        }
        CActor* A = sdk_find_actor(u16(id));
        if (!A)
        {
            Msg("! %s: актёра %u нет (sdk_players)", cName, id);
            return;
        }
        if (!sdk_camera_to_actor(A, 1.f))
        {
            Msg("! %s: камера SDK недоступна", cName);
            return;
        }
        Msg("- %s: камера у '%s' (%u)", cName, A->cName().c_str(), id);
        if (m_follow)
        {
            g_sdk_follow_id = u16(id);
            g_sdk_follow_on = true;
        }
        else
            g_sdk_follow_on = false;
    }
};

// net1074: cl_rights - какие права дал нам сервер.
class CCC_ClRights : public IConsole_Command
{
public:
    CCC_ClRights(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(LPCSTR)
    {
        if (!g_pGameLevel)
        {
            Msg("! cl_rights: уровня нет");
            return;
        }
        const u32 r = Level().GetRights();
        Msg("- cl_rights = 0x%x%s", r, (r & netrights::right_sdk) ? " (sdk)" : "");
    }
};

class CCC_ListPlayers : public IConsole_Command
{
public:
    CCC_ListPlayers(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        if (!g_pGameLevel || !Level().Server || !Level().Server->GetGameState())
            return;

        u32 cnt = Level().Server->GetGameState()->get_players_count();
        Msg("- Total Players : %d", cnt);
        Msg("- ----player list begin-----");
        struct PlayersEnumerator
        {
            LPCSTR filter_string;
            PlayersEnumerator() { filter_string = NULL; }
            void operator()(IClient* client)
            {
                xrClientData* l_pC = (xrClientData*)client;
                if (!l_pC)
                    return;
                ip_address Address;
                DWORD dwPort = 0;
                Level().Server->GetClientAddress(client->ID, Address, &dwPort);
                string512 tmp_string;
                xr_sprintf(tmp_string, "- (player session id : %u), (name : %s), (ip: %s), (ping: %u), (sdk: %s);",
                    client->ID.value(), l_pC->ps->getName(), Address.to_string().c_str(), l_pC->ps->ping,
                    (client->rights & netrights::right_sdk) ? "yes" : "no");
                if (filter_string)
                {
                    if (strstr(tmp_string, filter_string))
                    {
                        Msg(tmp_string);
                        last_printed_player = client->ID;
                    }
                }
                else
                {
                    Msg(tmp_string);
                    last_printed_player = client->ID;
                }
            }
        };
        PlayersEnumerator tmp_functor;
        string512 filter_string;
        string512 tmp_dest;
        if (xr_strlen(args))
        {
            exclude_raid_from_args(args, tmp_dest, sizeof(tmp_dest));
            if (xr_strlen(tmp_dest))
            {
                sscanf(tmp_dest, "%s", filter_string);
                tmp_functor.filter_string = filter_string;
            }
        }
        Level().Server->ForEachClientDo(tmp_functor);
        Msg("- ----player list end-------");
    };

    virtual void Info(TInfo& I) { xr_strcpy(I, "List Players. Format: \"sv_listplayers [ filter string ]\""); }
};

class CCC_AuthCheck : public CCC_Integer
{
public:
    CCC_AuthCheck(LPCSTR N, int* V, int _min = 0, int _max = 999) : CCC_Integer(N, V, _min, _max){};
    virtual void Save(IWriter* F){};
};

class CCC_GetServerAddress : public IConsole_Command
{
public:
    CCC_GetServerAddress(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args)
    {
        ip_address Address;
        u32 dwPort = 0;

        Level().GetServerAddress(Address, &dwPort);

        Msg("Server Address - %s:%i", Address.to_string().c_str(), dwPort);
    };

    virtual void Info(TInfo& I) { xr_strcpy(I, "List Players"); }
};

class CCC_SV_Integer : public CCC_Integer
{
public:
    CCC_SV_Integer(LPCSTR N, int* V, int _min = 0, int _max = 999) : CCC_Integer(N, V, _min, _max){};

    virtual void Execute(LPCSTR args)
    {
        CCC_Integer::Execute(args);

        if (!g_pGameLevel || !Level().Server || !Level().Server->GetGameState())
            return;

        Level().Server->GetGameState()->signal_Syncronize();
    }
};

class CCC_CompressorStatus : public IConsole_Command
{
public:
    CCC_CompressorStatus(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = false; };
    virtual void Execute(LPCSTR args)
    {
        if (strstr(args, "info_full"))
            DumpNetCompressorStats(false);
        else if (strstr(args, "info"))
            DumpNetCompressorStats(true);
        else
            InvalidSyntax();
    }
    virtual void Info(TInfo& I) { xr_strcpy(I, "valid arguments is [info info_full on off]"); }
};

class CCC_TrafficOptimizationLevel : public CCC_Integer
{
    int dummy;

public:
    CCC_TrafficOptimizationLevel(pcstr name) : CCC_Integer(name, &dummy, 0, 7) {}

    void Execute(pcstr args) override
    {
        CCC_Integer::Execute(args);
        g_sv_traffic_optimization_level._and(g_sv_available_traffic_optimization_level, static_cast<u8>(dummy));
        dummy = g_sv_traffic_optimization_level.get();
    }
};

void register_net_console_commands()
{
    ZoneScoped;

    // Net Interpolation
    CMD4(CCC_Float, "net_cl_interpolation", &g_cl_lvInterp, -1, 1);
    CMD4(CCC_Integer, "net_cl_icurvetype", &g_cl_InterpolationType, 0, 2);
    CMD4(CCC_Integer, "net_cl_icurvesize", (int*)&g_cl_InterpolationMaxPoints, 0, 2000);

    CMD1(CCC_Net_CL_Resync, "net_cl_resync");
    CMD1(CCC_Net_CL_ClearStats, "net_cl_clearstats");
    CMD1(CCC_Net_SV_ClearStats, "net_sv_clearstats");

    // Network
#ifdef DEBUG
    CMD4(CCC_Integer, "net_cl_update_rate", &psNET_ClientUpdate, 20, 100);
    CMD4(CCC_Integer, "net_cl_pending_lim", &psNET_ClientPending, 0, 10);
#endif
    CMD4(CCC_Integer, "net_sv_update_rate", &psNET_ServerUpdate, 1, 100);
    CMD4(CCC_Integer, "net_sv_pending_lim", &psNET_ServerPending, 0, 10);
    CMD4(CCC_Integer, "net_sv_gpmode", &psNET_GuaranteedPacketMode, 0, 2);
    CMD3(CCC_Mask, "net_sv_log_data", &psNET_Flags, NETFLAG_LOG_SV_PACKETS);
    CMD3(CCC_Mask, "net_cl_log_data", &psNET_Flags, NETFLAG_LOG_CL_PACKETS);
#ifdef DEBUG
    CMD3(CCC_Mask, "net_dump_size", &psNET_Flags, NETFLAG_DBG_DUMPSIZE);
    CMD1(CCC_Dbg_NumObjects, "net_dbg_objects");
#endif // DEBUG
    CMD4(CCC_Integer, "g_eventdelay", &g_dwEventDelay, 0, 1000);

    CMD1(CCC_KickPlayerByID, "sv_kick_id");
    CMD1(CCC_ListPlayers, "sv_listplayers");
    // net1074 (RL1)
    {
        static CCC_SdkRight grant("sv_sdk_grant", true);
        static CCC_SdkRight revoke("sv_sdk_revoke", false);
        Console->AddCommand(&grant);
        Console->AddCommand(&revoke);
    }
    CMD1(CCC_ClRights, "cl_rights");
    // net1074 (RL1b): наблюдение
    {
        static CCC_SdkPlayers players("sdk_players");
        static CCC_SdkGoto go("sdk_goto", false);
        static CCC_SdkGoto follow("sdk_follow", true);
        Console->AddCommand(&players);
        Console->AddCommand(&go);
        Console->AddCommand(&follow);
    }

    CMD4(CCC_Integer, "cl_cod_pickup_mode", &g_b_COD_PickUpMode, 0, 1);
    CMD4(CCC_Integer, "sv_remove_weapon", &g_iWeaponRemove, -1, 1);
    CMD4(CCC_Integer, "sv_remove_corpse", &g_iCorpseRemove, -1, 1);

#ifndef MASTER_GOLD
    // Using CCC_AuthCheck twice, yes. It's not a mistake.
    CMD4(CCC_AuthCheck, "sv_no_auth_check", &g_SV_Disable_Auth_Check, 0, 1);
    CMD4(CCC_AuthCheck, "sv_ignore_version_mismatch", &g_sv_ignore_version_mismatch, 0, 1);
#endif // MASTER_GOLD

#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD4(CCC_Integer, "net_dbg_dump_update_write", &g_Dump_Update_Write, 0, 1);
    CMD4(CCC_Integer, "net_dbg_dump_update_read", &g_Dump_Update_Read, 0, 1);
#endif
    CMD1(CCC_GetServerAddress, "get_server_address");

    CMD4(CCC_Integer, "sv_client_reconnect_time", (int*)&g_sv_Client_Reconnect_Time, 0, 60);
    CMD4(CCC_Integer, "sv_max_ping_limit", (int*)&g_sv_dwMaxClientPing, 1, 2000);

    CMD1(CCC_CompressorStatus, "net_compressor_status");
    CMD4(CCC_SV_Integer, "net_compressor_enabled", (int*)&g_net_compressor_enabled, 0, 1);
    CMD4(CCC_SV_Integer, "net_compressor_gather_stats", (int*)&g_net_compressor_gather_stats, 0, 1);
#ifdef DEBUG
    CMD4(CCC_SV_Integer, "cl_dbg_min_ping", (int*)&lag_simmulator_min_ping, 0, 1000);
    CMD4(CCC_SV_Integer, "cl_dbg_max_ping", (int*)&lag_simmulator_max_ping, 0, 1000);
#endif
    CMD4(CCC_Integer, "sv_write_update_bin", &g_sv_write_updates_bin, 0, 1);
    CMD1(CCC_TrafficOptimizationLevel, "sv_traffic_optimization_level");
}
