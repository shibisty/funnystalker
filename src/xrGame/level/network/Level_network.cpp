#include "pch_script.h"
#include "xrGame.h" // net91: гасим лампы SDK, заведённые по сети
#include "level/Level.h"
#include "items/weapons/ballistics/Level_Bullet_Manager.h"
#include "server/xrServer.h"
#include "xrMessages.h"
#include "game/game_cl_base.h"
#include "net/NET_Queue.h"
#include "ui/MainMenu.h"
#include "ai/restrictions/space_restriction_manager.h"
#include "ai/ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "object_item_script.h"
#include "ai/stalker/stalker_animation_data_storage.h"
#include "level/client_spawn_manager.h"
#include "ai/hierarchy/seniority_hierarchy_holder.h"
#include "objects/base/entity_alive.h" // net127
#include "ui/game/UIGameCustom.h"
#include "server/filetransfer/file_transfer.h"
#include "ui/UIGameTutorial.h"
#include "ui/UIPdaWnd.h"
#include "xrNetServer/NET_AuthCheck.h"
#include "xrNetServer/NET_Messages.h"

#include "xrPhysics/PhysicsCommon.h"
#include "xrPhysics/PHCommander.h"
#include "ai/stalker/ai_stalker.h"
#include "mp/diag/census.h" // net194
#include "mp/diag/diag.h" // net194

const int max_objects_size = 2 * 1024;
const int max_objects_size_in_save = 8 * 1024;

extern bool g_b_ClearGameCaptions;

void CLevel::remove_objects()
{
    if (!IsGameTypeSingle())
        Msg("CLevel::remove_objects - Start");
    BOOL b_stored = psDeviceFlags.test(rsDisableObjectsAsCrows);

    int loop = 5;
    while (loop)
    {
        if (OnServer())
        {
            R_ASSERT(Server);
            Server->SLS_Clear();
        }

        if (OnClient())
            ClearAllObjects();
        // XXX: why does one need to do this 20 times?
        for (int i = 0; i < 20; ++i)
        {
            snd_Events.clear();
            psNET_Flags.set(NETFLAG_MINIMIZEUPDATES, FALSE);
            // ugly hack for checks that update is twice on frame
            // we need it since we do updates for checking network messages
            ++(Device.dwFrame);
            psDeviceFlags.set(rsDisableObjectsAsCrows, TRUE);
            ClientReceive();
            ProcessGameEvents();
            Objects.Update(false);
#ifdef DEBUG
            Msg("Update objects list...");
#endif // #ifdef DEBUG
            Objects.dump_all_objects();
        }

        if (Objects.o_count() == 0)
            break;
        else
        {
            --loop;
            Msg("Objects removal next loop. Active objects count=%d", Objects.o_count());
        }
    }

    BulletManager().Clear();
    ph_commander().clear();
    ph_commander_scripts().clear();

    if (!GEnv.isDedicatedServer)
        space_restriction_manager().clear();

    psDeviceFlags.set(rsDisableObjectsAsCrows, b_stored);
    g_b_ClearGameCaptions = true;

    if (!GEnv.isDedicatedServer)
        GEnv.ScriptEngine->collect_all_garbage();

    stalker_animation_data_storage().clear();

    VERIFY(GEnv.Render);
    GEnv.Render->models_Clear(FALSE);

    GEnv.Render->clear_static_wallmarks();

#ifdef DEBUG
    if (!GEnv.isDedicatedServer)
        if (!client_spawn_manager().registry().empty())
            client_spawn_manager().dump();
#endif // DEBUG
    if (!GEnv.isDedicatedServer)
    {
        VERIFY(client_spawn_manager().registry().empty());
        client_spawn_manager().clear();
    }

    g_pGamePersistent->destroy_particles(false);

    //.	xr_delete									(m_seniority_hierarchy_holder);
    //.	m_seniority_hierarchy_holder				= new CSeniorityHierarchyHolder();
    if (!IsGameTypeSingle())
        Msg("CLevel::remove_objects - End");
}

#ifdef DEBUG
extern void show_animation_stats();
#endif // DEBUG

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

