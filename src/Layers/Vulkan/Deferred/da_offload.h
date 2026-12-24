// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The automatic choice of the GPU offloads (docs/dead-air/render-features/gpudriven.md 3.13): the
// GPU-driven trees (r__gpu_driven) and mesh grass (r__grass_mesh) move CPU work to the GPU, so at -1
// (auto, the default) they run only while the CPU is the frame's bottleneck.
#pragma once

#include "da_frame_pace.h"

namespace xray::render
{
// The switches' auto value.
constexpr int kOffloadAuto = -1;

// A switch's value for this frame: a forced value as it is, auto as the last decision (1 GPU path, 0 CPU).
int da_offload_resolve(int setting);
// Auto can pick the GPU paths this session (the GPU frame timers exist).
bool da_offload_auto_possible();
// A level was loaded: its measurements start over.
void da_offload_level_load();

// The end of the frame's work (OwnFrameLimit, before the engine's limiter), where the decision is made; null for a frame
// whose times say nothing (da_frame_pace.h).
void da_offload_frame_done(const FrameTimes* times);
} // namespace xray::render
