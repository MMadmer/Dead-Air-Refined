// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIItemIcon;
class CUIProgressBar;
class CUIProgressShape;
class CUIStatic;
class CUIXml;
class UI_Arrow;

// The player's health and strength, what is loaded and how it fires, and what an anomaly does to him: the node "hud_states"
// of maingame.xml. The parts a layout has no node for are not there.
class CUIHudStatesWnd final : public CUIWindow
{
public:
    CUIHudStatesWnd();

    void InitFromXml(CUIXml& xml, pcstr path);
    void Update() override;

    // Of the anomalies alone, in the window of things.
    void PaintHazards();

    pcstr GetDebugType() override { return "CUIHudStatesWnd"; }

private:
    // The sign and the scale of health or of strength. With the attribute "fade" of its group it is seen for so many
    // seconds after a change, and fades to the opacity "faded" while more than a half is left.
    struct SVital
    {
        CUIStatic* group{};
        CUIStatic* sign{};
        CUIProgressBar* bar{};
        u32 sign_color{}, bar_color{};
        float hold{};             // seconds; 0: it is always there
        float opacity{1.f}, faded{};
        float value{-1.f};
        float changed{-1000.f};   // when
        float seen{1.f};          // how much of it is, now
    };
    struct SHazard
    {
        CUIStatic* icon{};
        std::array<shared_str, 4> textures; // of the degrees, empty where the interface has none
        u32 color{};
        std::optional<ui::HudHazardView> shown;
    };
    class FireMode;

    void InitVital(CUIXml& xml, SVital& vital, pcstr group, pcstr bar, CUIWindow* parent);
    void InitWeapon(CUIXml& xml);
    void InitHazard(CUIXml& xml, ui::HudHazard hazard, pcstr node, pcstr texture);

    void ShowVital(SVital& vital, float value, bool warns);
    void FadeVital(SVital& vital, bool bad);
    void ShowHealth(float health);
    void ShowArmor(float condition);
    void ShowWeapon();
    void ShowIcon(const std::optional<ui::ItemView>& icon);
    void ShowTold(bool told);
    void ShowHazards(const std::array<ui::HudHazardView, size_t(ui::HudHazard::Count)>& hazards);

    SVital m_health, m_stamina;
    float m_last_health{};

    CUIStatic* m_armor_group{};
    CUIProgressBar* m_armor{};
    CUIStatic* m_bleeding{};
    CUIProgressShape* m_radiation{};
    UI_Arrow* m_arrow{};
    UI_Arrow* m_arrow_shadow{};

    std::array<SHazard, size_t(ui::HudHazard::Count)> m_hazards;
    shared_str m_danger_animation;

    CUIStatic* m_ammo{};     // "in the magazine/in all"
    CUIStatic* m_rounds{};   // in the magazine
    CUIStatic* m_kinds[3]{}; // of each kind of cartridges
    CUIStatic* m_grenades{};
    CUIStatic* m_fire_mode{};
    FireMode* m_fire_signs{};
    CUIStatic* m_jammed{};
    CUIItemIcon* m_icon{};
    u32 m_rounds_color{};
    // Where the picture of the cartridges keeps its right edge and what stands beside it makes room for it.
    float m_icon_cell{}, m_icon_gap{}, m_icon_right{}, m_icon_took{};

    ui::Binder m_binder;
};
