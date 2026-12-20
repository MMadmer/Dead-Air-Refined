// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The Streamline side the DLSS backends share (da_upscaler_dlss.cpp, da_framegen_dlss_vk.cpp): the
// feature entry points of the loaded plugins, this frame's token, the common constants (set once
// per frame, DLSS and DLSS-G read the same), and resources in the form the running API needs.
#pragma once

#include "da_streamline.h"

#include <sl.h>
#include <sl_helpers.h>

namespace xray::render::RENDER_NAMESPACE
{
// Entry points of the features; null where the feature is not available on this device.
struct StreamlineFunctions
{
    PFun_slDLSSGetOptimalSettings* dlssGetOptimalSettings{};
    PFun_slDLSSSetOptions* dlssSetOptions{};
    PFun_slDLSSGSetOptions* dlssgSetOptions{};
    PFun_slDLSSGGetState* dlssgGetState{};
    PFun_slReflexSleep* reflexSleep{};
    PFun_slReflexSetOptions* reflexSetOptions{};
    PFun_slPCLSetMarker* pclSetMarker{};
    PFun_slPCLGetState* pclGetState{};
};
const StreamlineFunctions& da_sl();

// The one viewport of the game; DLSS-G expects its tags on id 0.
constexpr u32 da_sl_viewport_id = 0;

// The most frames DLSS-G generates per rendered one (6x): r__framegen's last token.
constexpr u32 da_sl_dlssg_most = 5;

// This frame's token (taken at the frame start marker, or here if the frame loop sent none).
// Null while Streamline is off.
const sl::FrameToken* da_sl_frame();

// The camera of the frame as the common constants need it. Matrices are the engine's (row vectors,
// D3DX layout), without jitter; the camera basis comes from the inverse view.
struct StreamlineCamera
{
    Fmatrix view, project;         // this frame
    Fmatrix prevView, prevProject; // previous frame (the same as this one after a cut)
    float nearZ{}, farZ{};
    float fovY{};                  // radians, vertical
    u32 renderW{}, renderH{};
    float jitterX{}, jitterY{};    // render pixels, as the projection carried them
    bool reset{};
};
// Sets the common constants of this frame's token once; a second call in the same frame (DLSS,
// then DLSS-G) keeps the first. false = Streamline is off or the call failed.
bool da_sl_constants(const StreamlineCamera& camera);

// A texture as sl::Resource: the Direct3D 11 resource with state 0 on the DX11 module, the native Direct3D 12
// resource with its current state on the DX12 module.
sl::Resource da_sl_texture(gvk::Resource* resource, u32 d3d12State);
// A texture of the Vulkan module as Streamline takes it: image, memory, view and the layout the layer put
// it into for the evaluate (gvk::PrepareNativeImage).
sl::Resource da_sl_texture(const gvk::NativeImage& image);

// Logs a failed call once per call site and result.
void da_sl_report(pcstr what, sl::Result result);
} // namespace xray::render::RENDER_NAMESPACE
