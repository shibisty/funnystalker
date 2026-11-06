#include "stdafx.h"
#include "NET_Common.h"
#include "NET_Server.h"
#include <functional>
#include "NET_Messages.h"
#include "NET_Rights.h"
#include "NET_Log.h"
#include "NET_Ports.h" // net175: порты - свои, не GameSpy
#include "Core/xrCore/buffer_vector.h"
#include "Core/xrCore/Threading/ScopeLock.hpp"
#include "Core/xrCore/net/transport/transport.h"
#include "Core/xrCore/Threading/ThreadUtil.h"

static INetLog* pSvNetLog = nullptr;

#define NET_BANNED_STR "Player banned by server!"
#define NET_PROTECTED_SERVER_STR "Access denied by protected server for this player!"
#define NET_NOTFOR_SUBNET_STR "Your IP does not present in server's subnet"
#define NET_WRONG_PASSWORD_STR "Wrong session password"
#define NET_SESSION_FULL_STR "Session is full"

pcstr nameTraffic = "traffic.net";

XRCORE_API int psNET_ServerUpdate = 30; // FPS
XRCORE_API int psNET_ServerPending = 3;

XRCORE_API ClientID BroadcastCID(0xffffffff);

namespace
{
thread_local bool t_receive_thread = false; // net382: см. IPureServer::IsReceiveThread
}

bool IPureServer::IsReceiveThread() { return t_receive_thread; }

void ip_address::set(pcstr src_string)
{
    u32 buff[4];
    int cnt = sscanf(src_string, "%d.%d.%d.%d", &buff[0], &buff[1], &buff[2], &buff[3]);
    if (cnt == 4)
    {
        m_data.a1 = u8(buff[0] & 0xff);
        m_data.a2 = u8(buff[1] & 0xff);
        m_data.a3 = u8(buff[2] & 0xff);
        m_data.a4 = u8(buff[3] & 0xff);
    }
    else
    {
        Msg("! Bad ipAddress format [%s]", src_string);
        m_data.data = 0;
    }
}

xr_string ip_address::to_string() const
{
    string128 res;
    xr_sprintf(res, sizeof(res), "%d.%d.%d.%d", m_data.a1, m_data.a2, m_data.a3, m_data.a4);
    return res;
}

void IBannedClient::Load(CInifile& ini, const shared_str& sect)
{
    HAddr.set(sect.c_str());

    tm _tm_banned;
    const shared_str& time_to = ini.r_string(sect, "time_to");
    int res_t = sscanf(time_to.c_str(), "%02d.%02d.%d_%02d:%02d:%02d", &_tm_banned.tm_mday, &_tm_banned.tm_mon,
        &_tm_banned.tm_year, &_tm_banned.tm_hour, &_tm_banned.tm_min, &_tm_banned.tm_sec);
    VERIFY(res_t == 6);

    _tm_banned.tm_mon -= 1;
    _tm_banned.tm_year -= 1900;

    BanTime = mktime(&_tm_banned);

    Msg("- loaded banned client %s to %s", HAddr.to_string().c_str(), BannedTimeTo().c_str());
}

void IBannedClient::Save(CInifile& ini)
{
    ini.w_string(HAddr.to_string().c_str(), "time_to", BannedTimeTo().c_str());
}

xr_string IBannedClient::BannedTimeTo() const
{
    string256 res;
    tm* _tm_banned = _localtime64(&BanTime);
    xr_sprintf(res, sizeof(res), "%02d.%02d.%d_%02d:%02d:%02d", _tm_banned->tm_mday, _tm_banned->tm_mon + 1,
        _tm_banned->tm_year + 1900, _tm_banned->tm_hour, _tm_banned->tm_min, _tm_banned->tm_sec);

    return res;
}

IClient::IClient(CTimer* timer) : stats(timer), server(nullptr)
{
    dwTime_LastUpdate = 0;
    flags.bLocal = FALSE;
    flags.bConnected = FALSE;
    flags.bReconnect = FALSE;
    flags.bVerified = TRUE;
}

IClient::~IClient() {}

struct ClientStatisticImpl
{
    transport::stats st_last;
    u32 mps_receive, mps_receive_base;
    u32 mps_send, mps_send_base;
    u32 dwBaseTime;
    CTimer* device_timer;
};

IClientStatistic::IClientStatistic() :
    m_pimpl(xr_new<ClientStatisticImpl>()) {}

IClientStatistic::IClientStatistic(CTimer* timer)
{
    ZeroMemory(this, sizeof(*this));
    m_pimpl = xr_new<ClientStatisticImpl>();
    m_pimpl->device_timer = timer;
    m_pimpl->dwBaseTime = TimeGlobal(m_pimpl->device_timer);
}

