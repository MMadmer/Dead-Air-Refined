// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/PadStage.h"

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/TabControl/UITabButton.h"
#include "xrUICore/TabControl/UITabControl.h"
#include "xrUICore/ui_focus.h"

int g_ui_pad_stick = 0;

namespace
{
struct StepData
{
    float taken, let_go, lead, repeat_first, repeat, repeat_fast;
    s32 fast_after;

    void Read(const Tuning::Section& in)
    {
        in(taken, "taken");
        in(let_go, "let_go");
        in(lead, "lead");
        in(repeat_first, "repeat_first");
        in(repeat, "repeat");
        in(repeat_fast, "repeat_fast");
        in(fast_after, "fast_after");
    }
};
const Tuning::Table<StepData> g_steps{"engine_window_steps"};

struct CursorData
{
    float speed, curve, edge, gathers, gathers_most, over_choice, buttons_push, touch;

    void Read(const Tuning::Section& in)
    {
        in(speed, "speed");
        in(curve, "curve");
        in(edge, "edge");
        in(gathers, "gathers");
        in(gathers_most, "gathers_most");
        in(over_choice, "over_choice");
        in(buttons_push, "buttons_push");
        in(touch, "touch");
    }
};
const Tuning::Table<CursorData> g_cursor{"engine_window_cursor"};

struct ScrollData
{
    float idle, across, speed, curve, inertia, still, wheel_turn, frame_most;

    void Read(const Tuning::Section& in)
    {
        in(idle, "idle", 0.f, 0.99f);
        in(across, "across");
        in(speed, "speed");
        in(curve, "curve");
        in(inertia, "inertia", 0.001f);
        in(still, "still");
        in(wheel_turn, "wheel_turn", 1.f);
        in(frame_most, "frame_most");
    }
};
const Tuning::Table<ScrollData> g_scrolling{"engine_window_scrolling"};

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

// The sticks and the triggers of an open window never reach the game under it. A trigger does what a row of the window
// says and nothing else: only the button of the choice presses.
bool of_interface(EGameActions action)
{
    return action == kUI_MOVE || action == kUI_MOVE_SECONDARY || action == kUI_CLICK_1 || action == kUI_CLICK_2;
}

FocusDirection direction_of(const Fvector2& way)
{
    return way.x < 0.f ? FocusDirection::Left : way.x > 0.f ? FocusDirection::Right : way.y < 0.f ? FocusDirection::Up : FocusDirection::Down;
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

// Pushed far enough it holds until it is let back, and turns only when the other way clearly leads: no thumb is quite straight.
const Fvector2& CPadStage::SPush::Read(const ControllerAxisState& state)
{
    const bool held = way.x || way.y;
    if (state.magnitude < (held ? g_steps->let_go : g_steps->taken))
        return way = {};
    const float x = _abs(state.x), y = _abs(state.y);
    const bool across = !held ? x > y : way.x ? y < x * g_steps->lead : x > y * g_steps->lead;
    return way = across ? Fvector2{ state.x > 0.f ? 1.f : -1.f, 0.f } : Fvector2{ 0.f, state.y > 0.f ? 1.f : -1.f };
}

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
        next = now + g_steps->repeat_first;
        times = 0;
        return true;
    }
    if (now < next)
        return false;
    next = now + (++times > g_steps->fast_after ? g_steps->repeat_fast : g_steps->repeat);
    return true;
}

// Where the player may walk with the window open, the left stick is his legs, as it is without the window.
bool CPadStage::Walks(CUIDialogWnd& window) { return !g_ui_pad_stick && !window.StopAnyMove() && !CUIPadKeyboard::Shown(window); }

bool CPadStage::Steps(const CUIDialogWnd& window)
{
    return !g_ui_pad_stick && !window.PointsFreely() && !UI().Focus().Empty();
}

namespace
{
bool lies_in(const CUIWindow* window, const CUIWindow* part)
{
    for (; window && window != part; window = window->GetParent()) {}
    return window && part;
}

const CUIWindow* chosen_in(CUIWindow* chooser)
{
    auto* const tabs = smart_cast<CUITabControl*>(chooser);
    return tabs ? tabs->GetButtonById(tabs->GetActiveId()) : UI().Focus().First(chooser);
}
} // namespace

// Where the steps begin: where they were last, then what is chosen in a window of two parts, then what the window says.
void CPadStage::Enter(CUIDialogWnd& window)
{
    auto& focus = UI().Focus();
    const CUIWindow* to = window.m_pad_stood;
    if (!focus.IsValuable(to))
        to = window.m_pad_chooser ? chosen_in(window.m_pad_chooser) : window.PadEntry();
    if (!focus.IsValuable(to))
        to = focus.First();
    if (to)
        focus.SetFocused(to);
}

bool CPadStage::Leave(CUIDialogWnd& window, int key)
{
    auto& focus = UI().Focus();
    // An open list, a field and a key being set have a way back of their own.
    if (!window.m_pad_chooser || window.GetKeyboardCapturer() || !focus.Stepping() || !lies_in(focus.GetFocused(), window.m_pad_shown) ||
        (!IsBinded(kUI_BACK, key, EKeyContext::UI) && !IsBinded(kQUIT, key)))
        return false;
    const CUIWindow* const chosen = chosen_in(window.m_pad_chooser);
    if (!focus.IsValuable(chosen))
        return false;
    focus.SetFocused(chosen);
    return true;
}

