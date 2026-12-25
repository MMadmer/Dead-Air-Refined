// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

class CActor;
class CEntityAlive;

enum EAimAssist : u32
{
    AimAssistOff,
    AimAssistLight, // slows the look over an enemy and follows it a little
    AimAssistFull, // more of both, and a turn onto the enemy as the player takes aim
};

extern u32 g_gamepad_aim_assist;

// Help for a thumb on a stick. Nothing here moves the view by itself: it bends turns the player makes, keeps up with
// an enemy while the player is moving a stick, and finishes a short turn begun by taking aim. Only an enemy in plain
// sight counts, and bullets are never touched.
class CAimAssist
{
    CEntityAlive* Pick(const CActor& actor, float cone);
    Fvector2 Bearing(const Fvector& point) const; // radians right and down of the middle of the screen

    u16 m_target{ u16(-1) };
    Fvector m_last_direction{};
    float m_next_scan{};
    float m_slow{ 1.f };
    float m_snap{}; // seconds left of the turn that taking aim began
    bool m_was_aiming{};

public:
    // The turn to add this frame. `look` and `move` are how far the sticks are pushed, 0..1.
    Fvector2 Update(const CActor& actor, float look, float move, float dt);
    // What is left of a turn of the look stick.
    float LookScale() const { return m_slow; }
    void Reset() { *this = {}; }
};
