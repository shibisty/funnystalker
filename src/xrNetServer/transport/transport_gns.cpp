////////////////////////////////////////////////////////////////////////////
//	Module 		: transport_gns.cpp
//	Created 	: 08.09.2026
//	Description : Реализация транспорта поверх GameNetworkingSockets
////////////////////////////////////////////////////////////////////////////

#include "transport.h"

#include <steam/steamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>

#include <cstring>
#include <vector>
#include <mutex>

namespace transport
{
namespace
{
bool g_initialized = false;

// GNS отдаёт смену состояния соединения глобальным колбэком, без указателя на
// получателя. Ставим свой хост в user data соединения и достаём его оттуда -
// иначе пришлось бы держать единственный хост в статике, а это ровно то
// ограничение, которое потом мешает поднять сервер и клиент в одном процессе
// (а тестовый стенд шага 7 именно этого и хочет).
class gns_host;
gns_host* host_from(HSteamNetConnection conn);
// Список живых хостов: колбэк входящего соединения приходит без владельца и
// ищет его по слушающему сокету. Объявление здесь обязательно - friend внутри
// класса имя в пространство имён не вводит, и MSVC на for(... : hosts())
// спотыкался именно об это.
std::vector<gns_host*>& hosts();

int send_flags(channel via)
{
    // Поток кадров позы: без Nagle. Склеивать кадры бессмысленно, они
    // устаревают быстрее, чем накопится пакет, а повтор доставил бы устаревшую
    // позу - потерю лечит следующий кадр и экстраполяция. NoDelay здесь не
    // нужен: с ним GNS выбрасывает сообщение, если канал в этот миг занят, и
    // при 30 Гц с двумя десятками существ кадры терялись пачками.
    if (via == channel::unreliable)
        return k_nSteamNetworkingSend_UnreliableNoNagle;

    return k_nSteamNetworkingSend_Reliable;
}

// Параметры соединения. GNS по умолчанию шлёт не быстрее 256 КБ/с - это не
// оценка канала, а жёсткий предел (так и написано в steamnetworkingtypes.h).
// Тридцать кадров позы в секунду на пару десятков существ упираются в него,
// очередь отправки растёт, HasBandwidth у сервера и клиента видит её и
// перестаёт слать своё, а часы и актёры приходят пачками раз в полсекунды.
// Для локальной сети и loopback предел поднят; на настоящем канале его надо
// будет оценивать, а не задавать.
constexpr int k_send_rate_bytes_per_sec = 16 * 1024 * 1024;
constexpr int k_send_buffer_bytes = 4 * 1024 * 1024;


class gns_host final : public host
{
public:
    gns_host()
    {
        m_sockets = SteamNetworkingSockets();
        if (m_sockets)
            m_poll_group = m_sockets->CreatePollGroup();
    }

    ~gns_host() override
    {
        if (!m_sockets)
            return;

        for (const auto conn : m_connections)
            m_sockets->CloseConnection(conn, 0, "host destroyed", false);
        m_connections.clear();

        if (m_poll_group != k_HSteamNetPollGroup_Invalid)
            m_sockets->DestroyPollGroup(m_poll_group);

        if (m_listen != k_HSteamListenSocket_Invalid)
            m_sockets->CloseListenSocket(m_listen);
    }

    static int fill_connection_options(SteamNetworkingConfigValue_t* opt)
    {
        opt[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
            reinterpret_cast<void*>(on_status_changed));
        opt[1].SetInt32(k_ESteamNetworkingConfig_SendRateMin, k_send_rate_bytes_per_sec);
        opt[2].SetInt32(k_ESteamNetworkingConfig_SendRateMax, k_send_rate_bytes_per_sec);
        opt[3].SetInt32(k_ESteamNetworkingConfig_SendBufferSize, k_send_buffer_bytes);
        return 4;
    }

    bool listen(std::uint16_t port) override
    {
        if (!m_sockets)
            return false;

        SteamNetworkingIPAddr addr;
        addr.Clear();
        addr.m_port = port;

        SteamNetworkingConfigValue_t opt[4];
        const int count = fill_connection_options(opt);

        m_listen = m_sockets->CreateListenSocketIP(addr, count, opt);
        return m_listen != k_HSteamListenSocket_Invalid;
    }

