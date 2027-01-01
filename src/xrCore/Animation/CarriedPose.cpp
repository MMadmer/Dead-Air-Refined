// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Animation/CarriedPose.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace poses
{
namespace
{
// configs\engine\motion_change.ltx
struct StopRules
{
    float stops_in, least_stop;
    float reach, shortest_way, longest_way;
    float farthest_turn, farthest_turn_there, farthest_place;
    float fastest_turn, fastest_place;

    void Read(const Tuning::Section& in)
    {
        in(least_stop, "least_stop", EPS_S);
        in(stops_in, "stops_in", least_stop);
        in(reach, "reach");
        in(shortest_way, "shortest_way", stops_in);
        in(longest_way, "longest_way", shortest_way);
        in(farthest_turn, "farthest_turn", 0.f);
        in(farthest_turn_there, "farthest_turn_there", farthest_turn);
        in(farthest_place, "farthest_place", 0.f);
        in(fastest_turn, "fastest_turn", EPS_L);
        in(fastest_place, "fastest_place", EPS_L);
    }
};
const Tuning::Table<StopRules> g_stop{"engine_stopping_joints"};

// The turn from one key to another by the shorter way: its axis by its angle.
Fvector turn_between(const Fquaternion& from, const Fquaternion& to)
{
    Fquaternion change;
    change.mul(to, Fquaternion().inverse(from));
    Fvector axis{change.x, change.y, change.z};
    const float sine = axis.magnitude();
    const float angle = 2.f * std::atan2(sine, std::fabs(change.w));
    return axis.mul(sine > 0.f ? std::copysign(angle, change.w) / sine : 0.f);
}

// `ahead`: how much of the way it goes lies before what comes.
float stopping_time(const float speed, const float ahead, const float gives_way, const float farthest)
{
    const StopRules& rules = *g_stop;
    const float longest = clampr(2.f * rules.reach * gives_way, rules.shortest_way, rules.longest_way);
    return std::max(
        std::min(clampr(rules.reach * ahead / speed, rules.stops_in, longest), farthest / speed), rules.least_stop);
}

// Radians a joint may go on along the axis until it is straight.
float room_of(const Hinge& hinge, const Fquaternion& now, const Fquaternion& bound, const Fvector& axis)
{
    const float goes = axis[hinge.axis] * hinge.side;
    if (goes <= EPS_L)
        return flt_max;
    const float bent = turn_between(bound, now)[hinge.axis];
    return std::max((hinge.straight - bent) * hinge.side, 0.f) / goes;
}
} // namespace

float GivingWay::weight() const
{
    return *this ? AnimationBlend::ApplyCurve(m_amount, 1.f) / AnimationBlend::ApplyCurve(m_began, 1.f) : 0.f;
}

GivingWay GivingWay::after(const float seconds) const
{
    GivingWay then = *this;
    if (!*this)
        return then;
    then.m_amount = clampr(m_amount - seconds * m_falloff, 0.f, m_began);
    then.m_age = std::max(m_age + seconds, 0.f);
    return then;
}

void carry_on(const BoneSet& bones, const Taken& taken, CarriedJoint* joints)
{
    const StopRules& rules = *g_stop;
    const float stops_at_once = 1.f / rules.stops_in;
    bones.for_each([&](const u16 bone) {
        const BoneKey& now = taken.now[bone];
        const BoneKey& comes = taken.comes[bone];
        CarriedJoint& joint = joints[bone];
        joint = {.from = now, .rest = now, .comes = comes.Q, .turn_pace = stops_at_once, .place_pace = stops_at_once};

        Fvector turns = turn_between(taken.before[bone].Q, taken.after[bone].Q).div(taken.seconds);
        if (const float speed = turns.magnitude(); speed > EPS_L)
        {
            const Fvector axis = Fvector(turns).div(speed);
            const float going = std::min(speed, rules.fastest_turn);
            const float ahead = turn_between(now.Q, comes.Q).dotproduct(axis);
            float farthest = clampr(rules.reach * ahead, rules.farthest_turn, rules.farthest_turn_there);
            if (const Hinge& hinge = taken.hinges[bone]; hinge.side != 0.f)
                farthest = std::min(farthest, room_of(hinge, now.Q, taken.bound[bone].Q, axis));
            const float stops = stopping_time(going, ahead, taken.gives_way, farthest);
            Fvector about = axis;
            joint.rest.Q.mul(Fquaternion().rotation(about, going * stops), now.Q);
            joint.turn_pace = 1.f / stops;
        }

        Fvector goes = Fvector().sub(taken.after[bone].T, taken.before[bone].T).div(taken.seconds);
        if (const float speed = goes.magnitude(); speed > EPS_L)
        {
            const Fvector along = Fvector(goes).div(speed);
            const float going = std::min(speed, rules.fastest_place);
            const float ahead = Fvector().sub(comes.T, now.T).dotproduct(along);
            const float stops = stopping_time(going, ahead, taken.gives_way, rules.farthest_place);
            joint.rest.T.mad(along, going * stops);
            joint.place_pace = 1.f / stops;
        }

        // Both ends of its way lie on the side of what comes.
        const Fquaternion& turn = joint.from.Q;
        if (turn.x * comes.Q.x + turn.y * comes.Q.y + turn.z * comes.Q.z + turn.w * comes.Q.w < 0.f)
        {
            for (Fquaternion* const end : {&joint.from.Q, &joint.rest.Q})
                end->set(-end->w, -end->x, -end->y, -end->z);
        }
    });
}
} // namespace poses
