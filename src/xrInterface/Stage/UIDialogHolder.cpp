#include "pch.hpp"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/Narrator.h"

#include "xrEngine/CustomHUD.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Stage/UIHintStrip.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"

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

// What the strip says now, of the window's rows and the way back.
xr_vector<SHint> hints_of(const CUIDialogWnd& window, bool pad)
{
    // One order in every window, whatever the rows' own.
    constexpr EGameActions order[] = { kUI_TAB_PREV, kUI_ACCEPT, kUI_ACTION_1, kUI_ACTION_2, kUI_CLICK_2, kUI_CLICK_1, kUI_MOVE_UP,
        kUI_MOVE_SECONDARY, kUI_MOVE };
    constexpr size_t most = 3;

    if (!window.SaidInstead().empty())
        return window.SaidInstead();

    xr_vector<SHint> hints;
    size_t shown = 0;
    for (const SInputRow& row : window.Input())
    {
        if (row.words.empty() || !row.Can())
            continue;
        const bool page = row.action == kUI_TAB_PREV;
        const int key = pad ? row.action != kNOTBINDED ? GetActionDik(row.action, 2) : 0 : row.key;
        if (!key || (pad && !CPadStage::IsButton(key) && !CPadStage::IsAxis(key)) || (!page && !row.left && shown++ == most))
            continue;
        const auto at = std::ranges::find(order, row.action);
        hints.push_back({ key, pad && row.with != kNOTBINDED ? GetActionDik(row.with, 2) : 0, row.words, page || row.left, u8(at - order) });
    }
    // With a mouse the way out is a cross or a button of the window; one that has neither has its strip for it.
    if (const pcstr back = window.BackWords(); back && (pad || !hints.empty() || (window.HintStrip() && !window.HasCross())))
        hints.push_back({ pad ? GetActionDik(kUI_BACK, 2) : SDL_SCANCODE_ESCAPE, 0, back, false, u8(-1) });
    return hints;
}
} // namespace

namespace
{
// The player's scale of the window and of what lies in it. What covers the whole screen and holds nothing, a backdrop or a
// shade, covers it still.
UISpace scale_window(CUIWindow& window)
{
    if (g_ui_scale == 100 && window.Scale() == 1.f)
        return {};
    const auto place = [](const CUIWindow& of)
    {
        Frect r;
        of.GetAbsoluteRect(r);
        return r;
    };
    const auto* dialog = smart_cast<const CUIDialogWnd*>(&window);
    const Frect rect = place(window);
    const UISpace space = dialog && dialog->DrawnElsewhere() ? UISpace{} : UICore::SpaceOf(rect);
    window.SetScale(space);

    const UISpace back{1.f / space.scale, space.about};
    const auto whole = [](const Frect& r) { return r.lt.x <= 0.f && r.lt.y <= 0.f && r.rb.x >= UI_BASE_WIDTH && r.rb.y >= UI_BASE_HEIGHT; };
    const auto keep = [&](const auto& self, CUIWindow& in, int depth) -> void
    {
        for (CUIWindow* child : in.GetChildWndList())
        {
            if (!whole(place(*child)))
                continue;
            if (child->GetChildWndList().empty())
                child->SetScale(back);
            else if (depth)
                self(self, *child, depth - 1);
        }
    };
    if (whole(rect))
        keep(keep, window, 1);
    return space;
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
            ShowIndicators(saved.test(recvItem::eIndicators));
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
                item.Forget();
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

        if (CUIDialogWnd* wnd = m_input_receivers[i - 1].m_item; wnd->OfScript())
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

        b = IndicatorsShown();
        m_input_receivers.back().m_flags.set(recvItem::eIndicators, b);

        if (bDoHideIndicators)
        {
            psHUD_Flags.set(HUD_CROSSHAIR_RT, FALSE);
            ShowIndicators(false);
        }
    }
    pDialog->SetHolder(this);

    if (pDialog->NeedCursor())
    {
        GetUICursor().Show();
        m_become_visible_time = Device.dwTimeContinual;
    }

    OnTakesOver(pDialog->StopAnyMove());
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

        b = IndicatorsShown();
        m_input_receivers.back().m_flags.set(recvItem::eIndicators, b);