void CLevel::net_Stop()
{
    Msg("- Disconnect");

    // net127: зонд "кто рвёт уровень". net_Stop - единственное место, откуда
    // зовётся IPureClient::Disconnect (ниже по функции), поэтому каждой строке
    // "- IPureServer : client ... lost: client disconnect" в логе хоста
    // соответствует эта строка в логе клиента. Отличаем выход из процесса
    // (следом за KERNEL:disconnect поставлен KERNEL:quit - закрытие окна,
    // Alt+F4, команда quit) от переподключения (поставлен KERNEL:start, то
    // есть MakeReconnect по M_RELOAD_GAME / M_LOAD_GAME / M_CHANGE_LEVEL от
    // сервера; сервер рассылает их ШИРОКОВЕЩАТЕЛЬНО всем клиентам сразу,
    // xrServer.cpp:582-607 - это единственный механизм, который может
    // завершить игру у обоих игроков одновременно).
    {
        CEntityAlive* ea = smart_cast<CEntityAlive*>(CurrentControlEntity());
        DiagMsg("~ net127 net_Stop: server=%d client=%d puppet=%d quit_pending=%d start_pending=%d actor=%s",
            OnServer() ? 1 : 0, OnClient() ? 1 : 0, IsPuppetClient() ? 1 : 0,
            Engine.Event.Peek("KERNEL:quit") ? 1 : 0, Engine.Event.Peek("KERNEL:start") ? 1 : 0,
            ea ? (ea->g_Alive() ? "alive" : "dead") : "none");
    }

    // net91: лампы, заведённые по сети, гасим до того, как уедет рендер.
    xrGameSdkNetLightsReset();

    // Шаг 8a: перепись сторон за уровень (канал -mp_diag stalkers).
    CAI_Stalker::report_side_census("net_Stop");

    // Клиент-марионетка: объекты снова из скриптовых классов (см. Level_load).
    CObjectItemScript::cpp_bases_only(false);

    if (CurrentGameUI())
    {
        CurrentGameUI()->HideShownDialogs();
        CurrentGameUI()->GetPdaMenu().Reset();
    }

    if (g_tutorial && !g_tutorial->Persistent())
        g_tutorial->Stop();

    if (g_tutorial2 && !g_tutorial->Persistent())
        g_tutorial2->Stop();

    bReady = false;
    m_bGameConfigStarted = FALSE;

    if (m_file_transfer)
        xr_delete(m_file_transfer);

    remove_objects();

    // WARNING ! remove_objects() uses this flag, so position of this line must e here ..
    game_configured = FALSE;

    IGame_Level::net_Stop();
    IPureClient::Disconnect();

    if (Server)
    {
        Server->Disconnect();
        xr_delete(Server);
    }

    if (!GEnv.isDedicatedServer)
        GEnv.ScriptEngine->collect_all_garbage();

#ifdef DEBUG
    show_animation_stats();
#endif // DEBUG
}

bool CLevel::net_MinimizeUpdates() const
{
    if (GameID() != eGameIDSingle)
        return false;
    if (net_IsRemoteConnection())
        return false; // второй игрок: клиент по сети
    if (Server && Server->GetClientsCount() > 1)
        return false; // хост с сетевыми клиентами
    return true;
}

void CLevel::ClientSend()
{
    // Клиенты могли подключиться или уйти после последнего спавна, а флаг
    // читают и клиентская, и серверная полоса пропускания - держим его свежим.
    psNET_Flags.set(NETFLAG_MINIMIZEUPDATES, net_MinimizeUpdates());

    if (GameID() == eGameIDSingle || OnClient())
    {
        if (!net_HasBandwidth())
            return;
    };

    NET_Packet P;
    u32 start = 0;
    //----------- for E3 -----------------------------
    //	if ()
    {
        //		if (!(Game().local_player) || Game().local_player->testFlag(GAME_PLAYER_FLAG_VERY_VERY_DEAD)) return;
        if (CurrentControlEntity())
        {
            IGameObject* pObj = CurrentControlEntity();
            if (!pObj->getDestroy() && pObj->net_Relevant())
            {
                P.w_begin(M_CL_UPDATE);

                P.w_u16(u16(pObj->ID()));
                P.w_u32(0); // reserved place for client's ping

                pObj->net_Export(P);

                if (P.B.count > 9)
                {
                    if (!OnServer())
                        Send(P, net_flags(FALSE));
                }
            }
        }
    };
    if (m_file_transfer)
    {
        m_file_transfer->update_transfer();
        m_file_transfer->stop_obsolete_receivers();
    }
    if (OnClient())
    {
        Flush_Send_Buffer();
        return;
    }
    //-------------------------------------------------
    while (1)
    {
        P.w_begin(M_UPDATE);
        start = Objects.net_Export(&P, start, max_objects_size);

        if (P.B.count > 2)
        {
            stats.ClientSendInternal.Begin();
            Send(P, net_flags(FALSE));
            stats.ClientSendInternal.End();
        }
        else
            break;
    }
}

