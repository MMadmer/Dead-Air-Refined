//=============================================================================
//  Filename:   UIGameLog.h
//	Created by Vitaly 'Mad Max' Maximov, mad-max@gsc-game.kiev.ua
//	Copyright 2005. GSC Game World
//	---------------------------------------------------------------------------
//  Game log window
//=============================================================================

#pragma once

#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIXml;
class CUIPdaMsgListItem;
class CUIStatic;

class CUIGameLog final : public CUIScrollView
{
public:
    CUIGameLog();
    CUIStatic* AddLogMessage(LPCSTR msg);
    CUIPdaMsgListItem* AddPdaMessage();
    void Update() override;

    void SetTextAtrib(CGameFont* pFont, u32 color);
    u32 GetTextColor() { return txt_color; }

    pcstr GetDebugType() override { return "CUIGameLog"; }

private:
    WINDOW_LIST toDelList;
    u32 txt_color;
    CGameFont* m_pFont;
};
