// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the feet of a clip say of it: how fast the body has to go for them not to slide, when each of them is on the ground,
// where in its step the clip is. The files tell none of that. It is measured once for a motion and a skeleton together, by
// a job, from the keys as the game plays them, and nothing of it is written into the motions of a set.
#pragma once

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/BoneSet.h"
#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"

#include <cmath>
#include <functional>
#include <memory>
#include <span>

class CBlend;

namespace gait
{
constexpr u32 most_feet = 4;

// Seconds of the clip between which something is on the ground. One over the seam of a loop is two of them.
struct Contact
{
    float begins{}, ends{};
};

enum class Kind : u8
{
    Unknown, // the feet do not agree, or never stand: the clip is played as it always was
    Idle, // the body stays
    Turn, // it turns on the spot
    Loop, // it goes, and the clip repeats
    Start, // from a stand into a movement
    Stop,
    Pivot, // the way it goes turns by more than a right angle
    Other, // it goes and does not repeat
};

struct Foot
{
    xr_vector<Contact> stands; // in their order: the toe, the heel or the side of the sole
    xr_vector<float> strikes; // seconds of the clip when it comes down, without the piece a seam cuts off
};

// Where the body of a clip is, from where it began: the model itself, as if it went with its feet. Fmatrix::rotateY(heading)
// with `c` = place leads from the space of the body at this moment to that of the clip, so the inverse of it, after the root,
// leaves the clip in place. The sway of the steps is no part of it and stays in the pose.
struct Way
{
    Fvector place{}; // on the ground, metres
    float heading{}; // radians, as CObject headings grow: from Z to X
    float speed{}; // metres a second
};

struct Gait
{
    Kind kind{Kind::Unknown};
    bool loops{};
    bool travels{}; // the root itself goes: such a clip is played in place by CBlend::in_place
    float seconds{}; // from the first key to the last one: of a loop it is a whole turn, as the last key is the first one
    // Metres in a second of the clip, on the ground, in the space of the body as it is turned then. Where it changes: the mean.
    Fvector velocity{};
    float spin{}; // radians in a second of the clip, growing as Way::heading
    xr_vector<Way> way; // of every frame, only of one that travels or whose speed changes
    svector<Foot, most_feet> feet; // in the order of the marks of a motion: the left one, the right one; of beasts the front ones first

    bool known() const { return kind != Kind::Unknown; }
    bool goes() const { return kind == Kind::Loop || kind == Kind::Start || kind == Kind::Stop || kind == Kind::Pivot || kind == Kind::Other; }
    float speed() const { return velocity.magnitude(); }

    // Of a loop past its end as well: every turn goes on from where the last one came to.
    Way way_at(float seconds) const;
    // Metres in a second of the clip at this moment, in the space of the body as it is turned then.
    Fvector velocity_at(float seconds) const;
    // Whether the foot is on the ground at this moment, and how long until it comes down next: a negative number if never.
    bool stands(u32 foot, float seconds) const;
    float lands_in(u32 foot, float seconds) const;
    // The place in the step, 0 to 1: it is 0 where the first foot comes down. Negative without a step.
    float phase_at(float seconds) const;
    // The moment of this phase, in the first step of a clip that has several: 0 without a step.
    float moment_of(float phase) const;
};

// The bones of a leg from the hip down and the points of the sole, as the model is bound.
struct Leg
{
    u16 thigh{BI_NONE}, calf{BI_NONE}, foot{BI_NONE}, toe{BI_NONE}; // without a toe the foot stands for it
    Fvector tip{}; // in the space of the toe
    Fvector heel{}, side{}; // in the space of the foot
};
struct Legs
{
    svector<Leg, most_feet> legs;
    u16 root{}, pelvis{};
    float length{}; // of a leg with the height of the ankle, metres
};

// The places of the bones in the space of the model at a moment of the clip. It is called by jobs.
using Pose = std::function<void(float seconds, std::span<Fmatrix> places)>;

struct Clip
{
    u32 frames{};
    bool stops_at_end{};
};

Gait measure(const Legs& legs, u32 bone_count, const Clip& clip, const Pose& pose);

// The gaits of the motions of one model, shared by all that are drawn by it. Each is measured when it is first asked for.
class Book
{
public:
    // What a job needs of a motion: it is made on the thread that asks and used on another one.
    struct Source
    {
        Clip clip;
        Pose pose;
    };

    Book();
    ~Book(); // waits for the jobs that still measure

    // Told once: whoever tells it again changes nothing. Of a model whose legs are not found nothing is known.
    void legs(Legs legs, u32 bone_count);
    const Legs* legs() const;

    // Null until it is measured: it is asked for with the first call. The answer stays for as long as the book does. Any
    // thread may ask, and none waits.
    const Gait* find(u32 motion, const std::function<Source()>& source);
    // At once, on this thread.
    const Gait& now(u32 motion, const std::function<Source()>& source);

private:
    struct Entry;
    struct Pages;
    std::unique_ptr<Pages> m_pages;
};

// How the difference between the speed of a body and that of a clip is made up: the clip goes faster, its steps get longer,
// each by as much as looks like a walk still.
struct Pace
{
    float rate{1.f}; // of the clip
    float stride{1.f}; // of its steps
};

// configs\engine\motion_steps.ltx
struct PaceRules
{
    float least_rate, most_rate, least_stride, most_stride;
    float clip_goes_from, body_goes_from, rate_follows;

    void Read(const Tuning::Section& in)
    {
        in(least_rate, "least_rate", EPS_L);
        in(most_rate, "most_rate", least_rate);
        in(least_stride, "least_stride", EPS_L);
        in(most_stride, "most_stride", least_stride);
        in(clip_goes_from, "clip_goes_from", EPS_L);
        in(body_goes_from, "body_goes_from");
        in(rate_follows, "rate_follows");
    }
};
inline const Tuning::Table<PaceRules> g_pace{"engine_motion_steps"};

// Metres: how long the leg is that lengths and times of a foot are told for.
struct UsualLeg
{
    float length;

    void Read(const Tuning::Section& in) { in(length, "leg_of", EPS_L); }
};
inline const Tuning::Table<UsualLeg> g_usual_leg{"engine_legs"};

inline Pace pace(const float body, const float clip)
{
    const PaceRules& rules = *g_pace;
    if (clip < rules.clip_goes_from || body < rules.body_goes_from)
        return {};
    const float whole = body / clip, rate = clampr(std::sqrt(whole), rules.least_rate, rules.most_rate);
    return {rate, clampr(whole / rate, rules.least_stride, rules.most_stride)};
}

// Brings the rate of a playing clip to the speed of its body, soon but not at once. `authored`: the speed the
// motion has by its file, `body`: metres a second of the body over the ground. A body that stands leaves the rate as it is.
void keep_pace(CBlend& blend, const Gait& gait, float authored, float body, float seconds);
} // namespace gait
