// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The water on the visor: what its step (r4_rendertarget_phase_visor_drops.cpp) and its optics
// (r4_rendertarget_phase_combine.cpp) read.

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
struct VisorWater
{
    // How much of the visor the screen spans, metres. Not the visor's width: the eye is a few
    // centimetres behind the glass and the game's field of view cuts a window out of it, and that
    // window is what the screen shows edge to edge. Twelve centimetres puts a millimetre of glass
    // at sixteen pixels of a 1080p screen, which is where a two-millimetre bead stops being a dot
    // and starts having an inside - the scale every photograph of rain on a window is taken at.
    // Shared by the step (cell size, and from it the step length) and the optics (slope per mm).
    float width{};
    float fastest{}; // the fastest water the field has to carry, mm/s: the step follows from it
    int most_steps{}; // a frame
    float air_settles{}; // how fast the air over the glass follows the head's and the wind's, 1/s
    float air_weight{}; // m/s at which the push matches the weight
    float most_air{}, most_pull{}; // of one gravity: the air's push, the whole

    void Read(const Tuning::Section& in)
    {
        in(width, "width", 0.001f);
        in(fastest, "fastest", 1.f);
        in(most_steps, "most_steps", 1);
        in(air_settles, "air_settles");
        in(air_weight, "air_weight", 0.01f);
        in(most_air, "most_air");
        in(most_pull, "most_pull");
    }
};
inline const Tuning::Table<VisorWater> g_visor_water{"engine_visor_water"};
} // namespace xray::render
