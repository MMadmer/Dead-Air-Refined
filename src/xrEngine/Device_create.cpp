#include "stdafx.h"
#include "Include/xrRender/DrawUtils.h"
#include "Render.h"
#include "Start/StartupProfile.h"
#include "xrAssets/Lane.h"
#include "xrCDB/xrXRC.h"
#include "xrCore/Threading/TaskManager.hpp"

void CRenderDevice::SetupStates()
{
    // General Render States
    mView.identity();
    mProject.identity();
    mFullTransform.identity();
    vCameraPosition.set(0, 0, 0);
    vCameraDirection.set(0, 0, 1);
    vCameraTop.set(0, 1, 0);
    vCameraRight.set(1, 0, 0);
    GEnv.Render->SetupStates();
}

void CRenderDevice::Create()
{
    if (b_is_Ready)
        return; // prevent double call

    Statistic = xr_new<CStats>();
    Log("Starting RENDER device...");
    fFOV = 90.f;
    fASPECT = 1.f;

    // Reading more files at once than that is no faster; what is derived from them takes the cores.
    const u32 half = std::max(1u, u32(TaskScheduler->GetWorkersCount() / 2));
    Assets::lane().start(std::clamp(half, 2u, 6u), half);

    UpdateWindowProps();
    StartupProfileCheckpoint("the window's mode");
    GEnv.Render->Create(m_sdlWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);
    StartupProfileCheckpoint("the renderer's device and swap chain");

    Memory.mem_compact();
    b_is_Ready = true;

    SetupStates();
    string_path fname;
    FS.update_path(fname, "$game_data$", "shaders.xr");
    GEnv.Render->OnDeviceCreate(fname);
    picture_settings.Remember();
    StartupProfileCheckpoint("the renderer's resources");
    m_imgui_render = GEnv.RenderFactory->CreateImGuiRender();
    // ImGui windows dragged out of the game window would need swap chains of their own, which the renderer's device
    // does not back: they stay inside the main window.
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;
    m_imgui_render->OnDeviceCreate(GetImGuiContext());
    Statistic->OnDeviceCreate();
    dwFrame = 0;
    StartupProfileCheckpoint("ImGui's renderer and the statistics");
}
