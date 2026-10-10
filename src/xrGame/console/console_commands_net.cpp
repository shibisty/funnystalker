// net181 (I3): сетевые консольные команды, пережившие удаление console_commands_mp.cpp
// вместе с режимами DM/TDM/AHunt/CTA и GameSpy. Здесь только то, что относится к
// транспорту, интерполяции, отладке сети и управлению подключёнными игроками;
// голосования, баны по cd-key, скриншоты/дампы конфигов, демо MP, настройки
// режимов и gs_* ушли вместе с режимами.
#include "StdAfx.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "level/Level.h"
#include "server/xrServer.h"
#include "game/game_cl_base.h"
#include "xrServer_Object_Base.h"
#include "xrNetServer/NET_Messages.h"

namespace detail::console_commands::net
{
static constexpr pcstr STRING_KICKED_BY_SERVER = "st_kicked_by_server";
}

extern float g_cl_lvInterp;
extern int g_cl_InterpolationType; // 0 - Linear, 1 - BSpline, 2 - HSpline
extern u32 g_cl_InterpolationMaxPoints;
extern BOOL g_b_COD_PickUpMode;
extern int g_iWeaponRemove;
extern int g_iCorpseRemove;
extern BOOL g_SV_Disable_Auth_Check;
extern BOOL g_sv_ignore_version_mismatch;
extern int g_Dump_Update_Write;
extern int g_Dump_Update_Read;
extern u32 g_sv_dwMaxClientPing;
extern u32 g_sv_Client_Reconnect_Time;
int g_dwEventDelay = 0; // NET_Queue.h

#ifdef DEBUG
extern s32 lag_simmulator_min_ping;
extern s32 lag_simmulator_max_ping;
#endif

extern BOOL g_sv_write_updates_bin;
extern Flags8 g_sv_traffic_optimization_level;
extern Flags8 g_sv_available_traffic_optimization_level;

void XRNETSERVER_API DumpNetCompressorStats(bool brief);
extern BOOL XRNETSERVER_API g_net_compressor_enabled;
extern BOOL XRNETSERVER_API g_net_compressor_gather_stats;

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
                xr_sprintf(tmp_string, "- (player session id : %u), (name : %s), (ip: %s), (ping: %u);",
                    client->ID.value(), l_pC->ps->getName(), Address.to_string().c_str(), l_pC->ps->ping);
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
