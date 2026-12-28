// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Pda/UIRows.h"

class CUIProgressBar;

namespace ui
{
struct FactionStanding;
}

// A faction in the list of their powers.
class CUIRankFaction final : public CUIRow
{
public:
    CUIRankFaction() : CUIRow("CUIRankFaction") {}

    void Init(CUIXml& xml, pcstr path);
    using CUIWindow::Show;
    // `moved`: by how many places it went up since the player looked last.
    void Show(const ui::FactionStanding& faction, int place, int moved);
    pcstr GetDebugType() override { return "CUIRankFaction"; }

private:
    CUIStatic* m_place{};
    CUIStatic* m_name{};
    CUIStatic* m_icon{};
    CUIStatic* m_location{};
    CUIStatic* m_power{};
    CUIStatic* m_up{};
    CUIStatic* m_down{};
    // Towards an enemy and towards a friend; the outer ones go on from the inner.
    CUIProgressBar* m_worse{};
    CUIProgressBar* m_worst{};
    CUIProgressBar* m_better{};
    CUIProgressBar* m_best{};
};
