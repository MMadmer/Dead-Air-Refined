////////////////////////////////////////////////////////////////////////////
//	Module 		: detail_path_manager_space.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Detail path manager space
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_flat_map.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/_vector2.h"
#include "xrNav/Path.h"
#include "xrEngine/Feel_Touch.h"

namespace DetailPathManager
{
enum EDetailPathType : u32
{
    eDetailPathTypeSmooth,
    eDetailPathTypeSmoothDodge,
    eDetailPathTypeSmoothCriteria,
};

using STravelPathPoint = Nav::PathPoint;

struct STravelParams
{
    float linear_velocity;
    float angular_velocity;
    float real_angular_velocity;

    STravelParams() {}
    STravelParams(float l, float a) : linear_velocity(l), angular_velocity(a), real_angular_velocity(a) {}
    STravelParams(float l, float a, float ra) : linear_velocity(l), angular_velocity(a), real_angular_velocity(ra) {}
};

struct STravelPoint
{
    Fvector2 position;
    u32 vertex_id;
};

// What a body asks of its line: from where to where, and the speeds it may go and turn at.
struct SDetailPathWish
{
    using VELOCITIES = xr_flat_map<u32, STravelParams>;

    VELOCITIES m_movement_params;
    Fvector m_start_position{};
    Fvector m_start_direction{};
    Fvector m_dest_position{};
    Fvector m_dest_direction{};
    u32 m_desirable_mask{u32(-1)};
    u32 m_velocity_mask{};
    float m_extrapolate_length{8.f};
    bool m_try_min_time{};
    bool m_use_dest_orientation{};
    bool m_state_patrol_path{}; // goes on past the end, so that the next line begins on the move
    u32 m_changes{}; // by these who draws knows whether the line is still the one that is wanted

    const STravelParams& velocity(u32 velocity_id) const
    {
        const auto it = m_movement_params.find(velocity_id);
        VERIFY(it != m_movement_params.end());
        return it->second;
    }
};

// The line drawn.
struct SDetailPathShape
{
    xr_vector<STravelPathPoint> m_path;
    xr_vector<STravelPoint> m_key_points; // where its straight pieces meet
    Fvector m_corrected_dest_position{}; // the end, inside its node
    u32 m_last_patrol_point{}; // the end itself, when the line goes on past it
    u32 m_dest_vertex_id{u32(-1)};
    bool m_failed{};

    bool completed(u32 travel_point, bool to_the_last_point) const
    {
        return m_path.empty() ||
            (to_the_last_point ? travel_point == u32(m_path.size()) - 1 : travel_point >= m_last_patrol_point);
    }

    bool reaches_end(bool goes_on) const
    {
        return !m_path.empty() &&
            fis_zero((goes_on ? m_path[m_last_patrol_point] : m_path.back()).position.distance_to_xz_sqr(m_corrected_dest_position));
    }
};
} // namespace DetailPathManager
