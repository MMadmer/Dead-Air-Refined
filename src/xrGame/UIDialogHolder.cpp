#include "StdAfx.h"
#include "UIDialogHolder.h"
#include "ui/UIDialogWnd.h"
#include "ui/UIScriptWnd.h"
#include "GameUI.h"
#include "xrUICore/Cursor/UICursor.h"
#include "Level.h"
#include "Actor.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"

dlgItem::dlgItem(CUIWindow* pWnd)
{
    wnd = pWnd;
    enabled = true;
}

bool dlgItem::operator<(const dlgItem& itm) const { return (int)enabled > (int)itm.enabled; }
bool operator==(const dlgItem& i1, const dlgItem& i2) { return (i1.wnd == i2.wnd) && (i1.enabled == i2.enabled); }
recvItem::recvItem(CUIDialogWnd* r)
{
    m_item = r;
    m_flags.zero();
}
bool operator==(const recvItem& i1, const recvItem& i2) { return i1.m_item == i2.m_item; }

namespace
{
// Every holder alive, chained through m_next_holder. A dialog can sit in the lists of a holder it has no link to
// (AddDialogToRender alone, a script's raw SetMainInputReceiver), so a dying dialog asks all of them. A plain pointer
// so that windows freed by static destructors never meet a destroyed registry.
CDialogHolder* g_first_holder = nullptr;

bool is_pad_button(int dik) { return dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX; }
bool is_pad_axis(int dik) { return dik > XR_CONTROLLER_AXIS_INVALID && dik < XR_CONTROLLER_AXIS_MAX; }

Fvector2 step_way(EGameActions action)
{
    switch (action)
    {
    case kUI_MOVE_LEFT:  return { -1.f, 0.f };
    case kUI_MOVE_RIGHT: return { 1.f, 0.f };
    case kUI_MOVE_UP:    return { 0.f, -1.f };
    case kUI_MOVE_DOWN:  return { 0.f, 1.f };
    default:             return {};
    }
}

// The one of the four ways a stick is pushed, none while it is near its middle.
Fvector2 main_way(const ControllerAxisState& state)
{
    if (state.magnitude < 0.5f)
        return {};
    return _abs(state.x) > _abs(state.y) ? Fvector2{ state.x > 0.f ? 1.f : -1.f, 0.f } : Fvector2{ 0.f, state.y > 0.f ? 1.f : -1.f };
}
} // namespace

CDialogHolder::CDialogHolder()
{
    m_b_in_update = false;
    // AddDialogToRender takes any window, and a script's CUIStatic dies without a dialog's destructor.
    if (!g_first_holder)
        CUIWindow::SetDestroyHandler(&CDialogHolder::OnWindowDestroyed);
    m_next_holder = g_first_holder;
    g_first_holder = this;
    RegisterDebuggable();
}

CDialogHolder::~CDialogHolder()
{
    for (CDialogHolder** link = &g_first_holder; *link; link = &(*link)->m_next_holder)
    {
        if (*link == this)
        {
            *link = m_next_holder;
            break;
        }
    }
    if (!g_first_holder)
        CUIWindow::SetDestroyHandler(nullptr);

    xr_vector<CUIDialogWnd*> linked;
    linked.swap(m_linked_dialogs);
    for (CUIDialogWnd* dialog : linked)
        dialog->SetHolder(nullptr);

    UnregisterDebuggable();
}

void CDialogHolder::OnDialogDestroyed(CUIDialogWnd* pDialog)
{
    for (CDialogHolder* holder = g_first_holder; holder; holder = holder->m_next_holder)
        holder->ForgetDialog(pDialog);
}

void CDialogHolder::OnWindowDestroyed(CUIWindow* pWindow)
{
    for (CDialogHolder* holder = g_first_holder; holder; holder = holder->m_next_holder)
        holder->ForgetWindow(pWindow);
}

