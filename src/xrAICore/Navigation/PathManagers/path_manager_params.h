////////////////////////////////////////////////////////////////////////////
//	Module 		: path_manager_params.h
//	Created 	: 21.03.2002
//  Modified 	: 03.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Base path manager parameters
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/Tuning.h"

// configs\engine\ground_ways.ltx.
struct SZoneWays
{
    float farthest;

    void Read(const Tuning::Section& in) { in(farthest, "farthest"); }
};
inline const Tuning::Table<SZoneWays> g_zone_ways{"engine_zone_ways"};

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SBaseParameters
{
    _dist_type max_range;
    _iteration_type max_iteration_count;
    u32 max_visited_node_count;

    IC SBaseParameters(
        _dist_type max_range = type_max<_dist_type>, _iteration_type max_iteration_count = _iteration_type(-1),
        u32 max_visited_node_count = 65500
        )
        : max_range(max_range), max_iteration_count(max_iteration_count), max_visited_node_count(max_visited_node_count)
    {
    }

    IC bool actual() const { return (true); }
};
