// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Items/UIItemScales.h"

// The card of a suit or a helmet: its condition and what it guards from.
class CUIOutfitInfo final : public CUIItemScales
{
public:
    CUIOutfitInfo() : CUIItemScales("CUIOutfitInfo") {}

    bool InitFromXml(CUIXml& xml);
    void ShowArmour(const ui::ItemCard& card);

    pcstr GetDebugType() override { return "CUIOutfitInfo"; }
};