IClientStatistic::IClientStatistic(const IClientStatistic& rhs) :
    m_pimpl(xr_new<ClientStatisticImpl>())
{
    *m_pimpl = *rhs.m_pimpl;
}

IClientStatistic::~IClientStatistic()
{
    xr_delete(m_pimpl);
}

void IClientStatistic::Update(const transport::stats& st, u32 messages_received, u32 messages_sent)
{
    const u32 time_global = TimeGlobal(m_pimpl->device_timer);
    if (time_global - m_pimpl->dwBaseTime >= 999)
    {
        m_pimpl->dwBaseTime = time_global;

        m_pimpl->mps_receive = messages_received - m_pimpl->mps_receive_base;
        m_pimpl->mps_receive_base = messages_received;

        m_pimpl->mps_send = messages_sent - m_pimpl->mps_send_base;
        m_pimpl->mps_send_base = messages_sent;

        dwBytesSendedPerSec = dwBytesSended;
        dwBytesSended = 0;
        dwBytesReceivedPerSec = dwBytesReceived;
        dwBytesReceived = 0;
    }
    m_pimpl->st_last = st;
}

u32 IClientStatistic::getPing() const { return m_pimpl->st_last.ping_ms < 0 ? 0 : u32(m_pimpl->st_last.ping_ms); }
u32 IClientStatistic::getBPS() const { return u32(m_pimpl->st_last.out_bytes_per_sec + m_pimpl->st_last.in_bytes_per_sec); }
u32 IClientStatistic::getPeakBPS() const { return getBPS(); }
// GNS не считает потерянные и повторённые пакеты по соединению отдельно; у него
// есть качество канала 0..1. Старые счётчики оставлены ради вызывающих
// (панель статистики) и показывают потерю как процент от качества.
u32 IClientStatistic::getDroppedCount() const
{
    const float q = m_pimpl->st_last.quality_local;
    return q <= 0.f ? 0 : u32((1.f - q) * 100.f);
}
u32 IClientStatistic::getRetriedCount() const
{
    const float q = m_pimpl->st_last.quality_remote;
    return q <= 0.f ? 0 : u32((1.f - q) * 100.f);
}
u32 IClientStatistic::getMPS_Receive() const { return m_pimpl->mps_receive; }
u32 IClientStatistic::getMPS_Send() const { return m_pimpl->mps_send; }
u32 IClientStatistic::getReceivedPerSec() const { return dwBytesReceivedPerSec; }
u32 IClientStatistic::getSendedPerSec() const { return dwBytesSendedPerSec; }

void IClientStatistic::Clear()
{
    // XXX: Ugly, ugly hack (just following the lead of original code). FIX!
    ClientStatisticImpl* const saved_impl = m_pimpl;
    CTimer* const saved_timer = m_pimpl->device_timer;
    ZeroMemory(this, sizeof(*this));
    ZeroMemory(m_pimpl, sizeof(*m_pimpl));
    m_pimpl = saved_impl;
    m_pimpl->device_timer = saved_timer;
    m_pimpl->dwBaseTime = TimeGlobal(m_pimpl->device_timer);
}

//------------------------------------------------------------------------------

void IClient::_SendTo_LL(const void* data, u32 size, u32 flags, u32 timeout)
{
    R_ASSERT(server);
    server->IPureServer::SendTo_LL(ID, const_cast<void*>(data), size, flags, timeout);
}

//------------------------------------------------------------------------------
IClient* IPureServer::ID_to_client(ClientID ID, bool ScanAll)
{
    if (0 == ID.value())
        return nullptr;
    IClient* ret_client = GetClientByID(ID);
    if (ret_client || !ScanAll)
        return ret_client;

    return nullptr;
}

void IPureServer::_Recieve(const void* data, u32 data_size, u32 param)
{
    if (data_size >= NET_PacketSizeLimit)
    {
        Msg("! too large packet size[%d] received, DoS attack?", data_size);
        return;
    }

    NET_Packet packet;
    ClientID id;

    id.set(param);
    packet.construct(data, data_size);
    // u32 currentThreadId = Threading::GetCurrThreadId();
    // Msg("-S- Entering to csMessages from _Receive [%d]", currentThreadId);
    csMessage.Enter();
    // LogStackTrace(
    //		make_string("-S- Entered to csMessages [%d]", currentThreadId).c_str());
    //---------------------------------------
    if (psNET_Flags.test(NETFLAG_LOG_SV_PACKETS))
    {
        if (!pSvNetLog)
            pSvNetLog = xr_new<INetLog>("logs\\net_sv_log.log", TimeGlobal(device_timer));

        if (pSvNetLog)
            pSvNetLog->LogPacket(TimeGlobal(device_timer), &packet, true);
    }
    //---------------------------------------
    u32 result = OnMessage(packet, id);
    // Msg("-S- Leaving from csMessages [%d]", currentThreadId);
    csMessage.Leave();

    if (result)
        SendBroadcast(id, packet, result);
}