u32 CLevel::Objects_net_Save(NET_Packet* _Packet, u32 start, u32 max_object_size)
{
    NET_Packet& Packet = *_Packet;
    u32 position;
    for (; start < Objects.o_count(); start++)
    {
        IGameObject* object = Objects.o_get_by_iterator(start);
        CGameObject* P = smart_cast<CGameObject*>(object);
        //		Msg			("save:iterating:%d:%s, size[%d]",P->ID(),*P->cName(), Packet.w_tell() );
        if (P && !P->getDestroy() && P->net_SaveRelevant())
        {
            Packet.w_u16(u16(P->ID()));
            Packet.w_chunk_open16(position);
            //			Msg						("save:saving:%d:%s",P->ID(),*P->cName());
            P->net_Save(Packet);
#ifdef DEBUG
            u32 size = u32(Packet.w_tell() - position) - sizeof(u16);
            //			Msg						("save:saved:%d bytes:%d:%s",size,P->ID(),*P->cName());
            if (size >= 65536)
            {
                xrDebug::Fatal(DEBUG_INFO, "Object [%s][%d] exceed network-data limit\n size=%d, Pend=%d, Pstart=%d",
                    P->cName().c_str(), P->ID(), size, Packet.w_tell(), position);
            }
#endif
            Packet.w_chunk_close16(position);
            //			if (0==(--count))
            //				break;
            if (max_object_size >= (NET_PacketSizeLimit - Packet.w_tell()))
                break;
        }
    }
    return ++start;
}

void CLevel::ClientSave()
{
    NET_Packet P;
    u32 start = 0;

    for (;;)
    {
        P.w_begin(M_SAVE_PACKET);

        start = Objects_net_Save(&P, start, max_objects_size_in_save);

        if (P.B.count > 2)
            Send(P, net_flags(FALSE));
        else
            break;
    }
}

// extern	XRPHYSICS_API	float		phTimefactor;
extern BOOL g_SV_Disable_Auth_Check;

void CLevel::Send(NET_Packet& P, u32 dwFlags, u32 dwTimeout)
{
    mp::diag::census::client_sent(P); // net153: перепись событий (-mp_diag events)
    // optimize the case when server located in our memory
    if (psNET_direct_connect)
    {
        ClientID _clid;
        _clid.set(1);
        Server->OnMessage(P, _clid);
    }
    else if (Server && game_configured && OnServer())
    {
#ifdef DEBUG
        VERIFY2(Server->IsPlayersMonitorLockedByMe() == false, "potential deadlock detected");
#endif
        Server->OnMessageSync(P, Game().local_svdpnid);
    }
    else
        IPureClient::Send(P, dwFlags, dwTimeout);

    if (g_pGameLevel && Level().game && GameID() != eGameIDSingle && !g_SV_Disable_Auth_Check)
    {
        // anti-cheat
        phTimefactor = 1.f;
        psDeviceFlags.set(rsConstantFPS, FALSE);
    }
}

