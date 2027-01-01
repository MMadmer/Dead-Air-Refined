// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The player's low latency mode (r__low_latency): the start of a frame is held, before its input is read, until the
// graphics card is about to run out of work, so that no finished frame waits in a queue. NVIDIA Reflex through Streamline
// on GeForce cards (da_streamline.h), VK_AMD_anti_lag where the driver has it, the engine's own wait (da_frame_pace.h)
// on every other card. The mode switches from one frame to the next and needs neither a new device nor a new swap chain.
#pragma once

#include "xrEngine/Render.h"

namespace xray::render
{
// What the menu's row offers (r__caps, lowlat).
enum class da_low_latency_support : u32
{
    on = 1, // off and on
    boost,  // off, on and on with boost
};
da_low_latency_support da_low_latency_supported();

// Whether the mode is on and it is the engine that holds the frames: the driver has no such mode.
bool da_low_latency_ours();

// Every frame marker (CRenderBase::OnFrameMarker), before Streamline's.
void da_low_latency_frame_marker(IRender::FrameMarker marker);
} // namespace xray::render
