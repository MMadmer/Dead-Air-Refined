// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Limbs.h"

#include <algorithm>
#include <bit>
#include <cfloat>
#include <cmath>

namespace limbs
{
namespace
{
constexpr float nothing = 1e-5f;

// The bones: the share of the reach from which it is given out slower, and the one the body is moved for.
constexpr float eased_from = 0.97f;
constexpr float held_within = 0.98f;
// The least and the most a knee may be allowed to bend, whatever the model says.
constexpr float knee_least = 60.f * PI / 180.f, knee_most = 165.f * PI / 180.f;
// The sine of the bend under which the bones no longer tell the plane they bend in, and from which they alone do.
constexpr float plane_lost = 0.035f, plane_clear = 0.14f;

// The foot.
// The cosines of the lean a foot takes across an edge between two flat pieces of ground, and across any.
constexpr float one_step = 0.97f, one_ground = 0.66f;
constexpr float most_tilt = PI / 6.f;
constexpr float most_lift = 0.5f;
constexpr float least_climb = 0.9f; // how much of the way up leads away from the ground
constexpr float most_toe_bend = PI / 4.f;
constexpr float stand_strays = 0.3f, stand_twists = PI / 4.f; // the stand is given up at once
constexpr float stand_worn = 0.01f; // it is renewed when its time is over
constexpr float stands_at_least = 0.5f, stands_at_most = 1.2f; // seconds
constexpr float shrink_speed = 25.f; // of the way between two places of the foot, per second
constexpr float most_aside = 1.f;

Fvector from_to(const Fvector& from, const Fvector& to) { return Fvector().sub(to, from); }

// The motion of space that turns it about this point.
Fmatrix turn_about(const Fvector& point, const Fvector& axis, const float angle)
{
    Fmatrix turn;
    turn.rotation(axis, angle);
    Fvector moved;
    turn.transform_dir(moved, point);
    turn.c.sub(point, moved);
    return turn;
}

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

float distance_when_bent(const float upper, const float lower, const float bend)
{
    return _sqrt(std::max(0.f, upper * upper + lower * lower + 2.f * upper * lower * cosf(bend)));
}
} // namespace

Shape shape_of(const Joints& bind, const float knee_range)
{
    Shape shape;
    const Fvector thigh = from_to(bind.hip.c, bind.knee.c), calf = from_to(bind.knee.c, bind.ankle.c);
    Fvector hinge;
    hinge.crossproduct(thigh, calf);
    const float sine = hinge.magnitude();
    if (sine > 1e-3f * thigh.magnitude() * calf.magnitude())
        Fmatrix().invert(bind.hip).transform_dir(shape.hinge, hinge.mul(1.f / sine));
    shape.most_bent = std::clamp(atan2f(sine, thigh.dotproduct(calf)) + knee_range, knee_least, knee_most);
    shape.upper = thigh.magnitude();
    shape.lower = calf.magnitude();
    return shape;
}

Reach reach_of(const Shape& shape, const float now)
{
    return {std::min(distance_when_bent(shape.upper, shape.lower, shape.most_bent), now),
        std::max(held_within * (shape.upper + shape.lower), now)};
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
    const float eased = std::max(eased_from * whole, now), left = whole - eased;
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
        axis.mul(1.f / sine).lerp(hinge, axis, smooth(plane_lost, plane_clear, sine));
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
            to *= 2.f * std::clamp((to + bend) / plane_clear, 0.f, 1.f) - 1.f;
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
    if (normal.dotproduct(up) < std::max(one_step * steepest, one_ground))
        return whole;
    whole.normal = normal;
    whole.point = toe.point;
    return whole;
}

Fmatrix lay(const Footing& foot, const Contact& contact, const Fvector& up, const Lay how)
{
    Fmatrix ankle = foot.ankle;
    if (!contact.touched)
        return ankle;

    Fvector sole[] = {foot.toe, foot.heel, foot.side};
    if (how == Lay::Stand)
    {
        const Fmatrix tilt = arc(ankle.c, up, contact.normal, across(up), most_tilt);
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
    if (climb < least_climb)
    {
        along.mad(contact.normal, least_climb - climb);
        climb = least_climb;
    }
    ankle.c.mad(along, std::clamp(-height / climb, -most_lift, most_lift));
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
        turn_towards(toe, toe.c, arm, contact.normal, std::min(now - free, most_toe_bend));
}

void Foot::put_down(const Contact& contact, const Fmatrix& ankle, const Fvector& toe)
{
    const Fmatrix to_ground = Fmatrix().invert(contact.ground_place);
    m_ground = contact.ground;
    m_stand.mul_43(to_ground, ankle);
    to_ground.transform_tiny(m_toe, toe);
    m_stood = 0.f;
    // Two feet and two creatures do not shift their weight in step.
    m_chance = (m_chance ^ std::bit_cast<u32>(ankle.c.x)) * 1664525u + 1013904223u;
    m_stands_for = stands_at_least + (stands_at_most - stands_at_least) * float(m_chance >> 16) / 65535.f;
}

// Takes the ankle and the toe where the motion lands them now. False when they are too far from the stand.
bool Foot::hold(const Contact& contact, Fmatrix& ankle, const Fvector& toe) const
{
    if (!m_held || m_ground != contact.ground)
        return false;
    // The part of the turn that is about the normal of the ground.
    const Fvector turn = turn_between(ankle, Fmatrix().mul_43(contact.ground_place, m_stand));
    const float angle = turn.magnitude();
    const float about = angle > nothing ? turn.dotproduct(contact.normal) / angle : 0.f;
    const float twist = 2.f * atanf(tanf(0.5f * std::min(angle, 3.f)) * about);

    Fmatrix held = ankle;
    Fvector stands, turned;
    contact.ground_place.transform_tiny(stands, m_toe);
    const Fmatrix by = turn_about(ankle.c, contact.normal, twist);
    held.mulA_43(by);
    by.transform_tiny(turned, toe);
    Fvector aside = from_to(turned, stands);
    aside.mad(contact.normal, -aside.dotproduct(contact.normal));

    const float strays = aside.magnitude(), twists = _abs(twist);
    if (strays > stand_strays || twists > stand_twists ||
        (m_stood > m_stands_for && (strays > stand_worn || twists > stand_worn)))
        return false;
    ankle = held;
    ankle.c.add(aside);
    return true;
}

Fmatrix Foot::place(const Frame& frame)
{
    const Contact& contact = frame.contact;
    const bool stands = frame.step && contact.touched, glued = stands && frame.glue;
    Fmatrix place = lay(frame.motion, contact, frame.up, stands ? Lay::Stand : Lay::Clear);
    bool holds = false;
    if (glued)
    {
        Fvector toe;
        Fmatrix().mul_43(place, Fmatrix().invert(frame.motion.ankle)).transform_tiny(toe, frame.motion.toe);
        m_stood += frame.passed;
        holds = hold(contact, place, toe);
        if (!holds)
            put_down(contact, place, toe);
    }

    if (stands != m_stands || (m_held && !holds))
    {
        m_aside = from_to(place.c, m_shown.c);
        m_turned = turn_between(place, m_shown);
        m_shrinks = 0.f;
        if (!m_known || m_aside.magnitude() > most_aside)
            m_aside = m_turned = {};
    }
    else
        m_shrinks += frame.passed;

    const float way = shrink_speed * m_shrinks, share = (1.f + way) * expf(-way);
    turn_in_place(place, m_turned, share);
    place.c.mad(m_aside, share);
    m_known = true;
    m_stands = stands;
    m_held = glued;
    m_shown = place;
    return place;
}

Span span_of(const Fvector& hip, const Fvector& goal, const Fvector& up, const Reach& reach)
{
    const Fvector way = from_to(hip, goal);
    const float height = way.dotproduct(up);
    const float aside = std::max(0.f, way.square_magnitude() - height * height);
    const auto over = [aside](const float length) { return _sqrt(std::max(0.f, length * length - aside)); };
    return {height + over(reach.shortest), height + over(reach.longest)};
}

float body_offset(const std::span<const Span> limbs)
{
    float lowest = -FLT_MAX, highest = FLT_MAX;
    for (const Span& limb : limbs)
    {
        lowest = std::max(lowest, limb.lowest);
        highest = std::min(highest, limb.highest);
    }
    return std::clamp(std::min(std::max(0.f, lowest), highest), -most_lift, most_lift);
}

void Drift::follow(const float target, const float within, const float passed)
{
    // A spring without a swing: nine tenths of the way are behind when the time is over.
    const float rate = std::clamp(4.f / std::max(within, 0.01f), 2.f, shrink_speed);
    const float away = m_now - target, pull = m_speed + rate * away, rest = expf(-rate * passed);
    m_now = target + (away + pull * passed) * rest;
    m_speed = (m_speed - rate * pull * passed) * rest;
}

void Course::reset(const Fmatrix& place, const float now)
{
    *this = {};
    m_place = m_from = place;
    m_since = now;
}

void Course::follow(const Fmatrix& place, const float now)
{
    m_place = place;
    const float passed = now - m_since;
    if (passed < 0.05f)
        return;
    m_velocity = from_to(m_from.c, place.c).mul(1.f / passed);
    m_spin = turn_between(m_from, place).mul(1.f / passed);
    // It was moved, it did not go.
    if (m_velocity.magnitude() > 50.f)
        m_velocity = m_spin = {};
    m_from = place;
    m_since = now;
}

Fmatrix Course::after(const float seconds) const
{
    Fmatrix place = m_place;
    turn_in_place(place, m_spin, seconds);
    place.c.mad(m_velocity, seconds);
    return place;
}
} // namespace limbs
