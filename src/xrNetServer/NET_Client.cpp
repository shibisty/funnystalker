#include "stdafx.h"
#include "NET_Common.h"
#include "NET_Client.h"
#include "NET_Server.h"
#include "NET_Messages.h"
#include "NET_Rights.h"
#include "NET_Log.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrNetServer/transport/transport.h"
#include "xrCore/Threading/ThreadUtil.h"

#include "NET_Ports.h" // net175: порты - свои, не GameSpy

// net175 (I2): getaddrinfo/inet_ntop - разрешение имени сервера; на
// не-Windows те же функции из POSIX (CMake-сборка теперь с настоящим
// транспортом, а не с заглушками empty/).
#if defined(XR_PLATFORM_WINDOWS)
#include <WINSOCK2.H>
#include <Ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <chrono>
#include <cstdlib>

static INetLog* pClNetLog = nullptr;

INetQueue::INetQueue()
#ifdef CONFIG_PROFILE_LOCKS
    : cs(MUTEX_PROFILE_ID(INetQueue))
#endif
{
    unused.reserve(128);
    for (int i = 0; i < 16; i++)
        unused.push_back(xr_new<NET_Packet>());
}

INetQueue::~INetQueue()
{
    cs.Enter();
    u32 it;
    for (it = 0; it < unused.size(); it++)
        xr_delete(unused[it]);
    for (it = 0; it < ready.size(); it++)
        xr_delete(ready[it]);
    cs.Leave();
}

static u32 LastTimeCreate = 0;

NET_Packet* INetQueue::Create()
{
    NET_Packet* P = nullptr;
    //cs.Enter();
//#ifdef _DEBUG
    //Msg("- INetQueue::Create - ready %d, unused %d", ready.size(), unused.size());
//#endif
    if (unused.empty())
    {
        ready.push_back(xr_new<NET_Packet>());
        P = ready.back();
        //---------------------------------------------
        LastTimeCreate = CPU::GetTicks();
        //---------------------------------------------
    }
    else
    {
        ready.push_back(unused.back());
        unused.pop_back();
        P = ready.back();
    }
    //cs.Leave();
    return P;
}

NET_Packet* INetQueue::Create(const NET_Packet& _other)
{
    NET_Packet* P = nullptr;
    cs.Enter();
//#ifdef _DEBUG
    //Msg("- INetQueue::Create - ready %d, unused %d", ready.size(), unused.size());
//#endif
    if (unused.empty())
    {
        ready.push_back(xr_new<NET_Packet>());
        P = ready.back();
        //---------------------------------------------
        LastTimeCreate = CPU::GetTicks();
        //---------------------------------------------
    }
    else
    {
        ready.push_back(unused.back());
        unused.pop_back();
        P = ready.back();
    }
    CopyMemory(P, &_other, sizeof(NET_Packet));
    cs.Leave();
    return P;
}

NET_Packet* INetQueue::Retreive()
{
    NET_Packet* P = nullptr;
    //cs.Enter();
//#ifdef _DEBUG
    //Msg("INetQueue::Retreive - ready %d, unused %d", ready.size(), unused.size());
//#endif
    if (!ready.empty())
        P = ready.front();
    //---------------------------------------------
    else
    {
        u32 tmp_time = CPU::GetTicks() - 60000;
        u32 size = unused.size();
        if ((LastTimeCreate < tmp_time) && (size > 32))
        {
            xr_delete(unused.back());
            unused.pop_back();
        }
    }
    //---------------------------------------------
    //cs.Leave();
    return P;
}

void INetQueue::Release()
{
    //cs.Enter();
//#ifdef _DEBUG
    //Msg("INetQueue::Release - ready %d, unused %d", ready.size(), unused.size());
//#endif
    VERIFY(!ready.empty());
    //---------------------------------------------
    u32 tmp_time = CPU::GetTicks() - 60000;
    u32 size = unused.size();
    ready.front()->B.count = 0;
    if ((LastTimeCreate < tmp_time) && (size > 32))
    {
        xr_delete(ready.front());
    }
    else
        unused.push_back(ready.front());
    //---------------------------------------------
    ready.pop_front();
    //cs.Leave();
}