bool CPadStage::KeysStep(const CUIDialogWnd& window)
{
    return const_cast<CUIDialogWnd&>(window).StopAnyMove() && !window.PointsFreely() && GetUICursor().IsVisible() && !UI().Focus().Empty();
}

bool CPadStage::Key(CUIDialogWnd& window, int key)
{
    if (!KeysStep(window))
        return false;
    const EGameActions action = GetBindedAction(key, EKeyContext::UI);
    if (const Fvector2 way = step_way(action); way.x || way.y)
    {
        Step(window, way);
        return true;
    }
    if ((action != kUI_ACCEPT && key != SDL_SCANCODE_KP_ENTER) || !UI().Focus().Stepping())
        return false;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    m_click = key;
    window.OnMouseAction(at.x, at.y, WINDOW_LBUTTON_DOWN);
    return true;
}

bool CPadStage::KeyHold(CUIDialogWnd& window, int key)
{
    const Fvector2 way = step_way(GetBindedAction(key, EKeyContext::UI));
    if ((!way.x && !way.y) || !KeysStep(window))
        return false;
    if (m_step.Step(way))
        Step(window, way);
    return true;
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
    m_goes_in = left && UI().Focus().Stepping() && lies_in(UI().Focus().GetFocused(), window.m_pad_chooser);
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
    if (window.PointsFreely() && !keyboard)
        Glide(window, way, g_cursor->buttons_push);
    else if (m_step.Step(way))
        Step(window, way);
    return true;
}

bool CPadStage::AxisPress(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const EGameActions action = GetBindedAction(axis, EKeyContext::UI);
    if (action == kUI_MOVE_SECONDARY && Walks(window))
        return false;
    // the scrolling stick reaches a window in steps, from its hold
    if (action != kUI_MOVE && window.OnControllerAction(axis, state, WINDOW_KEY_PRESSED))
        return true;
    if (run_row(window, action))
        return true;

    return GetUICursor().IsVisible() && of_interface(action);
}

bool CPadStage::AxisRelease(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const EGameActions action = GetBindedAction(axis, EKeyContext::UI);
    if (action == kUI_MOVE_SECONDARY)
    {
        m_stick = {};
        m_stick_push = {};
        if (Walks(window))
            return false;
    }
    if (window.OnControllerAction(axis, state, WINDOW_KEY_RELEASED))
        return true;

    return GetUICursor().IsVisible() && of_interface(action);
}

bool CPadStage::AxisHold(CUIDialogWnd& window, int axis, const ControllerAxisState& state)
{
    const EGameActions action = GetBindedAction(axis, EKeyContext::UI);
    if (CUIPadKeyboard::Shown(window))
    {
        if (action == kUI_MOVE_SECONDARY && m_stick.Step(m_stick_push.Read(state)))
            m_keyboard.Move(m_stick_push.way);
        return true;
    }
    if (action == kUI_MOVE_SECONDARY && Walks(window))
        return false;

    if (window.OnControllerAction(axis, state, WINDOW_KEY_HOLD))
        return true;
    if (!GetUICursor().IsVisible())
        return false;

    switch (action)
    {
    case kUI_MOVE: Scroll(state); return true;
    case kUI_CLICK_1:
    case kUI_CLICK_2: return true;

    case kUI_MOVE_SECONDARY:
    {
        if (!Steps(window))
            Glide(window, Fvector2{ state.x, state.y }.div(_max(state.magnitude, EPS_L)), _min(state.magnitude, 1.f));
        // While the picture of a stick is looked at, a value is changed by the directional pad alone.
        else if (const Fvector2 way = m_stick_push.Read(state); m_stick.Step(way) && !(way.x && window.WatchesSticks()))
            Step(window, way);
        return true;
    }
    default: return false;
    }
}

// Fine near the middle; at the edge it gathers speed, and slows down over what can be chosen.
void CPadStage::Glide(CUIDialogWnd& window, const Fvector2& way, float push)
{
    m_cursor_time = push > g_cursor->edge ? m_cursor_time + Device.fTimeDeltaUnscaled : 0.f;
    float speed = g_cursor->speed * powf(push, g_cursor->curve) *
        (1.f + _min(m_cursor_time * g_cursor->gathers, g_cursor->gathers_most)) * psUICursorSens;
    if (UI().Focus().Hovered())
        speed *= g_cursor->over_choice;
    MoveCursor(window, Fvector2(way).mul(speed * Device.fTimeDeltaUnscaled));
}

void CPadStage::Touch(CUIDialogWnd& window, const Fvector2& move)
{
    MoveCursor(window, Fvector2(move).mul(g_cursor->touch * psUICursorSens));
}

