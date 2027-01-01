// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of things that are thrown and dropped, whatever they are (docs/dead-air/DATA.md).
#pragma once

#include "xrCore/Tuning.h"

struct ThrownThings
{
    Fvector2 spin; // turns a second
    float bolt_air_resistance;
    float density; // kg/m3

    void Read(const Tuning::Section& in)
    {
        in(spin, "spin");
        in(bolt_air_resistance, "bolt_air_resistance", 0.f);
        in(density, "density", 0.1f);
    }
};
inline const Tuning::Table<ThrownThings> g_thrown_things{"engine_thrown_things"};
