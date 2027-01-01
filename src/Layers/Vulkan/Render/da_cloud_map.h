// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The map of the cloud deck round the camera (r4_rendertarget_phase_cloud_map.cpp): how large a square of the deck it
// holds, for the pass that draws it and for the binders every reader of it takes its place from.

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
struct CloudMap
{
    float extent{}; // the edge of the square, metres
    u32 texels{}; // along it
    float sun_follows{}; // what the sun's visibility through the deck moves by a frame, of the way to the map's
    float lowest_sun{}; // the sine of the sun's height over the horizon up to which the deck hides nothing of it

    void Read(const Tuning::Section& in)
    {
        in(extent, "extent", 1.f);
        in(texels, "texels", 16, 4096);
        in(sun_follows, "sun_follows", 0.f, 1.f);
        in(lowest_sun, "lowest_sun", 0.001f);
    }
};
inline const Tuning::Table<CloudMap> g_cloud_map{"engine_cloud_map"};
} // namespace xray::render