// Runs inside the dialog's destructor, possibly while Lua is closing its state: nothing here calls into any window,
// and the cursor is left to the next UpdateCursorVisibility.
void CDialogHolder::ForgetDialog(CUIDialogWnd* pDialog)
{
    // The input stack hands over as StopMenu and SetMainInputReceiver do: the receiver above inherits the saved
    // HUD state, the top one restores it.
    for (size_t i = m_input_receivers.size(); i > 0; --i)
    {
        if (m_input_receivers[i - 1].m_item != pDialog)
            continue;

        const Flags8 saved = m_input_receivers[i - 1].m_flags;
        if (i < m_input_receivers.size())
        {
            m_input_receivers[i].m_flags.set(recvItem::eCrosshair, saved.test(recvItem::eCrosshair));
            m_input_receivers[i].m_flags.set(recvItem::eIndicators, saved.test(recvItem::eIndicators));
        }
        else if (UseIndicators())
        {
            psHUD_Flags.set(HUD_CROSSHAIR_RT, saved.test(recvItem::eCrosshair));
            if (auto* game_ui = smart_cast<CGameUI*>(this))
                game_ui->ShowGameIndicators(saved.test(recvItem::eIndicators));
        }
        m_input_receivers.erase(m_input_receivers.begin() + (i - 1));
    }

    ForgetWindow(pDialog);
}

// OnFrame may be walking the render list (a Lua GC step inside a window's Update), so the entry is only emptied and
// disabled; OnFrame drops disabled entries after its loop.
void CDialogHolder::ForgetWindow(CUIWindow* pWindow)
{
    const auto forget = [pWindow](xr_vector<dlgItem>& dialogs)
    {
        for (dlgItem& item : dialogs)
        {
            if (item.wnd == pWindow)
            {
                item.wnd = nullptr;
                item.enabled = false;
            }
        }
    };
    forget(m_dialogsToRender);
    forget(m_dialogsToRender_new);
}

// The script windows still open leave the way a close takes them, top first, while their Lua state still runs.
void CDialogHolder::StopScriptDialogs()
{
    for (size_t i = m_input_receivers.size(); i > 0; --i)
    {
        // a close may take more than one entry along
        if (i > m_input_receivers.size())
            continue;

        if (auto* wnd = smart_cast<CUIDialogWndEx*>(m_input_receivers[i - 1].m_item))
            wnd->HideDialog();
    }
}

void CDialogHolder::StartMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    R_ASSERT(!pDialog->IsShown());

    AddDialogToRender(pDialog);
    SetMainInputReceiver(pDialog, false);

    if (UseIndicators() && !m_input_receivers.empty()) //Alundaio
    {
        bool b = !!psHUD_Flags.test(HUD_CROSSHAIR_RT);
        m_input_receivers.back().m_flags.set(recvItem::eCrosshair, b);

        b = CurrentGameUI()->GameIndicatorsShown();
        m_input_receivers.back().m_flags.set(recvItem::eIndicators, b);

        if (bDoHideIndicators)
        {
            psHUD_Flags.set(HUD_CROSSHAIR_RT, FALSE);
            CurrentGameUI()->ShowGameIndicators(false);
        }
    }
    pDialog->SetHolder(this);

    if (pDialog->NeedCursor())
    {
        GetUICursor().Show();
        m_become_visible_time = Device.dwTimeContinual;
    }

    if (g_pGameLevel)
    {
        CActor* A = smart_cast<CActor*>(Level().CurrentViewEntity());
        if (A && pDialog->StopAnyMove())
        {
            A->StopAnyMove();
        };
        if (A)
        {
            A->IR_OnKeyboardRelease(kWPN_ZOOM);
            A->IR_OnKeyboardRelease(kWPN_FIRE);
        }
    }
}

// 3D PDA focused stage: put an ALREADY SHOWN dialog on the input stack. StartMenu asserts
// !IsShown() because it expects to be the one showing the dialog; here the dialog already
// lives on the device screen (render list included - AddDialogToRender dedups) and only
// needs input. Mirror of StartMenu minus the assert.
void CDialogHolder::FocusHeldDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    AddDialogToRender(pDialog);
    SetMainInputReceiver(pDialog, false);

    if (UseIndicators() && !m_input_receivers.empty())
    {
        bool b = !!psHUD_Flags.test(HUD_CROSSHAIR_RT);
        m_input_receivers.back().m_flags.set(recvItem::eCrosshair, b);

        b = CurrentGameUI()->GameIndicatorsShown();
        m_input_receivers.back().m_flags.set(recvItem::eIndicators, b);

        if (bDoHideIndicators)
        {
            psHUD_Flags.set(HUD_CROSSHAIR_RT, FALSE);
            CurrentGameUI()->ShowGameIndicators(false);
        }
    }
    pDialog->SetHolder(this);

    if (pDialog->NeedCursor())
    {
        GetUICursor().Show();
        m_become_visible_time = Device.dwTimeContinual;
    }

    // NOTE: StartMenu ends with IR_OnKeyboardRelease(kWPN_ZOOM/kWPN_FIRE) to unstick held
    // keys when a fullscreen menu opens. Here that block is POISON: focusing happens from
    // inside OnZoomIn, and the release lands in CWeapon::Action which promptly calls
    // OnZoomOut - the device silently lost its zoom the moment it gained focus.
}