void CLevel::net_Update()
{
    ZoneScoped;

    // net140: net_Update у хоста живёт в стадии parallel_seq графа кадра (см.
    // device.cpp, frame census), и вместе с ним там весь сервер: рассылка,
    // приём, game->Update. Если провал кадра окажется в parallel_seq, надо
    // знать, чья это половина - ClientSend или Server->Update. Считаем по
    // стенным часам сумму и худший вызов за секунду, печатаем раз в секунду
    // (канал -mp_diag timing).
    static u64 s_report_us = 0;
    static u64 s_send_sum = 0, s_send_max = 0, s_server_sum = 0, s_server_max = 0;
    static u32 s_calls = 0;
    static CTimer s_wall; // TimerMM у Device закрыт; свой таймер без пауз
    static bool s_wall_started = false;
    if (!s_wall_started)
    {
        s_wall.Start();
        s_wall_started = true;
    }
    const u64 t0 = s_wall.GetElapsed_ns() / 1000;

    if (game_configured)
    {
        // If we have enought bandwidth - replicate client data on to server
        stats.ClientSend.Begin();
        ClientSend();
        stats.ClientSend.End();
    }
    const u64 t1 = s_wall.GetElapsed_ns() / 1000;
    // If server - perform server-update
    if (Server && OnServer())
        Server->Update();
    const u64 t2 = s_wall.GetElapsed_ns() / 1000;

    ++s_calls;
    s_send_sum += t1 - t0;
    s_send_max = std::max(s_send_max, t1 - t0);
    s_server_sum += t2 - t1;
    s_server_max = std::max(s_server_max, t2 - t1);
    if (t2 - s_report_us >= 1000000)
    {
        if (s_report_us && Server && OnServer() && mp::diag::enabled(mp::diag::Channel::timing))
            mp::diag::log(mp::diag::Channel::timing,
                "net_Update: calls=%u in %u ms, client_send=%u/%u ms, server_update=%u/%u ms (sum/max)", s_calls, u32((t2 - s_report_us) / 1000), u32(s_send_sum / 1000), u32(s_send_max / 1000),
                u32(s_server_sum / 1000), u32(s_server_max / 1000));
        s_report_us = t2;
        s_calls = 0;
        s_send_sum = s_send_max = s_server_sum = s_server_max = 0;
    }
}

struct _NetworkProcessor : public pureFrame
{
    virtual void OnFrame()
    {
        if (g_pGameLevel && !Device.Paused())
            g_pGameLevel->net_Update();
    }
} NET_processor;

pureFrame* g_pNetProcessor = &NET_processor;

const int ConnectionTimeOut = 60000; // 1 min

bool CLevel::Connect2Server(const char* options)
{
    //NET_Packet P;
    m_bConnectResultReceived = false;
    m_bConnectResult = true;

    // net170: хэш геймдаты (FS.auth_generate - все ~44 тыс. файлов по одному)
    // нужен серверу только в сетевых типах игры: в одиночной он его не
    // проверяет (xrServer::OnBuildVersionRespond, `!IsGameTypeSingle()`) и
    // сам не считает (xrServer::Connect). Клиент же тратил на него 15,5 с
    // главного потока при каждом подключении (сторож net165, 23.09 18:49).
    if (!psNET_direct_connect && g_pGamePersistent && g_pGamePersistent->GameType() != eGameIDSingle)
    {
        xr_auth_strings_t tmp_ignore;
        xr_auth_strings_t tmp_check;
        fill_auth_check_params(tmp_ignore, tmp_check);
        FS.auth_generate(tmp_ignore, tmp_check);
    }

    if (!Connect(options))
        return FALSE;
    //---------------------------------------------------------------------------
    if (psNET_direct_connect)
        m_bConnectResultReceived = true;

    u32 EndTime = CPU::GetTicks() + ConnectionTimeOut;
    while (!m_bConnectResultReceived)
    {
        ClientReceive();
        Sleep(5);
        if (Server)
            Server->Update();
        //-----------------------------------------
        u32 CurTime = CPU::GetTicks();
        if (CurTime > EndTime)
        {
            NET_Packet P;
            P.B.count = 0;
            P.r_pos = 0;

            P.w_u8(0);
            P.w_u8(0);
            P.w_stringZ("Data verification failed. Cheater?");

            OnConnectResult(&P);
        }
        if (net_isFails_Connect())
        {
            OnConnectRejected();
            Disconnect();
            return FALSE;
        }
        //-----------------------------------------
    }
    Msg("%c client : connection %s - <%s>", m_bConnectResult ? '*' : '!', m_bConnectResult ? "accepted" : "rejected",
        m_sConnectResult.c_str());
    if (!m_bConnectResult)
    {
        if (Server)
        {
            Server->Disconnect();
            xr_delete(Server);
        }
        OnConnectRejected();
        Disconnect();
        return FALSE;
    };

    if (psNET_direct_connect)
        net_Syncronised = TRUE;
    else
        net_Syncronize();

    while (!net_IsSyncronised())
    {
        Sleep(1);
        if (net_Disconnected)
        {
            OnConnectRejected();
            Disconnect();
            return FALSE;
        }
    };

    //---------------------------------------------------------------------------
    // P.w_begin	(M_CLIENT_REQUEST_CONNECTION_DATA);
    // Send		(P, net_flags(TRUE, TRUE, TRUE, TRUE));
    //---------------------------------------------------------------------------
    return TRUE;
};

