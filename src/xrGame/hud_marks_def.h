// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "combat/StateTimeline.h"
#include "section_defs.h"

// What a hud section says of one motion of its item:
//     marks_reload = act 0.62, fire 0.8, sprint 0.62
// The moments are parts of the motion's length, 0 to 1.
struct HudMarks
{
    struct Mark
    {
        combat::Moment moment{};
        float part{};
    };

    xr_vector<Mark> marks;
    // The seconds the state lasts when there is no such motion; 0: not said.
    float length{};
};

struct HudMarksDef
{
    HudMarksDef() = default;
    HudMarksDef(const CInifile& ini, const shared_str& section);

    // Of a motion by the name the item plays it by, anm_reload; null when the section says nothing of it.
    const HudMarks* of(const shared_str& motion) const;

private:
    xr_node_hash_map<shared_str, HudMarks> m_motions;
};