// Counterpart: drop the input focus but KEEP the dialog rendered - the device stays in
// hands with its screen alive. Mirror of StopMenu minus RemoveDialogToRender.
void CDialogHolder::UnfocusHeldDialog(CUIDialogWnd* pDialog)
{
    if (TopInputReceiver() == pDialog)
    {
        if (UseIndicators() && !m_input_receivers.empty())
        {
            bool b = !!m_input_receivers.back().m_flags.test(recvItem::eCrosshair);
            psHUD_Flags.set(HUD_CROSSHAIR_RT, b);
            b = !!m_input_receivers.back().m_flags.test(recvItem::eIndicators);
            CurrentGameUI()->ShowGameIndicators(b);
        }
        SetMainInputReceiver(nullptr, false);
    }
    else
        SetMainInputReceiver(pDialog, true);

    pDialog->SetHolder(nullptr);

    if (!TopInputReceiver() || !TopInputReceiver()->NeedCursor())
        GetUICursor().Hide();
}

void CDialogHolder::StopMenu(CUIDialogWnd* pDialog)
{
    R_ASSERT(pDialog->IsShown());

    if (TopInputReceiver() == pDialog)
    {
        if (UseIndicators() && !m_input_receivers.empty()) //Alundaio
        {
            bool b = !!m_input_receivers.back().m_flags.test(recvItem::eCrosshair);
            psHUD_Flags.set(HUD_CROSSHAIR_RT, b);
            b = !!m_input_receivers.back().m_flags.test(recvItem::eIndicators);
            CurrentGameUI()->ShowGameIndicators(b);
        }

        SetMainInputReceiver(nullptr, false);
    }
    else
        SetMainInputReceiver(pDialog, true);

    RemoveDialogToRender(pDialog);
    pDialog->SetHolder(nullptr);

    if (!TopInputReceiver() || !TopInputReceiver()->NeedCursor())
        GetUICursor().Hide();
}

void CDialogHolder::AddDialogToRender(CUIWindow* pDialog)
{
    // Lua can pass nil; the crash arrived later at pDialog->Show(true)
    if (!pDialog)
    {
        Msg("! [UI] a null window was passed to the render list");
        return;
    }

    dlgItem itm(pDialog);
    itm.enabled = true;

    bool bAdd =
        (m_dialogsToRender_new.end() == std::find(m_dialogsToRender_new.begin(), m_dialogsToRender_new.end(), itm));
    if (!bAdd)
        return;

    bAdd = (m_dialogsToRender.end() == std::find(m_dialogsToRender.begin(), m_dialogsToRender.end(), itm));
    if (!bAdd)
        return;

    if (m_b_in_update)
        m_dialogsToRender_new.push_back(itm);
    else
        m_dialogsToRender.push_back(itm);

    pDialog->Show(true);
}

void CDialogHolder::RemoveDialogToRender(CUIWindow* pDialog)
{
    dlgItem itm(pDialog);
    itm.enabled = true;

    const auto disable = [&itm](xr_vector<dlgItem>& dialogs)
    {
        const auto it = std::find(dialogs.begin(), dialogs.end(), itm);
        if (it == dialogs.end())
            return;

        it->wnd->Show(false);
        it->wnd->Enable(false);
        it->enabled = false;
    };

    disable(m_dialogsToRender);
    disable(m_dialogsToRender_new);
}

