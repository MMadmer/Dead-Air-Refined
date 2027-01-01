// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The end of the frame and its marks (IRender::FrameMarker): the picture goes out, and those who follow the frame's times -
// the pacing, the low latency mode, the vendor's SDK - are told of them.
#include "stdafx.h"

#include "da_frame_pace.h"
#include "da_framegen.h"
#include "da_low_latency.h"
#include "da_streamline.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Render/da_menu_frame.h"
#include "Layers/Vulkan/Render/UIRender.h"

namespace xray::render
{
void CRender::End()
{
    UIRenderImpl.Flush();
    {
        CGpuTimerScope gpu_present_prep(CGpuTimers::PresentPrep);
        da_framegen_interface();
        gvk::Texture2D* preview = HW.BackgroundPreviewDue() ? frame_target()->sdr_picture()->pSurface : nullptr;
        frame_target()->phase_output();
        get_imm_context().cmd_list.OnFrameEnd();

        // we're done with rendering
        cleanup_contexts();

        // the game's frame under the pause menu ($user$game_frame), as it is about to be shown
        da_menu_frame_capture();
        if (preview)
            HW.TakeBackgroundPreview(preview);
        // A frame nothing prepared (menu, loading screen) is shown without a generated one.
        da_framegen_present();
    }
    // The GPU timers' frame ends here when it logs its anatomy: the UI drawn after the render is in it.
    GpuTimers.FramePresent();
    OnFrameMarker(FrameMarker::PresentStart);
    HW.Present();
    OnFrameMarker(FrameMarker::PresentEnd);
}

void CRender::OnFrameMarker(FrameMarker marker)
{
    da_frame_pace_marker(marker);
    da_low_latency_frame_marker(marker);
    da_streamline_frame_marker(marker);
    if (marker == FrameMarker::FrameStart)
        da_frame_pace_start();
}

// Once per frame, after the frame's work and before the engine's limiter.
bool CRender::OwnFrameLimit(u32 /*fpsLimit*/)
{
    da_frame_pace_done();
    return false;
}

u32 CRender::VsyncFrameLimit() const { return da_streamline_vsync_limit(); }
} // namespace xray::render
