// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Draws the line a body goes by through a corridor of nodes: arcs it can turn by and straight pieces between them. It
// has a copy of the wish and the line of its own, so it draws beside the game.
#pragma once

#include "base/detail_path_manager_space.h"

#include <span>
#include "object/PHMovementControl.h"

class CRestrictedObject;

class CDetailPathBuilder : DetailPathManager::SDetailPathWish, DetailPathManager::SDetailPathShape
{
    using STravelPathPoint = DetailPathManager::STravelPathPoint;
    using STravelParams = DetailPathManager::STravelParams;
    using STravelPoint = DetailPathManager::STravelPoint;

    struct STravelParamsIndex : public STravelParams
    {
        u32 index;

        STravelParamsIndex() {}
        STravelParamsIndex(float l, float a, u32 i) : STravelParams(l, a), index(i) {}
    };

    struct SPathPoint : public STravelParams, public STravelPoint
    {
        Fvector2 direction;
    };

    struct SCirclePoint
    {
        Fvector2 center;
        float radius;
        Fvector2 point;
        float angle;
    };

    struct STrajectoryPoint : public SPathPoint, public SCirclePoint
    {
    };

    struct SDist
    {
        u32 index;
        float time;

        bool operator<(const SDist& d1) const { return (time < d1.time); }
    };

    enum EDirectionType
    {
        eDirectionTypeFP = u32(0),
        eDirectionTypeFN = u32(1),
        eDirectionTypeSP = u32(0),
        eDirectionTypeSN = u32(2),
        eDirectionTypePP = eDirectionTypeFP | eDirectionTypeSP, // both linear velocities are positive
        eDirectionTypeNN = eDirectionTypeFN | eDirectionTypeSN, // both linear velocities are negative
        eDirectionTypePN =
            eDirectionTypeFP | eDirectionTypeSN, // the first linear velocity is positive, the second one - negative
        eDirectionTypeNP =
            eDirectionTypeFN | eDirectionTypeSP, // the first linear velocity is negative, the second one - positive
    };

    CRestrictedObject* m_restricted_object{};
    // kept for their storage
    xr_vector<STravelParamsIndex> m_start_params;
    xr_vector<STravelParamsIndex> m_dest_params;
    xr_vector<STravelPathPoint> m_temp_path;

    STravelPoint compute_better_key_point(
        const STravelPoint& point0, const STravelPoint& point1, const STravelPoint& point2, bool reverse_order);
    bool better_key_point(const STravelPoint& point0, const STravelPoint& point2, const STravelPoint& point10,
        const STravelPoint& point11);
    bool check_mask(u32 mask, u32 test) const;
    void adjust_point(const Fvector2& source, float yaw, float magnitude, Fvector2& dest) const;
    void assign_angle(float& angle, const float start_yaw, const float dest_yaw, const bool positive,
        const EDirectionType direction_type, const bool start = true) const;
    bool compute_circles(STrajectoryPoint& point, SCirclePoint* circles);
    bool compute_tangent(const STrajectoryPoint& start, const SCirclePoint& start_circle, const STrajectoryPoint& dest,
        const SCirclePoint& dest_circle, SCirclePoint* tangents, const EDirectionType direction_type);
    bool build_circle_trajectory(
        const STrajectoryPoint& position, xr_vector<STravelPathPoint>* path, u32* vertex_id, const u32 velocity);
    bool build_line_trajectory(const STrajectoryPoint& start, const STrajectoryPoint& dest, u32 vertex_id,
        xr_vector<STravelPathPoint>* path, const u32 velocity);
    bool build_trajectory(const STrajectoryPoint& start, const STrajectoryPoint& dest,
        xr_vector<STravelPathPoint>* path, const u32 velocity1, const u32 velocity2, const u32 velocity3);
    bool build_trajectory(STrajectoryPoint& start, STrajectoryPoint& dest, const SCirclePoint tangents[4][2],
        const u32 tangent_count, xr_vector<STravelPathPoint>* path, float& time, const u32 velocity1,
        const u32 velocity2, const u32 velocity3);
    bool compute_trajectory(STrajectoryPoint& start, STrajectoryPoint& dest, xr_vector<STravelPathPoint>* path,
        float& time, const u32 velocity1, const u32 velocity2, const u32 velocity3,
        const EDirectionType direction_type);
    bool compute_path(STrajectoryPoint& start, STrajectoryPoint& dest, xr_vector<STravelPathPoint>* m_tpTravelLine,
        const xr_vector<STravelParamsIndex>& m_start_params, const xr_vector<STravelParamsIndex>& m_dest_params,
        const u32 straight_line_index, const u32 straight_line_index_negative);
    void validate_vertex_position(STrajectoryPoint& point) const;
    bool init_build(std::span<const u32> level_path, STrajectoryPoint& start,
        STrajectoryPoint& dest, u32& straight_line_index, u32& straight_line_index_negative);
    bool fill_key_points(
        std::span<const u32> level_path, STrajectoryPoint& start, STrajectoryPoint& dest);
    void add_patrol_point();
    void postprocess_key_points(std::span<const u32> level_path, STrajectoryPoint& start,
        STrajectoryPoint& dest, xr_vector<STravelParamsIndex>& finish_params, const u32 straight_line_index,
        const u32 straight_line_index_negative);
    void build_path_via_key_points(STrajectoryPoint& start, STrajectoryPoint& dest,
        xr_vector<STravelParamsIndex>& finish_params, const u32 straight_line_index,
        const u32 straight_line_index_negative);
    void build_smooth_path(std::span<const u32> level_path);

public:
    DetailPathManager::SDetailPathWish& wish() { return *this; }
    DetailPathManager::SDetailPathShape& shape() { return *this; }

    // Draws the shape by the wish; `corridor` holds the nodes from the first to the last.
    void build(CRestrictedObject* restricted_object, std::span<const u32> corridor);
    // Straight from node to node, whatever lies between them, at the fastest of the wished speeds.
    void build_straight(u32 from, u32 to);
};
