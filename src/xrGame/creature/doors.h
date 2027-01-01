////////////////////////////////////////////////////////////////////////////
//	Created		: 25.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#ifndef DOORS_H_INCLUDED
#define DOORS_H_INCLUDED

#include "xrCore/Tuning.h"

namespace doors
{
class door;
using doors_type = xr_vector<door*>;

enum door_state : int
{
    door_state_open,
    door_state_closed,
}; // enum door_state

struct Habits
{
    float least_reach, least_open_time, longest_open_time, common_reach, common_open_time, coming_body, leaving_body;

    void Read(const Tuning::Section& in)
    {
        in(least_reach, "least_reach");
        in(least_open_time, "least_open_time");
        in(longest_open_time, "longest_open_time", least_open_time);
        in(common_reach, "common_reach");
        in(common_open_time, "common_open_time");
        in(coming_body, "coming_body");
        in(leaving_body, "leaving_body");
    }
};
inline const Tuning::Table<Habits> g_habits{"engine_doors"};

} // namespace doors

#endif // #ifndef DOORS_H_INCLUDED