void CDialogHolder::DoRenderDialogs()
{
    xr_vector<dlgItem>::iterator it = m_dialogsToRender.begin();
    for (; it != m_dialogsToRender.end(); ++it)
    {
        if ((*it).enabled && (*it).wnd->IsShown())
            (*it).wnd->Draw();
    }
    DrawPad();
}

void CDialogHolder::OnExternalHideIndicators()
{
    xr_vector<recvItem>::iterator it = m_input_receivers.begin();
    xr_vector<recvItem>::iterator it_e = m_input_receivers.end();
    for (; it != it_e; ++it)
    {
        (*it).m_flags.set(recvItem::eIndicators, FALSE);
        (*it).m_flags.set(recvItem::eCrosshair, FALSE);
    }
}

CUIDialogWnd* CDialogHolder::TopInputReceiver()
{
    if (!m_input_receivers.empty())
        return m_input_receivers.back().m_item;
    return nullptr;
};

void CDialogHolder::SetMainInputReceiver(CUIDialogWnd* ir, bool _find_remove)
{
    if (TopInputReceiver() == ir)
        return;

    if (!ir || _find_remove)
    {
        if (m_input_receivers.empty())
            return;

        if (!ir)
            m_input_receivers.pop_back();
        else
        {
            VERIFY(ir && _find_remove);

            u32 cnt = m_input_receivers.size();
            for (; cnt > 0; --cnt)
                if (m_input_receivers[cnt - 1].m_item == ir)
                {
                    m_input_receivers[cnt].m_flags.set(
                        recvItem::eCrosshair, m_input_receivers[cnt - 1].m_flags.test(recvItem::eCrosshair));
                    m_input_receivers[cnt].m_flags.set(
                        recvItem::eIndicators, m_input_receivers[cnt - 1].m_flags.test(recvItem::eIndicators));
                    xr_vector<recvItem>::iterator it = m_input_receivers.begin();
                    std::advance(it, cnt - 1);
                    m_input_receivers.erase(it);
                    break;
                }
        }
    }
    else
    {
        m_input_receivers.push_back(recvItem(ir));
    }
};

void CDialogHolder::StartDialog(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    StartMenu(pDialog, bDoHideIndicators);
}

void CDialogHolder::StopDialog(CUIDialogWnd* pDialog) { StopMenu(pDialog); }

void CDialogHolder::StartStopMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    if (pDialog->IsShown())
        StopDialog(pDialog);
    else
        StartDialog(pDialog, bDoHideIndicators);
}

void CDialogHolder::OnFrame()
{
    m_b_in_update = true;

    UpdateCursorVisibility();

    CUIDialogWnd* wnd = TopInputReceiver();
    if (wnd && wnd->IsEnabled())
    {
        wnd->Update();
    }
    // else
    {
        xr_vector<dlgItem>::iterator it = m_dialogsToRender.begin();
        for (; it != m_dialogsToRender.end(); ++it)
            if ((*it).enabled && (*it).wnd->IsEnabled())
                (*it).wnd->Update();
    }

    if (m_is_foremost)
        UI().Focus().Update(wnd);

    m_b_in_update = false;
    if (!m_dialogsToRender_new.empty())
    {
        m_dialogsToRender.insert(m_dialogsToRender.end(), m_dialogsToRender_new.begin(), m_dialogsToRender_new.end());
        m_dialogsToRender_new.clear();
    }

    std::sort(m_dialogsToRender.begin(), m_dialogsToRender.end());
    while (!m_dialogsToRender.empty() && (!m_dialogsToRender[m_dialogsToRender.size() - 1].enabled))
        m_dialogsToRender.pop_back();
}

void CDialogHolder::CleanInternals()
{
    while (!m_input_receivers.empty())
        m_input_receivers.pop_back();

    m_dialogsToRender.clear();
    GetUICursor().Hide();
}

void CDialogHolder::UpdateCursorVisibility()
{
    if (m_is_foremost)
    {
        auto& cursor = GetUICursor();
        const bool cursor_is_visible = cursor.IsVisible();
        const bool need_cursor = TopInputReceiver() && TopInputReceiver()->NeedCursor();

        const u32 cur_time = Device.dwTimeContinual;

        // These conditions are optimal, don't reorder.
        if (need_cursor)
        {
            if (!cursor_is_visible)
            {
                cursor.Show();
                m_become_visible_time = cur_time;
            }
        }
        else if (cursor_is_visible)
        {
            if (cur_time - m_become_visible_time > psControllerCursorAutohideTime * 1000.f)
                cursor.Hide();
        }
    }
}

