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

// The frame after it shows the game again, so it raises no loading screen and precaches nothing.
void CRenderDevice::Reset(pcstr what_for)
{
    const auto dwWidth_before = dwWidth;
    const auto dwHeight_before = dwHeight;
    pInput->GrabInput(false);

    // A timer of its own: the global one stands still while the game is paused (a reset from the main menu).
    CTimer timer;
    timer.Start();

    m_imgui_render->OnDeviceResetBegin();

    UpdateWindowProps();
    GEnv.Render->Reset(m_sdlWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);
    const u32 renderer_ms = u32(timer.GetElapsed_ms());

    m_imgui_render->OnDeviceResetEnd();

    UpdateWindowProps(); // hack

    SetupStates();
    picture_settings.Remember(GEnv.Render->SettingsMadeFrom());

    Msg("*** RESET [%u ms], the renderer's %u ms: %s", u32(timer.GetElapsed_ms()), renderer_ms, what_for);

    seqDeviceReset.Process();
    if (dwWidth_before != dwWidth || dwHeight_before != dwHeight)
        seqUIReset.Process();

    pInput->GrabInput(true);
}
