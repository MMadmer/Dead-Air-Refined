// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/ik_anim_state.h"

#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Gait.h"
#include "xrCore/Animation/Motion.hpp"
#include "xrCore/MotionFlags.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace
{
// configs\engine\legs.ltx
struct LeadingMotion
{
    float unknown_gait, staying_motion;

    void Read(const Tuning::Section& in)
    {
        in(unknown_gait, "unknown_gait");
        in(staying_motion, "staying_motion");
    }
};
const Tuning::Table<LeadingMotion> g_leading_motion{"engine_legs"};

const gait::Gait* known_gait(IKinematicsAnimated& model, const CBlend& blend)
{
    const gait::Gait* const gait = model.LL_Gait(blend.motionID);
    return gait && gait->known() ? gait : nullptr;
}

bool has_marks(const CMotionDef& motion)
{
    return std::ranges::any_of(motion.marks, [](const motion_marks& marks) { return !marks.is_empty(); });
}

float rate_of(const CBlend& blend) { return blend.playing ? blend.speed : 0.f; }

// The moment of the motion so many real seconds ahead.
float moment_of(const CBlend& blend, const float ahead)
{
    if (blend.timeTotal <= 0.f)
        return 0.f;
    const float moment = blend.timeCurrent + ahead * rate_of(blend);
    if (blend.stop_at_end)
        return clampr(moment, 0.f, blend.last());
    const float turns = moment / blend.timeTotal;
    return (turns - floorf(turns)) * blend.timeTotal;
}
} // namespace

void ik_anim_state::follow(IKinematicsAnimated& model, const u16 part)
{
    *this = {};
    if (part >= MAX_PARTS)
        return;
    float most = -1.f;
    for (u32 n = 0, count = model.LL_PartBlendsCount(part); n < count; ++n)
    {
        const BlendRef blend = model.LL_PartBlend(part, n);
        if (!blend)
            continue;
        const CMotionDef* const def = model.LL_GetMotionDef(blend->motionID);
        if (!def)
            continue;
        const gait::Gait* const gait = known_gait(model, *blend);
        const bool by_marks = has_marks(*def);
        // One that goes out counts for less than any that stays. Of the rest the one that is seen the most leads, and one whose
        // feet are not known has to be seen more.
        const float weight = clampr(blend->blendAmount, 0.f, 1.f) * (by_marks || gait ? 1.f : g_leading_motion->unknown_gait) +
            (blend->blend_state() == CBlend::eFalloff ? 0.f : g_leading_motion->staying_motion);
        if (weight <= most)
            continue;
        most = weight;
        m_blend = blend;
        m_motion = def;
        m_gait = gait;
        m_marked = by_marks;
    }
}

bool ik_anim_state::stands(const u16 number, const u32 foot, const float ahead) const
{
    const CBlend* const blend = m_blend.get();
    if (!blend)
        return false;
    const float moment = moment_of(*blend, ahead);
    if (m_marked)
        return number < m_motion->marks.size() && m_motion->marks[number].pick_mark(moment);
    return m_gait && m_gait->stands(foot, moment);
}

float ik_anim_state::lands_in(const u16 number, const u32 foot) const
{
    const CBlend* const blend = m_blend.get();
    if (!blend || rate_of(*blend) <= EPS_S || (m_motion->flags & esmIdle))
        return -1.f;
    const float moment = moment_of(*blend, 0.f);
    float time = -1.f;
    if (m_marked)
    {
        if (number >= m_motion->marks.size() || m_motion->marks[number].is_empty())
            return -1.f;
        const motion_marks& marks = m_motion->marks[number];
        time = marks.time_to_next_mark(moment);
        if (time == FLT_MAX)
        {
            if (blend->stop_at_end)
                return -1.f;
            time = blend->timeTotal - moment + marks.all().front().first;
        }
    }
    else if (m_gait && m_gait->kind != gait::Kind::Idle)
        time = m_gait->lands_in(foot, moment);
    // Real seconds: who foresees a pose applies the rate of the motion itself.
    return time < 0.f ? -1.f : time / blend->speed;
}

Fvector ik_anim_state::goes() const
{
    const CBlend* const blend = m_blend.get();
    if (!blend || !m_gait || !m_gait->goes() || (m_gait->travels && !blend->in_place))
        return {};
    const Fvector way = m_gait->kind == gait::Kind::Loop ? m_gait->velocity : m_gait->velocity_at(blend->timeCurrent);
    return Fvector().mul(way, rate_of(*blend));
}
