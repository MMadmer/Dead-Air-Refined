#include "stdafx.h"

#include "Render.h"
#include "xr_input.h"
#include "IGame_Persistent.h"

void CRenderDevice::Destroy()
{
    if (!b_is_Ready)
        return;

    ZoneScoped;
    Log("Destroying Render...");
    b_is_Ready = false;
    Statistic->OnDeviceDestroy();
    GEnv.Render->OnDeviceDestroy(false);
    Memory.mem_compact();
    GEnv.Render->Destroy();
    seqRender.Clear();
    seqAppActivate.Clear();
    seqAppDeactivate.Clear();
    seqAppEnd.Clear();
    seqFrame.Clear();
    seqFrameMT.Clear();
    seqDeviceReset.Clear();
    seqParallel.clear();
    seqParallelProcessing.clear();
    xr_delete(Statistic);

    SDL_DestroyWindow(m_sdlWnd);
}

void CRenderDevice::Reset(bool precache /*= true*/)
{
    ZoneScoped;

    const auto dwWidth_before = dwWidth;
    const auto dwHeight_before = dwHeight;
    pInput->GrabInput(false);

    // A timer of its own: the global one stands still while the game is paused (a reset from the main menu).
    CTimer timer;
    timer.Start();

    // The loading screen comes up first and the renderer is reset under it (the options applied as the menu closes):
    // a frame of the game's hands it to its own presenter, which draws it meanwhile. Not inside a loading, which shows
    // it already, not before the first one, which has no screen to show yet, not where the precache shows none, and
    // not for a device that cannot draw now (a frame of it would reset it once more, inside this reset).
    if (precache && !GEnv.isDedicatedServer && !GEnv.Render->GetForceGPU_REF() && !load_screen_renderer.IsActive() &&
        g_pGamePersistent && g_pGamePersistent->IsLoaded() && GEnv.Render->GetDeviceState() == DeviceState::Normal)
    {
        load_screen_renderer.Start(false);
        g_pGamePersistent->LoadStage();
    }

    m_imgui_render->OnDeviceResetBegin();

    UpdateWindowProps();
    GEnv.Render->Reset(m_sdlWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);
    const u32 renderer_ms = u32(timer.GetElapsed_ms());

    m_imgui_render->OnDeviceResetEnd();

    UpdateWindowProps(); // hack

    SetupStates();

    if (precache)
        PreCache(20, false);

    Msg("*** RESET [%u ms], the renderer's %u ms", u32(timer.GetElapsed_ms()), renderer_ms);

    // TODO: Remove this! It may hide crash
    Memory.mem_compact();

    seqDeviceReset.Process();
    if (dwWidth_before != dwWidth || dwHeight_before != dwHeight)
        seqUIReset.Process();

    if (!GEnv.isDedicatedServer)
        pInput->GrabInput(true);
}
