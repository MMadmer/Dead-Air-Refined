// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Talk.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUITalkDialogWnd;

// The window of the talk. Its opening begins the talk and its closing ends it; under the trade or the repair it
// stays open and shows nothing.
class CUITalkWnd final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    explicit CUITalkWnd(ui::Talk& talk = ui::talk());

    // What may be answered is asked of the game again: something changed hands in the trade.
    void NeedUpdateQuestions();

    void Show(bool status) override;
    void Update() override;

    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;

    // The replies carry their keys themselves.
    pcstr BackWords() const override { return nullptr; }
    CUIWindow* PadEntry() override;

    pcstr GetDebugType() override { return "CUITalkWnd"; }

private:
    void ShowCovered(bool covered);
    // Goes through the door to the trade or the repair; false when there is none.
    bool OpenDoor();
    void ScrollHistory(float by);

    ui::Talk& m_talk;
    CUITalkDialogWnd* m_pane;
    ui::Binder m_binder;
    bool m_arranged{}; // nothing changed since the pane was arranged
    bool m_replied{}; // the replies are new
    bool m_keys{};
    float m_scrolled{}; // of the history, less than a unit
};
