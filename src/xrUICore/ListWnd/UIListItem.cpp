#include "pch.hpp"

#include "UIListItem.h"

CUIListItem::CUIListItem()
{
    m_eButtonState = BUTTON_NORMAL;

    m_pData = nullptr;

    m_iIndex = -1;
    m_iValue = 0;
    m_bHighlightText = false;
    m_iGroupID = -1;
    SetAutoDelete(true);
    UI().Focus().RegisterFocusable(this);
}

CUIListItem::~CUIListItem()
{
    UI().Focus().UnregisterFocusable(this);
}

void CUIListItem::InitListItem(Fvector2 pos, Fvector2 size)
{
    inherited::SetWndPos(pos);
    inherited::SetWndSize(size);
}

void CUIListItem::InitTexture(pcstr tex_name)
{
    CUIButton::InitTexture(tex_name);
    TextItemControl()->SetTextOffset({m_UIStaticItem.GetTextureRect().width(), TextItemControl()->GetTextOffset().y});
}

bool CUIListItem::IsHighlightText()
{
    return CursorOverWindow();
}