bool CDialogHolder::IR_UIOnKeyboardPress(int dik)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    // mouse click
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
    {
        Fvector2 cp = GetUICursor().GetCursorPosition();
        EUIMessages action =
            (dik == MOUSE_1) ? WINDOW_LBUTTON_DOWN : (dik == MOUSE_2) ? WINDOW_RBUTTON_DOWN : WINDOW_CBUTTON_DOWN;
        if (TIR->OnMouseAction(cp.x, cp.y, action))
            return true;
    }

    if (is_pad_button(dik) && CUIPadKeyboard::Shown(*TIR) && m_pad_keyboard.Press(*TIR, dik))
        return true;

    if (TIR->OnKeyboardAction(dik, WINDOW_KEY_PRESSED))
        return true;

    if (is_pad_button(dik) && PadPress(*TIR, dik))
        return true;

    if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        IGameObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (IR)
            {
                EGameActions action = GetBindedAction(dik);
                if (action != kQUICK_USE_1 && action != kQUICK_USE_2 && action != kQUICK_USE_3 &&
                    action != kQUICK_USE_4)
                    IR->IR_OnKeyboardPress(action);
            }
            return false;
        }
    }

    return true;
}

bool CDialogHolder::IR_UIOnKeyboardRelease(int dik)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    // mouse click
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
    {
        Fvector2 cp = GetUICursor().GetCursorPosition();
        EUIMessages action =
            (dik == MOUSE_1) ? WINDOW_LBUTTON_UP : (dik == MOUSE_2) ? WINDOW_RBUTTON_UP : WINDOW_CBUTTON_UP;
        if (TIR->OnMouseAction(cp.x, cp.y, action))
            return true;
    }

    if (is_pad_button(dik) && PadRelease(*TIR, dik))
        return true;

    if (TIR->OnKeyboardAction(dik, WINDOW_KEY_RELEASED))
        return true;

    if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        IGameObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (IR)
                IR->IR_OnKeyboardRelease(GetBindedAction(dik));
            return false;
        }
    }
    return true;
}

bool CDialogHolder::IR_UIOnTextInput(pcstr text)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    return TIR->OnTextInput(text);
}

bool CDialogHolder::IR_UIOnKeyboardHold(int dik)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    if (is_pad_button(dik) && PadHold(*TIR, dik))
        return true;

    if (TIR->OnKeyboardAction(dik, WINDOW_KEY_HOLD))
        return true;

    if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        IGameObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (IR)
                IR->IR_OnKeyboardHold(GetBindedAction(dik));
            return false;
        }
    }
    return true;
}

bool CDialogHolder::IR_UIOnMouseWheel(float x, float y)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    UpdateCursorVisibility();

    // Vertical scroll is in higher priority
    EUIMessages wheelMessage;
    if (y > 0)
        wheelMessage = WINDOW_MOUSE_WHEEL_UP;
    else if (y < 0)
        wheelMessage = WINDOW_MOUSE_WHEEL_DOWN;
    else if (x > 0)
        wheelMessage = WINDOW_MOUSE_WHEEL_RIGHT;
    else
        wheelMessage = WINDOW_MOUSE_WHEEL_LEFT;

    const Fvector2 pos = GetUICursor().GetCursorPosition();
    TIR->OnMouseAction(pos.x, pos.y, wheelMessage);
    return true;
}

bool CDialogHolder::IR_UIOnMouseMove(int dx, int dy)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    UpdateCursorVisibility();

    if (GetUICursor().IsVisible())
    {
        GetUICursor().UpdateCursorPosition({ (float)dx, (float)dy });
        Fvector2 cPos = GetUICursor().GetCursorPosition();
        TIR->OnMouseAction(cPos.x, cPos.y, WINDOW_MOUSE_MOVE);
    }
    else if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        IGameObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (IR)
                IR->IR_OnMouseMove(dx, dy);
            return false;
        }
    };
    return true;
}