const u32 syncQueueSize = 512;
const int syncSamples = 256;

class XRNETSERVER_API syncQueue
{
    u32 table[syncQueueSize];
    u32 write;
    u32 count;

public:
    syncQueue() { clear(); }

    void push(u32 value)
    {
        table[write++] = value;
        if (write == syncQueueSize)
            write = 0;

        // net139: было "<=" - count доходил до 513, и end() указывал за
        // table[], а Sync_Average усреднял лишнее слово за массивом.
        if (count < syncQueueSize)
            count++;
    }

    u32* begin() { return table; }
    u32* end() { return table + count; }
    u32 size() const { return count; }

    void clear()
    {
        write = 0;
        count = 0;
    }
} net_DeltaArray;

// net139: подстройка часов после первой синхронизации.
//
// Замер 22.09: на клиенте timeServer() отставал от хоста на ~35 с всю
// сессию. Механизм: Sync_Thread меряет смещение один раз, при подключении, и
// выходит. Потом клиент грузит уровень и стоит на экране "нажмите любую
// клавишу" - лог: "phase time: 40009 ms", tglobal и tserver замерли
// (62201 / 42700), потому что device_timer на паузе. Хост в это время идёт
// дальше. После паузы таймер клиента продолжает с того же места, смещение
// уже неверно на длину паузы, а пересчитать его некому.
//
// Следствие для кукол: CCustomMonster::UpdateCL проигрывает позу на момент
// timeServer() - 100 мс, а метки кадров - хостовые, то есть на 35 с "в
// будущем". Очередь NET при этом не подрезается (NET[1] всегда новее
// dwTimeCL), копит всю историю, и интерполяция находит пару кадров
// 35-секундной давности. Отсюда "поведение сильно отстаёт". Подтверждение -
// перепись сталкеров: import_age_sum/imports = -31...-36 с.
//
// Лечение: пинг раз в секунду из сетевого потока (он живёт ровно столько же,
// сколько m_net, и Disconnect его дожидается - отдельный поток тут дал бы
// гонку с destroy_host) и скачок смещения, если три замера подряд согласно
// показывают другое значение. Одиночный выброс пинга скачка не вызовет, а
// во время самой паузы замеры плывут на секунду каждый - и тоже не
// совпадают, так что прыгаем один раз, когда пауза кончилась.
static constexpr s32 s_resync_step_ms = 1000; // расхождение, которое считаем скачком
static constexpr s32 s_resync_agree_ms = 250; // насколько должны совпасть замеры подряд
static constexpr u32 s_resync_confirm = 3; // сколько замеров подряд
static constexpr u32 s_resync_period_ms = 1000; // период пинга после синхронизации
static u32 s_resync_outliers = 0;
static s32 s_resync_last = 0;

//-------
XRNETSERVER_API Flags32 psNET_Flags = {0};
XRNETSERVER_API int psNET_ClientUpdate = 30; // FPS
XRNETSERVER_API int psNET_ClientPending = 2;
XRNETSERVER_API char psNET_Name[32] = "Player";
XRNETSERVER_API bool psNET_direct_connect = false;

/****************************************************************************
 *
 * DirectPlay8 Service Provider GUIDs
 *
 ****************************************************************************/

//------------------------------------------------------------------------------

void IPureClient::_SendTo_LL(const void* data, u32 size, u32 flags, u32 timeout)
{
    IPureClient::SendTo_LL(const_cast<void*>(data), size, flags, timeout);
}

//------------------------------------------------------------------------------

