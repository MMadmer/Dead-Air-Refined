// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Inventory.h"

class CUIActorMenu;
class CUICharacterInfo;
class CUIStatic;
class CUIWeightBar;
class CUIXml;

// The player's own side of CUIActorMenu, in every mode: his face and money, the bag with its load, the clock. A widget
// is there when the layout has its node.
class CActorMenuBag
{
    CUIActorMenu& m_menu;
    CUICharacterInfo* m_face;
    CUIStatic* m_money;
    CUIStatic* m_clock;
    CUIWeightBar* m_load;
    // As the layout places them before a technician.
    CUIStatic* m_bench_money{};
    CUIWeightBar* m_bench_load{};

public:
    CActorMenuBag(CUIActorMenu& menu, CUIXml& xml);

    void Bind(ui::Binder& shown);
    void ShowFor(EMenuMode mode);
};
