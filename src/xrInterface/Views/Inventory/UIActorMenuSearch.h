// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Inventory.h"

class CUI3tButton;
class CUIActorMenu;
class CUICharacterInfo;
class CUIItemIcon;
class CUIShape;
class CUIStatic;
class CUIWeightBar;
class CUIXml;

// The other side of CUIActorMenu: who or what it is, its things and their weight, taking them all. A box has its name
// and its picture where a person has his. In a trade the things are the trader's stock.
class CActorMenuSearch
{
    CUIActorMenu& m_menu;
    CUICharacterInfo* m_face;
    CUIShape* m_attitude;
    // Its gap behind the name; the height of the name, and of one with nothing under it.
    float m_attitude_gap{}, m_name_at{}, m_name_alone_at{};
    CUIStatic* m_box_name;
    CUIItemIcon* m_box_look{};
    CUI3tButton* m_take_all;
    // On the button, when the layout puts it there: it comes and goes with it.
    CUIWeightBar* m_load;
    bool m_load_on_button;

    void ShowWho();
    void PlaceName();
    void ShowTheirs();

public:
    CActorMenuSearch(CUIActorMenu& menu, CUIXml& xml);

    void Bind(ui::Binder& shown);
    void ShowFor(EMenuMode mode);
    void SetSide(bool theirs);
};
