// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// All that moves the first-person hands besides their clips and the seat of their item: they come after a turn of the view
// (and so after the kick of a shot and its return), hang behind a body that starts, stops or lands, give way to its step,
// go aside with a lean. Each of these only sets a goal for the same two springs or gives them a push,
// one of them for the place and one for the turn, so nothing of it ever jumps and any two of them go together:
//
//     sources.take(view, body, follow, aim, seconds);
//     sway.step(sources, rest);
//     hud_move(hands, sway.offset(aim));
#pragma once

#include "xrCore/Animation/Springs.h"

// In the space of the view: x to the side, y up, z ahead, in metres; the turns are about these axes, in radians, that about
// x first.
struct hud_offset
{
    Fvector place{};
    Fvector turn{};
};

// Moves the hands by an offset in their own space.
void hud_move(Fmatrix& hands, const hud_offset& by);

// What the body that has the hands does in a frame.
struct hud_body
{
    Fvector velocity{}; // over the ground, metres a second
    float landed{}; // metres a second it came down with in this frame
    float step{}; // the phase of its step: a foot lands at 0 and at PI
    float stride{}; // how far a step moves its eyes, metres
};

// How the hands come after a turn of the view.
struct hud_follow
{
    float speed{5.f}; // shares of the delay made up in a second
    float reach{-0.05f}; // metres for a whole length of delay
};

// What a frame asks of the hands, whatever they hold.
class hud_sources
{
public:
    // The view is that of the hands: mirrored in the left-handed mode. `aim` is 0 at the hip and 1 in the sights.
    void take(const Fmatrix& view, const hud_body& body, const hud_follow& follow, float aim, float seconds);
    // The next view is met with no delay: nobody saw the ones between.
    void forget() { m_known = false; }

private:
    friend class hud_sway;

    Fvector m_look{}; // of the view, and of the body its velocity
    Fvector m_velocity{};
    bool m_known{};

    hud_offset m_goal;
    hud_offset m_push; // metres and radians a second
    float m_rate{}; // of the springs, radians a second
    float m_seconds{};
    bool m_first{}; // there was no view before this one
};

class hud_sway
{
public:
    // Goes a frame on. `rest`: where the hands stand at the hip when nothing moves them.
    void step(const hud_sources& sources, const hud_offset& rest);

    // In the sights nothing is left of the rest, and the sway goes about the eye: the sights stay in line with it.
    [[nodiscard]]
    hud_offset offset(float aim) const;

private:
    springs::State<Fvector> m_place;
    springs::State<Fvector> m_turn;
    hud_offset m_rest;
};
