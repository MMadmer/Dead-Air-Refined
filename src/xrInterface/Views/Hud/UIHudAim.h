// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIHudText;

// The middle of the screen: the crosshair with the spread of the weapon in it, in the colour of who is under it, his name
// when he can be spoken with and the distance (hud_crosshair, hud_crosshair_dot, hud_crosshair_dynamic, hud_info,
// hud_crosshair_dist).
class CUIHudAim final : public CUIWindow
{
public:
    CUIHudAim();

    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUIHudAim"; }

private:
    void ShowAim(const ui::HudAim& aim);
    void DrawStrokes(float from, float length) const;
    void DrawDot(float ring) const;

    CUIHudText* m_name{};
    CUIHudText* m_distance{};
    u32 m_color{};
    float m_named{}; // when the name came
    // From the middle to a stroke, in units; less than 0: there is no crosshair.
    float m_radius{-1.f};
    bool m_dot{}, m_ring{};
    bool m_middle{}; // a dot that is always there (AccessibilityOptions::middle_dot)
    bool m_whole{};  // the player has the crosshair on
    ui::Binder m_binder;
};
