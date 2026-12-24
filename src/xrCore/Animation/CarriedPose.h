// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Animation/BoneSet.h"
#include "xrCore/Animation/ClipSet.h"

// What a part of a skeleton is shown in when another motion takes the part over. Every joint goes on the way it went, slower
// and slower, while the pose gives way to the motion. So nothing that played before is read any more, and motions that
// interrupt one another leave no trail of others behind them.
namespace poses
{
struct CarriedPose
{
    const BoneKey* from{}; // of every bone of the skeleton, null where there is no such pose
    const BoneKey* rest{}; // where the joints come to
    float way{}; // the share of the way between them that is behind
    float weight{}; // among the motions
};

// How far such a pose has gone and how much is left of it.
class GivingWay
{
public:
    GivingWay() = default;
    // It weighs a whole now and falls to nothing from this amount, as a motion with this falloff does.
    GivingWay(float amount, float falloff) : m_amount(amount), m_began(amount), m_falloff(falloff) {}

    explicit operator bool() const { return m_amount > 0.f; }
    float amount() const { return m_amount; }
    float weight() const;
    float way() const;
    GivingWay after(float seconds) const;

private:
    float m_amount{};
    float m_began{};
    float m_falloff{};
    float m_age{};
};

// Where the joints come to rest that stand at `now` and would stand at `soon` so many seconds later. A part keeps its
// shape: when one of its joints is too fast to be let go so far, all of them go less far alike.
void come_to_rest(const BoneSet& bones, const BoneKey* now, const BoneKey* soon, float seconds, BoneKey* rest);
} // namespace poses