void IPureClient::_Recieve(const void* data, u32 data_size, u32 /*param*/)
{
    MSYS_PING* cfg = (MSYS_PING*)data;
    net_Statistic.dwBytesReceived += data_size;
    ++m_messages_received;

    if ((data_size >= 2 * sizeof(u32)) && (cfg->sign1 == NET_SYS_SIGN1) && (cfg->sign2 == NET_SYS_SIGN2))
    {
        // Internal system message
        if (data_size == sizeof(MSYS_PING))
        {
            // It is reverted(server) ping
            u32 time = TimerAsync(device_timer);
            u32 ping = time - (cfg->dwTime_ClientSend);
            u32 delta = cfg->dwTime_Server + ping / 2 - time;

            // net139: скачок часов (пауза клиента) - см. комментарий у
            // s_resync_step_ms.
            if (net_Syncronised && net_DeltaArray.size())
            {
                const s32 sample = s32(delta);
                if (std::abs(sample - net_TimeDelta) > s_resync_step_ms)
                {
                    if (s_resync_outliers && std::abs(sample - s_resync_last) <= s_resync_agree_ms)
                        ++s_resync_outliers;
                    else
                        s_resync_outliers = 1;
                    s_resync_last = sample;

                    if (s_resync_outliers >= s_resync_confirm)
                    {
                        DiagMsg("~ net139: clock step %+d ms (delta %d -> %d, ping %u) - resync", sample - net_TimeDelta,
                            net_TimeDelta, sample, ping);
                        s_resync_outliers = 0;
                        net_DeltaArray.clear();
                        net_DeltaArray.push(delta);
                        net_TimeDelta_Calculated = sample;
                        net_TimeDelta = sample;
                    }
                    return; // выброс в среднее не пускаем
                }
                s_resync_outliers = 0;
            }

            net_DeltaArray.push(delta);
            Sync_Average();
            return;
        }

        if (data_size == sizeof(MSYS_CONFIG))
        {
            net_Connected = EnmConnectionCompleted;
            return;
        }

        if (data_size == sizeof(MSYS_DESCR) && ((const MSYS_DESCR*)data)->kind == NET_SYS_DESCR)
        {
            const MSYS_DESCR* d = (const MSYS_DESCR*)data;
            xr_strcpy(m_game_description.map_name, d->map_name);
            xr_strcpy(m_game_description.map_version, d->map_version);
            xr_strcpy(m_game_description.download_url, d->download_url);
            xr_strcpy(m_game_description.game_type, d->game_type);
            xr_strcpy(m_game_description.spawn_name, d->spawn_name);
            m_session_name = m_game_description.map_name;
            m_descr_received = true;
            return;
        }

        if (data_size == sizeof(MSYS_RIGHTS) && ((const MSYS_RIGHTS*)data)->kind == NET_SYS_RIGHTS)
        {
            const u32 old_rights = m_rights;
            m_rights = ((const MSYS_RIGHTS*)data)->rights;
            Msg("* mp: rights from server = 0x%x%s", m_rights, (m_rights & netrights::right_sdk) ? " (sdk)" : "");
            if (old_rights != m_rights)
                OnRightsChanged(old_rights, m_rights);
            return;
        }

        if (data_size == sizeof(MSYS_REJECT) && ((const MSYS_REJECT*)data)->kind == NET_SYS_REJECT)
        {
            const MSYS_REJECT* r = (const MSYS_REJECT*)data;
            Msg("! IPureClient : connection rejected: %s", r->reason);
            switch (r->code)
            {
            case NET_REJECT_PASSWORD: OnInvalidPassword(); break;
            case NET_REJECT_FULL: OnSessionFull(); break;
            default: OnConnectRejected(); break;
            }
            net_Connected = EnmConnectionFails;
            net_Disconnected = true;
            return;
        }

        Msg("! Unknown system message");
        return;
    }
    else if (net_Connected == EnmConnectionCompleted)
    {
        // one of the messages - decompress it

        if (psNET_Flags.test(NETFLAG_LOG_CL_PACKETS))
        {
            if (!pClNetLog)
                pClNetLog = xr_new<INetLog>("logs\\net_cl_log.log", timeServer());

            if (pClNetLog)
                pClNetLog->LogData(timeServer(), const_cast<void*>(data), data_size, true);
        }

        OnMessage(const_cast<void*>(data), data_size);
    }
}

//==============================================================================

