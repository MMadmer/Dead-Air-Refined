#include "stdafx.h"
#pragma hdrstop

#include "Environment.h"
#include "Render.h"
#include "xr_efflensflare.h"
#include "Rain.h"
#include "thunderbolt.h"

#include "IGame_Level.h"

//-----------------------------------------------------------------------------
// Environment render
//-----------------------------------------------------------------------------

void CEnvironment::RenderSky()
{
    if (!g_pWorld)
        return;

    m_pRender->RenderSky(*this);
}

void CEnvironment::RenderClouds()
{
    if (!g_pWorld)
        return;
    // draw clouds
    if (fis_zero(env::frame().weather.clouds_color.w, EPS_L))
        return;

    m_pRender->RenderClouds(*this);
}

void CEnvironment::RenderFlares()
{
    if (!g_pWorld)
        return;
    // 1
    eff_LensFlare->Render(false, true, true);
}

void CEnvironment::RenderLast()
{
    if (!g_pWorld)
        return;
    // 2
    eff_Rain->Render();
    eff_Thunderbolt->Render();
}

void CEnvironment::OnDeviceCreate()
{
    m_pRender->OnDeviceCreate();
    environment_detail::restore_resources(*this);
    OnFrame();
}

void CEnvironment::OnDeviceDestroy()
{
    environment_detail::release_resources(*this);
    CurrentEnv.on_device_destroy();
    m_pRender->OnDeviceDestroy();
}
