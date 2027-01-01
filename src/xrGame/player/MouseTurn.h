// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"
#include "xrEngine/IInputReceiver.h"

// How a way of the mouse turns the view, the player's and the one of the photo mode (configs\engine\player_view.ltx).
struct MouseView
{
    float mouse_turn, mouse_up_down;

    void Read(const Tuning::Section& in)
    {
        in(mouse_turn, "mouse_turn");
        in(mouse_up_down, "mouse_up_down");
    }

    // Aside and down, by the player's own sensitivity.
    [[nodiscard]] Fvector2 Turn(const float dx, const float dy, const float zoom = 1.f) const
    {
        const float scale = zoom * psMouseSens * psMouseSensScale * mouse_turn;
        return {dx * scale, (psMouseInvert.test(1) ? -dy : dy) * scale * mouse_up_down};
    }
};
inline const Tuning::Table<MouseView> g_mouse_view{"engine_mouse_view"};
