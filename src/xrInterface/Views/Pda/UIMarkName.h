// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Map.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIEditBox;
class CUI3tButton;

// The sheet over the map where the player gives a mark of his own another name. The layout is pda_mark_name.xml.
class CUIMarkName final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIMarkName();

    void Open(ui::MarkId mark, const shared_str& words);
    void Close();

    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;

    pcstr GetDebugType() override { return "CUIMarkName"; }

private:
    void Accept();

    CUIEditBox* m_name;
    CUI3tButton* m_accept;
    CUI3tButton* m_cancel;
    ui::MarkId m_mark{};
};
