// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search of a way for a vehicle. First over the nodes of the ground that have room for its width, all the way to the
// goal; then along these, a section after the other, for a way it can be steered by: pose after pose by arcs it can turn,
// backwards where it has to (Hybrid A*, Dolgov et al. 2008). It is done in slices, and stands still while the room it needs
// to know is not known yet.
#pragma once

#include "Floor.h"
#include "RoadSpace.h"
#include "Service.h"
#include "Turns.h"

#include "xrCommon/xr_hash_map.h"

#include <optional>
#include <span>

namespace Nav
{
struct RoadPoint
{
    RoadPose pose;
    float y; // of the ground
    u32 node; // it is on
    // The piece that ends here.
    float curvature;
    bool backwards;
    float speed; // it may have here, metres a second (RoadPilot.h)

    Fvector place() const { return {pose.x, y, pose.z}; }
};

// Something that stands on the road and is no part of the level.
struct RoadObstacle
{
    Fvector place;
    float radius;
};

class RoadSearch
{
public:
    // The place under the rear axle and where it looks. A goal without a heading may be come to from any side, and one there
    // is no room at is come to as near as there is. The space and the floor have to live as long as the search does.
    void begin(const RoadSpace& space, const Floor& floor, const Vehicle& vehicle, const Fvector& from, float heading,
        const Fvector& to, std::optional<float> heading_there, std::span<const RoadObstacle> obstacles);
    // The next section of the same way, from the end of the last one.
    void go_further();
    // A slice of the work.
    Outcome go_on();

    // What was found: the pose it begins at, then those after it. A vehicle that keeps to the arcs between them touches
    // nothing.
    const xr_vector<RoadPoint>& line() const { return m_line; }
    // The line ends at the goal; else there is a section after it.
    bool is_whole() const { return m_whole; }
    // The changes of the space it was found with.
    u32 since() const { return m_since; }

private:
    enum class Stage : u8
    {
        Ends,
        Nodes,
        Section,
        Poses,
    };

    // Of the search over nodes.
    struct Visit
    {
        u32 node;
        u32 from; // visit
        float cost;
        bool done;
    };
    struct Step
    {
        RoadPose pose;
        u32 node;
        u32 from; // step
        float cost;
        float run; // metres from where it stands now
        float curvature;
        bool backwards;
        bool done;
    };
    struct Open
    {
        float total;
        u32 step;
    };

    const RoadSpace* m_space{};
    const Floor* m_floor{};
    Vehicle m_vehicle{};
    xr_vector<RoadObstacle> m_obstacles;
    Stage m_stage{};
    u32 m_since{}; // the changes of the space the ground gone over was looked at with
    u32 m_looked{}; // at nodes and poses in this slice

    // the ends
    RoadPoint m_from{};
    float m_room_there{}; // at its node
    Fvector m_to{};
    u32 m_goal{}; // the node of it
    std::optional<float> m_heading_there;
    bool m_sets_out{}; // from where it stands, not from the end of a section

    VehicleBalls m_balls{};
    float m_needed{}; // room the nodes of the route have to have, or no pose fits between them
    float m_allowed{}; // room a pose has to have over them near the beginning

    // over the nodes
    xr_vector<Visit> m_visits;
    xr_flat_hash_map<u32, u32> m_visit_of;
    xr_vector<Open> m_open;
    std::optional<u32> m_unfinished; // whose neighbours were not all known
    xr_vector<u32> m_route; // from the start to the goal
    xr_vector<float> m_along; // of each of its nodes, metres from the start
    u32 m_at{}; // the node of it the section begins by

    // over the poses
    u32 m_section_end{}; // of the route
    RoadPose m_target{}; // it goes for in this section
    float m_radius{}; // of the arcs
    u32 m_tries{};
    xr_flat_hash_map<u32, float> m_left; // of the nodes of the section, metres to its end
    xr_vector<Step> m_steps;
    xr_flat_hash_map<u64, u32> m_step_of;
    u32 m_gone_on{}; // steps
    xr_vector<RoadPoint> m_shot;

    xr_vector<RoadPoint> m_line;
    bool m_whole{};

    // No more room than what stands on the road leaves at a place.
    float room_beside_obstacles(const Fvector& place, float room) const;
    // Metres to what stops the vehicle from the middle of a node and from any place on it; nothing while that is not known.
    std::optional<float> room_of(u32 node);
    std::optional<float> room_at(u32 node, float x, float z);
    // Over the balls of the body, of the one that has the least. Less than zero when it touches something.
    std::optional<float> room_at(const RoadPose& pose, u32 node);
    // Near the place it sets out from it may be as near to things as it is there.
    float needed_at(const Fvector& place, float needed) const;
    float needed_after(float run) const;
    // The node straight on over the ground from one to a place, or None.
    u32 walk(u32 from, float x, float z);
    // Calls `next` for every node around one that has so much room; false when some are not known.
    template <typename Next>
    bool around(u32 node, float needed, const Next& next);

    void start();
    // The ground the way was looked for over is still what it was.
    bool is_same() const;
    Outcome settle_ends();
    Outcome search_nodes();
    Outcome measure_section();
    void start_poses();
    Outcome search_poses();
    // Another try with less asked for; false when there is none left.
    bool ask_less();
    bool is_section_last() const { return size_t(m_section_end) + 1 == m_route.size(); }
    float left_from(const RoadPose& pose, u32 node);
    // To the poses around a step; false when the room of some is not known.
    bool enter_next(u32 step);
    // From a step right to the target: Found, NoWay when it touches something, More while that is not known.
    Outcome shoot(u32 step);
    void draw(u32 step);
    RoadPoint point_at(const RoadPose& pose, u32 node, float curvature, bool backwards) const;
    void end_line();
};
} // namespace Nav