//==============================================================================
#ifdef CONFIG_PROFILE_LOCKS
IPureServer::IPureServer(CTimer* timer, bool Dedicated) : m_bDedicated(Dedicated),
                                                          csPlayers(MUTEX_PROFILE_ID(IPureServer::csPlayers)),
                                                          csMessage(MUTEX_PROFILE_ID(csMessage))
#else
IPureServer::IPureServer(CTimer* timer, bool Dedicated) : m_bDedicated(Dedicated)
#endif
{
    device_timer = timer;
    stats.clear();
    stats.dwSendTime = TimeGlobal(device_timer);
    SV_Client = nullptr;
    m_net = nullptr;
    m_net_thread_run = false;
    m_net_thread_alive = false;
    m_max_players = 32;
    m_session_password[0] = 0;
    m_sdk_password[0] = 0;
    ZeroMemory(&m_game_descr, sizeof(m_game_descr));
    pSvNetLog = nullptr; // new INetLog("logs//net_sv_log.log", TimeGlobal(device_timer));
#ifdef DEBUG
    sender_functor_invoked = false;
#endif
}

IPureServer::~IPureServer()
{
    for (u32 it = 0; it < BannedAddresses.size(); it++)
        xr_delete(BannedAddresses[it]);

    BannedAddresses.clear();

    SV_Client = nullptr;

    xr_delete(pSvNetLog);

    psNET_direct_connect = false;
}

namespace
{
// Значение "key=" из строки опций вида a/b/key=value/c. Пусто, если ключа нет.
void option_value(pcstr options, pcstr key, pstr out, u32 out_size)
{
    out[0] = 0;
    pcstr p = strstr(options, key);
    if (!p)
        return;
    p += xr_strlen(key);
    pcstr e = strchr(p, '/');
    const u32 n = e ? u32(e - p) : xr_strlen(p);
    strncpy_s(out, out_size, p, n < out_size - 1 ? n : out_size - 1);
}

bool is_system_message(const void* data, u32 size)
{
    if (size < 2 * sizeof(u32))
        return false;
    const u32* w = static_cast<const u32*>(data);
    return w[0] == NET_SYS_SIGN1 && w[1] == NET_SYS_SIGN2;
}
} // namespace

IPureServer::EConnect IPureServer::Connect(pcstr options, GameDescriptionData& game_descr)
{
    connect_options = options;
    psNET_direct_connect = false;

    if (strstr(options, "/single"))
        psNET_direct_connect = true;

    m_game_descr = game_descr;

    string64 tmp;
    option_value(options, "psw=", m_session_password, sizeof(m_session_password));
    option_value(options, "sdkpsw=", m_sdk_password, sizeof(m_sdk_password));

    option_value(options, "maxplayers=", tmp, sizeof(tmp));
    m_max_players = tmp[0] ? u32(atol(tmp)) : 0;
    if (m_max_players > 32 || m_max_players < 1)
        m_max_players = 32;

    bool bPortWasSet = false;
    u32 dwServerPort = START_PORT_LAN_SV;
    option_value(options, "portsv=", tmp, sizeof(tmp));
    if (tmp[0])
    {
        dwServerPort = u32(atol(tmp));
        clamp(dwServerPort, u32(START_PORT), u32(END_PORT));
        bPortWasSet = true; // this is not casual game
    }

    // Одиночная игра ("/single") держит своего клиента в памяти без сокета.
    // "/listen" рядом с ним открывает сокет для вторых клиентов - хост владеет
    // NPC, остальные видят их марионетками (шаг 10 карты).
    const bool listen = !psNET_direct_connect || strstr(options, "/listen") != nullptr;

    // Всегда, одной строкой: по логу должно быть видно, что сервер получил и
    // что из этого решил, - иначе "сокета нет" неотличимо от "опция не дошла".
    Msg("- IPureServer : options '%s' direct=%d listen=%d port=%u", options, psNET_direct_connect ? 1 : 0,
        listen ? 1 : 0, dwServerPort);

    if (listen)
    {
        char err[256] = {};
        if (!transport::initialize(err, sizeof(err)))
        {
            Msg("! IPureServer : transport init failed: %s", err);
            return ErrConnect;
        }

        m_net = transport::create_host();
        if (!m_net)
        {
            Msg("! IPureServer : cannot create transport host");
            return ErrConnect;
        }
        m_net->set_peer_callback(&IPureServer::net_PeerCallback, this);

        // Порт подбирается так же, как раньше: заданный явно - только он, иначе
        // вверх от START_PORT_LAN_SV до END_PORT_LAN.
        psNET_Port = int(dwServerPort);
        for (;;)
        {
            if (m_net->listen(u16(psNET_Port)))
            {
                Msg("- IPureServer : created on port %d!", psNET_Port);
                break;
            }
            Msg("! IPureServer : port %d is BUSY!", psNET_Port);
            if (bPortWasSet || ++psNET_Port > END_PORT_LAN)
            {
                transport::destroy_host(m_net);
                m_net = nullptr;
                return ErrConnect;
            }
        }

        string512 res;
        Assign_ServerType(res); // once, as DirectPlay did on its own "server player"

        m_net_thread_run = true;
        m_net_thread_alive = true;
        Threading::SpawnThread(Threading::ThreadRole::net, "net-server-recv", [this]
        {
            net_Thread();
        });
    }

    if (!psNET_direct_connect)
    {
        BannedList_Load();
        IpList_Load();
    }

    return ErrNoError;
}

