// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIMiniMap;
class CUIStatic;

// The small map of the HUD with the clock, the north and the people near: zone_map.xml. It is as large as its parts
// together, so that they grow and move as one.
class CUIZoneMap final : public CUIWindow
{
public:
    // Round, with the signs of light and noise about it: the places in the layout are then shares of the screen's height,
    // those inside of the background shares of its size.
    explicit CUIZoneMap(bool round);

    // What the map is seen through.
    CUIStatic& MapFrame() { return *m_frame; }
    void Update() override;

    // Somebody new is near.
    void AnimateContacts();

    pcstr GetDebugType() override { return "CUIZoneMap"; }

private:
    void ShowPlace(const ui::HudMap& place);
    void Turn(float heading);

    CUIStatic* m_background{};
    CUIStatic* m_frame{};
    CUIMiniMap* m_map{};
    CUIStatic* m_compass{};
    CUIStatic* m_people{};
    CUIStatic* m_clock{};
    CUIStatic* m_distance{};
    float m_letter_radius{}; // the north is a letter that goes round the map; 0: the compass turns
    float m_opacity{};       // of the map; 0: its own
    float m_told_distance{-1.f};
    ui::Binder m_binder;
};
