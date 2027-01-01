// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIRankFaction.h"

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/PdaRanksData.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIStatic.h"

void CUIRankFaction::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    const auto part = [&](const pcstr node) { return UIHelper::CreateStatic(xml, pda::Node(path, node), this, false); };
    const auto bar = [&](const pcstr node) {
        return UIHelper::CreateProgressBar(xml, pda::Node(path, node), this, false);
    };
    m_place = part("serial_number");
    m_name = part("name");
    m_icon = part("icon");
    part("icon_over");
    CUIStatic* const location = part("location_static");
    m_location = part("location_value");
    CUIStatic* const power = part("power_static");
    m_power = part("power_value");
    m_worst = bar("relation_minus");
    m_worse = bar("relation_center_minus");
    m_better = bar("relation_center_plus");
    m_best = bar("relation_plus");
    for (const pcstr node : {"origin_static", "border_minus", "border_plus", "enemy_static", "frined_static"})
        part(node);
    m_up = part("rating_up");
    m_down = part("rating_down");

    const auto after = [](CUIStatic* const caption, CUIStatic* const value) {
        if (!caption || !value)
            return;
        caption->AdjustWidthToText();
        value->SetWndPos(
            {caption->GetWndPos().x + caption->GetWidth() + g_pda_ranks->faction_gap, value->GetWndPos().y});
    };
    after(location, m_location);
    after(power, m_power);
}

void CUIRankFaction::Show(const ui::FactionStanding& faction, const int place, const int moved)
{
    pda::write(m_place, place);
    pda::write(m_name, faction.name);
    pda::show_picture(m_icon, faction.icon);
    pda::write(m_location, faction.location);
    pda::write(m_power, iFloor(faction.power + 0.5f));
    if (m_up)
        m_up->SetVisible(moved > 0);
    if (m_down)
        m_down->SetVisible(moved < 0);

    const auto fill = [](CUIProgressBar* const inner, CUIProgressBar* const outer, const float length) {
        const float most = inner ? inner->GetRange_max() : 0.f;
        if (inner)
            inner->SetProgressPos(std::min(length, most));
        if (outer)
            outer->SetProgressPos(std::max(length - most, 0.f));
    };
    const float goodwill = float(faction.goodwill);
    fill(m_better, m_best, std::max(goodwill, 0.f));
    fill(m_worse, m_worst, std::max(-goodwill, 0.f));
}
