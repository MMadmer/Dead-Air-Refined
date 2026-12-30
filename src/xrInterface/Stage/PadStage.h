// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Stage/UIPadKeyboard.h"

class CUIDialogWnd;
struct ControllerAxisState;

// The gamepad in the windows. The directional pad and the left stick step between what can be chosen, and the focus is
// brought into sight; where there is nothing to step between, in a window that points freely and by the player's choice the
// left stick moves the cursor. The right stick scrolls. The buttons are the window's own first, then those of its rows
// (SInputRow), then the mouse's. Every window keeps the place of its focus while another lies over it.
class CPadStage
{
public:
    static bool IsButton(int key);
    static bool IsAxis(int key);

    // A button is down, whoever takes it: its repeats are counted from now.
    void Begin(int key);
    // True when the gamepad's part of the window took it.
    bool Press(CUIDialogWnd& window, int key);
    bool Release(CUIDialogWnd& window, int key);
    bool Hold(CUIDialogWnd& window, int key);

    // The keys of the steps go where the directional pad does, in a window that stops the player, and the key of the choice
    // presses what they have come to.
    bool Key(CUIDialogWnd& window, int key);
    bool KeyHold(CUIDialogWnd& window, int key);
    // The way back, before the window has it: from what a chooser shows to the chooser.
    bool Leave(CUIDialogWnd& window, int key);

    bool AxisPress(CUIDialogWnd& window, int axis, const ControllerAxisState& state);
    bool AxisRelease(CUIDialogWnd& window, int axis, const ControllerAxisState& state);
    bool AxisHold(CUIDialogWnd& window, int axis, const ControllerAxisState& state);
    void Touch(CUIDialogWnd& window, const Fvector2& move);

    // The keyboard on the screen takes a button before the window does.
    bool Type(CUIDialogWnd& window, int key) { return IsButton(key) && CUIPadKeyboard::Shown(window) && m_keyboard.Press(window, key); }

    // Once a frame, after the windows: puts the focus where it belongs. None: no window is on top.
    void Frame(CUIDialogWnd* top);
    CUIPadKeyboard& Keyboard() { return m_keyboard; }

private:
    struct SRepeat
    {
        Fvector2 way{};
        float next{};
        int times{};
        // On the first push and again while it lasts, sooner after a while.
        bool Step(const Fvector2& way_now);
    };

    // Which of the four ways a stick is pushed; none while it is near its middle.
    struct SPush
    {
        Fvector2 way{};
        const Fvector2& Read(const ControllerAxisState& state);
    };

    static bool Walks(CUIDialogWnd& window);
    static bool Steps(const CUIDialogWnd& window);
    static bool KeysStep(const CUIDialogWnd& window);
    static void Enter(CUIDialogWnd& window);
    void Step(CUIDialogWnd& window, const Fvector2& way);
    void Scroll(const ControllerAxisState& state);
    void Flow(CUIDialogWnd& window);
    void MoveCursor(CUIDialogWnd& window, const Fvector2& move);
    void Glide(CUIDialogWnd& window, const Fvector2& way, float push);

    CUIPadKeyboard m_keyboard;
    SRepeat m_step, m_stick;
    SPush m_stick_push;
    float m_scroll_wish{}, m_scroll_speed{}; // units of the layout a second: what the stick asks for and what it goes at
    float m_scroll_rest{}; // less than a pixel, for the frames to come
    float m_wheel{}; // the same for what knows the wheel alone
    float m_cursor_time{};
    int m_click{}, m_click_right{};
    const CUIDialogWnd* m_top{}; // compared, never used
    bool m_was_stepping{}, m_was_free{};
    bool m_goes_in{}; // something was chosen in the chooser of a window of two parts
    bool m_was_in{}; // the steps were in what it shows
};

// The console: the left stick steps (0) or moves the cursor (1).
extern int g_ui_pad_stick;
