// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// The bones of a man by what they are (configs\engine\human_bones.ltx).
struct HumanBonesData
{
    shared_str head, spine;
    shared_str left_hand, right_hand;
    shared_str left_finger, right_finger;
    shared_str left_foot, right_foot;

    void Read(const Tuning::Section& in)
    {
        in(head, "head");
        in(spine, "spine");
        in(left_hand, "left_hand");
        in(right_hand, "right_hand");
        in(left_finger, "left_finger");
        in(right_finger, "right_finger");
        in(left_foot, "left_foot");
        in(right_foot, "right_foot");
    }
};
inline const Tuning::Table<HumanBonesData> g_human_bones{"engine_human_bones"};
