#pragma once
#include "xrCore/_sphere.h"
#include "xrCore/_fbox.h"

#pragma pack(push, 4)
struct vis_data
{
    Fsphere sphere; //
    Fbox box; //
    // The main view's fade across its draw distance (r__dsgraph_build.cpp): the frame it was last judged, the time
    // its verdict began, the verdict, and the share of its pixels the frame draws.
    u32 fade_frame;
    float fade_since;
    float fade_draw;
    bool fade_in;
    float share; // of its pixels its owner lets be seen: what fades away

    IC void clear()
    {
        sphere.P.set(0, 0, 0);
        sphere.R = 0;
        box.invalidate();
        fade_frame = 0;
        fade_since = 0.f;
        fade_draw = 1.f;
        fade_in = false;
        share = 1.f;
    }
};
#pragma pack(pop)