        if (bDoHideIndicators)
        {
            psHUD_Flags.set(HUD_CROSSHAIR_RT, FALSE);
            ShowIndicators(false);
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
            ShowIndicators(b);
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
            ShowIndicators(b);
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

    if (Shown(pDialog))
        return;

    (m_b_in_update ? m_dialogsToRender_new : m_dialogsToRender).emplace_back(pDialog);

    pDialog->Show(true);
}

dlgItem* CDialogHolder::Shown(const CUIWindow* window)
{
    for (auto* dialogs : { &m_dialogsToRender, &m_dialogsToRender_new })
    {
        const auto it = std::ranges::find_if(*dialogs, [window](const dlgItem& item) { return item.wnd == window && item.enabled; });
        if (it != dialogs->end())
            return &*it;
    }
    return nullptr;
}

void CDialogHolder::RemoveDialogToRender(CUIWindow* pDialog)
{
    for (dlgItem* item; pDialog && (item = Shown(pDialog)) != nullptr;)
    {
        item->enabled = false;
        item->surface.Drop();
        pDialog->Show(false);
        pDialog->Enable(false);
    }
}

void CDialogHolder::DoRenderDialogs()
{
    for (dlgItem& item : m_dialogsToRender)
    {
        if (!item.enabled || !item.wnd->IsShown())
            continue;
        const auto* dialog = smart_cast<const CUIDialogWnd*>(item.wnd);
        if (!dialog || !dialog->DrawnElsewhere())
            item.surface.Show(*item.wnd);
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

            size_t cnt = m_input_receivers.size();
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

    // A window that only has the input, without being drawn here.
    if (CUIDialogWnd* top = TopInputReceiver(); top && top->IsEnabled() && !Shown(top))
    {
        UI().SetSpace({});
        top->Update();
    }
    // What a window's Update opens waits in the other list, what it closes is only disabled: the walk goes on over both.
    for (const dlgItem& item : m_dialogsToRender)
    {
        if (item.enabled && item.wnd->IsEnabled())
        {
            UI().SetSpace(scale_window(*item.wnd));
            item.wnd->Update();
        }
    }

    // Asked again: an Update may have closed the window that was on top, or ended it.
    if (m_is_foremost)
    {
        CUIDialogWnd* top = TopInputReceiver();
        UI().SetSpace(top && Shown(top) ? scale_window(*top) : UISpace{});
        m_pad.Frame(top);
        ShowHints();
        ui::narrator().Follow(top);
    }

    m_b_in_update = false;
    if (!m_dialogsToRender_new.empty())
    {
        std::ranges::move(m_dialogsToRender_new, std::back_inserter(m_dialogsToRender));
        m_dialogsToRender_new.clear();
    }
    std::erase_if(m_dialogsToRender, [](const dlgItem& item) { return !item.enabled; });
}

void CDialogHolder::CleanInternals()
{
    m_input_receivers.clear();
    m_dialogsToRender_new.clear();
    // A script starts or loads a game from a window's Update, and the menu goes while OnFrame walks the list.
    if (m_b_in_update)
    {
        for (dlgItem& item : m_dialogsToRender)
            item.Forget();
    }
    else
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

    m_pad.Begin(dik);
    if (m_pad.Type(*TIR, dik) || m_pad.Leave(*TIR, dik))
        return true;

    if (TIR->OnKeyboardAction(dik, WINDOW_KEY_PRESSED))
        return true;

    // The key of a row; its act may close the window and the row with it.
    const auto run_key = [TIR, key = dik == SDL_SCANCODE_RSHIFT ? SDL_SCANCODE_LSHIFT : dik]
    {
        const auto row = std::ranges::find_if(TIR->Input(), [key](const SInputRow& r) { return r.key == key && r.act && r.Can(); });
        if (row == TIR->Input().end())
            return false;
        const auto act = row->act;
        act(0);
        return true;
    };
    if (CPadStage::IsButton(dik) ? m_pad.Press(*TIR, dik) : run_key() || m_pad.Key(*TIR, dik))
        return true;

    // What a window that lets the player walk has no use for is the player's: the level passes it on.
    return TIR->StopAnyMove();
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

    if (m_pad.Release(*TIR, dik))
        return true;

    if (TIR->OnKeyboardAction(dik, WINDOW_KEY_RELEASED))
        return true;

    return TIR->StopAnyMove();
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

    if (CPadStage::IsButton(dik) && m_pad.Hold(*TIR, dik))
        return true;

    if (TIR->OnKeyboardAction(dik, WINDOW_KEY_HOLD))
        return true;
    if (!CPadStage::IsButton(dik) && m_pad.KeyHold(*TIR, dik))
        return true;

    return TIR->StopAnyMove();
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

bool CDialogHolder::IR_UIOnMouseMove(float dx, float dy)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR)
        return false;
    if (!TIR->IR_process())
        return false;

    UpdateCursorVisibility();

    // A shake of the desk is not a hand on the mouse: who steps with a gamepad keeps his place.
    if (UIPadGlyph::InUse() && UI().Focus().Stepping())
        return true;

    if (GetUICursor().IsVisible())
    {
        GetUICursor().UpdateCursorPosition({ dx, dy });
        Fvector2 cPos = GetUICursor().GetCursorPosition();
        TIR->OnMouseAction(cPos.x, cPos.y, WINDOW_MOUSE_MOVE);
    }
    else if (!TIR->StopAnyMove())
        return false;
    return true;
}

bool CDialogHolder::IR_UIOnControllerPress(int dik, const ControllerAxisState& state)
{
    if (CPadStage::IsButton(dik))
        return IR_UIOnKeyboardPress(dik);

    CUIDialogWnd* TIR = TopInputReceiver();
    return TIR && TIR->IR_process() && (m_pad.AxisPress(*TIR, dik, state) || !TopInputReceiver() || TopInputReceiver()->StopAnyMove());
}

bool CDialogHolder::IR_UIOnControllerRelease(int dik, const ControllerAxisState& state)
{
    if (CPadStage::IsButton(dik))
        return IR_UIOnKeyboardRelease(dik);

    CUIDialogWnd* TIR = TopInputReceiver();
    return TIR && TIR->IR_process() && (m_pad.AxisRelease(*TIR, dik, state) || !TopInputReceiver() || TopInputReceiver()->StopAnyMove());
}

bool CDialogHolder::IR_UIOnControllerHold(int dik, const ControllerAxisState& state)
{
    if (CPadStage::IsButton(dik))
        return IR_UIOnKeyboardHold(dik);

    CUIDialogWnd* TIR = TopInputReceiver();
    return TIR && TIR->IR_process() && (m_pad.AxisHold(*TIR, dik, state) || !TopInputReceiver() || TopInputReceiver()->StopAnyMove());
}

bool CDialogHolder::IR_UIOnControllerTouch(const Fvector2& move)
{
    CUIDialogWnd* TIR = TopInputReceiver();
    if (!TIR || !TIR->IR_process() || !GetUICursor().IsVisible())
        return false;
    m_pad.Touch(*TIR, move);
    return true;
}

// The window on top says what its buttons do, in its own strip or at the edge of the screen; the strips of those under it
// are empty.
void CDialogHolder::ShowHints()
{
    const CUIDialogWnd* top = TopInputReceiver();
    for (const recvItem& receiver : m_input_receivers)
    {
        if (receiver.m_item != top && receiver.m_item->HintStrip())
            receiver.m_item->HintStrip()->Show({});
    }

    const bool pad = UIPadGlyph::InUse() && GetUICursor().IsVisible();
    const bool typing = top && CUIPadKeyboard::Shown(*top);
    xr_vector<SHint> hints = top && top->IsShown() && !typing ? hints_of(*top, pad) : xr_vector<SHint>();
    if (top && top->HintStrip())
    {
        top->HintStrip()->Show(std::move(hints));
        hints.clear();
    }
    if (!m_free_strip)
    {
        if (hints.empty())
            return;
        m_free_strip = std::make_unique<CUIHintStrip>();
    }
    m_free_strip->Show(std::move(hints));
    m_free_strip->SetVisible(!m_free_strip->Empty());
    constexpr float height = 28.4f, edge = 10.f;
    const float length = m_free_strip->Length();
    m_free_strip->SetWndRect(Frect().set(UI_BASE_WIDTH - length - edge * UI().get_current_kx(), UI_BASE_HEIGHT - height - edge,
        UI_BASE_WIDTH - edge * UI().get_current_kx(), UI_BASE_HEIGHT - edge));
    m_free_strip->SetScale(UICore::SpaceOf(m_free_strip->GetWndRect()));
}

void CDialogHolder::DrawPad()
{
    if (!m_is_foremost)
        return;
    if (m_free_strip && m_free_strip->IsShown())
        m_free_strip_surface.Show(*m_free_strip);
    if (const CUIDialogWnd* top = TopInputReceiver(); top && top->IsShown() && GetUICursor().IsVisible() && CUIPadKeyboard::Shown(*top))
        m_pad.Keyboard().Draw();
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
