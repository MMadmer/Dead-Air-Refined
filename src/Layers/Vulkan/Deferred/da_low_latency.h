// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The player's low latency mode (r__low_latency): the graphics driver holds the start of a frame, before its input is
// read, until the graphics card is about to run out of work, so that no finished frame waits in a queue. NVIDIA Reflex
// through Streamline on GeForce cards (da_streamline.h), VK_AMD_anti_lag where the driver has it. The mode switches
// from one frame to the next and needs neither a new device nor a new swap chain.
#pragma once

#include "xrEngine/Render.h"

namespace xray::render
{
// What the menu's row offers (r__caps, lowlat).
enum class da_low_latency_support : u32
{
    none,
    on,    // off and on
    boost, // off, on and on with boost
};
da_low_latency_support da_low_latency_supported();

// Every frame marker (CRenderBase::OnFrameMarker), before Streamline's.
void da_low_latency_frame_marker(IRender::FrameMarker marker);
} // namespace xray::render
