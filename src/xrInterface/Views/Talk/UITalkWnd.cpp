// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Talk/UITalkWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Views/Talk/UITalkDialogWnd.h"
#include "xrUICore/Static/UIPadGlyph.h"

namespace
{
struct TalkScrollData
{
    float stick_speed, key_speed;
    void Read(const Tuning::Section& in)
    {
        in(stick_speed, "stick_speed");
        in(key_speed, "key_speed");
    }
};
const Tuning::Table<TalkScrollData> g_talk_scroll{"engine_talk_scroll"};
} // namespace

CUITalkWnd::CUITalkWnd(ui::Talk& talk) : CUIDialogWnd("CUITalkWnd"), m_talk(talk)
{
    SetWndRect({{0.f, 0.f}, {UI_BASE_WIDTH, UI_BASE_HEIGHT}});
    StayAwake(true);

    m_pane = xr_new<CUITalkDialogWnd>(talk);
    m_pane->SetAutoDelete(true);
    AttachChild(m_pane);

    m_binder.Bind(talk.covered, this, &CUITalkWnd::ShowCovered);
    m_binder.Watch(talk.partner, [this] { m_pane->ShowPeople(); });
    // An answer may change what they think of each other.
    m_binder.Watch(talk.history, [this] {
        m_pane->ShowPeople();
        m_pane->ShowHistory();
    });
    m_binder.Bind(talk.door, [this](const ui::TalkDoor door) {
        m_pane->ShowDoor(door);
        m_arranged = false;
    });
    m_binder.Bind(talk.voice, [this](bool) { m_arranged = false; });
    m_binder.Bind(talk.unbreakable, [this](bool) { m_replied = true; });
    m_binder.Watch(talk.replies, [this] { m_replied = true; });
}

void CUITalkWnd::NeedUpdateQuestions() { m_talk.refresh(); }

void CUITalkWnd::Show(const bool status)
{
    inherited::Show(status);
    if (!status)
    {
        m_pane->Close();
        m_talk.end();
        return;
    }
    m_talk.begin();
    m_binder.Forget();
    Update();
}

void CUITalkWnd::ShowCovered(const bool covered)
{
    if (covered)
        m_pane->Close();
    else
        m_pane->Open();
}

void CUITalkWnd::Update()
{
    inherited::Update();
    m_binder.Show(m_talk);

    if (const bool keys = !UIPadGlyph::InUse(); m_keys != keys)
    {
        m_keys = keys;
        m_arranged = false;
    }
    if (m_replied)
        m_pane->ShowReplies();
    if (m_replied || !m_arranged)
        m_pane->Arrange(m_keys);
    m_arranged = true;
    // The gamepad begins with the first of the new replies; the mouse stays where it is.
    if (std::exchange(m_replied, false) && !m_keys && GetHolder() && GetHolder()->TopInputReceiver() == this)
        m_pane->FocusReply(0);
}

CUIWindow* CUITalkWnd::PadEntry() { return m_pane->FirstReply(); }

bool CUITalkWnd::OpenDoor()
{
    if (m_talk.door == ui::TalkDoor::None)
        return false;
    (m_talk.door == ui::TalkDoor::Repair ? m_talk.repair : m_talk.trade)();
    return true;
}

void CUITalkWnd::ScrollHistory(const float by)
{
    m_scrolled += by;
    const int whole = int(m_scrolled);
    m_scrolled -= float(whole);
    if (whole)
        m_pane->ScrollHistory(whole);
}

bool CUITalkWnd::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    if (keyboard_action == WINDOW_KEY_PRESSED)
    {
        if (!m_talk.unbreakable &&
            (IsBinded(kUSE, dik) || IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
        {
            HideDialog();
            return true;
        }
        if ((IsBinded(kSPRINT_TOGGLE, dik) || IsBinded(kTALK_SWITCH_TO_TRADE, dik, EKeyContext::Talk)) && OpenDoor())
            return true;

        // The gamepad steps through the focus and presses what is under it by itself.
        if (!CPadStage::IsButton(dik))
        {
            switch (GetBindedAction(dik, EKeyContext::UI))
            {
            case kUI_MOVE_UP: m_pane->StepReply(false); return true;
            case kUI_MOVE_DOWN: m_pane->StepReply(true); return true;
            case kUI_ACCEPT:
                if (m_pane->SayFocused())
                    return true;
                break;
            default: break;
            }
        }
    }
    else if (keyboard_action == WINDOW_KEY_HOLD)
    {
        const EGameActions action = GetBindedAction(dik, EKeyContext::Talk);
        if (action == kTALK_LOG_SCROLL_UP || action == kTALK_LOG_SCROLL_DOWN)
        {
            const float held = g_talk_scroll->key_speed, speed = action == kTALK_LOG_SCROLL_UP ? -held : held;
            ScrollHistory(speed * Device.fTimeDeltaUnscaled);
            return true;
        }
    }
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

// Under a voice alone there is no history, and the replies are all that scrolls.
bool CUITalkWnd::ScrollAt(const Fvector2& at, const float by)
{
    return m_talk.voice ? inherited::ScrollAt(at, by) : m_pane->ReadHistory(by);
}

bool CUITalkWnd::OnControllerAction(
    const int axis, const ControllerAxisState& state, const EUIMessages controller_action)
{
    if (inherited::OnControllerAction(axis, state, controller_action))
        return true;

    // The scrolling stick comes to ScrollAt, the other one steps through the replies.
    const bool scrolls = IsBinded(kUI_MOVE, axis, EKeyContext::UI);
    const bool of_history = !scrolls && IsBinded(kTALK_LOG_SCROLL, axis, EKeyContext::Talk) &&
        !IsBinded(kUI_MOVE_SECONDARY, axis, EKeyContext::UI);
    if (controller_action == WINDOW_KEY_HOLD && !m_talk.voice && of_history)
    {
        ScrollHistory(state.y * g_talk_scroll->stick_speed * Device.fTimeDeltaUnscaled);
        return true;
    }
    // Under a voice alone there is no history.
    if (controller_action == WINDOW_KEY_PRESSED && !fis_zero(state.y) && scrolls)
    {
        m_pane->StepReply(state.y > 0.f);
        return true;
    }
    return false;
}
