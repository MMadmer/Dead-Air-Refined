// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/PadStage.h"

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/ui_focus.h"

int g_ui_pad_stick = 0;

namespace
{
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

bool run_row(const CUIDialogWnd& window, EGameActions action)
{
    for (const SInputRow& row : window.Input())
    {
        if (!row.Is(action) || !row.act)
            continue;
        if (row.Can())
        {
            // The act may close the window and the row with it.
            const auto act = row.act;
            act(row.with == kNOTBINDED ? 0 : action == row.with ? 1 : -1);
        }
        return true;
    }
    return false;
}
} // namespace

bool CPadStage::IsButton(int key) { return key > XR_CONTROLLER_BUTTON_INVALID && key < XR_CONTROLLER_BUTTON_MAX; }
bool CPadStage::IsAxis(int key) { return key > XR_CONTROLLER_AXIS_INVALID && key < XR_CONTROLLER_AXIS_MAX; }

bool CPadStage::SRepeat::Step(const Fvector2& way_now)
{
    if (fis_zero(way_now.x) && fis_zero(way_now.y))
    {
        *this = {};
        return false;
    }
    const float now = Device.ContinualSeconds();
    if (!way.similar(way_now))
    {
        way = way_now;
        next = now + 0.35f;
        times = 0;
        return true;
    }
    if (now < next)
        return false;
    next = now + (++times > 8 ? 0.055f : 0.1f);
    return true;
}

bool CPadStage::Steps(const CUIDialogWnd& window)
{
    return !g_ui_pad_stick && !window.PointsFreely() && !UI().Focus().Empty();
}

void CPadStage::Begin(int key)
{
    m_step = {};
    m_step.Step(step_way(GetBindedAction(key, EKeyContext::UI)));
}

// The window has had the button and did not take it.
bool CPadStage::Press(CUIDialogWnd& window, int key)
{
    const EGameActions action = GetBindedAction(key, EKeyContext::UI);
    if (run_row(window, action))
        return true;

    if (!GetUICursor().IsVisible())
        return false;

    if (const Fvector2 way = step_way(action); way.x || way.y)
    {
        Step(window, way);
        return true;
    }

    const Fvector2 at = GetUICursor().GetCursorPosition();
    if (action == kUI_ACCEPT || key == XR_CONTROLLER_BUTTON_TOUCHPAD)
    {
        m_click = key;
        window.OnMouseAction(at.x, at.y, WINDOW_LBUTTON_DOWN);
        return true;
    }
    if (action == kUI_ACTION_1)
    {
        m_click_right = key;
        window.OnMouseAction(at.x, at.y, WINDOW_RBUTTON_DOWN);
        return true;
    }
    // Every window of the game and of the mods knows Escape.
    if (action == kUI_BACK || GetBindedAction(key) == kQUIT)
        return window.OnKeyboardAction(SDL_SCANCODE_ESCAPE, WINDOW_KEY_PRESSED);
    return false;
}

bool CPadStage::Release(CUIDialogWnd& window, int key)
{
    m_keyboard.Release(key);
    if (const Fvector2 way = step_way(GetBindedAction(key, EKeyContext::UI)); way.x || way.y)
        m_step = {};

    const bool left = key == m_click;
    if (!left && key != m_click_right)
        return false;
    (left ? m_click : m_click_right) = 0;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    window.OnMouseAction(at.x, at.y, left ? WINDOW_LBUTTON_UP : WINDOW_RBUTTON_UP);
    return true;
}

bool CPadStage::Hold(CUIDialogWnd& window, int key)
{
    const Fvector2 way = step_way(GetBindedAction(key, EKeyContext::UI));
    const bool keyboard = CUIPadKeyboard::Shown(window);
    if (!way.x && !way.y)
    {
        if (keyboard)
            m_keyboard.Hold(window, key);
        return keyboard;
    }
    if (!GetUICursor().IsVisible())
        return false;
    if (m_step.Step(way))
        Step(window, way);
    return true;
}

bool CPadStage::AxisPress(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const EGameActions action = GetBindedAction(axis, EKeyContext::UI);
    // the scrolling stick reaches a window in steps, from its hold
    if (action != kUI_MOVE && window.OnControllerAction(axis, state, WINDOW_KEY_PRESSED))
        return true;
    if (run_row(window, action))
        return true;

    if (!GetUICursor().IsVisible())
        return false;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    switch (action)
    {
    case kUI_MOVE: return true;
    case kUI_CLICK_1: window.OnMouseAction(at.x, at.y, WINDOW_LBUTTON_DOWN); return true;
    case kUI_CLICK_2: window.OnMouseAction(at.x, at.y, WINDOW_RBUTTON_DOWN); return true;
    default: return false;
    }
}

