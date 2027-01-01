// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Items/UIItemScales.h"

class CUIItemIcon;
class CUIShape;

// The card of a weapon: its scales, the ammunition it takes with what is loaded, a tick of the magazine for each round, and
// its faults.
class CUIWpnParams final : public CUIItemScales
{
public:
    CUIWpnParams() : CUIItemScales("Weapon Params") {}

    bool InitFromXml(CUIXml& xml);
    void ShowWeapon(const ui::ItemCard& card);

    pcstr GetDebugType() override { return "CUIWpnParams"; }

private:
    struct SKind
    {
        CUIItemIcon* icon{};
        CUIShape* loaded{};
    };

    void ShowWords(const ui::ItemRounds& rounds);
    // Returns where the next part begins.
    float PlaceRounds(const ui::ItemRounds& rounds, float top);
    float PlaceFaults(const xr_string& faults, float top);
    SKind& KindAt(size_t index);

    // The ammunition as pictures in a row, as many as there are.
    CUIWindow* m_ammo{};
    xr_vector<SKind> m_kinds;
    CUIShape* m_loaded_look{};
    CUIShape* m_magazine{};
    Fvector2 m_kind_size{};
    float m_kind_gap{}, m_line_gap{}, m_magazine_least{}, m_tick_most{};
    // As the layout has them: from the rows down to the ammunition, and the least height of the faults.
    float m_rounds_apart{}, m_faults_least{};
    u32 m_pale{0xFFFFFFFF};

    // The same in words and with a place for each picture.
    CUIStatic* m_ammo_count{};
    CUIStatic* m_ammo_used{};
    CUIItemIcon* m_ammo_types[3]{};

    CUIWindow* m_faults{};
    CUIStatic* m_faults_words{};
};

// The condition of what has no other values.
class CUIConditionParams final : public CUIItemScales
{
public:
    CUIConditionParams() : CUIItemScales("Condition Params") {}

    bool InitFromXml(CUIXml& xml);

    pcstr GetDebugType() override { return "CUIConditionParams"; }
};
