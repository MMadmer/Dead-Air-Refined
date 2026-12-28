// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIScrollView;

// The news, the newest at the bottom: the list "sp_log_list" of messages_window.xml and the row of maingame_pda_msg.xml.
class CUIMessagesWindow final : public CUIWindow
{
public:
    CUIMessagesWindow();

    void Update() override;

    pcstr GetDebugType() override { return "CUIMessagesWindow"; }

private:
    class Row;

    void ShowNews();
    void DropGone();

    CUIScrollView* m_log{};
    u32 m_last{}; // the newest one that was shown
    int m_kept{}; // free of the screen along its edges
    ui::Binder m_binder;
};
