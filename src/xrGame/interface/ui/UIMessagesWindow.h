// File:		UIMessagesWindow.h
// Description:	Window with the game log (PDA messages)
// Created:		22.04.2005
// Author:		Serge Vynnychenko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#pragma once

#include "xrUICore/Windows/UIWindow.h"

class CUIGameLog;
struct GAME_NEWS_DATA;

class CUIMessagesWindow final : public CUIWindow
{
public:
    CUIMessagesWindow();

    void AddIconedPdaMessage(const GAME_NEWS_DATA* news);

    void AddLogMessage(const shared_str& msg) const;
    void Show(bool show) override;

    pcstr GetDebugType() override { return "CUIMessagesWindow"; }

protected:
    virtual void Init(float x, float y, float width, float height);

    CUIGameLog* m_pGameLog{};

};
