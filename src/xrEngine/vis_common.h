#pragma once
#include "xrCore/_sphere.h"
#include "xrCore/_fbox.h"

#pragma pack(push, 4)
struct vis_data
{
    Fsphere sphere; //
    Fbox box; //
    // What each render context knows of it, side by side: the walk that reached it last, and the frame the static
    // geometry filter last kept it (its hysteresis).
    struct Seen
    {
        u32 marker, valuable_frame;
    };
    Seen seen[R__NUM_CONTEXTS];
    // The main view's fade across its draw distance (r__dsgraph_build.cpp): the frame it was last judged, the time
    // its verdict began, the verdict, and the share of its pixels the frame draws (the walk's product).
    u32 fade_frame;
    float fade_since;
    float fade_draw;
    bool fade_in;
    float share; // of its pixels its owner lets be seen: what fades away
    u32 hom_frame; // when the next occlusion test is due

    IC void clear()
    {
        sphere.P.set(0, 0, 0);
        sphere.R = 0;
        box.invalidate();
        memset(seen, 0, sizeof(seen));
        fade_frame = 0;
        fade_since = 0.f;
        fade_draw = 1.f;
        fade_in = false;
        share = 1.f;
        hom_frame = 0;
    }
};
#pragma pack(pop)
