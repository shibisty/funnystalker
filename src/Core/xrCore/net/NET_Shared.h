#pragma once

#include "Core/xrCore/xr_types.h"
#include "Core/xrCore/_flags.h"
#include "Core/xrCore/client_id.h"
#include "Core/xrCore/FTimer.h"

// XXX: review and delete
//#include "Core/xrCore/net_utils.h"
//#include <dplay/dplay8.h>
//#include "NET_Messages.h"

#include "NET_Compressor.h"

XRCORE_API extern ClientID BroadcastCID;

XRCORE_API extern Flags32 psNET_Flags;
XRCORE_API extern int psNET_ClientUpdate;
XRCORE_API extern int get_psNET_ClientUpdate();
XRCORE_API extern int psNET_ClientPending;
XRCORE_API extern char psNET_Name[];
XRCORE_API extern int psNET_ServerUpdate;
XRCORE_API extern int get_psNET_ServerUpdate();
XRCORE_API extern int psNET_ServerPending;

XRCORE_API extern bool psNET_direct_connect;

enum
{
    NETFLAG_MINIMIZEUPDATES = 1 << 0,
    NETFLAG_DBG_DUMPSIZE = 1 << 1,
    NETFLAG_LOG_SV_PACKETS = 1 << 2,
    NETFLAG_LOG_CL_PACKETS = 1 << 3,
};

IC u32 TimeGlobal(CTimer* timer) { return timer->GetElapsed_ms(); }
IC u32 TimerAsync(CTimer* timer) { return TimeGlobal(timer); }

namespace transport
{
struct stats;
}

class XRCORE_API IClientStatistic
{
    struct ClientStatisticImpl* m_pimpl;

public:
    IClientStatistic();
    IClientStatistic(CTimer* timer);
    IClientStatistic(const IClientStatistic& rhs); // Required due to probable bug in CLevel::ProcessCompressedUpdate
    ~IClientStatistic();

    // Снимок статистики соединения от транспорта (GNS): пинг, полоса,
    // качество. Сообщения в секунду считаются здесь по своим счётчикам.
    void Update(const transport::stats& st, u32 messages_received, u32 messages_sent);

    u32 getPing() const;
    u32 getBPS() const;
    u32 getPeakBPS() const;
    u32 getDroppedCount() const;
    u32 getRetriedCount() const;
    u32 getMPS_Receive() const;
    u32 getMPS_Send() const;
    u32 getReceivedPerSec() const;
    u32 getSendedPerSec() const;
    void Clear();
    //-----------------------------------------------------------------------
    u32 dwTimesBlocked;

    u32 dwBytesSended;
    u32 dwBytesSendedPerSec;

    u32 dwBytesReceived;
    u32 dwBytesReceivedPerSec;
};
