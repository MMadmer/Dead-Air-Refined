// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/ObstacleMotion.h"

using motion::rises;

namespace
{
constexpr float ankle = 0.1f; // over the sole
constexpr float on_ground = 0.03f; // metres over it a foot still stands
constexpr float goes_along = 0.1f; // seconds after it left the ground a foot goes with the body
constexpr float lands_behind = 0.3f; // metres behind the far edge the nearest a foot comes down
constexpr float hand_lets_go = 0.35f; // metres off the top a hand goes with the body again
constexpr float under_ceiling = 0.16f; // metres the eye stays under what is over the obstacle
constexpr float stays_low = 0.55f; // from this share on the way he gets up is shortened
constexpr float latest = 0.12f; // of the motion may be left out at its beginning
} // namespace

bool ObstacleMotion::Load(const CInifile& settings, pcstr section)
{
    m_motion = {};
    BodyMotion motion;
    if (!motion.Load(settings, section))
        return false;
    m_top = settings.read_if_exists<float>(section, "top", 0.f);
    m_depth = settings.read_if_exists<float>(section, "depth", 0.f);
    m_goes_over = settings.line_exist(section, "deepest");
    if (m_top <= 0.f || (m_goes_over && m_depth <= 0.f) || motion.First(BodyMotion::Travel) >= 0.f)
    {
        Msg("! [%s] the motion has no top, no depth or no way to the obstacle", section);
        return false;
    }
    m_motion = std::move(motion);
    for (const BodyPose::Side side : {BodyPose::Left, BodyPose::Right})
    {
        const Step step = m_steps[side] = StepOf(side);
        if (step.arrives < 1.f && (!m_goes_over || step.passes < 1.f))
            continue;
        Msg("! [%s] the %s foot does not get %s", section, side == BodyPose::Left ? "left" : "right",
            m_goes_over ? "over the obstacle" : "onto the obstacle");
        m_motion = {};
        return false;
    }
    const float lands = _min(m_steps[BodyPose::Left].lands, m_steps[BodyPose::Right].lands);
    m_landed = (m_motion.Value(BodyMotion::Travel, m_motion.At(lands)) + m_motion.Last(BodyMotion::Travel)) * 0.5f;
    return true;
}

ObstacleMotion::Step ObstacleMotion::StepOf(BodyPose::Side side) const
{
    constexpr u32 parts = 200;
    Step step;
    for (u32 i = 0; i <= parts; ++i)
    {
        const float share = float(i) / float(parts);
        const Fvector foot = Written(share).feet[side].place;
        const bool stands = foot.y < ankle + on_ground;
        if (step.arrives == 1.f)
        {
            if (foot.z >= 0.f)
                step.arrives = share;
            else if (stands)
                step.leaves = share;
        }
        else if (m_goes_over && step.passes == 1.f && foot.z > m_depth)
            step.passes = share;
        else if (step.passes < 1.f && stands)
        {
            step.lands = share;
            break;
        }
    }
    return step;
}

float ObstacleMotion::Enters(float distance) const
{
    constexpr u32 parts = 24;
    float share = 0.f;
    for (u32 i = 1; i <= parts; ++i)
    {
        const float next = latest * float(i) / float(parts);
        if (m_motion.Value(BodyMotion::Travel, m_motion.At(next)) > -distance)
            break;
        share = next;
    }
    return share;
}

float ObstacleMotion::Seconds(const Place& place) const
{
    // As a throw up and a fall do.
    const float up = _sqrt(place.top / m_top);
    const float down = m_goes_over ? _sqrt(_max(place.top - place.beyond, 0.f) / m_top) : up;
    const float farther = _max(place.distance / Distance() - 1.f, 0.f);
    constexpr float least = 0.9f;
    return m_motion.Seconds() * _max((up + down) * 0.5f, least) * (1.f + 0.5f * farther);
}

float ObstacleMotion::OnTop(const Place& place) const
{
    const float end = m_motion.Last(BodyMotion::Travel);
    return end > 0.f ? clampr((place.depth - from_far_edge) / end, 0.f, 1.f) : 1.f;
}

