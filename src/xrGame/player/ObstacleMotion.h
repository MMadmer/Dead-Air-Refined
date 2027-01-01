// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A motion of the body over an obstacle, and how it is fitted to the one there is. The table is written for an obstacle of one
// height, one thickness and one distance: palms and feet that are on it stay on it whatever its size, and the rest of the
// body goes higher, farther and deeper by as much.
#pragma once

#include "player/BodyMotion.h"
#include "xrCore/Tuning.h"

// configs\engine\parkour.ltx
struct ObstacleFitData
{
    float ankle, on_ground, goes_along, lands_behind;
    Fvector2 hand_holds;
    float under_ceiling, stays_low, left_out, shortest, farther;
    float from_far_edge, down_from_top, down_from_feet;

    void Read(const Tuning::Section& in)
    {
        in(ankle, "ankle");
        in(on_ground, "on_ground");
        in(goes_along, "goes_along", EPS);
        in(lands_behind, "lands_behind", 0.f);
        in(hand_holds, "hand_holds");
        in(under_ceiling, "under_ceiling");
        in(stays_low, "stays_low");
        in(left_out, "left_out", 0.f, 0.9f);
        in(shortest, "shortest", EPS);
        in(farther, "farther", 0.f);
        in(from_far_edge, "from_far_edge");
        in(down_from_top, "down_from_top");
        in(down_from_feet, "down_from_feet");
    }
};
inline const Tuning::Table<ObstacleFitData> g_obstacle_fit{"engine_parkour_fit"};

class ObstacleMotion
{
public:
    // Metres, from the ground before the obstacle.
    struct Place
    {
        float distance{};
        float top{};
        float depth{};
        float beyond{};
        float headroom{flt_max}; // over the top
        float ends_at{flt_max}; // the height of his eye over his feet when it is over
        float entered{}; // the share of the time that was left out, see Enters()
    };

    // False when there is no whole motion there: then there is none.
    bool Load(const CInifile& settings, pcstr section);
    explicit operator bool() const { return !!m_motion; }

    float Seconds() const { return m_motion.Seconds(); }
    // Higher, deeper and from farther off it takes longer.
    float Seconds(const Place& place) const;
    // Of the feet before the edge as it begins.
    float Distance() const { return -m_motion.First(BodyMotion::Travel); }
    // Who begins nearer comes in later: the share of the time that is left out.
    float Enters(float distance) const;
    bool GoesOver() const { return m_goes_over; }
    // How far behind an obstacle so deep it ends.
    float Behind(float depth) const { return WayOf(m_motion.Last(BodyMotion::Travel), {.depth = depth}) - depth; }
    // How far down the motion takes him where the ground is so deep: the rest of the way is a fall.
    static float DownTo(float beyond, float top)
    {
        return _max(beyond, _max(-g_obstacle_fit->down_from_feet, top - g_obstacle_fit->down_from_top));
    }

    // The places are told from the feet of who stood before it.
    BodyPose At(float share, const Place& place) const;
    // As the table has it, before an obstacle of its own size.
    BodyPose Written(float share) const { return m_motion.Pose(m_motion.At(share)); }
    // Of the body as a whole.
    Fvector Feet(float share, const Place& place) const;
    // How fast it goes on when it is over, metres a second at the pace of the table.
    float LeavesAt() const { return m_motion.Slope(BodyMotion::Travel, m_motion.At(1.f)); }

private:
    // The shares of the time a foot leaves the ground at, gets over the near edge, over the far one, and stands again.
    struct Step
    {
        float leaves{}, arrives{1.f}, passes{1.f}, lands{1.f};
    };

    Step StepOf(BodyPose::Side side) const;
    // How much of the rise to the top is behind him.
    float Risen(const BodyMotion::Span& at, const Place& place) const;
    // The way from a place of the table to the one it has here, for what goes with the body.
    Fvector Moved(const BodyMotion::Span& at, const Place& place) const;
    Fvector FootAt(const Fvector& foot, const Step& step, float share, float risen, const Place& place) const;
    // How far along the obstacle a place of the table is.
    float WayOf(float way, const Place& place) const;
    // Of a top that is too short for it the way over it takes a share.
    float OnTop(const Place& place) const;

    BodyMotion m_motion;
    Step m_steps[BodyPose::Sides];
    float m_top{1.f}, m_depth{};
    float m_landed{}; // the way he is down after, between the first foot and the second
    bool m_goes_over{};
};
