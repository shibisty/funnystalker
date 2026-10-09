#include "StdAfx.h"
#include "xrServer.h"
#include "game/game_sv_single.h"
#include "xrMessages.h"
#include "game/game_cl_single.h"
#include "ui/MainMenu.h"
#include "server/filetransfer/file_transfer.h"
#include "xrNetServer/NET_AuthCheck.h"
#include "xrNetServer/NET_Messages.h"

LPCSTR xrServer::get_map_download_url(LPCSTR level_name, LPCSTR level_version)
{
    R_ASSERT(level_name && level_version);
    LPCSTR ret_url = "";
    CInifile* level_ini = g_pGamePersistent->GetArchiveHeader(level_name, level_version);
    if (!level_ini)
    {
        if (!IsGameTypeSingle())
            Msg("! Warning: level [%s][%s] has not header ltx", level_name, level_version);

        return ret_url;
    }

    ret_url = level_ini->r_string_wb("header", "link").c_str();
    if (!ret_url)
        ret_url = "";

    return ret_url;
}

xrServer::EConnect xrServer::Connect(shared_str& session_name, GameDescriptionData& game_descr)
{
#ifdef DEBUG
    Msg("* sv_Connect: %s", session_name.c_str());
#endif

    // Parse options and create game
    if (0 == strchr(session_name.c_str(), '/'))
        return ErrConnect;

    string1024 options;
    R_ASSERT2(xr_strlen(session_name) <= sizeof(options), "session_name too BIIIGGG!!!");
    xr_strcpy(options, strchr(session_name.c_str(), '/') + 1);

    // Parse game type
    string1024 type;
    R_ASSERT2(xr_strlen(options) <= sizeof(type), "options too BIIIGGG!!!");
    xr_strcpy(type, options);
    if (strchr(type, '/'))
        *strchr(type, '/') = 0;
    game = NULL;

    CLASS_ID clsid = game_GameState::getCLASS_ID(type, true);
    game = smart_cast<game_sv_GameState*>(NEW_INSTANCE(clsid));

    // Options
    if (0 == game)
        return ErrConnect;
    //	game->type				= type_id;
    if (game->Type() != eGameIDSingle)
    {
        m_file_transfers = xr_new<file_transfer::server_site>();
        LoadServerInfo();
        xr_auth_strings_t tmp_ignore;
        xr_auth_strings_t tmp_check;
        fill_auth_check_params(tmp_ignore, tmp_check);
        FS.auth_generate(tmp_ignore, tmp_check);
    }
#ifdef DEBUG
    Msg("* Created server_game %s", game->type_name());
#endif

    ZeroMemory(&game_descr, sizeof(game_descr));
    xr_strcpy(game_descr.map_name, game->level_name(session_name.c_str()).c_str());
    xr_strcpy(game_descr.map_version, game_sv_GameState::parse_level_version(session_name.c_str()).c_str());
    xr_strcpy(game_descr.download_url, get_map_download_url(game_descr.map_name, game_descr.map_version));

    game->Create(session_name);

    return IPureServer::Connect(session_name.c_str(), game_descr);
}

IClient* xrServer::new_client(SClientConnectData* cl_data)
{
    IClient* CL = client_Find_Get(cl_data->clientID);
    VERIFY(CL);

    // copy entity
    CL->ID = cl_data->clientID;
    CL->process_id = cl_data->process_id;
    CL->name = cl_data->name; // only for offline mode
    CL->pass._set(cl_data->pass);

    NET_Packet P;
    P.B.count = 0;
    P.r_pos = 0;

    game->AddDelayedEvent(P, GAME_EVENT_CREATE_CLIENT, 0, CL->ID);

    return CL;
}

void xrServer::AttachNewClient(IClient* CL)
{
    MSYS_CONFIG msgConfig;
    msgConfig.sign1 = 0x12071980;
    msgConfig.sign2 = 0x26111975;

    if (psNET_direct_connect && CL->ID.value() == 1) // single_game: клиент хоста в памяти
    {
        SV_Client = CL;
        CL->flags.bLocal = 1;
        SendTo_LL(SV_Client->ID, &msgConfig, sizeof(msgConfig), net_flags(TRUE, TRUE, TRUE, TRUE));
    }
    else
    {
        SendTo_LL(CL->ID, &msgConfig, sizeof(msgConfig), net_flags(TRUE, TRUE, TRUE, TRUE));
        Server_Client_Check(CL);
    }

    // net181: проверки клиента при подключении. Была цепочка: CD-key GameSpy ->
    // хэш геймдаты (M_AUTH_CHALLENGE, ответ - OnBuildVersionRespond) -> cdkey-digest
    // клиента и бан-лист game_sv_mp. Осталась проверка хэша; если она отключена
    // (sv_no_auth_check), клиент подтверждается сразу.
    if (!NeedToCheckClient_BuildVersion(CL))
        Check_BuildVersion_Success(CL);

    // xrClientData * CL_D=(xrClientData*)(CL);
    // ip_address				ClAddress;
    // GetClientAddress		(CL->ID, ClAddress);
    CL->m_guid[0] = 0;
}

