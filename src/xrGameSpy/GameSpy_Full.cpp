#include "stdafx.h"
#include "GameSpy_Full.h"
#include "GameSpy_Available.h"
#include "GameSpy_HTTP.h"
#include "GameSpy_BrowsersWrapper.h"
#include "GameSpy_GP.h"
#include "GameSpy_ATLAS.h"
#include "Common/object_broker.h"

CGameSpy_Full::CGameSpy_Full()
{
    m_pGSA = NULL;
    m_pGS_HTTP = NULL;
    m_pGS_SB = NULL;
    m_pGS_GP = NULL;
    //---------------------------------------
    m_pGSA = xr_new<CGameSpy_Available>();
    //-----------------------------------------------------
    shared_str resultstr;
    m_bServicesAlreadyChecked = m_pGSA->CheckAvailableServices(resultstr);
    //-----------------------------------------------------
    gsCoreInitialize();
    m_pGS_HTTP = xr_new<CGameSpy_HTTP>();
    m_pGS_SB = xr_new<CGameSpy_BrowsersWrapper>();

    m_pGS_GP = xr_new<CGameSpy_GP>();
    m_pGS_ATLAS = xr_new<CGameSpy_ATLAS>();
}

CGameSpy_Full::~CGameSpy_Full()
{
    delete_data(m_pGSA);
    delete_data(m_pGS_HTTP);
    delete_data(m_pGS_SB);
    delete_data(m_pGS_GP);
    delete_data(m_pGS_ATLAS);
    gsCoreShutdown();

    // gsCoreShutdown() only *requests* the shutdown: the static core stays in
    // "shutting down" until gsCoreThink() sees every task dead and clears the
    // flag. Nobody thinks after the main menu is gone, so the next
    // gsCoreInitialize() (main menu re-created without unloading the DLL -
    // renderer switch) would spin in its "someone else is shutting down"
    // loop forever. Drive the shutdown to completion here; bounded, because
    // a task that refuses to die must not hang app exit either.
    for (u32 i = 0; i < 200 && gsCoreIsShutdown() == GSCore_SHUTDOWN_PENDING; ++i)
    {
        gsCoreThink(0);
        if (gsCoreIsShutdown() == GSCore_SHUTDOWN_PENDING)
            msleep(5);
    }
    if (gsCoreIsShutdown() == GSCore_SHUTDOWN_PENDING)
        Msg("! GameSpy core did not finish shutting down; a re-initialize in this process would hang");
}

GSUpdateStatus CGameSpy_Full::Update()
{
    if (!m_bServicesAlreadyChecked)
    {
        m_bServicesAlreadyChecked = true;
        return GSUpdateStatus::OutOfService;
    }
    m_pGS_HTTP->Think();
    GSUpdateStatus status = m_pGS_SB->Update();
    m_pGS_GP->Think();
    CoreThink(15);
    m_pGS_ATLAS->Think();
    return status;
}

void CGameSpy_Full::CoreThink(u32 millisecondsTimeout) { gsCoreThink(millisecondsTimeout); }
