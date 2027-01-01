// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The windows by the gamepad: the focus steps to the nearest of what can be chosen, does not leave the window on top, passes
// over what is off; a button runs what the window said of it, and a step takes the focus along.
#include "xrEngine/stdafx.h"

#include "console.h"
#include "ui_screen.h"

#include "xrEngine/xr_input.h"
#include "xrInterface/Model/Lessons.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Options/UIOptionsItem.h"
#include "xrUICore/ScrollView/UIScrollView.h"

#include <initializer_list>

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

TEST(interface_pad, the_indicators_are_hidden_while_a_window_asks_for_it)
{
    tests::start_console();
    const tests::Screen screen(1440);
    screen.LayShipped();
    Stage stage;
    Window under, over;
    stage.StartDialog(&under, true);
    stage.StartDialog(&over, false);
    CHECK(stage.HidesIndicators());
    // They come back with the last of the windows that lay over them.
    stage.StopDialog(&under);
    CHECK(stage.HidesIndicators());
    stage.StopDialog(&over);
    CHECK(!stage.HidesIndicators());

    stage.StartDialog(&under, true);
    stage.LetIndicators();
    CHECK(!stage.HidesIndicators());
    stage.StopDialog(&under);
}

TEST(interface_pad, a_lesson_speaks_of_what_the_player_holds)
{
    tests::start_console();
    Console->Execute("default_controls");
    const tests::Screen screen(1440);
    const tests::Configs configs;
    configs.Lay("ui\\", "ui_lessons.xml", R"(<?xml version="1.0" encoding="utf-8"?><w>
        <lesson id="torch" title="t" words="keys" pad_words="pad" action="torch" pad_action="weapon_wheel" when="dark"/></w>)");
    ui::Lessons lessons;
    lessons.fact.Set([](const shared_str&) { return ui::LessonFact{true}; });
    lessons.calm.Set([] { return true; });
    lessons.in_view.Set([] { return true; });
    lessons.Load();

    using xray::devices::Event;
    const auto use = [](const std::initializer_list<Event> events) { pInput->Process({ events.begin(), events.size() }, SDL_GetTicksNS()); };
    const auto says = [&lessons](pcstr words, int action)
    {
        const std::optional<ui::LessonCard>& card = lessons.card;
        return card && card->words == words && card->actions == xr_vector<int>{action};
    };
    lessons.Look(100.f);
    CHECK(says("keys", kTORCH));
    use({ { .device = 9, .kind = Event::Kind::PadAttached }, { .device = 9, .kind = Event::Kind::PadButton, .down = true, .code = 0 } });
    lessons.Look(100.1f);
    CHECK(says("pad", kWEAPON_WHEEL));
    use({ { .kind = Event::Kind::Key, .down = true, .code = SDL_SCANCODE_W } });
    lessons.Look(100.2f);
    CHECK(says("keys", kTORCH));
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

namespace
{
struct Track final : public CUIOptionsItem
{
    int shown = 0, saved = 0;
    void ShowOptValue() override
    {
        ++shown;
        OnChangedOptValue();
    }
    void SaveBackUpOptValue() override {}
    bool IsChangedOptValue() const override { return true; }
    void SaveOptValue() override { ++saved; }
    void Turn() { OnChangedOptValue(); }
};

// A window the player may walk with.
struct Walked final : public CUIDialogWnd
{
    Grid grid;
    Walked() : CUIDialogWnd("walked")
    {
        SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
        AttachChild(&grid.root);
    }
    ~Walked() override { DetachChild(&grid.root); }
    bool StopAnyMove() override { return false; }
};
} // namespace

TEST(interface_pad, a_control_that_shows_a_value_writes_none)
{
    Track track;
    track.SetSystemDepends(CUIOptionsItem::sdApplyOnChange);
    track.SetCurrentOptValue();
    CHECK(track.shown == 1 && !track.saved, "%d %d", track.shown, track.saved);
    track.Turn();
    CHECK(track.saved == 1);
}

TEST(interface_pad, a_choice_goes_into_the_page_and_back_comes_out)
{
    tests::start_console();
    Console->Execute("default_controls");
    const tests::Screen screen(1440);
    screen.LayShipped();
    Stage stage;
    stage.MarkForemost(true);

    Window window;
    Grid page;
    page.root.SetWndPos({ 500.f, 100.f });
    window.AttachChild(&page.root);
    window.SetPadParts(&window.grid.root, &page.root);
    stage.StartDialog(&window, false);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_DPAD_DOWN);
    stage.OnFrame();
    auto& column = window.grid.buttons;
    UI().Focus().SetFocused(&column[1][2]);

    // The part is not left by a step.
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_DPAD_RIGHT);
    CHECK(UI().Focus().GetFocused() == &column[1][2]);

    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_A);
    stage.IR_UIOnKeyboardRelease(XR_CONTROLLER_BUTTON_A);
    stage.OnFrame();
    CHECK(UI().Focus().GetFocused() == &page.buttons[0][0]);
    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_DPAD_LEFT);
    CHECK(UI().Focus().GetFocused() == &page.buttons[0][0]);

    stage.IR_UIOnKeyboardPress(XR_CONTROLLER_BUTTON_B);
    CHECK(stage.TopInputReceiver() == &window && UI().Focus().GetFocused() == &column[0][0]);

    stage.StopDialog(&window);
    window.DetachChild(&page.root);
}

