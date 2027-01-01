// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/RollMotion.h"

#include "xrCore/Tuning.h"

using motion::rises;

namespace
{
// configs\engine\body_motions.ltx
struct RollMotionData
{
    float start_fades;
    Fvector2 feet_leave;
    float body_comes_back, gets_up;

    void Read(const Tuning::Section& in)
    {
        in(start_fades, "start_fades");
        in(feet_leave, "feet_leave");
        in(body_comes_back, "body_comes_back");
        in(gets_up, "gets_up");
    }
};
const Tuning::Table<RollMotionData> g_roll_motion{"engine_roll_motion"};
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

float RollMotion::MotionsLeft(float share)
{
    return 1.f - rises(share, 0.f, g_roll_motion->start_fades) + rises(share, g_roll_motion->body_comes_back, 1.f);
}

BodyPose RollMotion::At(float share, const Start& start, float up_to, bool mirrored) const
{
    BodyPose pose = m_motion.Pose(m_motion.At(share));
    pose.Move({0.f, 0.f, -Way(share)});

    const RollMotionData& roll = *g_roll_motion;
    const float left = 1.f - rises(share, 0.f, roll.start_fades);
    pose.eye.turn += (start.turn - deg2rad(m_motion.First(BodyMotion::EyeTurn))) * left;
    pose.eye.place.y += (start.height - m_motion.First(BodyMotion::EyeHeight)) * left;
    pose.hips.place.z += start.body * MotionsLeft(share);
    for (BodyPose::Part& foot : pose.feet)
        foot.place.z += start.body *
            (1.f - rises(share, roll.feet_leave.x, roll.feet_leave.y) + rises(share, roll.body_comes_back, 1.f));

    if (share > roll.gets_up)
    {
        const BodyMotion::Span lies = m_motion.At(roll.gets_up);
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
