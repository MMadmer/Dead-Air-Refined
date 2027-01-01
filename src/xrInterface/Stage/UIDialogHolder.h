#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_flags.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrUICore/Paint/UICanvas.h"
#include "xrUICore/ui_debug.h"

#include <memory>

class CUIDialogWnd;
class CUIHintStrip;
class CUIWindow;
struct ControllerAxisState;

// A window of the stack and what it drew.
class dlgItem
{
public:
    explicit dlgItem(CUIWindow* window) : wnd(window) {}

    // The window is gone, or no longer the holder's.
    void Forget()
    {
        wnd = nullptr;
        enabled = false;
        surface.Drop();
    }

    CUIWindow* wnd;
    bool enabled{ true };
    UISurface surface;
};

class recvItem
{
public:
    recvItem(CUIDialogWnd*);
    CUIDialogWnd* m_item;
    bool m_hides_indicators{}; // and the crosshair, while it is open
};

class CDialogHolder : public CUIDebuggable
{
    friend class CUIDialogWnd;

    // dialogs
    xr_vector<recvItem> m_input_receivers;
    xr_vector<dlgItem> m_dialogsToRender;
    xr_vector<dlgItem> m_dialogsToRender_new;
    // Dialogs whose holder link points here. The link is weak both ways: a dying dialog leaves the lists, a dying
    // holder clears the links.
    xr_vector<CUIDialogWnd*> m_linked_dialogs;
    CDialogHolder* m_next_holder{};
    u32 m_become_visible_time{};
    bool m_b_in_update;
    bool m_is_foremost{};

    CPadStage m_pad;
    std::unique_ptr<CUIHintStrip> m_free_strip; // of a window that has no strip of its own
    UISurface m_free_strip_surface;

    dlgItem* Shown(const CUIWindow* window);
    void ShowHints();
    void DrawPad();

    void StartMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    void StopMenu(CUIDialogWnd* pDialog);

    static void OnDialogDestroyed(CUIDialogWnd* pDialog);
    static void OnWindowDestroyed(CUIWindow* pWindow);
    void ForgetDialog(CUIDialogWnd* pDialog);
    void ForgetWindow(CUIWindow* pWindow);

protected:
    void DoRenderDialogs();
    void CleanInternals();
    void UpdateCursorVisibility();
    void StopScriptDialogs();

public:
    CDialogHolder();
    // The dialogs' back-links and the holder chain are this object's identity.
    CDialogHolder(const CDialogHolder&) = delete;
    CDialogHolder& operator=(const CDialogHolder&) = delete;
    ~CDialogHolder() override;

    // dialogs
    // Whether an open window hides the indicators and the crosshair of the game.
    bool HidesIndicators() const;
    // The windows that are open hide them no longer.
    void LetIndicators();
    CUIDialogWnd* TopInputReceiver();
    void AddDialogToRender(CUIWindow* pDialog);
    // 3D PDA focused stage: input focus for an already shown dialog / release it while the
    // dialog keeps rendering (see the .cpp notes).
    void FocusHeldDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    void UnfocusHeldDialog(CUIDialogWnd* pDialog);
    void RemoveDialogToRender(CUIWindow* pDialog);
    void SetMainInputReceiver(CUIDialogWnd* ir, bool _find_remove);
    virtual void OnFrame();
    // A window took the input: the hands of the player let go; with `stop_moves` he stands still.
    virtual void OnTakesOver(bool /*stop_moves*/) {}
    virtual void StartDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    virtual void StopDialog(CUIDialogWnd* pDialog);
    virtual void StartStopMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    virtual bool IgnorePause() { return false; }

    virtual bool IR_UIOnMouseMove(float dx, float dy);
    virtual bool IR_UIOnMouseWheel(float x, float y);

    virtual bool IR_UIOnKeyboardPress(int dik);
    virtual bool IR_UIOnKeyboardRelease(int dik);
    virtual bool IR_UIOnKeyboardHold(int dik);
    virtual bool IR_UIOnTextInput(pcstr text);

    virtual bool IR_UIOnControllerPress(int dik, const ControllerAxisState& state);
    virtual bool IR_UIOnControllerRelease(int dik, const ControllerAxisState& state);
    virtual bool IR_UIOnControllerHold(int dik, const ControllerAxisState& state);
    bool IR_UIOnControllerTouch(const Fvector2& move);

    void MarkForemost(bool foremost) { m_is_foremost = foremost; }

    pcstr GetDebugType() override { return "CDialogHolder"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;
    void FillDebugInfo() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// The one the player's windows go to now: the main menu's while it is open, else the game's.
CDialogHolder* CurrentDialogHolder();
