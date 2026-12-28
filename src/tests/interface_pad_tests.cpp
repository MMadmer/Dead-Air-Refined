// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The windows by the gamepad: the focus steps to the nearest of what can be chosen, does not leave the window on top, passes
// over what is off; a button runs what the window said of it, and a step takes the focus along.
#include "xrEngine/stdafx.h"

#include "console.h"
#include "ui_screen.h"

#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/Cursor/UICursor.h"

namespace
{
struct Grid
{
    CUIWindow root{"root"};
    CUIButton buttons[3][3];

    Grid()
    {
        root.SetWndRect(Frect().set(100.f, 100.f, 700.f, 700.f));
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 3; ++x)
            {
                buttons[y][x].SetWndPos({ 50.f + 180.f * x, 50.f + 120.f * y });
                buttons[y][x].SetWndSize({ 120.f, 40.f });
                root.AttachChild(&buttons[y][x]);
            }
    }
    ~Grid() { root.DetachAll(); }

    CUIWindow* Next(const CUIWindow& from, FocusDirection way)
    {
        UI().Focus().Update(&root);
        return UI().Focus().FindClosestFocusable(from.GetAbsoluteCenterPos(), way).first;
    }
};
} // namespace

TEST(interface_pad, the_focus_steps_along_rows_and_columns)
{
    const tests::Screen stage(1440);
    Grid grid;
    auto& b = grid.buttons;
    CHECK(grid.Next(b[1][1], FocusDirection::Left) == &b[1][0]);
    CHECK(grid.Next(b[1][1], FocusDirection::Right) == &b[1][2]);
    CHECK(grid.Next(b[1][1], FocusDirection::Up) == &b[0][1]);
    CHECK(grid.Next(b[1][1], FocusDirection::Down) == &b[2][1]);
    CHECK(!grid.Next(b[0][0], FocusDirection::Up) && !grid.Next(b[0][0], FocusDirection::Left));
    CHECK(UI().Focus().First() == &b[0][0]);
}

TEST(interface_pad, what_is_off_or_hidden_is_passed_over)
{
    const tests::Screen stage(1440);
    Grid grid;
    auto& b = grid.buttons;
    b[0][1].Enable(false);
    CHECK(grid.Next(b[0][0], FocusDirection::Right) == &b[0][2]);
    b[0][1].Enable(true);
    b[0][1].Show(false);
    CHECK(grid.Next(b[0][0], FocusDirection::Right) == &b[0][2]);
    b[0][0].Show(false);
    b[0][2].Show(false);
    UI().Focus().Update(&grid.root);
    CHECK(UI().Focus().First() == &b[1][0]);
}

TEST(interface_pad, the_focus_stays_in_the_window_on_top)
{
    const tests::Screen stage(1440);
    Grid under, over;
    over.root.SetWndPos({ 130.f, 130.f });
    UI().Focus().Update(&over.root);
    CHECK(UI().Focus().IsValuable(&over.buttons[0][0]) && !UI().Focus().IsValuable(&under.buttons[0][0]));

    UI().Focus().SetFocused(&over.buttons[2][2]);
    const Fvector2 at = GetUICursor().GetCursorPosition();
    CHECK(over.buttons[2][2].AbsoluteRect().in(at.x, at.y));
    CHECK(UI().Focus().GetFocused() == &over.buttons[2][2]);
}

namespace
{
class Stage final : public CDialogHolder
{
public:
    // A window is taken off the stack in the frame it was closed.
    ~Stage() override { CleanInternals(); }
};

struct Window final : public CUIDialogWnd
{
    Grid grid;
    Window() : CUIDialogWnd("window")
    {
        SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
        AttachChild(&grid.root);
    }
    ~Window() override { DetachChild(&grid.root); }
};
} // namespace

TEST(interface_pad, a_button_runs_the_row_of_the_window_on_top)
{
    tests::start_console();
    Console->Execute("default_controls");
    const tests::Screen screen(1440);
    screen.LayShipped();
    Stage stage;
    stage.MarkForemost(true);

    Window under, over;
    int under_ran = 0, filled = 0, turned = 0;
    bool possible = true;
    under.AddInput({ .action = kUI_ACTION_2, .words = "st", .act = [&](int) { ++under_ran; } });
    over.AddInput({ .action = kUI_ACTION_2, .key = SDL_SCANCODE_R, .words = "st", .act = [&](int) { ++filled; }, .can = [&] { return possible; } });
    over.AddInput({ .action = kUI_TAB_PREV, .with = kUI_TAB_NEXT, .act = [&](int way) { turned += way; } });
    stage.StartDialog(&under, false);
    stage.StartDialog(&over, false);
    CHECK(stage.TopInputReceiver() == &over);

    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_Y);
    stage.IR_UIOnKeyboardPress(SDL_SCANCODE_R);
    CHECK(filled == 2 && !under_ran, "%d %d", filled, under_ran);
    possible = false;
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_Y);
    stage.IR_UIOnKeyboardPress(SDL_SCANCODE_R);
    CHECK(filled == 2, "%d", filled);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_RIGHTSHOULDER);
    CHECK(turned == 1);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_LEFTSHOULDER);
    CHECK(!turned);

    stage.StopDialog(&over);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_Y);
    CHECK(under_ran == 1 && filled == 2);
    stage.StopDialog(&under);
}

TEST(interface_pad, the_directional_pad_steps_in_the_window_on_top)
{
    tests::start_console();
    Console->Execute("default_controls");
    const tests::Screen screen(1440);
    screen.LayShipped();
    Stage stage;
    stage.MarkForemost(true);

    Window under, over;
    stage.StartDialog(&under, false);
    stage.StartDialog(&over, false);
    stage.OnFrame();
    auto& b = over.grid.buttons;
    UI().Focus().SetFocused(&b[0][0]);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_DPAD_DOWN);
    CHECK(UI().Focus().GetFocused() == &b[1][0]);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_DPAD_RIGHT);
    CHECK(UI().Focus().GetFocused() == &b[1][1]);
    const Fvector2 at = GetUICursor().GetCursorPosition();
    CHECK(b[1][1].AbsoluteRect().in(at.x, at.y));
    stage.StopDialog(&over);
    stage.StopDialog(&under);
}