float ObstacleMotion::WayOf(float way, const Place& place) const
{
    // It begins where he stands, though a part of it is left out.
    if (way < 0.f)
        return place.distance * (1.f - way / m_motion.Value(BodyMotion::Travel, m_motion.At(place.entered)));
    if (!m_goes_over)
        return place.distance + way * OnTop(place);
    // Over what is deeper he goes farther, from the near edge until behind the far one.
    return place.distance + way + (place.depth - m_depth) * clampr(way / (m_depth + lands_behind), 0.f, 1.f);
}

float ObstacleMotion::Risen(const BodyMotion::Span& at, const Place& place) const
{
    const float entry = _min(m_motion.Value(BodyMotion::Stage, m_motion.At(place.entered)), 0.9f);
    return clampr((m_motion.Value(BodyMotion::Stage, at) - entry) / (1.f - entry), 0.f, 1.f);
}

Fvector ObstacleMotion::Moved(const BodyMotion::Span& at, const Place& place) const
{
    const float travel = m_motion.Value(BodyMotion::Travel, at);
    const float risen = Risen(at, place);
    const float down = m_goes_over ? rises(travel, m_depth, m_landed) : 0.f;
    const float begun = m_motion.Value(BodyMotion::Rise, m_motion.At(place.entered)) * (1.f - risen);
    return {0.f, risen * (1.f - down) * (place.top - m_top) + down * place.beyond - begun, WayOf(travel, place) - travel};
}

Fvector ObstacleMotion::FootAt(const Fvector& foot, const Step& step, float share, float risen, const Place& place) const
{
    const float leaves = _max(step.leaves, place.entered);
    const float off = rises(share, leaves, _min(leaves + goes_along / Seconds(), step.arrives));
    const float up = _max(risen, rises(share, leaves, step.arrives));
    const float down = m_goes_over ? rises(share, step.passes, step.lands) : 0.f;
    const float height = foot.y + off * (up * (1.f - down) * (place.top - m_top) + down * place.beyond);
    const float ground = foot.z > m_depth && m_goes_over ? place.beyond : 0.f;
    return {foot.x, _max(height, ground + ankle), WayOf(foot.z, place)};
}

Fvector ObstacleMotion::Feet(float share, const Place& place) const
{
    const BodyMotion::Span at = m_motion.At(share);
    return Fvector{0.f, m_motion.Value(BodyMotion::Rise, at), m_motion.Value(BodyMotion::Travel, at)}.add(Moved(at, place));
}

BodyPose ObstacleMotion::At(float share, const Place& place) const
{
    const BodyMotion::Span at = m_motion.At(share);
    BodyPose pose = m_motion.Pose(at);
    const float stage = m_motion.Value(BodyMotion::Stage, at);
    const Fvector moved = Moved(at, place);

    const float risen = Risen(at, place);
    for (const BodyPose::Side side : {BodyPose::Left, BodyPose::Right})
        pose.feet[side].place = FootAt(pose.feet[side].place, m_steps[side], share, risen, place);
    for (Fvector& hand : pose.hands)
    {
        const float held_at = hand.z < 0.f ? WayOf(hand.z, place) : place.distance + _min(hand.z, place.depth);
        const Fvector held{hand.x, hand.y - m_top + place.top, held_at};
        const float off = _max(_abs(hand.y - m_top), -hand.z);
        const float holds = 1.f - rises(off, 0.06f, hand_lets_go);
        hand.add(moved);
        hand.lerp(hand, held, holds);
    }
    pose.eye.place.add(moved);
    pose.hips.place.add(moved);

    // Under a beam, and where he may not stand up.
    float lower = 0.f;
    if (stage > 0.5f && stage < 1.9f)
        lower = _max(pose.eye.place.y - (place.top + place.headroom - under_ceiling), 0.f);
    if (const float eye = m_motion.Last(BodyMotion::EyeHeight) - m_motion.Last(BodyMotion::Rise); eye > place.ends_at)
        lower = _max(lower, (eye - place.ends_at) * rises(share, stays_low, 1.f));
    pose.eye.place.y -= lower;
    pose.hips.place.y -= lower;
    return pose;
}
