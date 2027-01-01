// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How far a lamp lights, one answer for everything that lights by it: the light volumes, the light grid, the lit air and
// the traced shadows (configs\engine\lamp_light.ltx).

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
struct LampLight
{
    float reach{}; // the share of a lamp's range its light reaches
    float torch_highlight{}; // the share of a torch's light in its highlight: the stock cookies held it in alpha
    shared_str beam_picture; // what a spot casts that names no picture of its own
    float least_fixture{}; // metres around a lamp where nothing hides it

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach", 0.01f);
        in(torch_highlight, "torch_highlight");
        in(beam_picture, "beam_picture");
        in(least_fixture, "least_fixture");
    }
};
inline const Tuning::Table<LampLight> g_lamp_light{"engine_lamp_light"};
} // namespace xray::render
