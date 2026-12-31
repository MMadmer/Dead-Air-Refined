// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Options.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/Callbacks/UIWndCallback.h"

extern int g_first_choices; // of the console: the last edition the player has seen

class CUIButton;
class CUICheckButton;
class CUIComboBox;

// The few settings a player is asked for before his first game. A choice is a check of the layout with the console
// variable it sets (choice_0, choice_1 and so on), the colours of the picture are a list. Each works as soon as it is made.
class CUIFirstChoicesWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    // One more with every choice that is added: who has seen fewer is asked again.
    static constexpr int Edition = 2;

    CUIFirstChoicesWnd();

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr GetDebugType() override { return "CUIFirstChoicesWnd"; }

    std::function<void()> done; // the player has seen them

private:
    void OnChoice(CUIWindow*, void*);
    void OnColors(CUIWindow*, void*);
    void OnDone(CUIWindow*, void*);
    void ShowColors(const ui::PictureColors& colors);

    ui::Binder m_binder;
    xr_vector<CUICheckButton*> m_choices;
    CUIComboBox* m_colors{};
    CUIButton* m_done{};
};
