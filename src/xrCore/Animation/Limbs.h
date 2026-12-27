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

    float length() const { return upper + lower; }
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

// The motion of space that turns it about this point.
Fmatrix turn_about(const Fvector& point, const Fvector& axis, float angle);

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

    // The same place of the object once that stands elsewhere.
    void carry(const Fmatrix& place);
};

// What the whole sole is on, by what lies under its toe, its heel and its side: the plane of the three, or the highest of
// them where they lie on different steps.
Contact under_sole(const Contact& toe, const Contact& heel, const Contact& side, const Fvector& up);

// A foot where the motion has it, in the world. The toe's tip goes with the toe, the rest of the sole with the ankle.
struct Footing
{
    Fmatrix ankle;
    Fvector toe, heel, side;

    // The whole of it with its ankle there.
    Footing at(const Fmatrix& place) const;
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

// The foot turned about a point of its sole until the ankle is no farther from the hip than this, by so much at most: a leg
// that is too short for its step raises the heel before the knee is straight. Returns the angle.
float raise_heel(Fmatrix& ankle, const Fvector& about, const Fvector& hip, float longest, float most);

// How the way of the feet about the hips is fitted to the way the body really goes: turned to it, and longer or shorter
// along it. A foot that stands goes back under the body, by its motion, as fast as the body goes.
struct Stride
{
    // Along where the feet of the motion take the body, forth or back, of length one. Zero while they take it nowhere.
    Fvector way{};
    float turn{}; // radians about up, from the way of the feet to that of the body
    float stretch{1.f};

    // As fast as a leg may change its way.
    void follow(const Stride& wanted, float seconds);
};
// Both in metres a second in the same space. The motion that goes the other way than its body is left as it is.
Stride stride_of(const Fvector& motion, const Fvector& body, const Fvector& up, float most_turn);
// Where the ankle of the motion comes to. The hip may have been turned already by a part of the turn.
Fvector stepped(const Stride& stride, const Fvector& hip, const Fvector& ankle, const Fvector& up, float turned = 0.f);

// The foot between the motion and the ground. It goes with the motion through the air and stands where it came down: its
// toe stays there and its heading as it was, and the rest is the motion's, from the heel's strike to the toe's leave. One
// that is dragged too far, or that the body has turned over, takes a quick step of its own. Its way is always smooth.
class Foot
{
public:
    struct Frame
    {
        Footing motion; // as the stride and the ground ahead have it
        Contact contact; // of the place the foot asks for
        Fvector up;
        float lift{}; // of the sole over the floor its motion was made on
        float leg{0.9f}; // how long the leg is
        bool step{}; // by the motion the foot is on the ground
        bool stays{true}; // and will be for as long as a step of its own takes
        bool rests{}; // the body goes nowhere: a foot that stands aside comes to its motion in its own time
        bool may_step{true}; // it is its turn among the feet of the body, and no other one is on its way
        bool may_leave{true}; // enough of the others carry the body for it to step out of its turn
        bool out_of_reach{}; // the leg does not come to the place where the foot stands
        float slow{0.6f}; // metres a second over the ground: a foot that is faster is not put down
        float swift{FLT_MAX}; // and one that is faster than this swings, however low its motion has it
        float passed{}; // seconds since the last frame
    };

    // The place whose ground the next frame is to be told of.
    Footing asks_at(const Footing& motion, const Fvector& up) const;
    Fmatrix place(const Frame& frame);

    // On the ground: held, or going along it with its motion.
    bool stands() const { return m_state == State::Stands || (m_state == State::Goes && m_laid); }
    bool holds() const { return m_state == State::Stands; }
    bool steps() const { return m_state == State::Steps; }
    // Where a step of its own ends.
    const Fmatrix& lands() const { return m_lands; }
    // How near it is to a step of its own: at one it takes it.
    float strain() const { return m_strain; }
    void forget() { *this = {}; }

private:
    enum class State : u8
    {
        Goes,
        Stands,
        Steps,
    };
    struct Held
    {
        Fmatrix place; // of the ankle
        float strays, twist; // of the motion from it
    };

    void watch(const Frame& frame);
    // Where it had the foot in the last frame: with the ground, if the foot has stayed on the same thing.
    Footing motion_before(const Contact& contact) const;
    bool other_ground(const Contact& contact, const Fvector& at, const Fvector& up) const;
    Footing ahead(const Footing& motion, const Fvector& up, float seconds) const;
    Held held(const Fmatrix& laid, const Fvector& toe, const Contact& contact) const;
    Fmatrix step(const Frame& frame, const Contact& contact);
    Fmatrix base(const Frame& frame, const Contact& contact);
    Fmatrix aside(const Fmatrix& there) const;
    void put_down(const Contact& contact, const Fmatrix& ankle, const Fvector& toe);
    void begin_step(const Frame& frame, const Fmatrix& from);

    bool m_known{};
    State m_state{State::Goes};
    bool m_laid{};
    bool m_waits{}; // for another foot to come down
    bool m_spent{}; // it was dragged away: it waits until the way back is behind it
    Contact m_contact; // of the last frame
    // Where it was put, in the space of what it stands on.
    Fmatrix m_stand{Fidentity};
    Fvector m_toe{};
    float m_stood{}, m_stands_for{};
    u32 m_chance{};
    float m_strain{};
    // A step of its own.
    Fmatrix m_from{Fidentity}, m_lands{Fidentity};
    float m_stepped{}, m_steps_for{}, m_raised{};
    bool m_redirected{}; // on its way it was told of other ground
    // The motion over the ground: where it had the foot, how fast that goes and turns.
    Footing m_motion{Fidentity, {}, {}, {}};
    Fvector m_way{};
    float m_spin{};
    // From where the foot has to be to where it is shown, and how long ago that began to shrink.
    Fvector m_aside{}, m_turned{};
    float m_shrinks{};
};

// How far along up the body has to move for one leg.
struct Stance
{
    float wanted; // the leg is as long as in its motion
    float most, least; // it is as long, and as short, as it may be
};
// `now`: from the hip to the ankle in the motion. `foot`: how long it is, the heel answers for the half of it before the
// body does.
Stance stance_of(const Fvector& hip, const Fvector& motion, const Fvector& goal, const Fvector& up, const Shape& shape,
    float now, float foot);
// Near the leg that hangs lowest, never over what it reaches; where not all can be served, a leg is not folded too far.
float body_offset(std::span<const Stance> legs);

// A value that comes to another one within a time, whatever it was doing when that was asked, and stands when time does.
class Drift
{
public:
    void put(float value)
    {
        m_now = value;
        m_speed = 0.f;
    }
    // What it is measured from has moved.
    void shift(float by) { m_now += by; }
    void follow(float target, float within, float passed);
    float now() const { return m_now; }

private:
    float m_now{}, m_speed{};
};

// The way a body goes, and where it will be if it goes on along it: a bend goes on as a bend, a body that slows down stops.
class Course
{
public:
    void reset(const Fmatrix& place, float now);
    // Returns how far the body was put up or down at one go, as onto a stair: that is no movement of its own.
    float follow(const Fmatrix& place, const Fvector& up, float now);
    // Until it was followed for a frame nothing is known of its speed.
    bool known() const { return m_known; }
    const Fvector& velocity() const { return m_velocity; }
    Fmatrix after(float seconds) const;

private:
    Fmatrix m_place{Fidentity};
    float m_since{};
    bool m_known{};
    bool m_leapt{};
    Fvector m_velocity{}, m_spin{}, m_pull{};
};
} // namespace limbs
