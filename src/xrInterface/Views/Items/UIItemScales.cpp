// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIItemScales.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/ProgressBar/UIDoubleProgressBar.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

u32 item_tone_color(const ui::Tone tone, const bool words)
{
    constexpr pcstr names[] = {"text", "good", "warn", "bad"};
    u32 color = 0xFFFFFFFF;
    UITheme::Color(words && tone == ui::Tone::Bad ? "negative" : names[size_t(tone)], color);
    return color;
}

float item_text_width(CUIStatic& text)
{
    float width = text.GetFont()->SizeOf_(text.GetText());
    UI().ClientToScreenScaledWidth(width);
    return width;
}

CUIStatic* item_text_like(CUIStatic& look, CUIWindow& parent)
{
    auto* const made = xr_new<CUIStatic>("text");
    made->SetAutoDelete(true);
    parent.AttachChild(made);
    made->SetWndRect(look.GetWndRect());
    made->SetFont(look.GetFont());
    made->SetTextColor(look.GetTextColor());
    CUILines& from = *look.TextItemControl();
    made->SetTextAlignment(from.GetTextAlignment());
    made->SetVTextAlignment(from.GetVTextAlignment());
    made->SetTextOffset(from.GetTextOffset().x, from.GetTextOffset().y);
    return made;
}

void CUIItemRule::Init(CUIXml& xml, const pcstr node, const pcstr line, CUIWindow& block)
{
    string256 path;
    m_line = UIHelper::CreateStatic(xml, strconcat(path, node, ":", line), &block, false);
    m_below = xml.ReadAttribFlt(node, 0, "rows_top", m_line ? m_line->GetWndPos().y + m_line->GetHeight() : 0.f);
}

void CUIItemRule::Stretch(const float width)
{
    if (m_line)
        m_line->SetWidth(width - m_line->GetWndPos().x);
}

void CUIItemScales::ReadBlock(CUIXml& xml, const pcstr node)
{
    CUIXmlInit::InitWindow(xml, node, 0, this);
    m_columns = xml.ReadAttribInt(node, 0, "columns", 0);
    m_gap = xml.ReadAttribFlt(node, 0, "column_gap", 0.f);
    m_step = xml.ReadAttribFlt(node, 0, "row_step", 0.f);
    m_rule.Init(xml, node, "prop_line", *this);
    m_height = m_rows_bottom = GetHeight();
}

CUIItemScales::SRow& CUIItemScales::AddRow(const pcstr name)
{
    auto* const cell = xr_new<CUIWindow>(name);
    cell->SetAutoDelete(true);
    cell->SetWndSize(GetWndSize());
    AttachChild(cell);
    return m_rows.emplace_back(SRow{.name = name, .cell = cell});
}

void CUIItemScales::ReadBar(CUIXml& xml, const pcstr node, SRow& row)
{
    if (!xml.NavigateToNode(node, 0))
        return;
    row.bar = xr_new<CUIDoubleProgressBar>();
    row.bar->SetAutoDelete(true);
    row.cell->AttachChild(row.bar);
    row.bar->InitFromXml(xml, node);
}

void CUIItemScales::ReadValue(CUIXml& xml, const pcstr node, SRow& row, const pcstr unit)
{
    row.value = UIHelper::CreateStatic(xml, node, row.cell, false);
    if (!row.value)
        return;
    row.magnitude = xml.ReadAttribFlt(node, 0, "magnitude", 100.f);
    row.unit = unit;
    row.color = row.value->GetTextColor();
}

void CUIItemScales::ShowScales(const std::span<const ui::ItemScale> scales)
{
    for (const SRow& row : m_rows)
        row.cell->Show(false);

    const float column = m_columns ? (GetWidth() - m_gap * float(m_columns - 1)) / float(m_columns) : 0.f;
    if (m_columns)
        m_rule.Stretch(GetWidth());
    int placed = 0;
    m_rows_bottom = m_columns ? m_rule.Below() : m_height;
    float below = m_rule.Below();
    for (const ui::ItemScale& scale : scales)
    {
        const auto row = std::ranges::find(m_rows, scale.row, &SRow::name);
        if (row == m_rows.end())
            continue;

        CUIWindow& cell = *row->cell;
        cell.Show(true);
        if (m_columns)
        {
            const float x = float(placed % m_columns) * (column + m_gap), y = m_rule.Below() + float(placed / m_columns) * m_step;
            cell.SetWndRect(Frect().set(x, y, x + column, y + m_step));
            m_rows_bottom = y + m_step;
            // the number takes the right end of the row, the scale what is left
            const float number = row->value ? row->value->GetWidth() : 0.f;
            if (row->value)
                row->value->SetWndPos({column - number, row->value->GetWndPos().y});
            if (row->bar)
                row->bar->SetBarWidth(column - row->bar->BarLeft() - number);
        }
        else if (row->stacked)
        {
            cell.SetWndPos({0.f, below});
            m_rows_bottom = below += cell.GetHeight();
        }
        ++placed;

        const u32 tone = scale.tone == ui::Tone::Plain ? 0 : item_tone_color(scale.tone, false);
        if (row->bar)
        {
            row->bar->SetFillColor(tone);
            row->bar->SetTwoPos(scale.share * 100.f, (scale.was < 0.f ? scale.share : scale.was) * 100.f);
        }
        if (row->value)
        {
            // a whole one only when nothing of it is lost
            row->value->SetText((ui::decimal(float(iFloor(scale.share * row->magnitude + 0.01f)), 0) + row->unit).c_str());
            row->value->SetTextColor(tone ? tone : row->color);
        }
        if (row->caption)
            row->caption->SetText(scale.name.c_str());
        if (row->sign)
            row->sign->m_stat_hint_text = scale.name;
    }
}
