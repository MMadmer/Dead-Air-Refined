////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_names.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation names
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_names.h"

const Tuning::Table<StalkerMotionNames> g_stalker_motions{"engine_stalker_motions"};

void StalkerMotionNames::Read(const Tuning::Section& in)
{
    in(states, "states");
    in(gaits, "gaits");
    in(ways, "ways");
    in(in_place, "in_place");
    in(torso, "torso");
    in(weapons, "weapons");
    in(weapon_actions, "weapon_actions");
    in(item, "item");
    in(global, "global");
    in(head, "head");
}
