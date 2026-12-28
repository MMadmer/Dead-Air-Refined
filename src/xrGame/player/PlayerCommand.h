// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the player asks for between two updates of the body, whichever device or script it came from. The body on foot
// reads it as the bits of its movement, a seat as a ControlIntent; neither hears of a key, a button or a stick.
#pragma once

#include "Common/world/ControlIntent.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"

#include <array>
#include <bitset>

class PlayerCommand
{
public:
    // `depth` is how far the key is pressed: a trigger has a way to go, a key none.
    void Press(EGameActions action, float depth = 1.f);
    void Hold(EGameActions action, float depth = 1.f);
    void Release(EGameActions action);
    void Walk(const ControllerAxisState& stick);
    void Look(float right, float down) { m_look.add({right, down}); } // radians

    // Pressed or held since the last update: a key that was let go of again counts for one update all the same.
    bool Asked(EGameActions action) const { return Known(action) && m_asked[action] > 0.f; }
    bool Pressed(EGameActions action) const { return Known(action) && m_pressed[action]; }
    // From the press to the release, for one update at least. A script that presses does not hold.
    bool Down(EGameActions action) const { return Known(action) && (m_down[action] > 0.f || m_pressed[action]); }
    // How far it is asked for or down.
    float Depth(EGameActions action) const;
    const ControllerAxisState& Stick() const { return m_stick; }

    // Bits of EMoveCommand. `state` is what is switched on and not held; a crouch may be either.
    u32 BodyWish(u32 state, bool crouch_is_held) const;
    ControlIntent Intent() const;

    // The body has done what was asked. What is still pressed stays so.
    void Answered();

private:
    static bool Known(EGameActions action) { return action < kLASTACTION; }

    std::array<float, kLASTACTION> m_down{}; // from the press to the release
    std::array<float, kLASTACTION> m_asked{}; // until the body answers
    std::bitset<kLASTACTION> m_pressed;
    std::bitset<kLASTACTION> m_released;
    ControllerAxisState m_stick{};
    Fvector2 m_look{};
    EGameActions m_leans{ kNOTBINDED }; // leant out by a press, until the next one (AccessibilityOptions::lean_toggle)
    bool m_walks{}; // kAUTO_WALK: on by himself, until he is told to go somewhere
};
