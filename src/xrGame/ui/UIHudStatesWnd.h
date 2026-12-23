#pragma once
#include "xrUICore/Windows/UIWindow.h"
#include "xrServerEntities/inventory_space.h"
#include "hazard_sense.h"

#include <optional>

class CUIStatic;
class CUIProgressBar;
class CUIProgressShape;
class CUIXml;
class UI_Arrow;
class CActor;

class CUIHudStatesWnd final : public CUIWindow
{
private:
    using inherited = CUIWindow;

    CUIStatic* m_back;
    CUIStatic* m_back_v;
    CUIStatic* m_back_over_arrow;
    CUIStatic* m_static_health;
    CUIStatic* m_static_armor;
    CUIStatic* m_static_weapon;

    struct HazardIndicator
    {
        CUIStatic* icon{};
        std::array<shared_str, 4> textures; // of the levels, empty where the interface has none
        u32 color{};
        std::optional<HazardSense::Reading> shown;
    };
    std::array<HazardIndicator, HazardSense::SHOWN> m_hazards;
    shared_str m_danger_animation;

    CUIStatic* m_ui_weapon_cur_ammo;
    CUIStatic* m_ui_weapon_fmj_ammo;
    CUIStatic* m_ui_weapon_ap_ammo;
    CUIStatic* m_ui_weapon_third_ammo; //Alundaio
    CUIStatic* m_fire_mode;
    CUIStatic* m_ui_grenade;
    II_BriefInfo m_item_info;

    CUIStatic* m_ui_weapon_sign_ammo;
    CUIStatic* m_ui_weapon_icon;
    Frect m_ui_weapon_icon_rect;

    CUIProgressBar* m_ui_health_bar;
    CUIProgressBar* m_ui_armor_bar;
    CUIProgressBar* m_ui_stamina_bar;

    CUIProgressShape* m_progress_self;
    UI_Arrow* m_arrow{};
    UI_Arrow* m_arrow_shadow{};

    CUIStatic* m_bleeding;
    float m_last_health{};
    float m_health_blink;

    bool m_b_force_update;

public:
    CUIHudStatesWnd();

    void InitFromXml(CUIXml& xml, LPCSTR path);
    void Update() override;

    void UpdateHealth(CActor* actor);
    void SetAmmoIcon(const shared_str& sect_name);
    void UpdateActiveItemInfo(CActor* actor);

    void DrawHazards(const HazardSense& sense);

    pcstr GetDebugType() override { return "CUIHudStatesWnd"; }

private:
    void InitHazard(ALife::EInfluenceType type, CUIXml& xml, pcstr node, pcstr texture);
    void ShowHazards(const HazardSense& sense);
};
