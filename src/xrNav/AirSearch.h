// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search of a way through the air: from cube to cube of the space, each time by the straightest line the air allows
// (Lazy Theta*, Nash et al. 2010), then drawn tight and rounded. It is done in slices, and stands still while the air it
// needs is not known yet.
#pragma once

#include "AirSpace.h"
#include "Path.h"
#include "Service.h"

#include "xrCommon/xr_hash_map.h"

namespace Nav
{
class AirSearch
{
public:
    // The ends of the way; `turn` is the radius the body turns by.
    void begin(const AirSpace& space, const Fvector& from, const Fvector& to, float turn);
    // A slice of the work.
    Outcome go_on();

    // What was found, the ends among it. Empty when nothing stands between them.
    xr_vector<PathPoint>& line() { return m_line; }
    // The changes of the space a line that is not empty was found with.
    u32 since() const { return m_since; }

private:
    // An end may lie where the body has no room: on the ground, beside a wall. The way is searched from the nearest place
    // that has, and near the end the line is not asked for more than that.
    struct End
    {
        Fvector place;
        Fvector room;
        float slack; // of the line at this end
    };

    struct Step
    {
        Fvector place; // half a voxel behind the side the cube was entered by
        u32 cube; // its corner
        u32 size;
        u32 from; // the step of the cube it was entered from
        u32 line; // the step the straight line to the place begins at
        s32 side; // the axis it was entered along, 1 to 3, less than zero downwards
        bool bent; // nothing is seen from `line`: the way leads through the side
        bool done;
        float cost;
        float total;
    };

    struct Open
    {
        float total;
        u32 step;
    };

    enum class Stage : u8
    {
        Ends,
        Cubes,
    };

    const AirSpace* m_space{};
    Stage m_stage{};
    u32 m_since{}; // the changes of the space the cubes have been gone over with
    float m_turn{};
    End m_from{}, m_to{};
    xr_vector<Step> m_steps;
    xr_flat_hash_map<u32, u32> m_places; // the step of a cube
    xr_vector<Open> m_open;
    std::optional<u32> m_unfinished; // the step whose neighbours were not all known
    u32 m_asked{}; // cubes looked at in this slice

    xr_vector<PathPoint> m_line;

    // The air of the cubes gone over is still what it was.
    bool is_same() const;
    AirSpace::Sight settle(End& end) const;
    Outcome look_straight();
    void start();
    Outcome search();
    AirSpace::Sight straighten(Step& step);
    bool enter_neighbours(u32 step);
    bool enter_side(u32 step, u32 axis, s32 way, const s32 (&corner)[3], s32 size);
    void enter(u32 from, u32 axis, s32 way, const s32 (&corner)[3], s32 side, u32 size);
    void offer(u32 step);
    bool reaches_goal(const Step& step) const;

    using Places = xr_vector<Fvector>;
    Places way_to(u32 step) const;
    bool is_open(Fvector from, Fvector to, float slack_from = 0.f, float slack_to = 0.f) const;
    bool is_leg_open(const Places& places, size_t from, size_t to) const;
    void draw(Places places);
    void pull(Places& places) const;
    void tighten(Places& places) const;
    void round(const Places& places);
    void put(const Fvector& grid_place);
};
} // namespace Nav
