// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the environment is this frame: one value the environment publishes as it ends its frame (CEnvironment::OnFrame) and
// nobody changes. Whoever draws, sounds, thinks or simulates reads this and never the services themselves; whoever makes
// wind or moves water tells the services (CEnvironment::wind).
#pragma once

#include "Wind.h"

#include <atomic>

namespace env
{
struct EnvironmentFrame
{
    u32 device_frame{u32(-1)};
    float time_global{}; // Device.fTimeGlobal of the frame

    WindFrame wind;
};

// The frame published last. Any thread.
const EnvironmentFrame& frame();
// What frame() was a device frame ago, for whoever draws a motion: the same as frame() while the environment stands (a
// pause).
const EnvironmentFrame& previous_frame();

// For the environment alone: the next frame to be filled in, with what the last one held, and its publication. Several
// publications in one device frame leave the previous frame as it is.
EnvironmentFrame& next_frame();
void publish();

// What the drawing tells the environment. Written by the renderer at any time, read by the services as they need it.
struct Feedback
{
    // How much green there is round the camera, 0..1.
    std::atomic<float> green{};
    // Whether there is grass under a walker, by WindFrame::presses: 1 or 0.
    std::atomic<float> press_grass[WindFrame::max_motors]{};
};
Feedback& feedback();
} // namespace env
