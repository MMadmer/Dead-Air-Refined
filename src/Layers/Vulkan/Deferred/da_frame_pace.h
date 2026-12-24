// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The main thread's time in a frame: how long it works, how long the card does, and where it waits for the card
// (LateStart.h). What the frame loop marks comes here first and last (CRenderBase::OnFrameMarker).
#pragma once

#include "xrEngine/Render.h"

namespace xray::render
{
void da_frame_pace_marker(IRender::FrameMarker marker);
// The end of the frame's start: the low latency mode of the vendor has slept, the input is read next.
void da_frame_pace_start();
// Ahead of the drawing: the card may have one frame of work left and no more. The statistics take both waits.
void da_frame_pace_limit(CStatTimer& waits);
// The end of the frame's work: its times decide whether the next frames begin late (LateStart.h). A frame that says
// nothing of the game's speed - behind the loading screen, in the menu or in a pause, or without the card's times -
// begins the count again.
void da_frame_pace_done();
} // namespace xray::render
