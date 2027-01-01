// File:        UIListWndEx.cpp
// Description: Extended ListItem
//              Required to use feature "Selected Item"
// Created:
// Author:      Serhiy O. Vynnychenko
// Mail:        narrator@gsc-game.kiev.ua

// Copyright:   2004 GSC Game World

#include "pch.hpp"

#include "UIListItemEx.h"
#include "TunedColor.h"

namespace
{
struct ChosenRow
{
    u32 chosen;

    void Read(const Tuning::Section& in) { ui::tuned::Color(in, chosen, "chosen"); }
};
const Tuning::Table<ChosenRow> g_chosen_row{"engine_row_list"};
} // namespace

CUIListItemEx::CUIListItemEx() : m_dwSelectionColor(g_chosen_row->chosen)
{
    inherited::SetTextureColor(color_argb(0, 0, 0, 0));
}

CUIListItemEx::~CUIListItemEx()
{
}

void CUIListItemEx::SendMessage(CUIWindow* /*pWnd*/, s16 msg, void* /*pData*/)
{

    switch (msg)
    {
    case LIST_ITEM_SELECT:
        this->SetTextureColor(m_dwSelectionColor);
        //this->Draw();
        break;
    case LIST_ITEM_UNSELECT:
        this->SetTextureColor(color_argb(0, 0, 0, 0));
        //this->Draw();
        break;
    }
}

void CUIListItemEx::SetSelectionColor(u32 dwColor)
{
    m_dwSelectionColor = dwColor;
}

