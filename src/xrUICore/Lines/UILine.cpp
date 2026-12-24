// File:		UILine.cpp
// Description:	Single text line
// Created:		05.04.2005
// Author:		Serge Vynnycheko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#include "pch.hpp"
#include "UILine.h"
#include "ui_base.h"

bool CUILine::ProcessNewLines(bool keep_empty_end)
{
    constexpr std::string_view new_line = "\\n";

    bool found = false;
    xr_vector<CUISubLine> cut;
    for (CUISubLine& subline : m_subLines)
    {
        size_t from = 0;
        for (size_t to; (to = subline.m_text.find(new_line, from)) != xr_string::npos; from = to + new_line.size())
            cut.push_back({ subline.m_text.substr(from, to - from), subline.m_color, true });

        if (!from)
            cut.push_back(std::move(subline));
        else
        {
            found = true;
            if (keep_empty_end || from < subline.m_text.size())
                cut.push_back({ subline.m_text.substr(from), subline.m_color, subline.m_last_in_line });
        }
    }
    m_subLines = std::move(cut);
    return found;
}

xr_string CUILine::Text() const
{
    xr_string text;
    for (const CUISubLine& subline : m_subLines)
        text += subline.m_text;
    return text;
}

void CUILine::Draw(CGameFont* pFont, float x, float y, u32 text_color) const
{
    float length = 0;

    for (const auto& subline : m_subLines)
    {
        subline.Draw(pFont, x + length, y, text_color);
        float ll = subline.Width(pFont);
        UI().ClientToScreenScaledWidth(ll);
        length += ll;
    }
}
