// File:		UISubLine.cpp
// Description:	Text line. Owns color attribute
// Created:		04.04.2005
// Author:		Serge Vynnycheko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#include "pch.hpp"
#include "UISubLine.h"
#include "ui_base.h"

const CTextRun& CUISubLine::Run(const CGameFont* pFont) const
{
    if (!pFont->Current(m_run))
        pFont->Layout(m_run, m_text);
    return m_run;
}

void CUISubLine::Draw(CGameFont* pFont, float x, float y, u32 text_color) const
{
    pFont->SetColor(m_color ? subst_alpha(*m_color, color_get_A(text_color)) : text_color);
    pFont->Draw(Run(pFont), UI().ClientToScreenScaledX(x), UI().ClientToScreenScaledY(y));
}
