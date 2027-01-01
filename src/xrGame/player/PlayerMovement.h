// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the player moves. One mode is on at a time, and a table says what leads from one to another; what lies over a mode
// (a jump, a landing, a crouch, a lean, water) is a value of its own. The movement is given the player's word and what the
// body and the things around it say, and answers what the body is asked to do. It touches nothing itself: what else has
// to happen - a camera, a sound, the hands - is told in the news.
//
// Scripts, saves, animations and creatures read all of it as bits of EMoveCommand, made in one place: Bits().
#pragma once

#include "Common/world/BodyFrame.h"
#include "xrEngine/xr_input.h"

#include <span>

enum class MoveMode : u8
{
    Ground,
    Air,
    Ladder,
    Roll, // the landing roll
    Slide, // down on the side, on what is left of a sprint
    Climb, // over an obstacle: a path carries the body
    Seat, // of a vehicle or a turret
    Flight, // through walls
    Dead,
    Count,
};

// The numbers are those of the body's boxes.
enum class Stance : u8
{
    Upright,
    Crouched,
    Low,
};

// The body's box: a stance is taken only where there is room for it.
class StanceBody
{
public:
    virtual bool Take(Stance stance) = 0;

protected:
    ~StanceBody() = default;
};

// What the body and everything around it say in this update.
struct MoveSense
{
    SupportKind support{SupportKind::Ground}; // the ground, the rungs of a ladder (Surface) or None
    bool alive{true};
    bool seated{};
    bool bodiless{}; // flies through walls
    bool wades{};
    bool aims{};
    bool may_walk{true};
    bool may_run{true};
    bool may_sprint{true};
    bool may_jump{true};
    Stance lowered{Stance::Upright}; // by the opening over the end of a ladder: he is no higher in it
};

// How the physics step has gone.
struct MoveContact
{
    bool landed{};
    float speed{}; // it landed with, metres a second
    bool hurts{};
    float pace{}; // of the body, metres a second
};

struct MoveFacts
{
    const MoveSense& sense;
    bool rolls;
    bool climbs;
    bool slides;
};

struct MoveTransition
{
    u32 from; // bits of MoveMode
    MoveMode to;
    bool (*when)(const MoveFacts& facts);
};

// Whether the gait is a run: the key of the slow one is not down. On a ladder and off the ground the key alone counts.
// Elsewhere nobody runs while he aims, nor while he leans out, unless he crouches.
bool isActorAccelerated(u32 state, bool aims);

class PlayerMovement
{
public:
    enum News : u32
    {
        Stopped = 1 << 0, // he wants to walk and may not
        LandedSoft = 1 << 1,
        LandedHard = 1 << 2,
        LadderTaken = 1 << 3,
        LadderLeft = 1 << 4,
        RollEnded = 1 << 5,
    };

    struct Request
    {
        Fvector way{}; // to the right, up and forward of where he looks; as long as the keys or the stick make it
        bool paced{}; // the length is that of the gait; in the air the way is taken as it is
        bool runs{};
        bool jumps{};
        u32 news{};
    };

    // `crouch_stays`: the crouch is switched on, not held.
    void Reset(Stance stance, bool slow, bool crouch_stays);

    // Before the physics step. `wish` is bits of EMoveCommand.
    Request Plan(u32 wish, const ControllerAxisState& stick, const MoveSense& sense, StanceBody& body, float dt);
    // After it. The news are those of both.
    u32 Settle(u32 wish, const MoveSense& sense, const MoveContact& contact, StanceBody& body, float dt);
    // Brings the mode to what is so. Both of the above do it themselves.
    u32 Follow(const MoveSense& sense);

    // False where it cannot begin.
    bool AskRoll(float time);
    // With `strides` it is but a step up, and he goes on as he went.
    bool AskClimb(bool strides = false);
    bool MayClimb() const;
    // It lasts until it is ended, or until the jump key is pressed in it: that is the word to get up and nothing more, whatever
    // the crouch says. The body is the lowest there is.
    bool AskSlide();
    void EndSlide() { m_slides = false; }
    void EndClimb() { m_climbs = false; }
    // To fit where he is about to be put. The body has taken it already.
    void GetLower(Stance stance) { m_stance = std::max(m_stance, stance); }

