// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Limbs.h"

#include "xrCore/Animation/Gait.h"
#include "xrCore/Animation/Springs.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <bit>
#include <cfloat>
#include <cmath>

namespace limbs
{
namespace
{
constexpr float nothing = 1e-5f;
constexpr float degree = PI / 180.f;

// configs\engine\feet_on_ground.ltx
struct LegRules
{
    float eased_from, held_within;
    float knee_least, knee_most;
    float plane_lost, plane_clear;

    void Read(const Tuning::Section& in)
    {
        in(eased_from, "eased_from", 0.f, 1.f);
        in(held_within, "held_within", 0.f, 1.f);
        in(knee_least, "knee_least");
        in(knee_most, "knee_most", knee_least);
        knee_least *= degree;
        knee_most *= degree;
        in(plane_lost, "plane_lost", 0.f);
        in(plane_clear, "plane_clear", plane_lost + EPS_L);
    }
};
const Tuning::Table<LegRules> g_leg{"engine_feet_on_ground_leg"};

struct SoleRules
{
    float one_step, one_ground;
    float most_tilt, most_lift, least_climb, most_toe_bend;

    void Read(const Tuning::Section& in)
    {
        in(one_step, "one_step");
        in(one_ground, "one_ground");
        in(most_tilt, "most_tilt");
        most_tilt *= degree;
        in(most_lift, "most_lift", 0.f);
        in(least_climb, "least_climb", EPS_L);
        in(most_toe_bend, "most_toe_bend");
        most_toe_bend *= degree;
    }
};
const Tuning::Table<SoleRules> g_sole{"engine_feet_on_ground_sole"};

struct StrideRules
{
    float least_speed;
    float body_begins, body_goes;
    float lost_from, lost_at;
    float turns, stretches;

    void Read(const Tuning::Section& in)
    {
        in(least_speed, "least_speed", EPS_L);
        in(body_begins, "body_begins", 0.f);
        in(body_goes, "body_goes", body_begins + EPS_L);
        in(lost_from, "lost_from");
        in(lost_at, "lost_at", lost_from + EPS_L);
        lost_from *= degree;
        lost_at *= degree;
        in(turns, "turns");
        in(stretches, "stretches");
    }
};
const Tuning::Table<StrideRules> g_stride{"engine_feet_on_ground_stride"};

// Lengths are those of a leg of gait::g_usual_leg.
struct FootRules
{
    float lands_under, leaves_over;
    float most_strays, most_twist, most_pivot;
    float settles_from, settles_later, settles_twist, settles_twist_later;
    float strays_too;
    Fvector2 stands_for;
    float still, caught, caught_on_the_spot;
    float waits_to, waits;
    float motion_felt;
    float same_height, same_lean;
    float shrink_speed, shrink_least;
    float most_aside, most_speed;

    void Read(const Tuning::Section& in)
    {
        in(lands_under, "lands_under");
        in(leaves_over, "leaves_over");
        in(most_strays, "most_strays", EPS_L);
        in(most_twist, "most_twist", EPS_L);
        most_twist *= degree;
        in(most_pivot, "most_pivot", 0.f);
        most_pivot *= degree;
        in(settles_from, "settles_from");
        in(settles_later, "settles_later");
        in(settles_twist, "settles_twist");
        settles_twist *= degree;
        in(settles_twist_later, "settles_twist_later");
        settles_twist_later *= degree;
        in(strays_too, "strays_too");
        in(stands_for, "stands_for");
        in(still, "still");
        in(caught, "caught");
        in(caught_on_the_spot, "caught_on_the_spot");
        in(waits_to, "waits_to");
        in(waits, "waits");
        in(motion_felt, "motion_felt");
        in(same_height, "same_height");
        in(same_lean, "same_lean");
        in(shrink_least, "shrink_least", EPS_L);
        in(shrink_speed, "shrink_speed", shrink_least);
        in(most_aside, "most_aside");
        in(most_speed, "most_speed");
    }
};
const Tuning::Table<FootRules> g_foot{"engine_feet_on_ground_foot"};

// A step the foot takes by itself.
struct OwnStep
{
    Fvector2 seconds, raise;
    float seconds_from, seconds_by_way, seconds_by_turn;
    float raise_from, raise_by_way, raise_by_turn;
    float most_ahead, most_turn;
    float turned_least;

    void Read(const Tuning::Section& in)
    {
        in(seconds, "seconds", EPS_L, flt_max);
        in(seconds_from, "seconds_from");
        in(seconds_by_way, "seconds_by_way");
        in(seconds_by_turn, "seconds_by_turn");
        in(raise, "raise", 0.f, flt_max);
        in(raise_from, "raise_from");
        in(raise_by_way, "raise_by_way");
        in(raise_by_turn, "raise_by_turn");
        in(most_ahead, "most_ahead", 0.f);
        in(most_turn, "most_turn", 0.f);
        most_turn *= degree;
        in(turned_least, "turned_least", EPS_L);
    }
};
const Tuning::Table<OwnStep> g_step{"engine_feet_on_ground_step"};

struct BodyRules
{
    float heel_share;
    float course_felt, course_bend_felt, course_most_speed, course_most_pull, course_bends_for;
    float leap_least, leap_most, leap_speed;

