// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What holds for every anomaly, and what one is whose section is silent: configs\engine\anomalies.ltx.
#pragma once

#include "xrCore/Tuning.h"

namespace anomaly
{
struct Rules
{
    float small_body;
    u32 most_steps;
    shared_str hit_type;
    float glow_spread, fire_size;
    u32 wind_rise, wind_fall;

    void Read(const Tuning::Section& in)
    {
        in(small_body, "small_body");
        in(most_steps, "most_steps", 1);
        in(hit_type, "hit_type");
        in(glow_spread, "glow_spread");
        in(fire_size, "fire_size");
        in(wind_rise, "wind_rise");
        in(wind_fall, "wind_fall");
    }
};
inline const Tuning::Table<Rules> g_rules{"engine_anomalies"};
} // namespace anomaly