bool CDialogHolder::IR_UIOnControllerPress(int dik, const ControllerAxisState& state)
{
    if (is_pad_button(dik))
        return IR_UIOnKeyboardPress(dik);

    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR || !TIR->IR_process())
        return false;

    const EGameActions action = GetBindedAction(dik, EKeyContext::UI);
    // the scrolling stick reaches a window in steps, from its hold
    if (action != kUI_MOVE && TIR->OnControllerAction(dik, state, WINDOW_KEY_PRESSED))
        return true;

    if (GetUICursor().IsVisible())
    {
        const Fvector2 at = GetUICursor().GetCursorPosition();
        switch (action)
        {
        case kUI_MOVE: return true;
        case kUI_CLICK_1: TIR->OnMouseAction(at.x, at.y, WINDOW_LBUTTON_DOWN); return true;
        case kUI_CLICK_2: TIR->OnMouseAction(at.x, at.y, WINDOW_RBUTTON_DOWN); return true;
        }
    }

    if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        if (IInputReceiver* actor = smart_cast<IInputReceiver*>(Level().CurrentEntity()))
            actor->IR_OnControllerPress(GetBindedAction(dik), state);
        return false;
    }
    return true;
}

bool CDialogHolder::IR_UIOnControllerRelease(int dik, const ControllerAxisState& state)
{
    if (is_pad_button(dik))
        return IR_UIOnKeyboardRelease(dik);

    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR || !TIR->IR_process())
        return false;

    const EGameActions action = GetBindedAction(dik, EKeyContext::UI);
    if (action == kUI_MOVE)
        m_pad_scroll = {};
    if (TIR->OnControllerAction(dik, state, WINDOW_KEY_RELEASED))
        return true;

    if (GetUICursor().IsVisible())
    {
        const Fvector2 at = GetUICursor().GetCursorPosition();
        switch (action)
        {
        case kUI_MOVE: return true;
        case kUI_CLICK_1: TIR->OnMouseAction(at.x, at.y, WINDOW_LBUTTON_UP); return true;
        case kUI_CLICK_2: TIR->OnMouseAction(at.x, at.y, WINDOW_RBUTTON_UP); return true;
        }
    }

    if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        if (IInputReceiver* actor = smart_cast<IInputReceiver*>(Level().CurrentEntity()))
            actor->IR_OnControllerRelease(GetBindedAction(dik), state);
        return false;
    }
    return true;
}

bool CDialogHolder::IR_UIOnControllerHold(int dik, const ControllerAxisState& state)
{
    if (is_pad_button(dik))
        return IR_UIOnKeyboardHold(dik);

    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR || !TIR->IR_process())
        return false;

    const EGameActions action = GetBindedAction(dik, EKeyContext::UI);
    if (CUIPadKeyboard::Shown(*TIR))
    {
        const Fvector2 way = main_way(state);
        if (action == kUI_MOVE_SECONDARY && m_pad_step.Step(way))
            m_pad_keyboard.Move(way);
        return true;
    }

    if (TIR->OnControllerAction(dik, state, WINDOW_KEY_HOLD))
        return true;

    if (GetUICursor().IsVisible())
    {
        switch (action)
        {
        case kUI_MOVE: PadScroll(*TIR, dik, state); return true;
        case kUI_CLICK_1:
        case kUI_CLICK_2: return true;

        case kUI_MOVE_SECONDARY:
        {
            // Fine near the middle; at the edge it gathers speed, and slows down over what can be chosen.
            const float push = _min(state.magnitude, 1.f);
            m_pad_cursor_time = push > 0.95f ? m_pad_cursor_time + Device.fTimeDeltaUnscaled : 0.f;
            float speed = 720.f * powf(push, 1.8f) * (1.f + _min(m_pad_cursor_time * 1.6f, 1.2f)) * psUICursorSens;
            if (UI().Focus().Hovered())
                speed *= 0.55f;
            PadCursor(*TIR, Fvector2(state.xy).mul(speed * Device.fTimeDeltaUnscaled / _max(state.magnitude, EPS_L)));
            return true;
        }
        }
    }

    if (!TIR->StopAnyMove() && g_pGameLevel)
    {
        if (IInputReceiver* actor = smart_cast<IInputReceiver*>(Level().CurrentEntity()))
            actor->IR_OnControllerHold(GetBindedAction(dik), state);
        return false;
    }
    return true;
}