    peer_id connect(const char* address, std::uint16_t port) override
    {
        if (!m_sockets)
            return invalid_peer;

        SteamNetworkingIPAddr addr;
        addr.Clear();
        if (!addr.ParseString(address))
            return invalid_peer;
        addr.m_port = port;

        SteamNetworkingConfigValue_t opt[4];
        const int count = fill_connection_options(opt);

        const HSteamNetConnection conn = m_sockets->ConnectByIPAddress(addr, count, opt);
        if (conn == k_HSteamNetConnection_Invalid)
            return invalid_peer;

        adopt(conn);
        return peer_id(conn);
    }

    void disconnect(peer_id peer, const char* reason) override
    {
        if (!m_sockets || peer == invalid_peer)
            return;

        m_sockets->CloseConnection(HSteamNetConnection(peer), 0, reason, true);
        forget(HSteamNetConnection(peer));
    }

    bool send(peer_id peer, channel via, const void* data, std::uint32_t size) override
    {
        if (!m_sockets || peer == invalid_peer || !data || !size)
            return false;

        const EResult r = m_sockets->SendMessageToConnection(
            HSteamNetConnection(peer), data, size, send_flags(via), nullptr);

        // k_EResultIgnored - ненадёжное сообщение выброшено, потому что канал
        // занят. Это не ошибка отправителя и не повод для повтора: следующий
        // кадр всё равно свежее.
        return r == k_EResultOK || r == k_EResultIgnored;
    }

    std::uint32_t receive(message* out, std::uint32_t max_messages) override
    {
        if (!m_sockets || !out || !max_messages)
            return 0;

        if (m_poll_group == k_HSteamNetPollGroup_Invalid)
            return 0;

        std::vector<SteamNetworkingMessage_t*> raw(max_messages, nullptr);
        const int count = m_sockets->ReceiveMessagesOnPollGroup(m_poll_group, raw.data(), int(max_messages));
        if (count <= 0)
            return 0;

        for (int i = 0; i < count; ++i)
        {
            SteamNetworkingMessage_t* const m = raw[size_t(i)];
            out[i].from = peer_id(m->m_conn);
            out[i].data = m->m_pData;
            out[i].size = std::uint32_t(m->m_cbSize);
            out[i].via = (m->m_nFlags & k_nSteamNetworkingSend_Reliable) ? channel::reliable : channel::unreliable;
            out[i].receive_time_us = std::uint64_t(m->m_usecTimeReceived);
            out[i].internal = m;
        }

        return std::uint32_t(count);
    }

    void release(message& msg) override
    {
        if (!msg.internal)
            return;

        static_cast<SteamNetworkingMessage_t*>(msg.internal)->Release();
        msg.internal = nullptr;
        msg.data = nullptr;
        msg.size = 0;
    }

    void poll() override
    {
        if (!m_sockets)
            return;

        m_sockets->RunCallbacks();
    }

    bool get_stats(peer_id peer, stats& out) const override
    {
        if (!m_sockets || peer == invalid_peer)
            return false;

        SteamNetConnectionRealTimeStatus_t s{};
        if (m_sockets->GetConnectionRealTimeStatus(HSteamNetConnection(peer), &s, 0, nullptr) != k_EResultOK)
            return false;

        out.ping_ms = s.m_nPing;
        out.quality_local = s.m_flConnectionQualityLocal;
        out.quality_remote = s.m_flConnectionQualityRemote;
        out.out_packets_per_sec = s.m_flOutPacketsPerSec;
        out.out_bytes_per_sec = s.m_flOutBytesPerSec;
        out.in_packets_per_sec = s.m_flInPacketsPerSec;
        out.in_bytes_per_sec = s.m_flInBytesPerSec;
        out.pending_unreliable = s.m_cbPendingUnreliable;
        out.pending_reliable = s.m_cbPendingReliable;
        return true;
    }

    bool get_address(peer_id peer, char* out, std::uint32_t out_size, std::uint16_t* port) const override
    {
        if (!m_sockets || peer == invalid_peer || !out || !out_size)
            return false;

        SteamNetConnectionInfo_t info{};
        if (!m_sockets->GetConnectionInfo(HSteamNetConnection(peer), &info))
            return false;

        info.m_addrRemote.ToString(out, out_size, false);
        if (port)
            *port = info.m_addrRemote.m_port;
        return true;
    }

    void set_peer_callback(peer_callback callback, void* context) override
    {
        m_callback = callback;
        m_context = context;
    }

