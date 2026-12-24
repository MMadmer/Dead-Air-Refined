// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "section_defs.h"

// The bones a stalker aims with and holds a weapon by, as his section names them.
struct StalkerBones
{
    StalkerBones(const CInifile& ini, const shared_str& section)
        : turned{ini.r_string(section, "bone_spin"), ini.r_string(section, "bone_shoulder"),
              ini.r_string(section, "bone_head")},
          weapon{ini.r_string(section, "weapon_bone0"), ini.r_string(section, "weapon_bone1"),
              ini.r_string(section, "weapon_bone2")}
    {
    }

    shared_str turned[3]; // the spine, the shoulders, the head
    shared_str weapon[3]; // the right hand, a finger of the left one, a finger of the right one
};
