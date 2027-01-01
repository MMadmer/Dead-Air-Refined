// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The barrel of a weapon in the hands of a person: a round leaves the one that is seen, and the body above the waist brings it
// to where he aims. Directions are of length one, angles are radians, a heading grows as the headings of CObject do.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/Tuning.h"

namespace barrel
{
constexpr float degree = PI / 180.f;

// What the hands and the body do for a barrel. Angles are in radians, lengths in metres, times in seconds.
struct Hold
{
    // How far aside of the barrel the hands carry a round: standing, on the move or from the hip, after a long aim in vain.
    float still_reach, moving_reach, last_reach;
    // What the spine and the shoulders add to the turns of the sight, for each of the two angles.
    float most_laid;
    // How far a chest turns from the pelvis, a neck from the chest, and a face from the pelvis by both of them; how far either
    // of them nods.
    float most_chest, most_neck, most_look, most_pitch;
    // How far a blow throws a barrel at the most whose trigger is held on.
    float most_thrown;
    // How far aside of the pelvis a weapon is fired: farther round the feet have to come first.
    float most_aside;
    // The way a round goes to what stands closer than the weapon is long.
    float least_way;
    // What the view of a body and the way he goes forgive.
    float half_width, most_width, forgiven_still, forgiven_moving;
    // The turns of the body that take the error out: what is no longer held to aim, the pace, the most of it in one frame.
    float most_error, laying_rate, most_share, relax_rate;
    // An aim in vain: the body comes round, the hands cover more and more, the clip is given up.
    float lost_after, reach_grows, over_after;
    float shake_lasts;
    // A throw: the hand has been this fast, and is this share of its fastest.
    float throw_speed, throw_past;

    void Read(const Tuning::Section& in);
};
extern const Tuning::Table<Hold> g_hold;

struct Angles
{
    float heading{}, pitch{};
};

Angles angles_of(const Fvector& direction);
// What turns one direction into another.
Angles way(const Fvector& from, const Fvector& to);

float between(const Fvector& a, const Fvector& b);
// The first direction brought to the second one by no more than so much.
Fvector brought(const Fvector& from, const Fvector& to, float most);

// Where a round begins to reach a point: at the muzzle, or behind it on the barrel, no further than the grip, when what is aimed
// at stands closer to the shooter than the weapon is long.
Fvector origin(const Fvector& muzzle, const Fvector& grip, const Fvector& along, const Fvector& point);

// How far the barrel may stand from the way to the point: what the hands cover, what the way he goes forgives, and what a body
// takes of the view at that distance.
float cone(float reach, bool moves, float distance);

// The error of the barrel taken out by turns of the body, a share of it a frame: the pose that shows the answer is a frame late.
class Laying
{
public:
    void follow(const Angles& error, float seconds);
    void relax(float seconds);
    void reset() { m_turn = {}; }
    const Angles& turn() const { return m_turn; }

private:
    Angles m_turn;
};

// He aims and the barrel does not come to the point: how long that lasts and what follows from it.
class Patience
{
public:
    void reset() { m_seconds = 0.f; }
    // `settled`: it stands within what the hands cover by themselves, `held`: within what has been given to them since.
    void count(bool settled, bool held, float seconds);

    // The body has to come round.
    bool lost() const { return m_seconds > g_hold->lost_after; }
    // The clip does not bring the barrel up at all.
    bool over() const { return m_seconds > g_hold->over_after; }
    // What the hands cover by now.
    float reach(float usual) const;

private:
    float m_seconds{};
};

// A blow has thrown the barrel aside: until the hands have the weapon again they bring no round back to the point, and the
// aim is unsteady.
class Shake
{
public:
    void reset() { m_share = 0.f; }
    // `force`: of the blows he stands on his feet, 0 .. 1. Those that come together add up.
    void struck(float force) { m_share += (1.f - m_share) * clampr(force, 0.f, 1.f); }
    void pass(float seconds);
    // How much of his hold is lost, 0 .. 1.
    float share() const { return m_share; }

private:
    float m_share{};
};

// The look of a person shared between the chest and the neck, neither past what it can do.
struct Bend
{
    Angles chest, neck;
};
// `chest` and `neck`: the shares of the look they take, `laid`: what the chest adds for the barrel, `lead`: the head goes first.
Bend bend(const Angles& look, float chest, float neck, const Angles& laid, const Angles& lead);
// The heading of a look against the pelvis: past what is behind him he goes on over the shoulder he has begun with.
float over_shoulder(float heading, float before);

// The hand throws forward: lets go when it has passed its fastest.
class Swing
{
public:
    void reset() { *this = {}; }
    // A frame of so many seconds, the hand being so far ahead of the body. True when the thing leaves the hand.
    bool passes(float ahead, float seconds);

private:
    float m_ahead{};
    float m_fastest{};
    bool m_begun{};
};
} // namespace barrel