    void handle_status(const SteamNetConnectionStatusChangedCallback_t* info)
    {
        switch (info->m_info.m_eState)
        {
        case k_ESteamNetworkingConnectionState_Connecting:
            // Входящее соединение. Принимаем и кладём в ту же группу опроса,
            // чтобы receive() был один на всех.
            if (info->m_eOldState == k_ESteamNetworkingConnectionState_None && m_listen != k_HSteamListenSocket_Invalid)
            {
                if (m_sockets->AcceptConnection(info->m_hConn) != k_EResultOK)
                {
                    m_sockets->CloseConnection(info->m_hConn, 0, "accept failed", false);
                    break;
                }
                adopt(info->m_hConn);
            }
            break;

        case k_ESteamNetworkingConnectionState_Connected:
            notify(peer_id(info->m_hConn), peer_event::connected, "");
            break;

        case k_ESteamNetworkingConnectionState_ClosedByPeer:
        case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
            notify(peer_id(info->m_hConn), peer_event::disconnected, info->m_info.m_szEndDebug);
            m_sockets->CloseConnection(info->m_hConn, 0, nullptr, false);
            forget(info->m_hConn);
            break;

        default: break;
        }
    }

private:
    void adopt(HSteamNetConnection conn)
    {
        m_sockets->SetConnectionPollGroup(conn, m_poll_group);
        m_sockets->SetConnectionUserData(conn, reinterpret_cast<std::int64_t>(this));
        m_connections.push_back(conn);
    }

    void forget(HSteamNetConnection conn)
    {
        for (auto it = m_connections.begin(); it != m_connections.end(); ++it)
        {
            if (*it != conn)
                continue;

            m_connections.erase(it);
            return;
        }
    }

    void notify(peer_id peer, peer_event event, const char* reason)
    {
        if (m_callback)
            m_callback(peer, event, reason ? reason : "", m_context);
    }

    static void on_status_changed(SteamNetConnectionStatusChangedCallback_t* info)
    {
        gns_host* const self = host_from(info->m_hConn);
        if (self)
        {
            self->handle_status(info);
            return;
        }

        // Соединение ещё без владельца: это входящее на слушающем сокете, и
        // владельца ему назначит тот хост, который его слушает. Ищем по сокету.
        for (gns_host* const h : hosts())
        {
            if (h->m_listen == info->m_info.m_hListenSocket)
            {
                h->handle_status(info);
                return;
            }
        }
    }

    friend gns_host* host_from(HSteamNetConnection conn);
    friend std::vector<gns_host*>& hosts();

    ISteamNetworkingSockets* m_sockets{ nullptr };
    HSteamListenSocket m_listen{ k_HSteamListenSocket_Invalid };
    HSteamNetPollGroup m_poll_group{ k_HSteamNetPollGroup_Invalid };
    std::vector<HSteamNetConnection> m_connections;

    peer_callback m_callback{ nullptr };
    void* m_context{ nullptr };
};

std::vector<gns_host*>& hosts()
{
    static std::vector<gns_host*> s_hosts;
    return s_hosts;
}

gns_host* host_from(HSteamNetConnection conn)
{
    ISteamNetworkingSockets* const sockets = SteamNetworkingSockets();
    if (!sockets)
        return nullptr;

    const std::int64_t data = sockets->GetConnectionUserData(conn);
    if (data == -1 || data == 0)
        return nullptr;

    return reinterpret_cast<gns_host*>(data);
}

} // namespace

bool initialize(char* error, std::size_t error_size)
{
    if (g_initialized)
        return true;

    SteamNetworkingErrMsg msg{};
    if (!GameNetworkingSockets_Init(nullptr, msg))
    {
        if (error && error_size)
        {
            std::strncpy(error, msg, error_size - 1);
            error[error_size - 1] = '\0';
        }
        return false;
    }

    g_initialized = true;
    return true;
}

void shutdown()
{
    if (!g_initialized)
        return;

    GameNetworkingSockets_Kill();
    g_initialized = false;
}

host* create_host()
{
    if (!g_initialized)
        return nullptr;

    gns_host* const h = new gns_host();
    hosts().push_back(h);
    return h;
}

void destroy_host(host* h)
{
    if (!h)
        return;

    auto& list = hosts();
    for (auto it = list.begin(); it != list.end(); ++it)
    {
        if (*it != static_cast<gns_host*>(h))
            continue;

        list.erase(it);
        break;
    }

    delete static_cast<gns_host*>(h);
}

} // namespace transport
