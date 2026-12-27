// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Blends.h"

class CMotionDef;
class IKinematicsAnimated;

namespace gait
{
struct Gait;
}

// The motion that leads the legs, and what it says of each foot: by the marks of its author, else by the way its keys go.
class ik_anim_state
{
public:
    // The game's thread, once the motions have come to this frame. What only begins leads at once: the pose comes to it,
    // and a foot it lifts must not be held down for the sake of the one that ends.
    void follow(IKinematicsAnimated& model, u16 part);

    const BlendRef& motion() const { return m_blend; }
    // The marks tell when a foot is on the ground, whatever else is known.
    bool marked() const { return m_blend && m_marked; }
    // Neither the marks nor the keys say anything otherwise.
    bool known() const { return m_blend && (m_marked || m_gait); }

    // Whether the foot is on the ground, now or so many seconds ahead. A foot has its number in the marks and its place
    // among the legs the model was told.
    bool stands(u16 number, u32 foot, float ahead = 0.f) const;
    // Seconds until it comes down, negative when nothing is known of that.
    float lands_in(u16 number, u32 foot) const;
    // How fast its feet would take the body over the ground, in the space of the model. Nothing where the motion moves the
    // body itself, or is not known to go anywhere.
    Fvector goes() const;

private:
    BlendRef m_blend;
    const CMotionDef* m_motion{};
    const gait::Gait* m_gait{}; // only a known one
    bool m_marked{};
};
