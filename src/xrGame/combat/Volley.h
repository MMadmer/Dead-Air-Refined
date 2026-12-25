// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pellets of one shot and the fragments of one blast that strike the same stuff side by side are one event to the ear
// and nearly one to the eye: they sound once, as loud as they are many, and only the first of them raise dust.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"

#include <span>
#include "xrEngine/Feel_Touch.h"

namespace combat
{
struct VolleyImpact
{
    Fvector point{};
    u32 volley{};
    u32 matter{}; // what struck what
    u16 object{};
};

// How one impact is shown. It always leaves its mark.
struct ImpactShow
{
    float loudness{}; // 0: another one of its group speaks for it
    bool dust{};
};

// How much louder than one of them `count` sounds at once are: 10 lg of it, 6 dB at most.
float loudness_of(u32 count);

class VolleyShow
{
public:
    // An entry for each impact, in their order; good until the next call.
    std::span<const ImpactShow> arrange(std::span<const VolleyImpact> impacts);

private:
    struct Group
    {
        VolleyImpact first;
        u32 speaker;
        u32 count;
    };

    xr_vector<Group> m_groups;
    xr_vector<ImpactShow> m_shows;
};
} // namespace combat
