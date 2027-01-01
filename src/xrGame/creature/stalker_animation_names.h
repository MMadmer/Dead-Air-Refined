////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_names.h
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation names
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/Tuning.h"

// The parts of the names of the motions (configs\engine\stalker_motions.ltx).
struct StalkerMotionNames
{
    std::array<shared_str, 3> states;
    std::array<shared_str, 2> gaits;
    std::array<shared_str, 4> ways;
    std::array<shared_str, 10> in_place;
    shared_str torso;
    std::array<shared_str, 11> weapons;
    std::array<shared_str, 15> weapon_actions;
    shared_str item;
    std::array<shared_str, 23> global;
    std::array<shared_str, 2> head;

    void Read(const Tuning::Section& in);
};
extern const Tuning::Table<StalkerMotionNames> g_stalker_motions;

enum ECriticalWoundType : u32
{
    critical_wound_type_head = u32(4),
    critical_wound_type_torso,
    critical_wound_type_hand_left,
    critical_wound_type_hand_right,
    critical_wound_type_leg_left,
    critical_wound_type_leg_right,
    critical_wound_type_dummy = u32(-1),
};