void IPureServer::Disconnect()
{
    if (!psNET_direct_connect)
    {
        BannedList_Save();
        IpList_Unload();
    }

    if (m_net)
    {
        m_net_thread_run = false;
        while (m_net_thread_alive)
            Sleep(1);

        struct Closer
        {
            transport::host* net;
            void operator()(IClient* client) { net->disconnect(client->ID.value(), "server shutdown"); }
        } closer{ m_net };
        net_players.ForEachClientDo(closer);

        transport::destroy_host(m_net);
        m_net = nullptr;
    }
}

//------------------------------------------------------------------------------
// Приём. Поток крутит poll+receive, пока сервер жив; сообщения разбираются
// здесь же, как раньше в DirectPlay-колбэке.

void IPureServer::net_PeerCallback(transport::peer_id peer, transport::peer_event event, const char* reason, void* context)
{
    IPureServer* self = static_cast<IPureServer*>(context);
    if (event == transport::peer_event::disconnected)
        self->net_OnPeerLost(peer, reason);
    // connected: ждём HELLO, клиент появится в net_players только после него
}

void IPureServer::net_Thread()
{
    t_receive_thread = true; // net382
    while (m_net_thread_run)
    {
        net_Pump();
        Sleep(1);
    }
    m_net_thread_alive = false;
}

void IPureServer::net_Pump()
{
    if (!m_net)
        return;

    m_net->poll();

    // Отключённые нами - см. комментарий у m_pending_destroy.
    {
        xr_vector<u32> gone;
        {
            ScopeLock guard(&csPending);
            gone.swap(m_pending_destroy);
        }
        for (const u32 peer : gone)
            net_OnPeerLost(peer, "disconnected by server");
    }

    transport::message msgs[64];
    const u32 count = m_net->receive(msgs, 64);
    for (u32 i = 0; i < count; ++i)
    {
        transport::message& m = msgs[i];
        const u32 peer = m.from;

        if (is_system_message(m.data, m.size))
        {
            if (m.size == sizeof(MSYS_PING))
            {
                // ping - save server time and reply
                MSYS_PING ping = *static_cast<const MSYS_PING*>(m.data);
                ping.dwTime_Server = TimerAsync(device_timer);
                ClientID ID;
                ID.set(peer);
                if (GetClientByID(ID))
                    IPureServer::SendTo_Buf(ID, &ping, sizeof(ping), net_flags(false, false, true, true));
            }
            else if (m.size == sizeof(MSYS_HELLO) && static_cast<const MSYS_HELLO*>(m.data)->kind == NET_SYS_HELLO)
            {
                net_OnHello(peer, *static_cast<const MSYS_HELLO*>(m.data));
            }
            else
            {
                Msg("! IPureServer : unknown system message, size=%u", m.size);
            }
        }
        else
        {
            ClientID ID;
            ID.set(peer);
            if (GetClientByID(ID))
                MultipacketReciever::RecievePacket(m.data, m.size, peer);
        }

        m_net->release(m);
    }
}

