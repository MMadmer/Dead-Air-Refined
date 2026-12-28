// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIThingCell.h"

#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr float wear_steps = 13.f; // of a scale that is a picture, as in the cells of a bag
constexpr u32 dim_alpha = 90;

SUIShapeStyle& gain_ticks(CUIStatic& gain) { return gain.GetShapeSkin()->looks[SUIShapeSkin::Normal]; }
} // namespace

void CUIThingCell::Init(CUIXml& xml, pcstr path, int index)
{
    CUIXmlInit::InitStatic(xml, path, index, this);

    const XML_NODE stored = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode(path, index));

    if (xml.NavigateToNode("picture", 0))
    {
        m_picture = xr_new<CUIItemIcon>("Picture");
        m_picture->SetAutoDelete(true);
        AttachChild(m_picture);
        CUIXmlInit::InitStatic(xml, "picture", 0, m_picture);
        m_cell = xml.ReadAttribFlt("picture", 0, "cell", 0.f);
    }
    m_wear = UIHelper::CreateProgressBar(xml, "wear", this, false);
    if (m_wear)
    {
        m_wear_width = m_wear->GetWidth();
        m_wear->Show(false);
    }
    m_count = UIHelper::CreateStatic(xml, "count", this, false);
    if (m_count)
    {
        m_count_place = m_count->GetWndRect();
        m_count->Show(false);
    }
    m_gain = UIHelper::CreateStatic(xml, "gain", this, false);
    if (m_gain && !m_gain->GetShapeSkin())
    {
        DetachChild(m_gain);
        m_gain = nullptr;
    }
    if (m_gain)
    {
        m_gain_width = m_gain->GetWidth();
        m_gain_step = gain_ticks(*m_gain).segment;
        m_gain->Show(false);
    }

    xml.SetLocalRoot(stored);
}

bool CUIThingCell::ShowObject(u16 id)
{
    const auto view = ui::items().of(id);
    if (!view)
    {
        Clear();
        return false;
    }
    if (m_picture)
        m_picture->Show(*view, false, m_cell);
    m_stat_hint_text = view->name;
    if (m_wear)
    {
        const bool shown = view->condition >= 0.f || (!view->rounds && view->uses >= 0 && view->uses_most > 1);
        m_wear->Show(shown);
        if (shown)
            CUICellItem::ShowWear(*m_wear, *view, m_wear_width, wear_steps);
    }
    return true;
}

bool CUIThingCell::ShowSection(pcstr section)
{
    const auto view = ui::items().of_section(section);
    if (!view)
    {
        Clear();
        return false;
    }
    if (m_picture)
        m_picture->Show(*view, false, m_cell);
    m_stat_hint_text = view->name;
    // what is not made yet is not worn
    if (m_wear)
        m_wear->Show(false);
    return true;
}

void CUIThingCell::Clear()
{
    if (m_picture)
        m_picture->Show(ui::ItemView{});
    if (m_wear)
        m_wear->Show(false);
    m_stat_hint_text = nullptr;
    SetCount(0);
    SetGain(0);
}

void CUIThingCell::SetCount(int count)
{
    if (!m_count)
        return;
    m_count->Show(count > 1);
    if (count <= 1)
        return;

    string16 text;
    xr_sprintf(text, "%d", count);
    m_count->SetText(text);
    // The plate stands out from the number by half of its own height and keeps its right side.
    m_count->AdjustWidthToText();
    const float around = m_count_place.height() * 0.5f * UI().get_current_kx();
    const float width = std::max(m_count_place.width(), m_count->GetWidth() + around);
    m_count->SetWidth(width);
    m_count->SetWndPos({m_count_place.rb.x - width, m_count_place.lt.y});
}

void CUIThingCell::SetGain(int percent)
{
    if (!m_gain)
        return;
    m_gain->Show(percent > 0);
    if (percent <= 0)
        return;

    // Closer to one another when there are too many of them for the place; whole pixels, as the ticks are drawn.
    SUIShapeStyle& ticks = gain_ticks(*m_gain);
    const float across = UI().ClientToScreenScaledX(1.f), unit = UI().ClientToScreenScaledY(1.f);
    const float gap = std::max(1.f, std::round(ticks.gap * unit));
    const float step = std::max(gap + 1.f,
        std::floor(std::min(m_gain_step * unit, (m_gain_width * across + gap) / float(percent))));
    ticks.gap = gap / unit;
    ticks.segment = step / unit;
    // As a share of the whole place: a scale cut to one tick would be higher than it is wide, and so an upright one.
    ticks.fraction = std::min(float(percent) / std::floor((m_gain_width * across + gap) / step), 1.f);
    m_gain->Stale();
}

void CUIThingCell::SetDim(bool dim)
{
    if (m_picture)
        m_picture->SetTextureColor(dim ? subst_alpha(0xFFFFFFFF, dim_alpha) : 0xFFFFFFFF);
}
