// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

// The player's switch: dar_damage_indicator
extern int g_dar_damage_indicator;

// Where harm comes from, on a ring round the middle of the screen and over every open window: an arc of ticks on the side of
// a hit and a sign towards each grenade, both turning with the look. How bright and how wide an arc is and how long it
// stays is the share of the health the hit took; hits from about the same side make one. Its look is "damage_arc" of
// ui_theme.xml. Round it, for who has asked for them, a sign of every sound of the world (AccessibilityOptions::sounds).
class CUIDangers final : public CUIWindow
{
public:
    CUIDangers();

    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUIDangers"; }

private:
    struct SMark
    {
        Fvector2 from; // on the ground, of the length 1
        float strength;
        float start;
        float life;
    };

    void Add(const ui::HudHit& hit);
    void DrawArcs(const Fvector2& forward, const Fvector2& right) const;
    void DrawGrenades(const Fvector2& forward, const Fvector2& right) const;
    void DrawSounds(const Fvector2& forward, const Fvector2& right) const;

    xr_vector<SMark> m_marks;
    u32 m_last{}; // the number of the last hit taken
    // What the last frame was drawn by.
    bool m_any{};
    Fvector2 m_look{};
    float m_time{};
    ui::Binder m_binder;
};
