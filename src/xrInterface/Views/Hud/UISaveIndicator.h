// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrUICore/Static/UIShapeStyle.h"

// The sign of saving at the middle of the screen's right edge: a gas mask in a ring of ticks. It slides in when a save the
// player is meant to see starts, a part of the ring runs round while the game is saved; then the ring closes and a tick
// tells that it is done, or all of it turns red with a cross, shudders and stays longer. The place and the times come from
// ui_save_indicator.xml, the look of the ring from the style "hud_save" of the theme.
class CUISaveIndicator final
{
public:
    // A save with its status shown was asked for. `holdMs`: it counts as in flight at least that long (a look at it).
    void Request(u32 holdMs = 0);
    // A save with its status shown ended. The outcome waits until no other save is in flight.
    void Finish(bool succeeded);
    // The frame's UI pass, in game and over the main menu: draws at most once a frame.
    void Render();

private:
    enum class Phase : u8
    {
        Idle,
        Saving,
        Result,
    };

    struct Look
    {
        SUIShapeStyle ring;
        // 768-line units: the gap to the screen's right edge, the middle of the sign, its size, the way it slides in
        float right{24.f};
        float y{384.f};
        float size{40.f};
        float slide{24.f};
        // the size of the mask and of the tick as shares of the sign's, the length of the running arc (radians)
        float maskShare{0.56f};
        float badgeShare{0.4f};
        float arc{2.2f};
        // seconds
        float enter{0.25f};
        float spin{1.1f};
        float close{0.25f};
        float badgeIn{0.3f};
        float shake{0.45f};
        float hold{1.6f};
        float holdFailed{3.f};
        float exit{0.4f};
    };

    void ReadLook();
    void Enter(Phase phase, u32 now);
    float Seconds(u32 now) const { return (now - m_phaseAt) * 0.001f; }

    Look m_look;
    bool m_lookRead{};
    Phase m_phase{Phase::Idle};
    bool m_failed{};
    bool m_finished{};
    u32 m_phaseAt{};
    u32 m_requestedAt{};
    u32 m_holdMs{};
    u32 m_requestFrame{};
    u32 m_drawnFrame{u32(-1)};
    // how far it is in (0 out of sight, 1 in place) last frame and as the current phase began: a change never jumps
    float m_shown{};
    float m_from{};
    // where the arc was: the ring closes from there
    float m_angle{};
};