void IPureServer::net_Reject(u32 peer, u32 code, pcstr reason)
{
    MSYS_REJECT r;
    ZeroMemory(&r, sizeof(r));
    r.sign1 = NET_SYS_SIGN1;
    r.sign2 = NET_SYS_SIGN2;
    r.kind = NET_SYS_REJECT;
    r.code = code;
    xr_strcpy(r.reason, reason);
    m_net->send(peer, transport::channel::reliable, &r, sizeof(r));
    // Отдать отказ до закрытия: GNS сбрасывает надёжную очередь при
    // disconnect с linger, так что сообщение уйдёт.
    m_net->disconnect(peer, reason);
}

void IPureServer::net_OnHello(u32 peer, const MSYS_HELLO& hello)
{
    ClientID ID;
    ID.set(peer);
    if (GetClientByID(ID))
        return; // повторный HELLO - игнорируем

    ip_address HAddr;
    HAddr.m_data.data = 0;
    GetClientAddress(ID, HAddr);

    if (GetBannedClient(HAddr))
    {
        net_Reject(peer, NET_REJECT_BANNED, NET_BANNED_STR);
        return;
    }
    // first connected client is SV_Client so if it is NULL then this server client tries to connect ;)
    if (SV_Client && !m_ip_filter.is_ip_present(HAddr.m_data.data))
    {
        net_Reject(peer, NET_REJECT_SUBNET, NET_NOTFOR_SUBNET_STR);
        return;
    }
    if (m_session_password[0] && 0 != xr_strcmp(m_session_password, hello.session_password))
    {
        net_Reject(peer, NET_REJECT_PASSWORD, NET_WRONG_PASSWORD_STR);
        return;
    }
    if (GetClientsCount() >= m_max_players)
    {
        net_Reject(peer, NET_REJECT_FULL, NET_SESSION_FULL_STR);
        return;
    }

    // Описание игры - клиенту, прежде чем игра начнёт слать ему конфиг: раньше
    // он получал это перечислением хостов DirectPlay ещё до соединения.
    GameDescriptionData descr;
    ZeroMemory(&descr, sizeof(descr));
    net_DescribeGame(descr);

    MSYS_DESCR d;
    ZeroMemory(&d, sizeof(d));
    d.sign1 = NET_SYS_SIGN1;
    d.sign2 = NET_SYS_SIGN2;
    d.kind = NET_SYS_DESCR;
    xr_strcpy(d.map_name, descr.map_name);
    xr_strcpy(d.map_version, descr.map_version);
    xr_strcpy(d.download_url, descr.download_url);
    xr_strcpy(d.game_type, descr.game_type);
    xr_strcpy(d.spawn_name, descr.spawn_name);
    Msg("- IPureServer : client 0x%08x gets map '%s' v%s game '%s' spawn '%s'", peer, d.map_name, d.map_version,
        d.game_type, d.spawn_name);
    m_net->send(peer, transport::channel::reliable, &d, sizeof(d));

    SClientConnectData cl_data;
    xr_strcpy(cl_data.name, hello.name);
    xr_strcpy(cl_data.pass, hello.pass);
    cl_data.process_id = xrpid_t(hello.process_id);
    cl_data.clientID.set(peer);

    // net1074 (RL1): право SDK. Сообщение уходит до new_client, чтобы клиент знал
    // свои права к моменту первых игровых пакетов.
    const bool want_sdk = (hello.flags & NET_HELLO_WANT_SDK) != 0;
    const bool loopback = HAddr.m_data.a1 == 127;
    const netrights::SdkGrant grant =
        netrights::decide_sdk_grant(want_sdk, m_sdk_password, hello.sdk_password, loopback, false);
    const u32 rights = netrights::granted(grant) ? netrights::right_sdk : netrights::right_none;
    if (want_sdk || rights)
        Msg("* mp: client '%s' (0x%08x, %s) sdk right: %s (%s)", hello.name, peer, HAddr.to_string().c_str(),
            rights ? "granted" : "denied", netrights::reason(grant));
    net_SendRights(peer, rights);

    new_client(&cl_data);
    if (IClient* C = GetClientByID(ID))
        C->rights = rights;
}

void IPureServer::net_SendRights(u32 peer, u32 rights)
{
    MSYS_RIGHTS r;
    ZeroMemory(&r, sizeof(r));
    r.sign1 = NET_SYS_SIGN1;
    r.sign2 = NET_SYS_SIGN2;
    r.kind = NET_SYS_RIGHTS;
    r.rights = rights;
    m_net->send(peer, transport::channel::reliable, &r, sizeof(r));
}

void IPureServer::SetClientRights(IClient* C, u32 rights)
{
    if (!C)
        return;
    C->rights = rights;
    net_SendRights(C->ID.value(), rights);
    Msg("* mp: client '%s' (0x%08x) rights = 0x%x", C->name.c_str(), C->ID.value(), rights);
}