void CLevel::OnBuildVersionChallenge()
{
    NET_Packet P;
    P.w_begin(M_CL_AUTH);
#ifdef USE_DEBUG_AUTH
    u64 auth = MP_DEBUG_AUTH;
    Msg("* Sending auth value ...");
#else
    u64 auth = FS.auth_get();
#endif //#ifdef DEBUG
    P.w_u64(auth);
    SecureSend(P, net_flags(TRUE, TRUE, TRUE, TRUE));
};

void CLevel::OnConnectResult(NET_Packet* P)
{
    // multiple results can be sent during connection they should be "AND-ed"
    m_bConnectResultReceived = true;
    u8 result = P->r_u8();
    u8 res1 = P->r_u8();
    string512 ResultStr;
    P->r_stringZ_s(ResultStr);
    ClientID tmp_client_id;
    P->r_clientID(tmp_client_id);
    SetClientID(tmp_client_id);
    if (!result)
    {
        m_bConnectResult = false;
        switch (res1)
        {
        case ecr_data_verification_failed: // Standart error
        {
            if (strstr(ResultStr, "Data verification failed. Cheater?"))
                MainMenu()->SetErrorDialog(CMainMenu::ErrDifferentVersion);
        }
        break;
        case ecr_password_verification_failed: // login+password
        {
            MainMenu()->SetErrorDialog(CMainMenu::ErrInvalidPassword);
        }
        break;
        case ecr_have_been_banned:
        {
            if (!xr_strlen(ResultStr))
            {
                MainMenu()->OnSessionTerminate(StringTable().translate("st_you_have_been_banned").c_str());
            }
            else
            {
                MainMenu()->OnSessionTerminate(StringTable().translate(ResultStr).c_str());
            }
        }
        break;
        case ecr_profile_error:
        {
            if (!xr_strlen(ResultStr))
            {
                MainMenu()->OnSessionTerminate(StringTable().translate("st_profile_error").c_str());
            }
            else
            {
                MainMenu()->OnSessionTerminate(StringTable().translate(ResultStr).c_str());
            }
        }
        }
    };
    m_sConnectResult = ResultStr;
};

