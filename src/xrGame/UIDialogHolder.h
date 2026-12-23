#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_flags.h"
#include "xrEngine/pure.h"
#include "xrUICore/ui_debug.h"
#include "ui/UIPadKeyboard.h"

#include <SDL3/SDL.h>

class CUIDialogWnd;
class CUIWindow;
struct ControllerAxisState;

class dlgItem
{
public:
    dlgItem(CUIWindow* pWnd);
    CUIWindow* wnd;
    bool enabled;
    bool operator<(const dlgItem& itm) const;
};

class recvItem
{
public:
    enum
    {
        eCrosshair = (1 << 0),
        eIndicators = (1 << 1)
    };
    recvItem(CUIDialogWnd*);
    CUIDialogWnd* m_item;
    Flags8 m_flags;
};

class CDialogHolder : public pureFrame, public CUIDebuggable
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

    // The gamepad in the windows: the left stick moves the cursor, the directional pad steps between what can be
    // chosen, the right stick scrolls; what a window does not take of the buttons is the mouse's.
    struct SPadRepeat
    {
        Fvector2 way{};
        float next{};
        // On the first push and again while it lasts.
        bool Step(const Fvector2& way_now);
    };
    SPadRepeat m_pad_step, m_pad_scroll;
    CUIPadKeyboard m_pad_keyboard;
    float m_pad_wheel{};
    float m_pad_cursor_time{};
    int m_pad_click{};
    int m_pad_click_right{};
    bool m_pad_scroll_taken{};

    bool PadPress(CUIDialogWnd& window, int dik);
    bool PadRelease(CUIDialogWnd& window, int dik);
    bool PadHold(CUIDialogWnd& window, int dik);
    void PadStep(CUIDialogWnd& window, const Fvector2& way);
    void PadScroll(CUIDialogWnd& window, int axis, const ControllerAxisState& state);
    void PadCursor(CUIDialogWnd& window, const Fvector2& move);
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
    void OnExternalHideIndicators();
    CUIDialogWnd* TopInputReceiver();
    void AddDialogToRender(CUIWindow* pDialog);
    // 3D PDA focused stage: input focus for an already shown dialog / release it while the
    // dialog keeps rendering (see the .cpp notes).
    void FocusHeldDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    void UnfocusHeldDialog(CUIDialogWnd* pDialog);
    void RemoveDialogToRender(CUIWindow* pDialog);
    void SetMainInputReceiver(CUIDialogWnd* ir, bool _find_remove);
    virtual void OnFrame();
    virtual bool UseIndicators() { return true; }
    virtual void StartDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    virtual void StopDialog(CUIDialogWnd* pDialog);
    virtual void StartStopMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators);
    virtual bool IgnorePause() { return false; }

    virtual bool IR_UIOnMouseMove(int dx, int dy);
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