void IPureServer::net_OnPeerLost(u32 peer, pcstr reason)
{
    IClient* tmp_client = net_players.GetFoundClient(ClientIdSearchPredicate(ClientID(peer)));
    if (!tmp_client)
        return;

    Msg("- IPureServer : client 0x%08x lost: %s", peer, reason ? reason : "");
    tmp_client->flags.bConnected = FALSE;
    tmp_client->flags.bReconnect = FALSE;
    OnCL_Disconnected(tmp_client);
    // real destroy
    client_Destroy(tmp_client);
}

void IPureServer::Flush_Clients_Buffers()
{
    ZoneScoped;

#if NET_LOG_PACKETS
    Msg("# flush server send-buf");
#endif

    struct LocalSenderFunctor
    {
        static void FlushBuffer(IClient* client) { client->FlushSendBuffer(0); }
    };

    net_players.ForEachClientDo(LocalSenderFunctor::FlushBuffer);
}

void IPureServer::SendTo_Buf(ClientID id, void* data, u32 size, u32 dwFlags, u32 dwTimeout)
{
    IClient* tmp_client = net_players.GetFoundClient(ClientIdSearchPredicate(id));
    VERIFY(tmp_client);
    tmp_client->SendPacket(data, size, dwFlags, dwTimeout);
}

void IPureServer::SendTo_LL(ClientID ID, void* data, u32 size, u32 dwFlags, u32 dwTimeout)
{
    if (psNET_Flags.test(NETFLAG_LOG_SV_PACKETS))
    {
        if (!pSvNetLog)
            pSvNetLog = xr_new<INetLog>("logs\\net_sv_log.log", TimeGlobal(device_timer));
        if (pSvNetLog)
            pSvNetLog->LogData(TimeGlobal(device_timer), data, size);
    }

#ifdef _DEBUG
    u32 time_global = TimeGlobal(device_timer);
    if (time_global - stats.dwSendTime >= 999)
    {
        stats.dwBytesPerSec = (stats.dwBytesPerSec * 9 + stats.dwBytesSended) / 10;
        stats.dwBytesSended = 0;
        stats.dwSendTime = time_global;
    }
    if (ID.value())
        stats.dwBytesSended += size;
#endif

    VERIFY(size);
    VERIFY(data);

    if (!m_net)
        return; // прямое соединение: локального клиента обслуживает xrServer::SendTo_LL

    const transport::channel via =
        (dwFlags & DPNSEND_GUARANTEED) ? transport::channel::reliable : transport::channel::unreliable;
    m_net->send(ID.value(), via, data, size);
}

void IPureServer::SendTo(ClientID ID /*DPNID ID*/, NET_Packet& P, u32 dwFlags, u32 dwTimeout)
{
    SendTo_LL(ID, P.B.data, P.B.count, dwFlags, dwTimeout);
}

void IPureServer::SendBroadcast_LL(ClientID exclude, void* data, u32 size, u32 dwFlags)
{
    struct ClientExcluderPredicate
    {
        ClientID id_to_exclude;
        ClientExcluderPredicate(ClientID exclude) : id_to_exclude(exclude) {}

        bool operator()(IClient* client)
        {
            if (client->ID == id_to_exclude)
                return false;
            if (!client->flags.bConnected)
                return false;
            return true;
        }
    };

    struct ClientSenderFunctor
    {
        IPureServer* m_owner;
        void* m_data;
        u32 m_size;
        u32 m_dwFlags;

        ClientSenderFunctor(IPureServer* owner, void* data, u32 size, u32 dwFlags)
            : m_owner(owner), m_data(data), m_size(size), m_dwFlags(dwFlags) {}

        void operator()(IClient* client) { m_owner->SendTo_LL(client->ID, m_data, m_size, m_dwFlags); }
    };

    ClientSenderFunctor temp_functor(this, data, size, dwFlags);
    net_players.ForFoundClientsDo(ClientExcluderPredicate(exclude), temp_functor);
}

void IPureServer::SendBroadcast(ClientID exclude, NET_Packet& P, u32 dwFlags)
{
    // Perform broadcasting
    SendBroadcast_LL(exclude, P.B.data, P.B.count, dwFlags);
}

u32 IPureServer::OnMessage(NET_Packet& P, ClientID sender) // Non-Zero means broadcasting with "flags" as returned
{
    /*
    u16 m_type;
    P.r_begin(m_type);
    switch (m_type)
    {
    case M_CHAT:
    {
        string256 buffer;
        P.r_string(buffer);
        printf("RECEIVE: %s\n",buffer);
    }
    break;
    }
    */

    return 0;
}

