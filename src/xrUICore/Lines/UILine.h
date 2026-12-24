// File:		UILine.h
// Description:	Single text line
// Created:		11.03.2005
// Author:		Serge Vynnycheko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#pragma once

#include "UISubLine.h"

class CUILine final
{
    friend class CUILines;

public:
    void AddSubLine(CUISubLine&& subLine) { m_subLines.emplace_back(std::move(subLine)); }

    void Clear() { m_subLines.clear(); }

    [[nodiscard]]
    bool IsEmpty() const { return m_subLines.empty(); }
    // Without the colours.
    xr_string Text() const;

    // Cuts the text at every written "\n"; true if there was one. With `keep_empty_end` a text that ends with one has an
    // empty line after it.
    bool ProcessNewLines(bool keep_empty_end);

    void Draw(CGameFont* pFont, float x, float y, u32 text_color) const;

protected:
    xr_vector<CUISubLine> m_subLines;
};
