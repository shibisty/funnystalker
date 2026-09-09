#include "stdafx.h"
#pragma hdrstop

#include "Environment.h"
#ifndef _EDITOR
#include "Render.h"
#endif
#include "xr_efflensflare.h"
#include "Rain.h"
#include "thunderbolt.h"

#ifndef _EDITOR
#include "IGame_Level.h"
#endif

//-----------------------------------------------------------------------------
// Environment render
//-----------------------------------------------------------------------------

void CEnvironment::RenderSky()
{
#ifndef _EDITOR
    if (0 == g_pGameLevel)
        return;
#endif

    m_pRender->RenderSky(*this);
}

void CEnvironment::RenderClouds()
{
#ifndef _EDITOR
    if (0 == g_pGameLevel)
        return;
#endif
    // draw clouds
    if (fis_zero(CurrentEnv.clouds_color.w, EPS_L))
        return;

    m_pRender->RenderClouds(*this);
}

void CEnvironment::RenderFlares()
{
#ifndef _EDITOR
    if (0 == g_pGameLevel)
        return;
#endif
    // 1
    eff_LensFlare->Render(false, true, true);
}

void CEnvironment::RenderLensFlare(bool bSun, bool bFlares, bool bGradient)
{
    if (eff_LensFlare)
        eff_LensFlare->Render(bSun, bFlares, bGradient);
}

void CEnvironment::RenderLast()
{
#ifndef _EDITOR
    if (0 == g_pGameLevel)
        return;
#endif
    // 2
    eff_Rain->Render();
    eff_Thunderbolt->Render();
}

void CEnvironment::OnDeviceCreate()
{
    m_pRender->OnDeviceCreate();

    // weathers
    for (auto& cycle : WeatherCycles)
    {
        for (auto& envDescriptor : cycle.second)
            envDescriptor->on_device_create();
    }

    // effects
    for (auto& cycle : WeatherFXs)
    {
        for (auto& envDescriptor : cycle.second)
            envDescriptor->on_device_create();
    }

    // Пара была несимметричной: OnDeviceDestroy снимает CurrentEnv, а создать
    // его обратно было некому. Пока OnDeviceCreate звали только из конструктора
    // CEnvironment (больше ниоткуда), это не мешало - смешанного описания там
    // ещё нет. Смене рендера на лету мешает: CurrentEnv - это то, что реально
    // рисуется, и без его текстур небо остаётся чёрным.
    CurrentEnv.on_device_create();

    Invalidate();
    OnFrame();
}

void CEnvironment::OnDeviceDestroy()
{
    m_pRender->OnDeviceDestroy();

    // weathers
    for (auto& cycle : WeatherCycles)
    {
        for (auto& envDescriptor : cycle.second)
            envDescriptor->on_device_destroy();
    }

    // effects
    for (auto& cycle : WeatherFXs)
    {
        for (auto& envDescriptor : cycle.second)
            envDescriptor->on_device_destroy();
    }

    CurrentEnv.on_device_destroy();
}
