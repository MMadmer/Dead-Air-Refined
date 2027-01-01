// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The picture gathered out of several frames (da_temporal.cpp, da_upscaler.cpp).

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
// configs\engine\gathered_frames.ltx
struct GatheredFrames
{
    float camera_cut, mip_bias;
    u32 anisotropy, samples;

    void Read(const Tuning::Section& in)
    {
        in(camera_cut, "camera_cut");
        in(mip_bias, "mip_bias");
        in(anisotropy, "anisotropy", 0, 16);
        in(samples, "samples", 1);
    }
};
inline const Tuning::Table<GatheredFrames> g_gathered_frames{"engine_gathered_frames"};
} // namespace xray::render
