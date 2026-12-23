// File:		UISubLine.h
// Description:	Text line. Owns color attribute
// Created:		04.04.2005
// Author:		Serge Vynnycheko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#pragma once

#include "xrEngine/GameFont.h"

#include <optional>

class CUISubLine final
{
public:
    // `text_color` colours a line without a colour of its own and gives any line its transparency.
    void Draw(CGameFont* pFont, float x, float y, u32 text_color) const;
    // In pixels.
    float Width(CGameFont* pFont) const { return Run(pFont).Width(); }

public:
    xr_string m_text;
    std::optional<u32> m_color; // named by a tag of the text
    bool m_last_in_line{};
    mutable CTextRun m_run{}; // read through Run()

    const CTextRun& Run(const CGameFont* pFont) const;
};

static_assert(std::is_aggregate_v<CUISubLine>,
    "CUISubLine being aggregate is just convenient. "
    "If you don't think like that just remove this assert, "
    "but make sure that code using CUISubLine is working correctly.");