bool CDialogHolder::IR_UIOnControllerTouch(const Fvector2& move)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR || !TIR->IR_process() || !GetUICursor().IsVisible())
        return false;
    PadCursor(*TIR, Fvector2(move).mul(900.f * psUICursorSens));
    return true;
}

bool CDialogHolder::SPadRepeat::Step(const Fvector2& way_now)
{
    if (fis_zero(way_now.x) && fis_zero(way_now.y))
    {
        way = {};
        return false;
    }
    const float now = Device.ContinualSeconds();
    if (!way.similar(way_now))
    {
        way = way_now;
        next = now + 0.38f;
        return true;
    }
    if (now < next)
        return false;
    next = now + 0.1f;
    return true;
}

// The window has had the button and did not take it.
bool CDialogHolder::PadPress(CUIDialogWnd& window, int dik)
{
    if (!GetUICursor().IsVisible())
        return false;

    const EGameActions action = GetBindedAction(dik, EKeyContext::UI);
    if (const Fvector2 way = step_way(action); way.x || way.y)
    {
        m_pad_step.way = {};
        m_pad_step.Step(way);
        PadStep(window, way);
        return true;
    }

    const Fvector2 at = GetUICursor().GetCursorPosition();
    if (action == kUI_ACCEPT || dik == XR_CONTROLLER_BUTTON_TOUCHPAD)
    {
        m_pad_click = dik;
        window.OnMouseAction(at.x, at.y, WINDOW_LBUTTON_DOWN);
        return true;
    }
    if (action == kUI_ACTION_1)
    {
        m_pad_click_right = dik;
        window.OnMouseAction(at.x, at.y, WINDOW_RBUTTON_DOWN);
        return true;
    }
    // Every window of the game and of the mods knows Escape.
    if (action == kUI_BACK || GetBindedAction(dik) == kQUIT)
        return window.OnKeyboardAction(SDL_SCANCODE_ESCAPE, WINDOW_KEY_PRESSED);
    return false;
}

bool CDialogHolder::PadRelease(CUIDialogWnd& window, int dik)
{
    const bool left = dik == m_pad_click;
    if (!left && dik != m_pad_click_right)
        return false;
    (left ? m_pad_click : m_pad_click_right) = 0;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    window.OnMouseAction(at.x, at.y, left ? WINDOW_LBUTTON_UP : WINDOW_RBUTTON_UP);
    return true;
}

bool CDialogHolder::PadHold(CUIDialogWnd& window, int dik)
{
    const Fvector2 way = step_way(GetBindedAction(dik, EKeyContext::UI));
    const bool keyboard = CUIPadKeyboard::Shown(window);
    if (!way.x && !way.y)
    {
        if (keyboard)
            m_pad_keyboard.Hold(window, dik);
        return keyboard;
    }
    if (!GetUICursor().IsVisible())
        return false;
    if (m_pad_step.Step(way))
        PadStep(window, way);
    return true;
}

void CDialogHolder::PadStep(CUIDialogWnd& window, const Fvector2& way)
{
    if (CUIPadKeyboard::Shown(window))
    {
        m_pad_keyboard.Move(way);
        return;
    }

    // A list, a track or a talk takes it as a push of the stick they know.
    const int axis = GetActionDik(kUI_MOVE, 2);
    if (axis != SDL_SCANCODE_UNKNOWN && window.OnControllerAction(axis, { way, 1.f }, WINDOW_KEY_PRESSED))
        return;

    auto& focus = UI().Focus();
    const CUIWindow* from = focus.GetFocused();
    if (!from)
        from = focus.Hovered();
    const auto [ahead, aside] = focus.FindClosestFocusable(from ? from->GetAbsoluteCenterPos() : GetUICursor().GetCursorPosition(),
        way.x < 0.f ? FocusDirection::Left : way.x > 0.f ? FocusDirection::Right : way.y < 0.f ? FocusDirection::Up : FocusDirection::Down);
    if (const CUIWindow* to = ahead ? ahead : aside)
    {
        focus.SetFocused(to);
        const Fvector2 at = GetUICursor().GetCursorPosition();
        window.OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
    }
}