bool CPadStage::AxisRelease(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const EGameActions action = GetBindedAction(axis, EKeyContext::UI);
    if (action == kUI_MOVE)
        m_scroll = {};
    if (action == kUI_MOVE_SECONDARY)
        m_stick = {};
    if (window.OnControllerAction(axis, state, WINDOW_KEY_RELEASED))
        return true;

    if (!GetUICursor().IsVisible())
        return false;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    switch (action)
    {
    case kUI_MOVE: return true;
    case kUI_CLICK_1: window.OnMouseAction(at.x, at.y, WINDOW_LBUTTON_UP); return true;
    case kUI_CLICK_2: window.OnMouseAction(at.x, at.y, WINDOW_RBUTTON_UP); return true;
    default: return false;
    }
}

bool CPadStage::AxisHold(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const EGameActions action = GetBindedAction(axis, EKeyContext::UI);
    if (CUIPadKeyboard::Shown(window))
    {
        const Fvector2 way = main_way(state);
        if (action == kUI_MOVE_SECONDARY && m_stick.Step(way))
            m_keyboard.Move(way);
        return true;
    }

    if (window.OnControllerAction(axis, state, WINDOW_KEY_HOLD))
        return true;
    if (!GetUICursor().IsVisible())
        return false;

    switch (action)
    {
    case kUI_MOVE: Scroll(window, axis, state); return true;
    case kUI_CLICK_1:
    case kUI_CLICK_2: return true;

    case kUI_MOVE_SECONDARY:
    {
        if (Steps(window))
        {
            const Fvector2 way = main_way(state);
            if (m_stick.Step(way))
                Step(window, way);
            return true;
        }
        // Fine near the middle; at the edge it gathers speed, and slows down over what can be chosen.
        const float push = _min(state.magnitude, 1.f);
        m_cursor_time = push > 0.95f ? m_cursor_time + Device.fTimeDeltaUnscaled : 0.f;
        float speed = 720.f * powf(push, 1.8f) * (1.f + _min(m_cursor_time * 1.6f, 1.2f)) * psUICursorSens;
        if (UI().Focus().Hovered())
            speed *= 0.55f;
        MoveCursor(window, Fvector2{state.x, state.y}.mul(speed * Device.fTimeDeltaUnscaled / _max(state.magnitude, EPS_L)));
        return true;
    }
    default: return false;
    }
}

void CPadStage::Touch(CUIDialogWnd& window, const Fvector2& move) { MoveCursor(window, Fvector2(move).mul(900.f * psUICursorSens)); }

void CPadStage::Step(CUIDialogWnd& window, const Fvector2& way)
{
    if (CUIPadKeyboard::Shown(window))
    {
        m_keyboard.Move(way);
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

void CPadStage::Scroll(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const Fvector2 way = main_way(state);
    if (m_scroll.Step(way))
        m_scroll_taken = window.OnControllerAction(axis, { way, 1.f }, WINDOW_KEY_PRESSED);
    if (m_scroll_taken || fis_zero(way.y))
        return;

    m_wheel += state.y * Device.fTimeDeltaUnscaled * 14.f;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    for (; _abs(m_wheel) >= 1.f; m_wheel -= m_wheel > 0.f ? 1.f : -1.f)
        window.OnMouseAction(at.x, at.y, m_wheel > 0.f ? WINDOW_MOUSE_WHEEL_DOWN : WINDOW_MOUSE_WHEEL_UP);
}

void CPadStage::MoveCursor(CUIDialogWnd& window, const Fvector2& move)
{
    Fvector2 at = GetUICursor().GetCursorPosition();
    const Frect screen = UI().Room();
    at.x = clampr(at.x + move.x * UI().get_current_kx(), screen.lt.x, screen.rb.x);
    at.y = clampr(at.y + move.y, screen.lt.y, screen.rb.y);
    GetUICursor().SetUICursorPosition(at);
    window.OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
}

void CPadStage::Frame(CUIDialogWnd* top)
{
    auto& focus = UI().Focus();
    focus.Update(top);

    const bool entered = std::exchange(m_top, top) != top;
    if (!top || !UIPadGlyph::InUse() || !GetUICursor().IsVisible())
    {
        // Who takes the gamepad later enters the window with it.
        m_top = UIPadGlyph::InUse() ? m_top : nullptr;
        m_was_stepping = false;
        return;
    }
    if (g_ui_pad_stick || top->PointsFreely())
    {
        m_was_free = true;
        return;
    }

    if (std::exchange(m_was_free, false) || entered)
    {
        const CUIWindow* to = focus.IsValuable(top->m_pad_stood) ? top->m_pad_stood : top->PadEntry();
        if (!focus.IsValuable(to))
            to = focus.First();
        if (to)
            focus.SetFocused(to);
    }
    // What it stood on went: a row was taken, a page was turned.
    else if (m_was_stepping && !focus.GetFocused())
    {
        const CUIWindow* to = focus.Nearest(GetUICursor().GetCursorPosition());
        if (to)
            focus.SetFocused(to);
    }
    m_was_stepping = focus.Stepping();
    if (m_was_stepping)
        top->m_pad_stood = focus.GetFocused();
}