TEST(interface_pad, a_scrolled_list_is_not_pulled_back_to_the_focus)
{
    const tests::Screen screen(1440);
    CUIWindow root("root");
    root.SetWndSize({ UI_BASE_WIDTH, UI_BASE_HEIGHT });
    CUIScrollView list;
    list.SetWndPos({ 100.f, 100.f });
    list.SetWndSize({ 400.f, 300.f });
    list.InitScrollView();
    root.AttachChild(&list);
    CUIButton rows[30];
    for (CUIButton& row : rows)
    {
        row.SetWndSize({ 300.f, 30.f });
        list.AddWindow(&row, false);
    }
    list.ScrollToBegin();
    auto& focus = UI().Focus();
    focus.Update(&root);
    focus.SetFocused(&rows[1]);

    list.ScrollToEnd();
    const int end = list.GetCurrentScrollPos();
    focus.Update(&root);
    const CUIWindow* const now = focus.GetFocused();
    CHECK(end > 0 && list.GetCurrentScrollPos() == end, "%d %d", end, list.GetCurrentScrollPos());
    CHECK(now && now != &rows[1] && now->GetAbsoluteCenterPos().y > 100.f && now->GetAbsoluteCenterPos().y < 400.f);
    focus.SetFocused(nullptr);
    list.Clear();
    root.DetachAll();
}

TEST(interface_pad, the_left_stick_is_the_legs_where_the_player_walks)
{
    tests::start_console();
    Console->Execute("default_controls");
    const tests::Screen screen(1440);
    screen.LayShipped();
    Stage stage;
    stage.MarkForemost(true);

    Walked walked;
    stage.StartDialog(&walked, false);
    stage.OnFrame();
    const ControllerAxisState right{ { 1.f, 0.f }, 1.f };
    CHECK(!stage.IR_UIOnControllerPress(XR_CONTROLLER_AXIS_LEFT, right));
    CHECK(!stage.IR_UIOnControllerHold(XR_CONTROLLER_AXIS_LEFT, right));
    stage.StopDialog(&walked);

    Window still;
    stage.StartDialog(&still, false);
    stage.OnFrame();
    CHECK(stage.IR_UIOnControllerPress(XR_CONTROLLER_AXIS_LEFT, right));
    stage.StopDialog(&still);
}

TEST(interface_pad, shift_applies_and_enter_chooses)
{
    tests::start_console();
    Console->Execute("default_controls");
    const tests::Screen screen(1440);
    screen.LayShipped();
    Stage stage;
    stage.MarkForemost(true);

    Window window;
    int applied = 0;
    window.AddInput({ .action = kUI_ACTION_2, .key = SDL_SCANCODE_LSHIFT, .words = "st", .act = [&](int) { ++applied; } });
    stage.StartDialog(&window, false);
    stage.OnFrame();
    stage.IR_UIOnKeyboardPress(SDL_SCANCODE_RETURN);
    stage.IR_UIOnKeyboardRelease(SDL_SCANCODE_RETURN);
    CHECK(!applied);
    stage.IR_UIOnKeyboardPress(SDL_SCANCODE_LSHIFT);
    stage.IR_UIOnKeyboardPress(SDL_SCANCODE_RSHIFT);
    CHECK(applied == 2, "%d", applied);
    stage.StopDialog(&window);
}

// The list of a drop-down at the lower edge of a window opens over what lies under the window.
TEST(interface_pad, an_open_list_has_the_mouse_past_the_edge_of_its_window)
{
    tests::start_console();
    const tests::Screen stage(1080, true);
    constexpr float field = 20.f;
    CUIWindow window("window");
    window.SetWndRect(Frect().set(100.f, 100.f, 400.f, 140.f));
    auto* const list = xr_new<CUIComboBox>();
    list->SetAutoDelete(true);
    window.AttachChild(list);
    list->SetWndSize({200.f, field});
    list->InitComboBox({10.f, 10.f}, 200.f);
    for (int i = 0; i < 6; ++i)
        list->AddItem_("row", i + 1);

    const auto mouse = [&window](const Fvector2 at, const EUIMessages action) {
        GetUICursor().SetUICursorPosition(at);
        return window.OnMouseAction(at.x, at.y, action);
    };
    const auto click = [&mouse](const Fvector2 at) {
        mouse(at, WINDOW_MOUSE_MOVE);
        mouse(at, WINDOW_LBUTTON_DOWN);
        mouse(at, WINDOW_LBUTTON_UP);
    };
    const Fvector2 in_field{150.f, 120.f};
    const auto row = [](const int i) { return Fvector2{150.f, 130.f + 5.f + field * (i + 0.5f)}; };

    click(in_field);
    CHECK(list->IsOpen());
    click(row(5));
    CHECK(!list->IsOpen() && list->GetSelectedIDX() == 5, "row %d", list->GetSelectedIDX());
    click(in_field);
    click(row(4));
    CHECK(list->GetSelectedIDX() == 4, "row %d", list->GetSelectedIDX());

    click(in_field);
    CHECK(list->IsOpen());
    click({700.f, 600.f});
    CHECK(!list->IsOpen() && list->GetSelectedIDX() == 4);
    CHECK(!mouse({700.f, 600.f}, WINDOW_MOUSE_MOVE));
}
