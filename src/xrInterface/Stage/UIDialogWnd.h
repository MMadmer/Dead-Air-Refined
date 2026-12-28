#pragma once

#include "xrUICore/Windows/UIWindow.h"

#include "xrInterface/Stage/InputRow.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrUICore/UIMessages.h"

class CUIHintStrip;
class CUIXml;

class CUIDialogWnd : public CUIWindow
{
private:
    using inherited = CUIWindow;
    CDialogHolder* m_pParentHolder{};
    xr_vector<SInputRow> m_input;
    xr_vector<SHint> m_said;
    CUIHintStrip* m_strip{};
    shared_str m_back_words{"st_pad_back"};
    // Where the gamepad's focus stood when the window was last on top, and in what the chooser shows; asked of the focus
    // system before they are used.
    const CUIWindow* m_pad_stood{};
    const CUIWindow* m_pad_stood_in{};
    CUIWindow* m_pad_chooser{};
    CUIWindow* m_pad_shown{};
    friend class CDialogHolder;
    friend class CPadStage;

protected:
public:
    bool m_bWorkInPause;
    bool m_watches_sticks{};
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
    // It is drawn on a thing of the world and not over the frame.
    virtual bool DrawnElsewhere() const { return false; }
    // A script's window, closed before its state ends.
    virtual bool OfScript() const { return false; }

    // What the buttons and keys do here, besides choosing what stands under the focus and going back. A row takes the place
    // of an earlier one of the same button.
    void AddInput(SInputRow row);
    void RemoveInput(EGameActions action);
    const xr_vector<SInputRow>& Input() const { return m_input; }
    // The words of a button the window takes by itself; none take them away.
    void SetPadHint(EGameActions action, pcstr words);
    // What the strip says in place of the rows while a control of the window has all the keys; nothing: the rows again.
    void SayInstead(xr_vector<SHint>&& hints) { m_said = std::move(hints); }
    const xr_vector<SHint>& SaidInstead() const { return m_said; }
    // Puts the strip of hints where the layout has the node. A window without one has its hints at the edge of the screen.
    // `form`: the window the strip stands in when that is not the dialog itself.
    void InitHintStrip(CUIXml& xml, pcstr path = "hint_strip", CUIWindow* form = nullptr);
    CUIHintStrip* HintStrip() const { return m_strip; }
    // The words beside the button that leads back; none: it does not.
    // A mouse closes the window by a sign of its own.
    virtual bool HasCross() const { return false; }
    virtual pcstr BackWords() const { return m_back_words.size() ? m_back_words.c_str() : nullptr; }

    // Where the gamepad begins in the window; none: at the topmost of what can be chosen.
    virtual CUIWindow* PadEntry() { return nullptr; }
    // A window of two parts: a column that chooses, and what the chosen shows. The steps stay in the part they are in: a
    // choice in the column goes in, and the way back leads to the column first.
    void SetPadParts(CUIWindow* chooser, CUIWindow* shown)
    {
        m_pad_chooser = chooser;
        m_pad_shown = shown;
    }
    // The stick moves the cursor and does not step: a map, a wheel.
    virtual bool PointsFreely() const { return false; }
    // A picture in the window follows the right stick, which does nothing else then, and the left one changes no value.
    void WatchSticks(bool watches) { m_watches_sticks = watches; }
    bool WatchesSticks() const { return m_watches_sticks; }

    virtual void ShowOrHideDialog(bool bDoHideIndicators);
    virtual void ShowDialog(bool bDoHideIndicators);
    virtual void HideDialog();

    virtual bool IR_process();

    pcstr GetDebugType() override { return "CUIDialogWnd"; }
    void FillDebugInfo() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow, CDialogHolder);
};
