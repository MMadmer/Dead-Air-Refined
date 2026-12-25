// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/world/Mover.h"
#include "xrEngine/Feel_Touch.h"

class CPhysicObject;

// The movers of the level: every thing that has a leaf on a hinge or a slide (the bone "door") and every one whose bodies
// an animation leads. Whoever moves them - a script, a motor, a hand - goes on doing so; here is seen what comes of it,
// once a frame after the physics, and here is asked who gets in whose way.
namespace movers
{
// One of them, a part of its object.
class Moving
{
    CPhysicObject& m_object;
    Mover m_mover;
    bool m_is_obstacle;
    float m_travel{};
    float m_told_phase{}; // the ways of the creatures were reckoned with it here
    bool m_unseen{true};

    // Of a leaf on a joint.
    u16 m_bone{BI_NONE};
    Fmatrix m_from_rest; // of the bone in the space of the object, inverted
    float m_away{-1.f}; // seconds since it has left an end; less than 0 when it has not
    bool m_left_far{}; // the end it has left

    bool take_joint();
    bool take_animation();
    void observe_joint();
    void observe_animation();
    void fall_apart();

public:
    explicit Moving(CPhysicObject& object);
    ~Moving();
    Moving(const Moving&) = delete;
    Moving& operator=(const Moving&) = delete;

    // Whether the object is a mover at all.
    bool valid() const { return !m_mover.leaves.empty(); }
    CPhysicObject& object() const { return m_object; }
    const Mover& mover() const { return m_mover; }
    // Seconds from one end to the other, by what was seen of it; 0 while nothing was.
    float travel() const { return m_travel; }
    void observe();
};

// Nothing for an object that is none.
xr_unique_ptr<Moving> make(CPhysicObject& object);

// Somebody who walks the segment in this time, seconds from now, against everything that moves now: the share of the way
// at which the first of it is met.
std::optional<float> meets(const Fvector& from, const Fvector& to, float start, float finish, const MoverWalker& walker = {});
// Whether anything that moves now may come within this distance of the place, for who would have to prepare the question.
bool any_near(const Fvector& place, float distance);

void update();
} // namespace movers