void IPureServer::OnCL_Connected(IClient* CL) { Msg("* Player 0x%08x connected.\n", CL->ID.value()); }
void IPureServer::OnCL_Disconnected(IClient* CL) { Msg("* Player 0x%08x disconnected.\n", CL->ID.value()); }

bool IPureServer::HasBandwidth(IClient* C)
{
    u32 dwTime = TimeGlobal(device_timer);
    u32 dwInterval = 0;

    if (psNET_direct_connect && (C == SV_Client || !m_net))
    {
        UpdateClientStatistic(C);
        C->dwTime_LastUpdate = dwTime;
        dwInterval = 1000;
        return true;
    }

    if (psNET_ServerUpdate != 0)
        dwInterval = 1000 / psNET_ServerUpdate;
    if (psNET_Flags.test(NETFLAG_MINIMIZEUPDATES))
        dwInterval = 1000; // approx 2 times per second

    if (psNET_ServerUpdate != 0 && (dwTime - C->dwTime_LastUpdate) > dwInterval)
    {
        transport::stats st;
        if (!m_net || !m_net->get_stats(C->ID.value(), st))
            return false;

        // DirectPlay считал ожидающие сообщения, GNS - байты. Порог тот же по
        // смыслу: psNET_ServerPending пакетов размером с MTU.
        // GNS кладёт данные на провод из сервисного потока, так что сразу после
        // отправки очередь ненулевая всегда; порог в три MTU ловил бы собственный
        // же пакет. Нижняя граница - 64 КБ, четверть секунды при 256 КБ/с.
        const int pending = st.pending_reliable + st.pending_unreliable;
        if (pending > _max(psNET_ServerPending * 1400, 64 * 1024))
        {
            C->stats.dwTimesBlocked++;
            return false;
        }

        UpdateClientStatistic(C);
        C->dwTime_LastUpdate = dwTime;
        return true;
    }
    return false;
}

void IPureServer::UpdateClientStatistic(IClient* C)
{
    transport::stats st;
    // Локальный клиент хоста через транспорт не ходит - у него статистики нет.
    const bool local = psNET_direct_connect && (C == SV_Client);
    if (!local)
    {
        if (!m_net || !m_net->get_stats(C->ID.value(), st))
            return;
    }
    C->stats.Update(st, u32(st.in_packets_per_sec), u32(st.out_packets_per_sec));
}

void IPureServer::ClearStatistic()
{
    stats.clear();
    struct StatsClearFunctor
    {
        static void Clear(IClient* client) { client->stats.Clear(); }
    };
    net_players.ForEachClientDo(StatsClearFunctor::Clear);
}

bool IPureServer::DisconnectClient(IClient* C, pcstr Reason)
{
    if (!C)
        return false;

    if (m_net)
        m_net->disconnect(C->ID.value(), Reason);

    // Дальше - как DirectPlay: уведомление и разрушение приходят с потока
    // приёма, а не изнутри вызова, потому что вызывающий (SendConnectResult и
    // ему подобные) ещё держит указатель на клиента.
    ScopeLock guard(&csPending);
    m_pending_destroy.push_back(C->ID.value());
    return true;
}

bool IPureServer::DisconnectAddress(const ip_address& Address, pcstr reason)
{
    u32 players_count = net_players.ClientsCount();
    buffer_vector<IClient*> PlayersToDisconnect(xr_alloca(players_count * sizeof(IClient*)), players_count);

    struct ToDisconnectFillerFunctor
    {
        IPureServer* m_owner;
        buffer_vector<IClient*>* dest;
        ip_address const* address_to_disconnect;

        ToDisconnectFillerFunctor(
            IPureServer* owner, buffer_vector<IClient*>* dest_disconnect, ip_address const* address)
            : m_owner(owner), dest(dest_disconnect), address_to_disconnect(address) {}

        void operator()(IClient* client)
        {
            ip_address tmp_address;
            m_owner->GetClientAddress(client->ID, tmp_address);
            if (*address_to_disconnect == tmp_address)
            {
                dest->push_back(client);
            }
        }
    };

    ToDisconnectFillerFunctor tmp_functor(this, &PlayersToDisconnect, &Address);
    net_players.ForEachClientDo(tmp_functor);

    buffer_vector<IClient*>::iterator it = PlayersToDisconnect.begin();
    buffer_vector<IClient*>::iterator it_e = PlayersToDisconnect.end();

    for (; it != it_e; ++it)
    {
        DisconnectClient(*it, reason);
    }
    return true;
}