void CLevel::ClearAllObjects()
{
    u32 CLObjNum = Level().Objects.o_count();

    bool ParentFound = true;

    for (u32 pass = 0; ParentFound && pass < 16; ++pass) // net312: не больше 16 проходов (было while)
    {
        ParentFound = false;
        // net312: число объектов - заново на каждом проходе. ProcessGameEvents ниже разбирает и спавны,
        // пришедшие перед выходом (НПС с инвентарём, трупы) - их предметы с родителем стояли за старым
        // CLObjNum, проход их не видел, и второй цикл падал на FATAL (выход клиента кооператива
        // сразу после смерти актёра)
        CLObjNum = Level().Objects.o_count();
        for (u32 i = 0; i < CLObjNum; i++)
        {
            IGameObject* pObj = Level().Objects.o_get_by_iterator(i);
            if (!pObj->H_Parent())
                continue;
            //-----------------------------------------------------------
            NET_Packet GEN;
            GEN.w_begin(M_EVENT);
            //---------------------------------------------
            GEN.w_u32(Level().timeServer());
            GEN.w_u16(GE_OWNERSHIP_REJECT);
            GEN.w_u16(pObj->H_Parent()->ID());
            GEN.w_u16(u16(pObj->ID()));
            game_events->insert(GEN);
            if (g_bDebugEvents)
                ProcessGameEvents();
            //-------------------------------------------------------------
            ParentFound = true;
//-------------------------------------------------------------
#ifdef DEBUG
            Msg("Rejection of %s[%d] from %s[%d]", pObj->cNameSect().c_str(), pObj->ID(), pObj->H_Parent()->cNameSect().c_str(),
                pObj->H_Parent()->ID());
#endif
        };
        ProcessGameEvents();
    };

    CLObjNum = Level().Objects.o_count();

    for (u32 i = 0; i < CLObjNum; i++)
    {
        IGameObject* pObj = Level().Objects.o_get_by_iterator(i);
        if (pObj->H_Parent() != NULL)
        {
            // net312: кто остался с родителем - в лог до падения
            Msg("! ClearAllObjects: [%s] (%s, id %u) still has parent [%s] (%s, id %u)", pObj->cName().c_str(),
                pObj->cNameSect().c_str(), u32(pObj->ID()), pObj->H_Parent()->cName().c_str(),
                pObj->H_Parent()->cNameSect().c_str(), u32(pObj->H_Parent()->ID()));
            if (IsGameTypeSingle() && OnServer())
            {
                FATAL("pObj->H_Parent()==NULL");
            }
            else if (IsGameTypeSingle())
            {
                // клиент кооператива: мир всё равно уничтожается, авторитетен сервер - отцепить
                pObj->H_SetParent(nullptr, true);
            }
            else
            {
                Msg("! ERROR: object's parent is not NULL");
            }
        }

        //-----------------------------------------------------------
        NET_Packet GEN;
        GEN.w_begin(M_EVENT);
        //---------------------------------------------
        GEN.w_u32(Level().timeServer());
        GEN.w_u16(GE_DESTROY);
        GEN.w_u16(u16(pObj->ID()));
        game_events->insert(GEN);
        if (g_bDebugEvents)
            ProcessGameEvents();
        //-------------------------------------------------------------
        ParentFound = true;
//-------------------------------------------------------------
#ifdef DEBUG
        Msg("Destruction of %s[%d]", pObj->cNameSect().c_str(), pObj->ID());
#endif
    };
    ProcessGameEvents();
};

void CLevel::OnInvalidHost()
{
    IPureClient::OnInvalidHost();
    if (MainMenu()->GetErrorDialogType() == CMainMenu::ErrNoError)
        MainMenu()->SetErrorDialog(CMainMenu::ErrInvalidHost);
};

void CLevel::OnInvalidPassword()
{
    IPureClient::OnInvalidPassword();
    MainMenu()->SetErrorDialog(CMainMenu::ErrInvalidPassword);
};

void CLevel::OnSessionFull()
{
    IPureClient::OnSessionFull();
    if (MainMenu()->GetErrorDialogType() == CMainMenu::ErrNoError)
        MainMenu()->SetErrorDialog(CMainMenu::ErrSessionFull);
}

void CLevel::OnConnectRejected()
{
    IPureClient::OnConnectRejected();

    //	if (MainMenu()->GetErrorDialogType() != CMainMenu::ErrNoError)
    //		MainMenu()->SetErrorDialog(CMainMenu::ErrServerReject);
};

void CLevel::net_OnChangeSelfName(NET_Packet* P)
{
    if (!P)
        return;
    string64 NewName;
    P->r_stringZ(NewName);
    if (!strstr(m_caClientOptions.c_str(), "/name="))
    {
        string1024 tmpstr;
        xr_strcpy(tmpstr, m_caClientOptions.c_str());
        xr_strcat(tmpstr, "/name=");
        xr_strcat(tmpstr, NewName);
        m_caClientOptions = tmpstr;
    }
    else
    {
        string1024 tmpstr;
        xr_strcpy(tmpstr, m_caClientOptions.c_str());
        *(strstr(tmpstr, "name=") + 5) = 0;
        xr_strcat(tmpstr, NewName);
        pcstr ptmp = strchr(strstr(m_caClientOptions.c_str(), "name="), '/');
        if (ptmp)
            xr_strcat(tmpstr, ptmp);
        m_caClientOptions = tmpstr;
    }
}