void CPadStage::Step(CUIDialogWnd& window, const Fvector2& way)
{
    if (CUIPadKeyboard::Shown(window))
    {
        m_keyboard.Move(way);
        return;
    }
    // There the cursor glides while the button is held.
    if (window.PointsFreely())
        return;

    // A list, a track or a talk takes it as a push of the stick they know.
    const int axis = GetActionDik(kUI_MOVE, 2);
    if (axis != SDL_SCANCODE_UNKNOWN && window.OnControllerAction(axis, { way, 1.f }, WINDOW_KEY_PRESSED))
        return;

    auto& focus = UI().Focus();
    const CUIWindow* from = focus.GetFocused();
    if (!from)
        from = focus.Hovered();
    if (!from)
    {
        Enter(window);
        return;
    }
    const CUIWindow* const part = lies_in(from, window.m_pad_chooser) ? window.m_pad_chooser :
        lies_in(from, window.m_pad_shown) ? window.m_pad_shown : nullptr;
    const auto [ahead, aside] = focus.FindClosestIn(part, from->GetAbsoluteCenterPos(), direction_of(way));
    if (const CUIWindow* to = ahead ? ahead : aside)
    {
        focus.SetFocused(to);
        const Fvector2 at = GetUICursor().GetCursorPosition();
        window.OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
    }
}

// How far it is pushed is how fast it goes. It scrolls and changes no value: that is the directional pad's.
void CPadStage::Scroll(const ControllerAxisState& state)
{
    const float push = (_min(_abs(state.y), 1.f) - g_scrolling->idle) / (1.f - g_scrolling->idle);
    if (push > 0.f && _abs(state.x) < _abs(state.y) * g_scrolling->across)
        m_scroll_wish = std::copysign(powf(push, g_scrolling->curve) * g_scrolling->speed, state.y);
}

// Once a frame: it gathers speed and comes to rest softly, by whole pixels, so that the words do not tremble.
void CPadStage::Flow(CUIDialogWnd& window)
{
    const float turn_of_wheel = g_scrolling->wheel_turn;
    const float time = _min(Device.fTimeDeltaUnscaled, g_scrolling->frame_most);
    const float wish = std::exchange(m_scroll_wish, 0.f);
    m_scroll_speed += (wish - m_scroll_speed) * (1.f - expf(-time / g_scrolling->inertia));
    if (fis_zero(wish) && _abs(m_scroll_speed) < g_scrolling->still)
    {
        m_scroll_speed = m_scroll_rest = m_wheel = 0.f;
        return;
    }

    float pixel = 1.f;
    UI().ClientToScreenScaledHeight(pixel);
    pixel /= UI().Space().scale;
    m_scroll_rest += m_scroll_speed * time;
    const float by = std::trunc(m_scroll_rest / pixel) * pixel;
    m_scroll_rest -= by;
    const Fvector2 at = GetUICursor().GetCursorPosition();
    if (fis_zero(by) || window.ScrollAt(at, by))
        return;
    for (m_wheel += by; _abs(m_wheel) >= turn_of_wheel; m_wheel -= std::copysign(turn_of_wheel, m_wheel))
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
    const bool pad = UIPadGlyph::InUse();
    if (pad && top && top == m_top && GetUICursor().IsVisible())
        Flow(*top);
    else
        m_scroll_wish = m_scroll_speed = m_scroll_rest = m_wheel = 0.f;
    focus.Update(top);

    // The keys step until a mouse is moved.
    const bool keys = !pad && focus.Parked() && (m_was_stepping || focus.Stepping());
    const bool entered = std::exchange(m_top, top) != top;
    const bool goes_in = std::exchange(m_goes_in, false);
    if (!top || (!pad && !keys) || !GetUICursor().IsVisible())
    {
        // Who takes the gamepad later enters the window with it.
        m_top = pad ? m_top : nullptr;
        m_was_stepping = false;
        return;
    }
    if ((pad && g_ui_pad_stick) || top->PointsFreely())
    {
        m_was_free = true;
        return;
    }

    // The first step of whoever takes the gamepad may have come before this frame.
    if ((std::exchange(m_was_free, false) || entered) && !focus.Stepping())
        Enter(*top);
    else if (goes_in && top->m_pad_shown)
    {
        const CUIWindow* const stood = top->m_pad_stood_in;
        const CUIWindow* const to = focus.IsValuable(stood) && lies_in(stood, top->m_pad_shown) ? stood : focus.First(top->m_pad_shown);
        if (to)
            focus.SetFocused(to);
    }
    // What it stood on went: a row was taken, a page was turned.
    else if (m_was_stepping && !focus.GetFocused())
    {
        const CUIWindow* to = m_was_in ? focus.First(top->m_pad_shown) : nullptr;
        if (!to)
            to = focus.Nearest(GetUICursor().GetCursorPosition());
        if (to)
            focus.SetFocused(to);
    }
    m_was_stepping = focus.Stepping();
    if (!m_was_stepping)
        return;
    top->m_pad_stood = focus.GetFocused();
    m_was_in = lies_in(top->m_pad_stood, top->m_pad_shown);
    if (m_was_in)
        top->m_pad_stood_in = top->m_pad_stood;
}
