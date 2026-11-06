#pragma once

#include "NET_Shared.h"
#include "NET_Common.h"
#include "Core/xrCore/common/xr_deque.h"
#include "Core/xrCore/common/xr_vector.h"
#include "Core/xrCore/common/Noncopyable.hpp"
#include "Core/xrCore/xrstring.h"

struct ip_address;

#include "Core/xrCore/net/transport/transport.h"

class XRCORE_API INetQueue : Noncopyable
{
    Lock cs;
    xr_deque<NET_Packet*> ready;
    xr_vector<NET_Packet*> unused;

public:
    INetQueue();
    ~INetQueue();

    NET_Packet* Create();
    NET_Packet* Create(const NET_Packet& _other);
    NET_Packet* Retreive();
    void Release();
    void Lock() { cs.Enter(); }
    void Unlock() { cs.Leave(); }
};

//==============================================================================

class XRCORE_API IPureClient : MultipacketReciever, MultipacketSender, Noncopyable
{
    enum ConnectionState
    {
        EnmConnectionFails = 0,
        EnmConnectionWait = -1,
        EnmConnectionCompleted = 1
    };

    friend void sync_thread(void*);

protected:
    GameDescriptionData m_game_description;
    CTimer* device_timer;

protected:
    // Транспорт (шаг 7): GNS через transport/ (net175: бывший xrNet2). Нулевой при прямом соединении.
    transport::host* m_net;
    transport::peer_id m_server_peer;
    // Поток приёма - по той же причине, что и у сервера (см. NET_Server.h):
    // игра ждёт сообщения из чужого потока, как их отдавал DirectPlay.
    volatile bool m_net_thread_run;
    volatile bool m_net_thread_alive;
    // Что послать в HELLO и куда мы подключались.
    string64 m_user_name;
    string64 m_user_pass;
    string64 m_session_password;
    string64 m_sdk_password; // sdkpsw= - для права SDK (net1074)
    string256 m_server_address;
    u32 m_server_port;
    shared_str m_session_name;
    volatile bool m_descr_received;
    volatile u32 m_rights = 0; // от сервера (MSYS_RIGHTS)
    // Счётчики сообщений для статистики (GNS отдаёт байты и пакеты в секунду,
    // а панель хочет сообщения).
    u32 m_messages_received;
    u32 m_messages_sent;

    NET_Compressor net_Compressor;

    ConnectionState net_Connected;
    bool net_Syncronised;
    bool net_Disconnected;

    INetQueue net_Queue;
    IClientStatistic net_Statistic;

    u32 net_Time_LastUpdate;
    s32 net_TimeDelta;
    s32 net_TimeDelta_Calculated;
    s32 net_TimeDelta_User;

    void Sync_Thread();
    void Sync_Average();

    void net_Thread();
    void net_Pump();
    void net_SendHello();
    static void net_PeerCallback(transport::peer_id peer, transport::peer_event event, const char* reason, void* context);

    void SetClientID(ClientID const& local_client) { net_ClientID = local_client; }
    virtual void SendTo_LL(void* data, u32 size, u32 dwFlags = 0x0008 /*DPNSEND_GUARANTEED*/, u32 dwTimeout = 0);

public:
    IPureClient(CTimer* tm);
    virtual ~IPureClient();

    bool Connect(pcstr server_name);

    // net1074 (RL1): процесс просит право SDK (ставит xrGame из SdkMode), итог - в GetRights().
    bool m_want_sdk = false;
    u32 GetRights() const { return m_rights; }
    bool HasRight(u32 mask) const { return (m_rights & mask) == mask; }
    void Disconnect();

    void net_Syncronize();
    bool net_isCompleted_Connect() const { return net_Connected == EnmConnectionCompleted; }
    bool net_isFails_Connect() const { return net_Connected == EnmConnectionFails; }
    bool net_isCompleted_Sync() const { return net_Syncronised; }
    bool net_isDisconnected() const { return net_Disconnected; }
    GameDescriptionData const& get_net_DescriptionData() const { return m_game_description; }
    // Имя сессии - это имя карты из описания игры, как его давал DirectPlay
    // (dpSessionName); до рукопожатия - адрес сервера.
    pcstr net_SessionName() { return m_session_name.c_str(); }
    // Соединение по сети, а не прямое в памяти. Раньше это узнавали по
    // непустому списку хостов DirectPlay (net_Hosts).
    bool net_IsRemoteConnection() const { return m_net != nullptr; }

    // receive
    void StartProcessQueue() { net_Queue.Lock(); } // WARNING ! after Start must be End !!! <-
    virtual NET_Packet* net_msg_Retreive() { return net_Queue.Retreive(); } //							|
    void net_msg_Release() { net_Queue.Release(); } //							|
    void EndProcessQueue() { net_Queue.Unlock(); } //							<-

    // send
    virtual void Send(NET_Packet& P, u32 dwFlags = 0x0008 /*DPNSEND_GUARANTEED*/, u32 dwTimeout = 0);
    virtual void Flush_Send_Buffer();
    virtual void OnMessage(void* data, u32 size);
    virtual void OnInvalidHost() {}
    virtual void OnInvalidPassword() {}
    virtual void OnSessionFull() {}
    virtual void OnConnectRejected() {}
    // net1074 (RL1): итог от сервера (MSYS_RIGHTS), приходит и при смене на лету.
    virtual void OnRightsChanged(u32 /*old_rights*/, u32 /*new_rights*/) {}

    bool net_HasBandwidth();
    void ClearStatistic();
    IClientStatistic& GetStatistic() { return net_Statistic; }
    void UpdateStatistic();
    ClientID const& GetClientID() const { return net_ClientID; }
    bool GetServerAddress(ip_address& pAddress, u32* pPort);

    // time management
    u32 timeServer() const { return TimeGlobal(device_timer) + net_TimeDelta + net_TimeDelta_User; }
    u32 timeServer_Async() const { return TimerAsync(device_timer) + net_TimeDelta + net_TimeDelta_User; }
    u32 timeServer_Delta() const { return net_TimeDelta; }
    void timeServer_UserDelta(s32 d) { net_TimeDelta_User = d; }
    IC void timeServer_Correct(u32 sv_time, u32 cl_time);

    virtual bool net_IsSyncronised() const { return net_Syncronised; }

    virtual pcstr GetMsgId2Name(u16 ID) { return ""; }
    virtual void OnSessionTerminate(pcstr reason) {}

    virtual bool TestLoadBEClient() { return false; }

private:
    ClientID net_ClientID;

    void _Recieve(const void* data, u32 data_size, u32 param) override;
    void _SendTo_LL(const void* data, u32 size, u32 flags, u32 timeout) override;
};
