//=============================================================================
//  Filename:   UIGameLog.h
//	Created by Vitaly 'Mad Max' Maximov, mad-max@gsc-game.kiev.ua
//	Copyright 2005. GSC Game World
//	---------------------------------------------------------------------------
//  Game log window
//=============================================================================
#include "StdAfx.h"
#include "interface/ui/UIGameLog.h"
#include "interface/ui/UIPdaMsgListItem.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_base.h"

CUIGameLog::CUIGameLog()
{
    txt_color = 0xff000000;
    m_pFont = nullptr;
}

CUIStatic* CUIGameLog::AddLogMessage(LPCSTR msg)
{
    CUIStatic* pItem{};
    ADD_TEXT_TO_VIEW3(msg, pItem, this);
    pItem->SetFont(m_pFont);
    pItem->SetTextColor(txt_color);
    pItem->SetColorAnimation("ui_main_msgs_short", LA_ONLYALPHA | LA_TEXTCOLOR, 5000.0f);
    ForceUpdate();
    return pItem;
}

CUIPdaMsgListItem* CUIGameLog::AddPdaMessage()
{
    CUIPdaMsgListItem* pItem = xr_new<CUIPdaMsgListItem>();
    pItem->InitPdaMsgListItem(Fvector2().set(GetDesiredChildWidth(), 10.0f));
    pItem->SetColorAnimation("ui_main_msgs_short", LA_ONLYALPHA | LA_TEXTCOLOR | LA_TEXTURECOLOR);
    AddWindow(pItem, true);

    return pItem;
}

void CUIGameLog::SetTextAtrib(CGameFont* pFont, u32 color)
{
    m_pFont = pFont;
    txt_color = color;
}

void CUIGameLog::Update()
{
    CUIScrollView::Update();
    toDelList.clear();

    auto it = m_pad->GetChildWndList().begin();
    auto it_e = m_pad->GetChildWndList().end();

    for (; it != it_e; ++it)
    {
        CUILightAnimColorConroller* pItem = smart_cast<CUILightAnimColorConroller*>(*it);

        if (!pItem->IsColorAnimationPresent())
            toDelList.push_back(*it);
    }

    // Delete elements
    it_e = toDelList.end();

    for (it = toDelList.begin(); it != it_e; ++it)
        RemoveWindow(*it);

    // REMOVE INVISIBLE AND PART VISIBLE ITEMS
    if (m_flags.test(eNeedRecalc))
        RecalcSize();

    toDelList.clear();
    Frect visible_rect;
    GetAbsoluteRect(visible_rect);
    it_e = m_pad->GetChildWndList().end();
    for (it = m_pad->GetChildWndList().begin(); it != it_e; ++it)
    {
        Frect r;
        (*it)->GetAbsoluteRect(r);
        r.shrink(3.0f, 3.0f);

        if (!(visible_rect.in(r.lt.x, r.lt.y) && visible_rect.in(r.rb.x, r.lt.y) && visible_rect.in(r.lt.x, r.rb.y) &&
                visible_rect.in(r.rb.x, r.rb.y)))
            toDelList.push_back(*it);
    }

    // Delete elements
    it_e = toDelList.end();
    for (it = toDelList.begin(); it != it_e; ++it)
        RemoveWindow(*it);

    if (m_flags.test(eNeedRecalc))
        RecalcSize();
}
