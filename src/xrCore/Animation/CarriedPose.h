// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/BoneSet.h"
#include "xrCore/Animation/ClipSet.h"

#include <algorithm>

// What a part of a skeleton is shown in when another motion takes the part over. Every joint goes on the way it went, slower
// and slower, while the pose gives way to the motion: longer the one that goes to where the motion has it, and no longer
// than it takes to stop the one that goes elsewhere. So nothing that played before is read any more, and motions that
// interrupt one another leave no trail of others behind them.
namespace poses
{
struct CarriedJoint
{
    BoneKey from; // where it was
    BoneKey rest; // where it comes to
    Fquaternion comes; // how the motion that takes the part over begins: the side the joint turns to it by
    float turn_pace, place_pace; // the share of the speed it loses, a second
    float unused[2];
};

struct CarriedPose
{
    const CarriedJoint* joints{}; // of every bone of the skeleton, null where there is no such pose
    float age{}; // seconds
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
    float age() const { return m_age; }
    // Seconds until nothing is left of it.
    float left() const { return m_amount / m_falloff; }
    // Less than zero: before, as far as it is that old. One that is gone is gone at any time.
    GivingWay after(float seconds) const;
    // Another motion comes in: it falls as fast as one that gives way to it.
    void hasten(const float falloff) { m_falloff = std::max(m_falloff, falloff); }

private:
    float m_amount{};
    float m_began{};
    float m_falloff{};
    float m_age{};
};

// A joint that bends to one side alone, as a knee and an elbow do, is not carried past where it is straight.
struct Hinge
{
    u8 axis{}; // of the bone, it turns about it
    float side{}; // 1 or -1, the way it turns to be straight. Zero: the joint is none of these
    float straight{}; // radians from where it is bound
};

struct Taken
{
    const BoneKey* now{};
    // Two poses so many seconds apart: they tell how the joints go.
    const BoneKey* before{};
    const BoneKey* after{};
    float seconds{};
    const BoneKey* comes{}; // the motion that takes the part over, as it begins
    float gives_way{}; // seconds
    const BoneKey* bound{};
    const Hinge* hinges{};
};

// The part is taken over: what its joints are carried by from now on. The keys and the joints are those of all the bones.
void carry_on(const BoneSet& bones, const Taken& taken, CarriedJoint* joints);
} // namespace poses
