// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Paint/UICanvas.h"

class CUICustomEdit;
class CUIDialogWnd;

// The keyboard on the screen for a player with a gamepad: up while an edit box has the focus and the gamepad is in
// use. The directional pad or the left stick chooses a letter, the face buttons write, erase and put a space, the
// bumpers change the case and the alphabet. What is chosen goes to the edit box as typed text. Its look is
// ui_pad_keyboard.xml.
class CUIPadKeyboard
{
public:
    CUIPadKeyboard();
    ~CUIPadKeyboard();

    static bool Shown(const CUIDialogWnd& window);

    // True when the button was the keyboard's.
    bool Press(CUIDialogWnd& window, int key);
    void Hold(CUIDialogWnd& window, int key);
    void Release(int key) { m_held = key == m_held ? 0 : m_held; }
    void Move(const Fvector2& way);
    void Draw();

private:
    static constexpr int Columns = 12, Rows = 4;
    struct Board;

    void ShowText(CUICustomEdit& edit);
    void ShowLetters();
    bool Russian() const;
    char32_t Letter(int row, int column) const;
    void Write(CUIDialogWnd& window) const;

    int m_row{ 1 };
    int m_column{};
    float m_next_repeat{};
    int m_held{}; // the button that was pressed here, not the one that opened the keyboard
    bool m_capital{};
    bool m_other_alphabet{};

    std::unique_ptr<Board> m_board;
    UISurface m_surface;
};