IPureClient::IPureClient(CTimer* timer)
    : device_timer(timer), m_net(nullptr), m_server_peer(transport::invalid_peer),
      m_net_thread_run(false), m_net_thread_alive(false), m_server_port(0), m_descr_received(false),
      m_messages_received(0), m_messages_sent(0),
      net_Connected(EnmConnectionFails), net_Syncronised(false), net_Disconnected(true), net_Statistic(timer),
      net_Time_LastUpdate(0), net_TimeDelta(0), net_TimeDelta_Calculated(0), net_TimeDelta_User(0)
{
    m_user_name[0] = m_user_pass[0] = m_session_password[0] = m_server_address[0] = m_sdk_password[0] = 0;
    pClNetLog = nullptr; // new INetLog("logs\\net_cl_log.log", timeServer());
}

IPureClient::~IPureClient()
{
    xr_delete(pClNetLog);
    pClNetLog = nullptr;
    psNET_direct_connect = false;
}

namespace
{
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

// Имя хоста -> IPv4 текстом. GNS принимает только числовой адрес.
bool resolve_host(pcstr name, pstr out, u32 out_size)
{
#if defined(XR_PLATFORM_WINDOWS)
    // net181: getaddrinfo требует WSAStartup. Раньше его делал GameSpy
    // (CGameSpy_Full в конструкторе CMainMenu), GNS делает свой только в
    // transport::initialize - а имя разрешается до неё. Без этого
    // "cannot resolve host '127.0.0.1'". Счётчик WinSock - на процесс, WSACleanup
    // не зовём: ссылка живёт до выхода.
    static const bool wsa_ready = []
    {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    if (!wsa_ready)
        return false;
#endif
    addrinfo hints;
    ZeroMemory(&hints, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (0 != getaddrinfo(name, nullptr, &hints, &res) || !res)
        return false;
    const sockaddr_in* sa = reinterpret_cast<const sockaddr_in*>(res->ai_addr);
    const bool ok = inet_ntop(AF_INET, &sa->sin_addr, out, out_size) != nullptr;
    freeaddrinfo(res);
    return ok;
}
} // namespace

bool IPureClient::Connect(pcstr options)
{
    R_ASSERT(options);
    net_Disconnected = false;

    if (!psNET_direct_connect)
    {
        string256 server_name = "";
        if (strchr(options, '/'))
            strncpy_s(server_name, options, strchr(options, '/') - options);
        else
            xr_strcpy(server_name, options);

        option_value(options, "psw=", m_session_password, sizeof(m_session_password));
        option_value(options, "sdkpsw=", m_sdk_password, sizeof(m_sdk_password));
        option_value(options, "name=", m_user_name, sizeof(m_user_name));
        option_value(options, "pass=", m_user_pass, sizeof(m_user_pass));

        string64 tmp;
        int psSV_Port = START_PORT_LAN_SV;
        option_value(options, "port=", tmp, sizeof(tmp));
        if (tmp[0])
        {
            psSV_Port = atol(tmp);
            clamp(psSV_Port, int(START_PORT), int(END_PORT));
        }
        // portcl= принимался DirectPlay для локального порта клиента; GNS
        // выбирает исходящий порт сам, опция читается и игнорируется.

        net_Connected = EnmConnectionWait;
        net_Syncronised = false;
        net_Disconnected = false;
        m_descr_received = false;
        m_session_name = server_name;
        m_server_port = u32(psSV_Port);

        // Что дал DirectPlay-транспорту хост по имени, GNS хочет адресом.
        if (!resolve_host(server_name, m_server_address, sizeof(m_server_address)))
        {
            Msg("! IPureClient : cannot resolve host '%s'", server_name);
            OnInvalidHost();
            net_Connected = EnmConnectionFails;
            return false;
        }

        char err[256] = {};
        if (!transport::initialize(err, sizeof(err)))
        {
            Msg("! IPureClient : transport init failed: %s", err);
            net_Connected = EnmConnectionFails;
            return false;
        }

        m_net = transport::create_host();
        if (!m_net)
        {
            net_Connected = EnmConnectionFails;
            return false;
        }
        m_net->set_peer_callback(&IPureClient::net_PeerCallback, this);

        m_server_peer = m_net->connect(m_server_address, u16(psSV_Port));
        if (m_server_peer == transport::invalid_peer)
        {
            Msg("! IPureClient : connect to %s:%d failed", m_server_address, psSV_Port);
            OnInvalidHost();
            net_Connected = EnmConnectionFails;
            return false;
        }
        Msg("- IPureClient : connecting to %s:%d", m_server_address, psSV_Port);

        m_net_thread_run = true;
        m_net_thread_alive = true;
        Threading::SpawnThread(Threading::ThreadRole::net, "net-client-recv", [this]
        {
            net_Thread();
        });

        // DirectPlay соединялся синхронно и описание игры знал ещё до
        // соединения (перечисление хостов). Здесь ждём того же результата:
        // соединение установлено, HELLO ушёл, описание пришло - или отказ.
        const u32 deadline = TimerAsync(device_timer) + 15000;
        while (!m_descr_received && !net_Disconnected && net_Connected != EnmConnectionFails)
        {
            if (TimerAsync(device_timer) > deadline)
            {
                Msg("! IPureClient : connection to %s:%d timed out", m_server_address, psSV_Port);
                OnInvalidHost();
                net_Connected = EnmConnectionFails;
                break;
            }
            Sleep(1);
        }

        if (!m_descr_received)
        {
            Disconnect();
            net_Connected = EnmConnectionFails;
            return false;
        }
    } // psNET_direct_connect

    net_TimeDelta = 0;
    return true;
}

void IPureClient::Disconnect()
{
    ZoneScoped;

    if (m_net)
    {
        m_net_thread_run = false;
        while (m_net_thread_alive)
            Sleep(1);

        if (m_server_peer != transport::invalid_peer)
            m_net->disconnect(m_server_peer, "client disconnect");
        m_server_peer = transport::invalid_peer;

        transport::destroy_host(m_net);
        m_net = nullptr;
    }

    net_Connected = EnmConnectionWait;
    net_Syncronised = false;
}

//------------------------------------------------------------------------------

void IPureClient::net_PeerCallback(transport::peer_id peer, transport::peer_event event, const char* reason, void* context)
{
    IPureClient* self = static_cast<IPureClient*>(context);
    if (peer != self->m_server_peer)
        return;

    if (event == transport::peer_event::connected)
    {
        self->net_SendHello();
        return;
    }

    // Отвалились. Причина - в текст, как это делал DPN_MSGID_TERMINATE_SESSION.
    self->net_Disconnected = true;
    if (self->net_Connected == EnmConnectionWait)
        self->net_Connected = EnmConnectionFails;
    self->OnSessionTerminate(reason && reason[0] ? reason : "connection lost");
    Msg("- IPureClient : session terminated: %s", reason ? reason : "");
}

void IPureClient::net_SendHello()
{
    MSYS_HELLO h;
    ZeroMemory(&h, sizeof(h));
    h.sign1 = NET_SYS_SIGN1;
    h.sign2 = NET_SYS_SIGN2;
    h.kind = NET_SYS_HELLO;
    xr_strcpy(h.name, m_user_name[0] ? m_user_name : psNET_Name);
    xr_strcpy(h.pass, m_user_pass);
    xr_strcpy(h.session_password, m_session_password);
    h.process_id = u32(GetCurrentProcessId());
    h.flags = m_want_sdk ? NET_HELLO_WANT_SDK : 0;
    xr_strcpy(h.sdk_password, m_sdk_password);
    m_net->send(m_server_peer, transport::channel::reliable, &h, sizeof(h));
}

void IPureClient::net_Thread()
{
    // net139: часы для периода пинга - настенные, не device_timer: тот стоит
    // на паузе, а пинговать нужно как раз тогда, когда он стоял.
    using clock = std::chrono::steady_clock;
    clock::time_point next_resync = clock::now();

    while (m_net_thread_run)
    {
        net_Pump();

        if (net_Syncronised && !net_Disconnected && m_net && m_server_peer != transport::invalid_peer &&
            clock::now() >= next_resync)
        {
            next_resync = clock::now() + std::chrono::milliseconds(s_resync_period_ms);

            MSYS_PING ping{};
            ping.sign1 = NET_SYS_SIGN1;
            ping.sign2 = NET_SYS_SIGN2;
            ping.dwTime_ClientSend = TimerAsync(device_timer);
            m_net->send(m_server_peer, transport::channel::unreliable, &ping, sizeof(ping));
        }

        Sleep(1);
    }
    m_net_thread_alive = false;
}

void IPureClient::net_Pump()
{
    if (!m_net)
        return;

    m_net->poll();

    transport::message msgs[64];
    const u32 count = m_net->receive(msgs, 64);
    for (u32 i = 0; i < count; ++i)
    {
        transport::message& m = msgs[i];
        if (m.from == m_server_peer)
        {
            // Описание игры и отказ сервер шлёт сырыми, минуя склейку
            // (клиента в его списке ещё нет); всё остальное - через
            // multipacket, как и раньше.
            const u32* w = static_cast<const u32*>(m.data);
            if (m.size >= 2 * sizeof(u32) && w[0] == NET_SYS_SIGN1 && w[1] == NET_SYS_SIGN2)
                _Recieve(m.data, m.size, 0);
            else
                RecievePacket(m.data, m.size);
        }
        m_net->release(m);
    }
}

void IPureClient::OnMessage(void* data, u32 size)
{
    // One of the messages - decompress it
    net_Queue.Lock();
    NET_Packet* P = net_Queue.Create();

    P->construct(data, size);
    P->timeReceive = timeServer_Async(); // TimerAsync(device_timer);

    u16 m_type;
    P->r_begin(m_type);
    net_Queue.Unlock();
}

void IPureClient::timeServer_Correct(u32 sv_time, u32 cl_time)
{
    u32 ping = net_Statistic.getPing();
    u32 delta = sv_time + ping / 2 - cl_time;
    net_DeltaArray.push(delta);
    Sync_Average();
}

void IPureClient::SendTo_LL(void* data, u32 size, u32 dwFlags, u32 dwTimeout)
{
    if (net_Disconnected)
        return;

    if (psNET_Flags.test(NETFLAG_LOG_CL_PACKETS))
    {
        if (!pClNetLog)
            pClNetLog = xr_new<INetLog>("logs\\net_cl_log.log", timeServer());
        if (pClNetLog)
            pClNetLog->LogData(timeServer(), data, size);
    }

    net_Statistic.dwBytesSended += size;
    ++m_messages_sent;

    VERIFY(size);
    VERIFY(data);
    if (!m_net || m_server_peer == transport::invalid_peer)
        return;

    const transport::channel via =
        (dwFlags & DPNSEND_GUARANTEED) ? transport::channel::reliable : transport::channel::unreliable;
    if (!m_net->send(m_server_peer, via, data, size))
        Msg("! ERROR: Failed to send net-packet");
}

void IPureClient::Send(NET_Packet& packet, u32 dwFlags, u32 dwTimeout)
{
    SendPacket(packet.B.data, packet.B.count, dwFlags, dwTimeout);
}

void IPureClient::Flush_Send_Buffer() { FlushSendBuffer(0); }

bool IPureClient::net_HasBandwidth()
{
    u32 dwTime = TimeGlobal(device_timer);
    u32 dwInterval = 0;
    if (net_Disconnected)
        return false;

    if (psNET_ClientUpdate != 0)
        dwInterval = 1000 / psNET_ClientUpdate;
    if (psNET_Flags.test(NETFLAG_MINIMIZEUPDATES))
        dwInterval = 1000; // approx 3 times per second

    if (psNET_direct_connect)
    {
        if (0 != psNET_ClientUpdate && (dwTime - net_Time_LastUpdate) > dwInterval)
        {
            net_Time_LastUpdate = dwTime;
            return true;
        }
        return false;
    }
    if (0 != psNET_ClientUpdate && (dwTime - net_Time_LastUpdate) > dwInterval)
    {
        transport::stats st;
        if (!m_net || !m_net->get_stats(m_server_peer, st))
            return false;

        // Порог тот же по смыслу, что у DirectPlay: psNET_ClientPending
        // пакетов размером с MTU в очереди - и обновление пропускается.
        const int pending = st.pending_reliable + st.pending_unreliable;
        if (pending > _max(psNET_ClientPending * 1400, 64 * 1024))
        {
            net_Statistic.dwTimesBlocked++;
            return false;
        }

        UpdateStatistic();

        net_Time_LastUpdate = dwTime;
        return true;
    }
    return false;
}

void IPureClient::UpdateStatistic()
{
    transport::stats st;
    if (!m_net || !m_net->get_stats(m_server_peer, st))
        return;

    net_Statistic.Update(st, m_messages_received, m_messages_sent);
}

void IPureClient::Sync_Thread()
{
    MSYS_PING clPing;

    net_DeltaArray.clear();
    for (; m_net && !net_Disconnected;)
    {
        if (net_Syncronised)
            break; // Sleep(2000);

        // Дождаться, пока очередь отправки пуста: пинг меряется на свободном
        // канале, иначе в него войдёт время ожидания своих же пакетов.
        for (;;)
        {
            transport::stats st;
            if (!m_net || net_Disconnected || !m_net->get_stats(m_server_peer, st))
                break;
            if (st.pending_reliable + st.pending_unreliable == 0)
                break;
            Sleep(1);
        }
        if (!m_net || net_Disconnected)
            break;

        clPing.sign1 = NET_SYS_SIGN1;
        clPing.sign2 = NET_SYS_SIGN2;
        clPing.dwTime_ClientSend = TimerAsync(device_timer);

        if (!m_net->send(m_server_peer, transport::channel::unreliable, &clPing, sizeof(clPing)))
        {
            Msg("* CLIENT: SyncThread: EXIT. (failed to send - disconnected?)");
            break;
        }

        if (!net_Syncronised)
        {
            u32 old_size = net_DeltaArray.size();
            u32 timeBegin = TimerAsync(device_timer);
            while ((net_DeltaArray.size() == old_size) && (TimerAsync(device_timer) - timeBegin < 5000))
                Sleep(1);

            if (net_DeltaArray.size() >= syncSamples)
            {
                net_Syncronised = true;
                net_TimeDelta = net_TimeDelta_Calculated;
            }
        }
    }
}

void IPureClient::Sync_Average()
{
    //***** Analyze results
    s64 summary_delta = 0;
    s32 size = net_DeltaArray.size();
    u32* I = net_DeltaArray.begin();
    u32* E = I + size;
    for (; I != E; I++)
        summary_delta += *((int*)I);

    s64 frac = s64(summary_delta) % s64(size);
    if (frac < 0)
        frac = -frac;
    summary_delta /= s64(size);
    if (frac > s64(size / 2))
        summary_delta += (summary_delta < 0) ? -1 : 1;
    net_TimeDelta_Calculated = s32(summary_delta);
    net_TimeDelta = (net_TimeDelta * 5 + net_TimeDelta_Calculated) / 6;
    //	Msg("* CLIENT: d(%d), dc(%d), s(%d)",net_TimeDelta,net_TimeDelta_Calculated,size);
}

void IPureClient::net_Syncronize()
{
    net_Syncronised = false;
    net_DeltaArray.clear();

    Threading::SpawnThread(Threading::ThreadRole::net, "network-time-sync", [this]
    {
        Sync_Thread();
    });
}

void IPureClient::ClearStatistic()
{
    net_Statistic.Clear();
}

bool IPureClient::GetServerAddress(ip_address& pAddress, u32* pPort)
{
    *pPort = 0;
    if (!m_net || !m_server_address[0])
        return false;

    pAddress.set(m_server_address);
    *pPort = m_server_port;
    return true;
}
