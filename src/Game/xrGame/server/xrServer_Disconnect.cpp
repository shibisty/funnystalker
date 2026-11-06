#include "StdAfx.h"
#include "xrServer.h"
#include "server/filetransfer/file_transfer.h"

void xrServer::Disconnect()
{
    xr_delete(m_file_transfers);

    IPureServer::Disconnect();
    SLS_Clear();
    xr_delete(game);
}
