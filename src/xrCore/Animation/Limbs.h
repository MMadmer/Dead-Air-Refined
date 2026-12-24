// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xrCore.h"

#include <span>

// Limbs that reach for the ground, in closed form and without a game: a limb is two bones and a foot, whatever creature
// it belongs to and however many it has, and "up" is any direction. Spaces are the caller's: everything given to one
// call is in one of them.
namespace limbs
{
struct Joints
{
    Fmatrix hip, knee, ankle;
};

// What a model says of a limb, from its bind pose.
struct Shape
{
    Fvector hinge{0.f, 1.f, 0.f}; // the axis the knee bends about, in the space of the upper bone
    float most_bent{PI}; // the angle between the two bones where the knee stops
    float upper{}, lower{}; // how long they are
};

// The knee bends by so much more than in the bind pose.
Shape shape_of(const Joints& bind, float knee_range);

// How far from the hip the ankle may be: what the motion does the limb can do too.
struct Reach
{
    float shortest, longest;
};
Reach reach_of(const Shape& shape, float now);

// Moves the joints so that the ankle takes the goal. The bones turn by the least that does it: the knee within the plane
// the motion bends it in, the limb as a whole along the shortest way, so what the motion says of the twist stays. The last
// few per cent of the reach are given out ever slower. Returns how far from the goal the ankle is left.
float reach(Joints& joints, const Shape& shape, const Fmatrix& goal);

// Turns by the shortest arc, no more than this angle, about a point.
void turn_towards(Fmatrix& place, const Fvector& about, const Fvector& from, const Fvector& to, float most = PI);

// The ground under a foot, in the world.
struct Contact
{
    Fvector point{};
    Fvector normal{0.f, 1.f, 0.f};
    bool touched{};
    u32 ground{}; // whose it is: a number of an object, zero for the level
    Fmatrix ground_place{Fidentity}; // where that object is
};

// What the whole sole is on, by what lies under its toe, its heel and its side: the plane of the three, or the highest of
// them where they lie on different steps.
Contact under_sole(const Contact& toe, const Contact& heel, const Contact& side, const Fvector& up);

// A foot where the motion has it, in the world. The toe's tip goes with the toe, the rest of the sole with the ankle.
struct Footing
{
    Fmatrix ankle;
    Fvector toe, heel, side;
};

enum class Lay : u8
{
    Stand, // turned with the ground and brought down or up to it
    Clear, // left as it is, but not in the ground
};

// The place of the ankle that lays the sole on the ground. Up is the body's: the ground its motion was made on lies across.
Fmatrix lay(const Footing& foot, const Contact& contact, const Fvector& up, Lay how);

// The toe turned about its joint until its tip is out of the ground.
void clear_toe(Fmatrix& toe, const Fvector& tip, const Contact& contact);

// The foot between the motion and the ground: while it stands, its toe stays where it was put and its heading as it was,
// and the rest is the motion's, from the heel's strike to the toe's leave. Its way between the two is smooth.
class Foot
{
public:
    struct Frame
    {
        Footing motion;
        Contact contact;
        Fvector up;
        bool step; // by the motion the foot is on the ground
        bool glue; // and stays where it was put
        float passed; // seconds since the last frame
    };

    Fmatrix place(const Frame& frame);
    bool stands() const { return m_stands; }
    void forget() { *this = {}; }

private:
    void put_down(const Contact& contact, const Fmatrix& ankle, const Fvector& toe);
    bool hold(const Contact& contact, Fmatrix& ankle, const Fvector& toe) const;

    bool m_known{};
    bool m_stands{};
    // Where it was put, in the space of what it stands on.
    bool m_held{};
    u32 m_ground{};
    Fmatrix m_stand{Fidentity};
    Fvector m_toe{};
    float m_stood{}, m_stands_for{};
    u32 m_chance{};
    Fmatrix m_shown{Fidentity};
    // From where the foot has to be to where it is shown, and how long ago that began to shrink.
    Fvector m_aside{}, m_turned{};
    float m_shrinks{};
};

// How far along up the body may move for a limb to reach its goal.
struct Span
{
    float lowest, highest;
};
Span span_of(const Fvector& hip, const Fvector& goal, const Fvector& up, const Reach& reach);
// The least that serves them all; where they cannot all be served, the one that hangs lowest is.
float body_offset(std::span<const Span> limbs);

// A value that comes to another one within a time, whatever it was doing when that was asked, and stands when time does.
class Drift
{
public:
    void put(float value)
    {
        m_now = value;
        m_speed = 0.f;
    }
    void follow(float target, float within, float passed);
    float now() const { return m_now; }

private:
    float m_now{}, m_speed{};
};

// Where a body will be if it goes on as it goes now.
class Course
{
public:
    void reset(const Fmatrix& place, float now);
    void follow(const Fmatrix& place, float now);
    Fmatrix after(float seconds) const;

private:
    Fmatrix m_place{Fidentity}, m_from{Fidentity};
    float m_since{};
    Fvector m_velocity{}, m_spin{};
};
} // namespace limbs
