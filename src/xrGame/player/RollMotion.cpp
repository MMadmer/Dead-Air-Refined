// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/RollMotion.h"

using motion::rises;

namespace
{
constexpr float start_fades = 0.1f; // by this share of the roll the view goes as the motion has it
// The boots stay where they stood until they are off the ground.
constexpr float feet_leave = 0.125f, feet_gone = 0.275f;
constexpr float body_comes_back = 0.67f;
constexpr float gets_up = 0.58f; // from here on the body goes up, onto its feet
} // namespace

bool RollMotion::Load(const CInifile& settings, pcstr section)
{
    m_motion = {};
    BodyMotion motion;
    if (!motion.Load(settings, section))
        return false;
    if (motion.Last(BodyMotion::Travel) <= motion.First(BodyMotion::Travel))
    {
        Msg("! [%s] travel: the roll goes nowhere", section);
        return false;
    }
    m_motion = std::move(motion);
    return true;
}

float RollMotion::Pace(float share) const
{
    return m_motion.Slope(BodyMotion::Travel, m_motion.At(share)) * m_motion.Seconds() /
        (m_motion.Last(BodyMotion::Travel) - m_motion.First(BodyMotion::Travel));
}

float RollMotion::MotionsLeft(float share) { return 1.f - rises(share, 0.f, start_fades) + rises(share, body_comes_back, 1.f); }

BodyPose RollMotion::At(float share, const Start& start, float up_to, bool mirrored) const
{
    BodyPose pose = m_motion.Pose(m_motion.At(share));
    pose.Move({0.f, 0.f, -Way(share)});

    const float left = 1.f - rises(share, 0.f, start_fades);
    pose.eye.turn += (start.turn - deg2rad(m_motion.First(BodyMotion::EyeTurn))) * left;
    pose.eye.place.y += (start.height - m_motion.First(BodyMotion::EyeHeight)) * left;
    pose.hips.place.z += start.body * MotionsLeft(share);
    for (BodyPose::Part& foot : pose.feet)
        foot.place.z += start.body * (1.f - rises(share, feet_leave, feet_gone) + rises(share, body_comes_back, 1.f));

    if (share > gets_up)
    {
        const BodyMotion::Span lies = m_motion.At(gets_up);
        const float eye = m_motion.Value(BodyMotion::EyeHeight, lies), hips = m_motion.Value(BodyMotion::HipsHeight, lies);
        // Of the way up from there, so much is not gone.
        const float lower = up_to < 1.f ? 1.f - _max(up_to - eye, 0.f) / _max(1.f - eye, EPS_L) : 0.f;
        const float eye_down = (pose.eye.place.y - eye) * lower;
        pose.eye.place.y -= eye_down;
        pose.hips.place.y -= (pose.hips.place.y - hips) * lower;
        for (Fvector& hand : pose.hands)
            hand.y -= eye_down;
    }

    if (mirrored)
        pose.eye.bank = -pose.eye.bank;
    return pose;
}
