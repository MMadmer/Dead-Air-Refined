#pragma once

#include "xrUICore/Windows/UIWindow.h"

#include "interface/UIDialogHolder.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/UIMessages.h"

// What a button of the gamepad does in a window: "sign words" at the bottom of the screen.
struct SPadHint
{
    EGameActions action;
    shared_str words;
};

class CUIDialogWnd : public CUIWindow
{
private:
    using inherited = CUIWindow;
    CDialogHolder* m_pParentHolder;
    xr_vector<SPadHint> m_pad_hints;

protected:
public:
    bool m_bWorkInPause;
    CUIDialogWnd(pcstr window_name);
    virtual ~CUIDialogWnd();

    virtual void Show(bool status) override;

    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;

    CDialogHolder* GetHolder() const { return m_pParentHolder; }
    void SetHolder(CDialogHolder* h);

    virtual bool StopAnyMove() { return true; }
    // Every press, hold, wheel and look is the window's: the game's scripts, the game and the actor get none while it
    // is on top (releases still go on, so nothing held as it opened stays pressed). Level_input.cpp.
    virtual bool TakesAllInput() const { return false; }
    virtual bool NeedCursor() const { return true; }
    virtual bool NeedCenterCursor() const { return true; }
    virtual bool WorkInPause() const { return m_bWorkInPause; }
    virtual bool Dispatch(int cmd, int param) { return true; }
    // The hints of this moment, in their order.
    virtual void PadHints(xr_vector<SPadHint>& hints) const;
    // A hint of the window's own, before "Select" and "Back"; no words take it away.
    void SetPadHint(EGameActions action, pcstr words);
    virtual void ShowOrHideDialog(bool bDoHideIndicators);
    virtual void ShowDialog(bool bDoHideIndicators);
    virtual void HideDialog();

    virtual bool IR_process();

    pcstr GetDebugType() override { return "CUIDialogWnd"; }
    void FillDebugInfo() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow, CDialogHolder);
};
