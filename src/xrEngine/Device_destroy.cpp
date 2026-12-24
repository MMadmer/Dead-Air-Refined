#include "stdafx.h"

#include "Render.h"
#include "xr_input.h"
#include "IGame_Persistent.h"
#include "xrAssets/Lane.h"
#include "xrCore/ReadAhead.h"

void CRenderDevice::Destroy()
{
    if (!b_is_Ready)
        return;

    Log("Destroying Render...");
    b_is_Ready = false;
    // What is still being loaded belongs to the renderer, and so does what was to be read for it.
    Assets::lane().stop();
    {
        const ReadAhead::Pause last;
    }
    Statistic->OnDeviceDestroy();
    m_imgui_render->OnDeviceDestroy();
    GEnv.RenderFactory->DestroyImGuiRender(m_imgui_render);
    m_imgui_render = nullptr;
    GEnv.Render->OnDeviceDestroy(false);
    Memory.mem_compact();
    GEnv.Render->Destroy();
    overlays.Clear();
    seqAppActivate.Clear();
    seqAppDeactivate.Clear();
    seqDeviceReset.Clear();
    xr_delete(Statistic);
}

void CRenderDevice::Reset(pcstr what_for, bool precache /*= true*/)
{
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
    if (precache &&
        !load_screen_renderer.IsActive() &&
        g_pGamePersistent &&
        g_pGamePersistent->IsLoaded() &&
        GEnv.Render->GetDeviceState() == DeviceState::Normal)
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
    picture_settings.Remember();

    if (precache)
        PreCache(20, false);

    Msg("*** RESET [%u ms], the renderer's %u ms: %s", u32(timer.GetElapsed_ms()), renderer_ms, what_for);

    // TODO: Remove this! It may hide crash
    Memory.mem_compact();

    seqDeviceReset.Process();
    if (dwWidth_before != dwWidth || dwHeight_before != dwHeight)
        seqUIReset.Process();

    pInput->GrabInput(true);
}
