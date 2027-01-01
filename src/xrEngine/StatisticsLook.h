// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "TunedColour.h"

// configs\engine\statistics.ltx: the counters drawn over the picture.
struct StatisticsLook
{
    shared_str font;
    float renderer_at;
    float camera_letters;
    Fvector2 camera_at;
    float quiet;
    float alert_over, alert_size;
    Fvector2 alert_at;
    u32 alert_colour;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(renderer_at, "renderer_at");
        in(camera_letters, "camera_letters");
        in(camera_at, "camera_at");
        in(quiet, "quiet");
        in(alert_over, "alert_over");
        in(alert_size, "alert_size");
        in(alert_at, "alert_at");
        TunedColour(in, alert_colour, "alert_colour");
    }
};
inline const Tuning::Table<StatisticsLook> g_statistics{"engine_statistics"};