void CDialogHolder::PadScroll(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const Fvector2 way = main_way(state);
    if (m_pad_scroll.Step(way))
        m_pad_scroll_taken = window.OnControllerAction(axis, { way, 1.f }, WINDOW_KEY_PRESSED);
    if (m_pad_scroll_taken || fis_zero(way.y))
        return;

    m_pad_wheel += state.y * Device.fTimeDeltaUnscaled * 14.f;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    for (; _abs(m_pad_wheel) >= 1.f; m_pad_wheel -= m_pad_wheel > 0.f ? 1.f : -1.f)
        window.OnMouseAction(at.x, at.y, m_pad_wheel > 0.f ? WINDOW_MOUSE_WHEEL_DOWN : WINDOW_MOUSE_WHEEL_UP);
}

void CDialogHolder::PadCursor(CUIDialogWnd& window, const Fvector2& move)
{
    Fvector2 at = GetUICursor().GetCursorPosition();
    at.x = clampr(at.x + move.x * UI().get_current_kx(), 0.f, UI_BASE_WIDTH);
    at.y = clampr(at.y + move.y, 0.f, UI_BASE_HEIGHT);
    GetUICursor().SetUICursorPosition(at);
    window.OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
}

void CDialogHolder::DrawPad()
{
    const CUIDialogWnd* window = m_is_foremost && UIPadGlyph::InUse() && GetUICursor().IsVisible() ? TopInputReceiver() : nullptr;
    if (!window || !window->IsShown())
        return;
    if (CUIPadKeyboard::Shown(*window))
    {
        m_pad_keyboard.Draw();
        return;
    }

    static xr_vector<SPadHint> hints;
    hints.clear();
    window->PadHints(hints);
    std::erase_if(hints, [](const SPadHint& hint) { return !is_pad_button(GetActionDik(hint.action, 2)) && !is_pad_axis(GetActionDik(hint.action, 2)); });
    if (hints.empty())
        return;

    constexpr float size = 22.f, height = 32.f, margin = 10.f;
    const float kx = UI().get_current_kx();
    float width = margin * kx;
    for (const SPadHint& hint : hints)
        width += UIPadGlyph::HintWidth(StringTable().translate(hint.words).c_str(), size) + margin * kx;

    const Fvector2 corner = { UI_BASE_WIDTH - width - 12.f * kx, UI_BASE_HEIGHT - height - 8.f };
    SUIShapeStyle plate;
    plate.fill = 0xC0101010;
    plate.radius = height * 0.5f;
    UIShape::Draw(Frect().set(corner.x, corner.y, corner.x + width, corner.y + height), plate);
    Fvector2 left = { corner.x + margin * kx, corner.y + height * 0.5f };
    for (const SPadHint& hint : hints)
        left.x += UIPadGlyph::DrawHint(GetActionDik(hint.action, 2), StringTable().translate(hint.words).c_str(), left, size) + margin * kx;
}

bool CDialogHolder::FillDebugTree(const CUIDebugState& debugState)
{
    if (m_input_receivers.empty())
        ImGui::BulletText("Input receivers: 0");
    else
    {
        if (ImGui::TreeNode(&m_input_receivers, "Input receivers: %zu", m_input_receivers.size()))
        {
            // by index: a script window's tree walks its Lua table, and a GC step there may drop a receiver
            for (size_t i = 0; i < m_input_receivers.size(); ++i)
                m_input_receivers[i].m_item->FillDebugTree(debugState);
            ImGui::TreePop();
        }
    }

    if (m_dialogsToRender.empty())
        ImGui::BulletText("Dialogs to render: 0");
    else
    {
        if (ImGui::TreeNode(&m_dialogsToRender, "Dialogs to render: %zu", m_dialogsToRender.size()))
        {
            for (const auto& item : m_dialogsToRender)
            {
                if (item.wnd)
                    item.wnd->FillDebugTree(debugState);
            }
            ImGui::TreePop();
        }
    }
    return true;
}

void CDialogHolder::FillDebugInfo()
{
    if (ImGui::CollapsingHeader(CDialogHolder::GetDebugType()))
    {
        ImGui::DragScalar("Cursor become visible time", ImGuiDataType_U32, &m_become_visible_time);
        ImGui::Checkbox("Foremost", &m_is_foremost);
    }
}
