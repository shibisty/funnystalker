#include "StdAfx.h"
#include "level/Level.h"
#include "xrServer.h"
#include "xrServerMapSync.h"
#include "Core/xrCore/net/NET_Messages.h"

void xrServer::OnProcessClientMapData(NET_Packet& P, ClientID const& clientID)
{
#ifdef DEBUG
    Msg("--- Sending map data to client 0x%08x", clientID);
#endif // #ifdef DEBUG
    NET_Packet responseP;
    string128 client_map_name;
    string128 client_map_version;
    u32 client_geom_crc32;

    P.r_stringZ_s(client_map_name);
    P.r_stringZ_s(client_map_version);
    P.r_u32(client_geom_crc32);

    // Раньше сервер сверял карту клиента с описанием, которое его собственный
    // клиент получил при подключении. У хоста одиночной игры соединение
    // прямое, описания у него нет - пустые строки, и любой второй клиент
    // уходил в "Incorect map or version, reconnecting..." по кругу. Источник
    // правды - тот же, что при рукопожатии: net_DescribeGame().
    GameDescriptionData descr;
    ZeroMemory(&descr, sizeof(descr));
    net_DescribeGame(descr);
    LPCSTR server_map_name = descr.map_name;
    LPCSTR server_map_version = descr.map_version;

    // Хост одиночной игры level.geom не хэшировал - досчитываем здесь, иначе
    // сравнение с нулём даёт InvalidChecksum и клиент молча роняет соединение.
    Level().EnsureLevelCrc32();

    responseP.w_begin(M_SV_MAP_NAME);

    if ((xr_strcmp(server_map_name, client_map_name)) || (xr_strcmp(server_map_version, client_map_version)))
    {
        responseP.w_u8(static_cast<u8>(YouHaveOtherMap));
#ifdef DEBUG
        Msg("--- Client [0x%08x] has incorrect map [%s] or version [%s]", client_map_name, client_map_version);
#endif // #ifdef DEBUG
        // here we can make hard disconnect of this client...
    }
    else if (!Level().IsChecksumsEqual(client_geom_crc32))
    {
        responseP.w_u8(static_cast<u8>(InvalidChecksum));
    }
    else
    {
        responseP.w_u8(static_cast<u8>(SuccessSync));
    }

    SendTo(clientID, responseP, net_flags(TRUE, TRUE));
}
