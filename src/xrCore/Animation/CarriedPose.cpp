// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Animation/CarriedPose.h"

#include <algorithm>
#include <cmath>

namespace poses
{
namespace
{
// A joint left to itself goes as far as it would go in this time at the speed it had.
constexpr float slows_in = 0.1f;

// The farthest a joint is let go, in radians and in metres.
constexpr float farthest_turn = 0.7f;
constexpr float farthest_place = 0.1f;

float held_back(const float farthest, const float goes) { return goes > farthest ? farthest / goes : 1.f; }
} // namespace

float GivingWay::weight() const
{
    return *this ? AnimationBlend::ApplyCurve(m_amount, 1.f) / AnimationBlend::ApplyCurve(m_began, 1.f) : 0.f;
}

float GivingWay::way() const { return 1.f - std::exp(-m_age / slows_in); }

GivingWay GivingWay::after(const float seconds) const
{
    GivingWay then = *this;
    then.m_amount = std::max(m_amount - seconds * m_falloff, 0.f);
    then.m_age += seconds;
    return then;
}

void come_to_rest(const BoneSet& bones, const BoneKey* now, const BoneKey* soon, const float seconds, BoneKey* rest)
{
    const float times = slows_in / seconds;
    Fvector turns[BoneSet::capacity], ways[BoneSet::capacity];
    float turn = 0.f, way = 0.f;
    bones.for_each([&](const u16 bone) {
        Fquaternion change;
        change.mul(soon[bone].Q, Fquaternion().inverse(now[bone].Q));
        // The shorter way round.
        const Fvector axis{change.x, change.y, change.z};
        const float sine = axis.magnitude();
        const float angle = 2.f * std::atan2(sine, std::fabs(change.w)) * times;
        turns[bone].mul(axis, sine > 0.f ? std::copysign(angle, change.w) / sine : 0.f);
        turn = std::max(turn, angle);
        ways[bone].sub(soon[bone].T, now[bone].T).mul(times);
        way = std::max(way, ways[bone].magnitude());
    });
    const float turn_share = held_back(farthest_turn, turn), way_share = held_back(farthest_place, way);
    bones.for_each([&](const u16 bone) {
        rest[bone] = now[bone];
        rest[bone].T.mad(ways[bone], way_share);
        if (const float angle = turns[bone].magnitude(); angle > 0.f)
        {
            Fvector axis = turns[bone].div(angle);
            rest[bone].Q.mul(Fquaternion().rotation(axis, angle * turn_share), now[bone].Q);
        }
    });
}
} // namespace poses