bool IPureServer::GetClientAddress(ClientID ID, ip_address& Address, DWORD* pPort)
{
    Address.m_data.data = 0;
    if (pPort)
        *pPort = 0;
    if (!m_net)
    {
        Address.set("127.0.0.1");
        return true;
    }

    char buf[128] = {};
    u16 port = 0;
    if (!m_net->get_address(ID.value(), buf, sizeof(buf), &port))
        return false;

    Address.set(buf);
    if (pPort)
        *pPort = port;
    return true;
}

IBannedClient* IPureServer::GetBannedClient(const ip_address& Address)
{
    for (u32 it = 0; it < BannedAddresses.size(); it++)
    {
        IBannedClient* pBClient = BannedAddresses[it];
        if (pBClient->HAddr == Address)
            return pBClient;
    }
    return nullptr;
}

void IPureServer::BanClient(IClient* C, u32 BanTime)
{
    ip_address ClAddress;
    GetClientAddress(C->ID, ClAddress);
    BanAddress(ClAddress, BanTime);
}

void IPureServer::BanAddress(const ip_address& Address, u32 BanTimeSec)
{
    if (GetBannedClient(Address))
    {
        Msg("Already banned\n");
        return;
    }

    IBannedClient* pNewClient = xr_new<IBannedClient>();
    pNewClient->HAddr = Address;
    time(&pNewClient->BanTime);
    pNewClient->BanTime += BanTimeSec;
    if (pNewClient)
    {
        BannedAddresses.push_back(pNewClient);
        BannedList_Save();
    }
}

void IPureServer::UnBanAddress(const ip_address& Address)
{
    if (!GetBannedClient(Address))
    {
        Msg("! Can't find address %s in ban list.", Address.to_string().c_str());
        return;
    };

    for (u32 it = 0; it < BannedAddresses.size(); it++)
    {
        IBannedClient* pBClient = BannedAddresses[it];
        if (pBClient->HAddr == Address)
        {
            xr_delete(BannedAddresses[it]);
            BannedAddresses.erase(BannedAddresses.begin() + it);
            Msg("Unbanning %s", Address.to_string().c_str());
            BannedList_Save();
            break;
        }
    }
}

void IPureServer::Print_Banned_Addreses()
{
    Msg("- ----banned ip list begin-------");
    for (u32 i = 0; i < BannedAddresses.size(); i++)
    {
        IBannedClient* pBClient = BannedAddresses[i];
        Msg("- %s to %s", pBClient->HAddr.to_string().c_str(), pBClient->BannedTimeTo().c_str());
    }
    Msg("- ----banned ip list end-------");
}

void IPureServer::BannedList_Save()
{
    string_path temp;
    FS.update_path(temp, "$app_data_root$", GetBannedListName());

    CInifile ini(temp, false, false, true);

    for (u32 it = 0; it < BannedAddresses.size(); it++)
    {
        IBannedClient* cl = BannedAddresses[it];
        cl->Save(ini);
    }
}

void IPureServer::BannedList_Load()
{
    string_path temp;
    FS.update_path(temp, "$app_data_root$", GetBannedListName());

    CInifile ini(temp);

    auto it = ini.sections().begin();
    auto it_e = ini.sections().end();

    for (; it != it_e; ++it)
    {
        const shared_str& sect_name = (*it)->Name;
        IBannedClient* Cl = xr_new<IBannedClient>();
        Cl->Load(ini, sect_name);
        BannedAddresses.push_back(Cl);
    }
}

void IPureServer::IpList_Load()
{
    Msg("* Initializing IP filter.");
    m_ip_filter.load();
}

void IPureServer::IpList_Unload()
{
    Msg("* Deinitializing IP filter.");
    m_ip_filter.unload();
}

bool IPureServer::IsPlayerIPDenied(u32 ip_address)
{
    return !m_ip_filter.is_ip_present(ip_address);
}

bool banned_client_comparer(IBannedClient* C1, IBannedClient* C2)
{
    return C1->BanTime > C2->BanTime;
}

void IPureServer::UpdateBannedList()
{
    ZoneScoped;

    if (!BannedAddresses.size())
        return;
    std::sort(BannedAddresses.begin(), BannedAddresses.end(), banned_client_comparer);
    time_t T;
    time(&T);

    IBannedClient* Cl = BannedAddresses.back();
    if (Cl->BanTime < T)
    {
        ip_address Address = Cl->HAddr;
        UnBanAddress(Address);
    }
}

constexpr pcstr IPureServer::GetBannedListName() const { return "banned_list_ip.ltx"; }