    // The body was put somewhere: it neither jumps nor falls nor lands there.
    void Placed();
    void StopWalking() { m_ways = 0; }
    void Turn(bool turns) { m_turns = turns; }
    // Takes a share of the pace, and gives it back by the second.
    void SlowDown(float share) { m_slowdown = share; }

    // What is switched on and lasts without a key.
    // Nobody sees in a motion whether he sprints: who asks for it there means to.
    void ToggleSprint() { m_sprint_on = InMotion() || !m_sprint_on; }
    void StopSprint() { m_sprint_on = false; }
    void ToggleCrouch();
    void ToggleLowCrouch() { m_low_on = !m_low_on; }
    // The crouch is up to its key again.
    void HoldCrouch() { m_crouch_on = m_low_on = m_crouch_spent = false; }
    bool CrouchStays() const { return m_crouch_on; }
    void SwitchOff() { m_sprint_on = m_crouch_on = m_low_on = false; }
    u32 Switched() const;

    MoveMode Mode() const { return m_mode; }
    u32 Bits() const;
    // As they were before the last Plan().
    u32 LastBits() const { return m_last; }
    Stance Posture() const { return m_stance; }
    bool Rolls() const { return m_rolls; }
    bool Climbs() const { return m_climbs; }
    bool Slides() const { return m_slides; }
    // A motion of the whole body has him, whatever his keys say.
    bool InMotion() const { return m_climbs || m_slides || m_rolls; }
    // Something other than the physics places the body.
    bool Carried() const { return m_climbs || m_mode == MoveMode::Climb || m_mode == MoveMode::Flight; }
    float RollShare() const;
    float Slowdown() const { return m_slowdown; }
    bool JumpKeySpent() const { return m_jump_spent; }
    // The key of a jump takes hold of an edge on the way for as long as it is held.
    bool JumpKeyGrips() const { return !m_grip_spent; }
    // It has done something else than a jump.
    void SpendJumpKey() { m_jump_spent = m_grip_spent = true; }
    // The crouch that was asked for as he got up out of a slide is not heard until it is asked for anew.
    bool CrouchSpent() const { return m_crouch_spent; }

    static std::span<const MoveTransition> Transitions();

private:
    enum class Leap : u8
    {
        None,
        Jump,
        Fall,
    };

    enum class Landing : u8
    {
        None,
        Soft,
        Hard,
    };

    u32 Change(MoveMode to);
    void Rest();
    void GetUp();
    // What is not asked for any more may be asked for again.
    void RenewKeys(u32 wish);
    void Step(u32 wish, const MoveSense& sense, StanceBody& body, float dt, Request& request);
    bool Crouches() const { return m_stance != Stance::Upright; }

    MoveMode m_mode{MoveMode::Ground};
    float m_time{}; // in the mode
    float m_roll_time{};
    bool m_rolls{};
    bool m_climbs{};
    bool m_strides{};
    bool m_slides{};

    u32 m_ways{}; // of mcAnyMove
    u32 m_lean{}; // of mcLookout
    Stance m_stance{Stance::Upright};
    bool m_slow{};
    bool m_sprint{};
    float m_resume_left{}; // seconds he has after a motion to go on with the sprint he came with
    bool m_turns{};
    bool m_wades{};

    Leap m_leap{Leap::None};
    Landing m_landing{Landing::None};
    float m_landing_left{};
    float m_air_time{};
    float m_jump_rest{}; // until the next jump, counted on the feet
    bool m_jump_spent{}; // the key has to be let go of before it jumps again
    bool m_grip_spent{}; // or takes hold of an edge
    bool m_crouch_spent{};

    bool m_sprint_on{};
    bool m_crouch_on{};
    bool m_low_on{}; // the lower crouch of a gamepad, which has no key to hold for it

    float m_slowdown{};
    u32 m_last{};
};
