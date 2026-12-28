// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"

// Who an object is to the player, for the ones that are told apart by a colour (RenderData::mark). The numbers go through
// the stencil of the G-buffer (CRenderTarget::phase_marks) and are known to da_marks.h.
enum class SceneMark : u8
{
    None,
    Enemy,
    Neutral,
    Friend,
    Thing,
    Count
};

// What a player who sees, hears or moves otherwise than most asks of the game: the page "Accessibility" of the options, the
// console commands acc_*. As they stand here the game is what it was made; who has asked his system for a screen reader or a
// high contrast is given the narrator and the contrast unless he says otherwise.
struct AccessibilityOptions
{
    enum class Sight : u32 { Usual, Protanopia, Deuteranopia, Tritanopia };
    enum class Marks : u32 { Off, Colored, WorldMuted };
    enum class Sounds : u32 { Off, Dangerous, All };
    enum class Narrator : u32 { Off, Menus, MenusAndMessages };

    // the eyes
    u32 sight{ u32(Sight::Usual) };
    float sight_strength{ 1.f };
    u32 contrast{ 0 }; // the windows in black, white and one bright colour
    u32 marks{ u32(Marks::Off) }; // people, mutants and things in colours of their own
    u32 narrator{ u32(Narrator::Off) };
    float narrator_speed{ 0.f }; // -1 to 1, 0 is the voice's own
    float narrator_volume{ 1.f };

    // the ears
    u32 sounds{ u32(Sounds::Off) }; // signs round the middle of the screen
    u32 deafening{ 1 }; // an explosion takes the hearing away for a while

    // the balance
    float camera_shake{ 1.f };
    float head_bob{ 1.f };
    float hands_sway{ 1.f };
    float screen_effects{ 1.f };
    u32 calm_lights{ 0 }; // lightning, flickering lamps and shots
    u32 middle_dot{ 0 };

    // the hands
    u32 lean_toggle{ 0 };
    float aim_sway{ 1.f };

    // the pace and the strength of the game
    float game_speed{ 1.f };
    float damage_taken{ 1.f };
    float message_time{ 1.f };

    // The share of a sudden light that is left.
    float flash() const { return calm_lights ? 0.25f : 1.f; }
};

extern AccessibilityOptions g_accessibility;

void register_accessibility_commands();
