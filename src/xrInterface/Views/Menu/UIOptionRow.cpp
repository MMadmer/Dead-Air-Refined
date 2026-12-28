// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIOptionRow.h"

#include "xrUICore/Static/UIShape.h"
#include "xrUICore/ui_focus.h"

CUIOptionRow::CUIOptionRow() : CUIStatic("CUIOptionRow") {}

CUIOptionRow::~CUIOptionRow()
{
    if (m_closed)
        UI().Focus().UnregisterFocusable(this);
}

void CUIOptionRow::SetCaption(CUIStatic* caption)
{
    m_caption = caption;
    m_open_color = caption ? caption->GetTextColor() : 0;
}

void CUIOptionRow::SetClosed(bool closed)
{
    if (m_closed == closed)
        return;
    m_closed = closed;
    if (closed)
        UI().Focus().RegisterFocusable(this);
    else
        UI().Focus().UnregisterFocusable(this);

    if (m_caption)
    {
        u32 color = m_open_color;
        if (closed)
            UITheme::Color("text_muted", color);
        m_caption->SetTextColor(color);
    }
    Stale();
}

u8 CUIOptionRow::ShapeLook() const { return CursorOverWindow() ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal; }