    void Read(const Tuning::Section& in)
    {
        in(heel_share, "heel_share");
        in(course_felt, "course_felt");
        in(course_bend_felt, "course_bend_felt");
        in(course_most_speed, "course_most_speed");
        in(course_most_pull, "course_most_pull");
        in(course_bends_for, "course_bends_for");
        in(leap_least, "leap_least");
        in(leap_most, "leap_most");
        in(leap_speed, "leap_speed");
    }
};
const Tuning::Table<BodyRules> g_body{"engine_feet_on_ground_body"};

Fvector from_to(const Fvector& from, const Fvector& to) { return Fvector().sub(to, from); }

Fvector across_up(const Fvector& way, const Fvector& up) { return Fvector(way).mad(up, -way.dotproduct(up)); }

Fvector across(const Fvector& direction)
{
    const Fvector least = _abs(direction.x) < 0.6f ? Fvector{1.f, 0.f, 0.f} : Fvector{0.f, 1.f, 0.f};
    return Fvector().crossproduct(direction, least).normalize();
}

// Both of any length. The axis is taken where they are opposite.
Fmatrix arc(const Fvector& point, const Fvector& from, const Fvector& to, const Fvector& when_opposite, const float most)
{
    Fvector axis;
    axis.crossproduct(from, to);
    const float sine = axis.magnitude(), cosine = from.dotproduct(to);
    const float scale = from.magnitude() * to.magnitude();
    if (scale < nothing || (sine < nothing * scale && cosine > 0.f))
        return Fidentity;
    if (sine < nothing * scale)
        axis = when_opposite;
    else
        axis.mul(1.f / sine);
    return turn_about(point, axis, std::min(atan2f(sine, cosine), most));
}

// The turn that leads from one place to another: its axis, as long as its angle.
Fvector turn_between(const Fmatrix& from, const Fmatrix& to)
{
    const Fmatrix turn = Fmatrix().mul_43(to, Fmatrix().invert(from));
    Fvector axis{turn.j.z - turn.k.y, turn.k.x - turn.i.z, turn.i.y - turn.j.x};
    const float sine = 0.5f * axis.magnitude(), cosine = 0.5f * (turn.i.x + turn.j.y + turn.k.z - 1.f);
    const float angle = atan2f(sine, cosine);
    if (sine > 1e-4f)
        return axis.mul(0.5f * angle / sine);
    if (cosine > 0.f)
        return axis.mul(0.5f);
    // Half a turn: the axis is what the turn leaves in its place, up to its sign.
    axis = {turn.i.x + 1.f, turn.i.y, turn.i.z};
    if (axis.square_magnitude() < 0.5f)
        axis = {turn.j.x, turn.j.y + 1.f, turn.j.z};
    if (axis.square_magnitude() < 0.5f)
        axis = {turn.k.x, turn.k.y, turn.k.z + 1.f};
    return axis.normalize().mul(angle);
}

void turn_in_place(Fmatrix& place, const Fvector& turn, const float share)
{
    const float angle = turn.magnitude();
    if (angle * share < nothing)
        return;
    place.mulA_43(turn_about(place.c, Fvector().mul(turn, 1.f / angle), angle * share));
}

float smooth(const float from, const float to, const float value)
{
    const float t = std::clamp((value - from) / (to - from), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float height_over(const Contact& contact, const Fvector& point)
{
    return from_to(contact.point, point).dotproduct(contact.normal);
}

// Radians about up from one way to another one.
float angle_between(const Fvector& from, const Fvector& to, const Fvector& up)
{
    return atan2f(Fvector().crossproduct(from, to).dotproduct(up), from.dotproduct(to));
}

Fvector turned_about(const Fvector& way, const Fvector& axis, const float angle)
{
    Fvector made;
    Fmatrix().rotation(axis, angle).transform_dir(made, way);
    return made;
}

float distance_when_bent(const float upper, const float lower, const float bend)
{
    return _sqrt(std::max(0.f, upper * upper + lower * lower + 2.f * upper * lower * cosf(bend)));
}
} // namespace

Fmatrix turn_about(const Fvector& point, const Fvector& axis, const float angle)
{
    Fmatrix turn;
    turn.rotation(axis, angle);
    Fvector moved;
    turn.transform_dir(moved, point);
    turn.c.sub(point, moved);
    return turn;
}

Shape shape_of(const Joints& bind, const float knee_range)
{
    Shape shape;
    const Fvector thigh = from_to(bind.hip.c, bind.knee.c), calf = from_to(bind.knee.c, bind.ankle.c);
    Fvector hinge;
    hinge.crossproduct(thigh, calf);
    const float sine = hinge.magnitude();
    if (sine > 1e-3f * thigh.magnitude() * calf.magnitude())
        Fmatrix().invert(bind.hip).transform_dir(shape.hinge, hinge.mul(1.f / sine));
    shape.most_bent = std::clamp(atan2f(sine, thigh.dotproduct(calf)) + knee_range, g_leg->knee_least, g_leg->knee_most);
    shape.upper = thigh.magnitude();
    shape.lower = calf.magnitude();
    return shape;
}

Reach reach_of(const Shape& shape, const float now)
{
    return {std::min(distance_when_bent(shape.upper, shape.lower, shape.most_bent), now),
        std::max(g_leg->held_within * (shape.upper + shape.lower), now)};
}

float reach(Joints& joints, const Shape& shape, const Fmatrix& goal)
{
    const Fvector thigh = from_to(joints.hip.c, joints.knee.c), calf = from_to(joints.knee.c, joints.ankle.c);
    const float upper = thigh.magnitude(), lower = calf.magnitude(), whole = upper + lower;
    if (upper < nothing || lower < nothing)
        return joints.ankle.c.distance_to(goal.c);

    const Fvector way = from_to(joints.hip.c, goal.c);
    const float now = joints.hip.c.distance_to(joints.ankle.c);
    float distance = way.magnitude();
    const float eased = std::max(g_leg->eased_from * whole, now), left = whole - eased;
    if (distance > eased)
        distance = left > nothing ? eased + left * (1.f - expf((eased - distance) / left)) : eased;
    distance = std::max(distance, std::min(distance_when_bent(upper, lower, shape.most_bent), now));

    // The plane of the bend: the motion's, or the model's where the limb is all but straight.
    const Fvector along = Fvector().mul(thigh, 1.f / upper);
    Fvector hinge;
    joints.hip.transform_dir(hinge, shape.hinge);
    hinge.mad(along, -hinge.dotproduct(along));
    if (hinge.magnitude() < 0.1f)
        hinge = across(along);
    hinge.normalize();
    Fvector axis;
    axis.crossproduct(along, calf).mul(1.f / lower);
    if (const float sine = axis.magnitude(); sine > nothing)
        axis.mul(1.f / sine).lerp(hinge, axis, smooth(g_leg->plane_lost, g_leg->plane_clear, sine));
    else
        axis = hinge;
    if (axis.magnitude() < 0.1f)
        axis = hinge;
    axis.normalize();

    if (_abs(distance - now) > 1e-6f)
    {
        const Fvector side = Fvector().crossproduct(axis, along);
        const float aside = calf.dotproduct(axis);
        const float bend = atan2f(calf.dotproduct(side), calf.dotproduct(along));
        // By the sine of the half, which is exact for a limb that is all but straight.
        const float half = std::clamp((whole - distance) * (whole + distance) / (4.f * upper * lower), 0.f, 1.f);
        const float reached = lower * (1.f - 2.f * half);
        const float beside = 4.f * lower * lower * half * (1.f - half) - aside * aside;
        float to = atan2f(_sqrt(std::max(0.f, beside)), reached);
        // A knee that the motion has bent the wrong way by a trifle comes back through the straight one.
        if (bend < 0.f)
            to *= 2.f * std::clamp((to + bend) / g_leg->plane_clear, 0.f, 1.f) - 1.f;
        const Fmatrix turn = turn_about(joints.knee.c, axis, to - bend);
        joints.knee.mulA_43(turn);
        joints.ankle.mulA_43(turn);
    }

    const Fmatrix swing = arc(joints.hip.c, from_to(joints.hip.c, joints.ankle.c), way, axis, PI);
    joints.hip.mulA_43(swing);
    joints.knee.mulA_43(swing);
    swing.transform_tiny(joints.ankle.c);
    joints.ankle.i = goal.i;
    joints.ankle.j = goal.j;
    joints.ankle.k = goal.k;
    return joints.ankle.c.distance_to(goal.c);
}

void turn_towards(Fmatrix& place, const Fvector& about, const Fvector& from, const Fvector& to, const float most)
{
    place.mulA_43(arc(about, from, to, across(from), most));
}

void Contact::carry(const Fmatrix& place)
{
    const Fmatrix by = Fmatrix().mul_43(place, Fmatrix().invert(ground_place));
    by.transform_tiny(point);
    by.transform_dir(normal);
    ground_place = place;
}

Contact under_sole(const Contact& toe, const Contact& heel, const Contact& side, const Fvector& up)
{
    const Contact* highest = nullptr;
    for (const Contact* contact : {&toe, &heel, &side})
    {
        if (contact->touched && (!highest || from_to(highest->point, contact->point).dotproduct(up) > 0.f))
            highest = contact;
    }
    if (!highest)
        return {};
    Contact whole = *highest;
    if (!toe.touched || !heel.touched || !side.touched)
        return whole;

    const Fvector along = from_to(toe.point, heel.point), aside = from_to(toe.point, side.point);
    Fvector normal = Fvector().crossproduct(along, aside);
    const float area = normal.magnitude();
    if (area < nothing)
        return whole;
    normal.mul((normal.dotproduct(up) < 0.f ? -1.f : 1.f) / area);
    // Pieces of ground that all lean less than the plane over them are steps.
    const float steepest = std::min({toe.normal.dotproduct(up), heel.normal.dotproduct(up), side.normal.dotproduct(up)});
    if (normal.dotproduct(up) < std::max(g_sole->one_step * steepest, g_sole->one_ground))
        return whole;
    whole.normal = normal;
    whole.point = toe.point;
    return whole;
}

Footing Footing::at(const Fmatrix& place) const
{
    const Fmatrix by = Fmatrix().mul_43(place, Fmatrix().invert(ankle));
    Footing there{.ankle = place};
    by.transform_tiny(there.toe, toe);
    by.transform_tiny(there.heel, heel);
    by.transform_tiny(there.side, side);
    return there;
}

Fmatrix lay(const Footing& foot, const Contact& contact, const Fvector& up, const Lay how)
{
    Fmatrix ankle = foot.ankle;
    if (!contact.touched)
        return ankle;

    const SoleRules& rules = *g_sole;
    Fvector sole[] = {foot.toe, foot.heel, foot.side};
    if (how == Lay::Stand)
    {
        // About the middle of the sole: whatever hangs over it, a paw or a claw, the sole stays where it is.
        const Fmatrix tilt = arc(Fvector().lerp(foot.toe, foot.heel, 0.5f), up, contact.normal, across(up), rules.most_tilt);
        ankle.mulA_43(tilt);
        for (Fvector& point : sole)
            tilt.transform_tiny(point);
    }
    float height = FLT_MAX;
    for (const Fvector& point : sole)
        height = std::min(height, height_over(contact, point));
    if (how == Lay::Clear && height >= 0.f)
        return ankle;

    // Where up runs along the ground the foot also moves away from it.
    Fvector along = up;
    float climb = contact.normal.dotproduct(along);
    if (climb < rules.least_climb)
    {
        along.mad(contact.normal, rules.least_climb - climb);
        climb = rules.least_climb;
    }
    ankle.c.mad(along, std::clamp(-height / climb, -rules.most_lift, rules.most_lift));
    return ankle;
}

void clear_toe(Fmatrix& toe, const Fvector& tip, const Contact& contact)
{
    if (!contact.touched)
        return;
    Fvector end;
    toe.transform_tiny(end, tip);
    const Fvector arm = from_to(toe.c, end);
    const float length = arm.magnitude();
    if (length < nothing || height_over(contact, end) >= 0.f)
        return;
    const float now = acosf(std::clamp(arm.dotproduct(contact.normal) / length, -1.f, 1.f));
    const float free = acosf(std::clamp(-height_over(contact, toe.c) / length, -1.f, 1.f));
    if (now > free)
        turn_towards(toe, toe.c, arm, contact.normal, std::min(now - free, g_sole->most_toe_bend));
}

float raise_heel(Fmatrix& ankle, const Fvector& about, const Fvector& hip, const float longest, const float most)
{
    if (ankle.c.distance_to(hip) <= longest)
        return 0.f;
    const Fvector foot = from_to(about, ankle.c), way = from_to(about, hip);
    const float length = foot.magnitude(), distance = way.magnitude();
    if (length < nothing || distance < nothing)
        return 0.f;
    // The triangle of the hip, the point the foot stands on and the ankle, as it is and as it has to be.
    const float is = acosf(std::clamp(foot.dotproduct(way) / (length * distance), -1.f, 1.f));
    const float must = acosf(std::clamp(
        (length * length + distance * distance - longest * longest) / (2.f * length * distance), -1.f, 1.f));
    const float angle = std::clamp(is - must, 0.f, most);
    turn_towards(ankle, about, foot, way, angle);
    return angle;
}

void Stride::follow(const Stride& wanted, const float seconds)
{
    // Only the line counts, so one that is taken for another turns by a right angle at most.
    if (const float same = way.dotproduct(wanted.way); same == 0.f && way.square_magnitude() < 0.5f)
        way = wanted.way;
    else if (wanted.way.square_magnitude() > 0.5f)
        way.lerp(way, Fvector().mul(wanted.way, same < 0.f ? -1.f : 1.f), springs::share(g_stride->turns, seconds)).normalize();
    turn += (wanted.turn - turn) * springs::share(g_stride->turns, seconds);
    stretch += (wanted.stretch - stretch) * springs::share(g_stride->stretches, seconds);
}

Stride stride_of(const Fvector& motion, const Fvector& body, const Fvector& up, const float most_turn)
{
    const StrideRules& rules = *g_stride;
    Stride stride;
    const Fvector feet = across_up(motion, up), goes = across_up(body, up);
    const float speed = feet.magnitude(), pace = goes.magnitude();
    if (speed < rules.least_speed)
        return stride;
    stride.way.mul(feet, 1.f / speed);
    if (pace <= rules.body_begins)
        return stride;
    const float angle = angle_between(stride.way, goes, up);
    const float share = std::min(smooth(rules.body_begins, rules.body_goes, pace),
        1.f - smooth(rules.lost_from, rules.lost_at, _abs(angle)));
    stride.turn = std::clamp(angle, -most_turn, most_turn) * share;
    const float along = goes.dotproduct(turned_about(stride.way, up, stride.turn)) / speed;
    stride.stretch = 1.f + (std::clamp(along, gait::g_pace->least_stride, gait::g_pace->most_stride) - 1.f) * share;
    return stride;
}

Fvector stepped(const Stride& stride, const Fvector& hip, const Fvector& ankle, const Fvector& up, const float turned)
{
    const Fvector way = from_to(hip, ankle);
    Fvector flat = turned_about(across_up(way, up), up, stride.turn - turned);
    const Fvector along = turned_about(stride.way, up, stride.turn);
    flat.mad(along, flat.dotproduct(along) * (stride.stretch - 1.f));
    return Fvector().add(hip, flat).mad(up, way.dotproduct(up));
}

Footing Foot::motion_before(const Contact& contact) const
{
    if (!contact.touched || !m_contact.touched || !contact.ground || contact.ground != m_contact.ground)
        return m_motion;
    const Fmatrix carried = Fmatrix().mul_43(contact.ground_place, Fmatrix().invert(m_contact.ground_place));
    return m_motion.at(Fmatrix().mul_43(carried, m_motion.ankle));
}

// How the motion has the foot over the ground now, whatever is shown of it.
void Foot::watch(const Frame& frame)
{
    if (m_known)
    {
        const Footing before = motion_before(frame.contact);
        const Fvector moved = across_up(from_to(before.toe, frame.motion.toe), frame.up);
        if (moved.magnitude() > g_foot->most_aside + g_foot->most_speed * frame.passed)
            forget();
        else if (frame.passed > nothing)
        {
            const float share = springs::share(g_foot->motion_felt, frame.passed);
            m_way.lerp(m_way, Fvector().mul(moved, 1.f / frame.passed), share);
            const float turned = turn_between(before.ankle, frame.motion.ankle).dotproduct(frame.up);
            m_spin += (turned / frame.passed - m_spin) * share;
        }
    }
    m_motion = frame.motion;
}

// Whether the answer is another one than that of the last frame, and not because the ground moves as a whole.
bool Foot::other_ground(const Contact& contact, const Fvector& at, const Fvector& up) const
{
    if (contact.touched != m_contact.touched || contact.ground != m_contact.ground)
        return true;
    if (!contact.touched)
        return false;
    Contact before = m_contact;
    before.carry(contact.ground_place);
    const auto height = [&](const Contact& ground) {
        return height_over(ground, at) / std::max(ground.normal.dotproduct(up), 0.5f);
    };
    return before.normal.dotproduct(contact.normal) < g_foot->same_lean ||
        _abs(height(before) - height(contact)) > g_foot->same_height;
}

// Where the motion will have the foot if it goes on over the ground as it goes now.
Footing Foot::ahead(const Footing& motion, const Fvector& up, const float seconds) const
{
    Fvector way = Fvector().mul(m_way, seconds);
    if (const float length = way.magnitude(); length > g_step->most_ahead)
        way.mul(g_step->most_ahead / length);
    Fmatrix there = motion.ankle;
    there.mulA_43(turn_about(motion.toe, up, std::clamp(m_spin * seconds, -g_step->most_turn, g_step->most_turn)));
    there.c.add(way);
    return motion.at(there);
}

// The ankle and the toe where the motion lands them now, taken to where the foot stands. It turns no farther than it can
// on its ball.
Foot::Held Foot::held(const Fmatrix& laid, const Fvector& toe, const Contact& contact) const
{
    // The part of the turn that is about the normal of the ground.
    const Fvector turn = turn_between(laid, Fmatrix().mul_43(contact.ground_place, m_stand));
    const float angle = turn.magnitude();
    const float about = angle > nothing ? turn.dotproduct(contact.normal) / angle : 0.f;
    const float twist = 2.f * atanf(tanf(0.5f * std::min(angle, 3.f)) * about);

    Held found{.place = laid, .twist = twist};
    Fvector toe_must, toe_is;
    contact.ground_place.transform_tiny(toe_must, m_toe);
    const Fmatrix by = turn_about(laid.c, contact.normal, std::clamp(twist, -g_foot->most_pivot, g_foot->most_pivot));
    found.place.mulA_43(by);
    by.transform_tiny(toe_is, toe);
    const Fvector way = across_up(from_to(toe_is, toe_must), contact.normal);
    found.strays = way.magnitude();
    found.place.c.add(way);
    return found;
}

Footing Foot::asks_at(const Footing& motion, const Fvector& up) const
{
    switch (m_state)
    {
    case State::Stands: return motion.at(held(motion.ankle, motion.toe, m_contact).place);
    case State::Steps: return ahead(motion, up, std::max(0.f, m_steps_for - m_stepped));
    default: return motion;
    }
}

void Foot::put_down(const Contact& contact, const Fmatrix& ankle, const Fvector& toe)
{
    const Fmatrix to_ground = Fmatrix().invert(contact.ground_place);
    m_state = State::Stands;
    m_stand.mul_43(to_ground, ankle);
    to_ground.transform_tiny(m_toe, toe);
    m_stood = 0.f;
    // Two feet and two creatures do not shift their weight in step.
    m_chance = (m_chance ^ std::bit_cast<u32>(ankle.c.x)) * 1664525u + 1013904223u;
    const Fvector2& between = g_foot->stands_for;
    m_stands_for = between.x + (between.y - between.x) * float(m_chance >> 16) / 65535.f;
}

void Foot::begin_step(const Frame& frame, const Fmatrix& from)
{
    const OwnStep& rules = *g_step;
    const float scale = frame.leg / gait::g_usual_leg->length;
    const Footing to = ahead(frame.motion, frame.up, rules.seconds.x);
    const float way = across_up(from_to(frame.motion.at(from).toe, to.toe), frame.up).magnitude() / scale;
    const float turn = _abs(turn_between(from, to.ankle).dotproduct(frame.up));
    m_state = State::Steps;
    m_laid = false;
    m_from.mul_43(Fmatrix().invert(frame.contact.ground_place), from);
    m_stepped = 0.f;
    m_steps_for = std::clamp(rules.seconds_from + rules.seconds_by_way * way + rules.seconds_by_turn * turn, rules.seconds.x,
        rules.seconds.y);
    m_raised = scale *
        std::clamp(rules.raise_from + rules.raise_by_way * way + rules.raise_by_turn * turn, rules.raise.x, rules.raise.y);
    m_aside = m_turned = {};
    m_waits = m_redirected = false;
}

// A step of its own, on its way to where the motion will have the foot when it comes down.
Fmatrix Foot::step(const Frame& frame, const Contact& contact)
{
    m_lands = lay(ahead(frame.motion, frame.up, std::max(0.f, m_steps_for - m_stepped)), contact, frame.up, Lay::Stand);
    const float way = std::clamp(m_stepped / m_steps_for, 0.f, 1.f), share = way * way * (3.f - 2.f * way);
    Fmatrix shown = Fmatrix().mul_43(contact.ground_place, m_from);
    const Fvector from = shown.c;
    turn_in_place(shown, turn_between(shown, m_lands), share);
    shown.c.lerp(from, m_lands.c, share).mad(frame.up, m_raised * 4.f * way * (1.f - way));
    return shown;
}

// Where the foot has to be, by what it does now.
Fmatrix Foot::base(const Frame& frame, const Contact& contact)
{
    if (m_state == State::Steps)
        return step(frame, contact);
    const bool on_ground = m_state == State::Stands || m_laid;
    const Fmatrix laid = lay(frame.motion, contact, frame.up, on_ground ? Lay::Stand : Lay::Clear);
    return m_state == State::Stands ? held(laid, frame.motion.at(laid).toe, contact).place : laid;
}

// And where it is shown, on its way there.
Fmatrix Foot::aside(const Fmatrix& there) const
{
    const float way = g_foot->shrink_speed * m_shrinks, share = (1.f + way) * expf(-way);
    Fmatrix shown = there;
    turn_in_place(shown, m_turned, share);
    shown.c.mad(m_aside, share);
    return shown;
}

Fmatrix Foot::place(const Frame& frame)
{
    watch(frame);
    const Contact& contact = frame.contact;
    const FootRules& rules = *g_foot;
    const float scale = frame.leg / gait::g_usual_leg->length, most = rules.most_strays * scale, pace = m_way.magnitude();
    const bool first = !m_known, down = frame.step && contact.touched && pace <= frame.swift;
    m_shrinks += frame.passed;
    m_strain = 0.f;

    // Whatever changes, the foot goes on from where it would be shown now if nothing had.
    bool changes = false;
    Fmatrix shown = Fidentity;
    const auto change = [&]
    {
        if (changes)
            return;
        changes = true;
        Contact before = first ? contact : m_contact;
        if (contact.touched && contact.ground == before.ground)
            before.carry(contact.ground_place);
        shown = aside(base(frame, before));
    };

    if (m_state == State::Steps)
        m_stepped += frame.passed;
    if (!first)
    {
        Fvector at = frame.motion.toe;
        if (m_state == State::Stands)
            m_contact.ground_place.transform_tiny(at, m_toe);
        if (other_ground(contact, at, frame.up))
            change();
    }

    switch (m_state)
    {
    case State::Stands:
    {
        if (!down || frame.lift > rules.leaves_over * scale)
        {
            change();
            m_state = State::Goes;
            m_laid = false;
            break;
        }
        // It stands on another thing now, in the same place.
        if (contact.ground != m_contact.ground)
        {
            const Fmatrix to_ground = Fmatrix().mul_43(Fmatrix().invert(contact.ground_place), m_contact.ground_place);
            m_stand.mulA_43(to_ground);
            to_ground.transform_tiny(m_toe);
        }
        m_stood += frame.passed;
        const Fmatrix laid = lay(frame.motion, contact, frame.up, Lay::Stand);
        const Held stand = held(laid, frame.motion.at(laid).toe, contact);
        const float twist = _abs(stand.twist);
        m_strain = std::max(stand.strays / most, twist / rules.most_twist);
        const float meets = frame.rests ? rules.caught_on_the_spot : rules.caught;
        const bool leaves = stand.strays > most || (frame.out_of_reach && stand.strays > rules.strays_too * most);
        m_waits = leaves && !frame.may_leave && (frame.rests || (m_waits && stand.strays < rules.waits_to * most));
        const bool away = leaves && !m_waits;
        const bool settles = pace < rules.still &&
            (stand.strays > rules.settles_from * most || twist > rules.settles_twist ||
                (m_stood > m_stands_for &&
                    (stand.strays > rules.settles_later * most || twist > rules.settles_twist_later)));
        // One that its motion lifts soon leaves the ground a little earlier. Dragged is only what no step can catch.
        if (away && frame.stays && pace >= meets)
        {
            change();
            m_state = State::Goes;
            m_laid = m_spent = true;
        }
        else if (away || (frame.rests && frame.may_step && pace < meets && (settles || twist > rules.most_twist)))
        {
            change();
            begin_step(frame, shown);
        }
        else if (twist > rules.most_pivot)
            m_stand.mul_43(Fmatrix().invert(contact.ground_place), stand.place);
        break;
    }
    case State::Steps:
        if (!down)
        {
            change();
            m_state = State::Goes;
            m_laid = false;
        }
        else if (m_stepped >= m_steps_for)
        {
            const Fmatrix laid = lay(frame.motion, contact, frame.up, Lay::Stand);
            put_down(contact, laid, frame.motion.at(laid).toe);
        }
        else if (changes)
        {
            const float left = m_steps_for - m_stepped, raised = m_raised * left / m_steps_for;
            // Time for a turn of the way is given once, so that ground that changes at every step of it does not keep it up.
            const bool again = m_redirected;
            begin_step(frame, shown);
            m_steps_for = again ? left : std::max(left, g_step->turned_least * g_step->seconds.x);
            m_raised = raised;
            m_redirected = true;
        }
        break;
    case State::Goes:
    {
        const bool laid = down && frame.lift < (m_laid ? rules.leaves_over : rules.lands_under) * scale;
        if (laid != m_laid)
            change();
        m_laid = laid;
        if (!frame.step)
            m_spent = false;
        if (laid && pace < frame.slow && (!m_spent || m_shrinks > rules.waits))
        {
            change();
            const Fmatrix there = first ? lay(frame.motion, contact, frame.up, Lay::Stand) : shown;
            put_down(contact, there, frame.motion.at(there).toe);
            m_laid = m_spent = false;
        }
        else if (laid && frame.rests && frame.may_leave && !first && pace < rules.caught_on_the_spot)
        {
            // The body has stopped, and the motion still brings the foot to where it will stand.
            change();
            begin_step(frame, shown);
            m_spent = false;
        }
        break;
    }
    }

    const Fmatrix must = base(frame, contact);
    if (first)
        m_aside = m_turned = {};
    else if (changes && m_state != State::Steps)
    {
        m_aside = from_to(must.c, shown.c);
        m_turned = turn_between(must, shown);
        m_shrinks = 0.f;
        if (m_aside.magnitude() > rules.most_aside)
            m_aside = m_turned = {};
    }
    m_contact = contact;
    m_known = true;
    return aside(must);
}

Stance stance_of(const Fvector& hip, const Fvector& motion, const Fvector& goal, const Fvector& up, const Shape& shape,
    const float now, const float foot)
{
    const float length = shape.length();
    const float longest = std::max(now, std::min(0.5f * (now + length), g_leg->held_within * length));
    const float shortest = reach_of(shape, now).shortest, heel = g_body->heel_share;

    Fvector stands = goal;
    const Fvector aside = across_up(from_to(goal, motion), up);
    if (const float distance = aside.magnitude(); distance > nothing)
        stands.mad(aside, heel * std::min(distance, foot) / distance);

    const Fvector way = from_to(hip, stands);
    const float height = way.dotproduct(up), beside = across_up(way, up).magnitude();
    const float beside_motion = across_up(from_to(hip, motion), up).magnitude();
    // A leg that has to go far aside raises the heel rather than take the body down with it.
    const float over = std::max(0.f, -height - heel * foot);
    const auto with = [&](const float leg)
    {
        const float farthest = std::max(beside_motion, _sqrt(std::max(0.f, leg * leg - over * over)));
        const float distance = std::min(beside, farthest);
        return height + _sqrt(std::max(0.f, leg * leg - distance * distance));
    };
    Stance stance{.wanted = with(now)};
    stance.most = std::max(stance.wanted, with(longest));
    stance.least = height + _sqrt(std::max(0.f, shortest * shortest - beside * beside));
    return stance;
}

float body_offset(const std::span<const Stance> legs)
{
    if (legs.empty())
        return 0.f;
    float lowest = FLT_MAX, sum = 0.f, most = FLT_MAX, least = -FLT_MAX;
    for (const Stance& leg : legs)
    {
        lowest = std::min(lowest, leg.wanted);
        sum += leg.wanted;
        most = std::min(most, leg.most);
        least = std::max(least, leg.least);
    }
    // From the lowest wish towards the middle one, ever slower as the lowest leg comes to its end.
    const float middle = sum / float(legs.size()) - lowest, room = most - lowest;
    if (middle > nothing && room > nothing)
        lowest += middle * room / (middle + room);
    return std::clamp(std::max(std::min(lowest, most), least), -g_sole->most_lift, g_sole->most_lift);
}

void Drift::follow(const float target, const float within, const float passed)
{
    // A spring without a swing: nine tenths of the way are behind when the time is over.
    const float rate = std::clamp(4.f / std::max(within, 0.01f), g_foot->shrink_least, g_foot->shrink_speed);
    const float away = m_now - target, pull = m_speed + rate * away, rest = expf(-rate * passed);
    m_now = target + (away + pull * passed) * rest;
    m_speed = (m_speed - rate * pull * passed) * rest;
}

void Course::reset(const Fmatrix& place, const float now)
{
    *this = {};
    m_place = place;
    m_since = now;
}

float Course::follow(const Fmatrix& place, const Fvector& up, const float now)
{
    const BodyRules& rules = *g_body;
    const float passed = now - m_since;
    if (passed < 1e-4f)
    {
        m_place = place;
        return 0.f;
    }
    Fvector speed = from_to(m_place.c, place.c).mul(1.f / passed);
    const Fvector spin = turn_between(m_place, place).mul(1.f / passed);
    m_place = place;
    m_since = now;
    if (speed.magnitude() > rules.course_most_speed)
    {
        m_velocity = m_spin = m_pull = {};
        m_known = m_leapt = false;
        return 0.f;
    }
    if (!m_known)
    {
        m_velocity = speed;
        m_spin = spin;
        m_known = true;
        return 0.f;
    }

    // One leap is a stair. Two in a row are the speed the body has now.
    const float leap = (speed.dotproduct(up) - m_velocity.dotproduct(up)) * passed;
    const bool leaps = _abs(leap) > std::max(rules.leap_least, rules.leap_speed * passed);
    const float stair = leaps && !m_leapt && _abs(leap) < rules.leap_most ? leap : 0.f;
    m_leapt = leaps;
    speed.mad(up, -stair / passed);

    const Fvector before = m_velocity;
    const float share = springs::share(rules.course_felt, passed);
    m_velocity.lerp(before, speed, share);
    m_spin.lerp(m_spin, spin, share);
    const Fvector pull = from_to(before, m_velocity).mul(1.f / passed);
    m_pull.lerp(m_pull, pull, springs::share(rules.course_bend_felt, passed));
    return stair;
}

Fmatrix Course::after(const float seconds) const
{
    Fmatrix place = m_place;
    turn_in_place(place, m_spin, seconds);
    const float speed = m_velocity.magnitude();
    if (speed < nothing)
        return place;
    Fvector pull = m_pull;
    if (const float strength = pull.magnitude(); strength > g_body->course_most_pull)
        pull.mul(g_body->course_most_pull / strength);
    // One that slows down goes no farther than to where it stands still.
    const float slows = -pull.dotproduct(m_velocity) / speed;
    const float goes = slows > nothing ? std::min(seconds, speed / slows) : seconds;
    const float bends = std::min(goes, g_body->course_bends_for);
    place.c.mad(m_velocity, goes).mad(pull, bends * (goes - 0.5f * bends));
    return place;
}
} // namespace limbs
