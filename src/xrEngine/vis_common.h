#pragma once
#include "xrCore/_sphere.h"
#include "xrCore/_fbox.h"

#pragma pack(push, 4)
// A fade across a distance (r__dsgraph_build.cpp): the frame it was last judged, the time its verdict began, the verdict.
struct VisFade
{
    u32 frame{};
    float since{};
    bool in{};
};

struct vis_data
{
    Fsphere sphere; //
    Fbox box; //
    // The main view's fade across its draw distance, and the share of its pixels the frame draws.
    VisFade fade;
    float fade_draw;
    float share; // of its pixels its owner lets be seen: what fades away
    bool rest; // they are those another of the share left over from it leaves: the two make one whole

    IC void clear()
    {
        sphere.P.set(0, 0, 0);
        sphere.R = 0;
        box.invalidate();
        fade = {};
        fade_draw = 1.f;
        share = 1.f;
        rest = false;
    }
};
#pragma pack(pop)
