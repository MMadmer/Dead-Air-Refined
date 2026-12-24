// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "xrEngine/device.h"
#include "xrEngine/IInputReceiver.h"
#include "xrEngine/xr_input.h"

#include "check.h"

#include <vector>

namespace
{
// Writes down what it is told, a word for each call.
struct Listener final : IInputReceiver
{
    std::string told;
    Fvector2 moved{};
    int moves{};
    IInputReceiver* heir{}; // takes the input over at the first press

    void say(const char* what, int code) { told += std::string(told.empty() ? "" : " ") + what + std::to_string(code); }

    void IR_OnKeyboardPress(int key) override
    {
        say(IR_GetKeyState(SDL_SCANCODE_LCTRL) && key != SDL_SCANCODE_LCTRL ? "ctrl+down" : "down", key);
        if (IInputReceiver* next = std::exchange(heir, nullptr))
            next->IR_Capture();
    }
    void IR_OnKeyboardRelease(int key) override { say("up", key); }
    void IR_OnKeyboardHold(int key) override { say("held", key); }
    void IR_OnMousePress(int button) override { say("press", button - MOUSE_INVALID); }
    void IR_OnMouseRelease(int button) override { say("release", button - MOUSE_INVALID); }
    void IR_OnMouseHold(int button) override { say("hold", button - MOUSE_INVALID); }
    void IR_OnMouseWheel(float, float y) override { say("wheel", int(y)); }
    void IR_OnTextInput(pcstr text) override { told += std::string(" \"") + text + '"'; }
    void IR_OnMouseMove(float x, float y) override
    {
        say("move", int(x));
        moved.add({ x, y });
        ++moves;
    }

    std::string heard() { return std::exchange(told, {}); }
};

struct Devices
{
    CInput input;
    Listener player;

    Devices()
    {
        pInput = &input;
        player.IR_Capture();
        player.heard();
    }
    ~Devices()
    {
        player.IR_Release();
        pInput = nullptr;
    }

    std::string frame(const std::vector<SDL_Event>& events)
    {
        input.Process({ events.data(), events.size() });
        return player.heard();
    }
};

SDL_Event motion(float x, float y)
{
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.xrel = x;
    event.motion.yrel = y;
    return event;
}

SDL_Event wheel(float y)
{
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.y = y;
    return event;
}

SDL_Event button(int number, bool down)
{
    SDL_Event event{};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = u8(number);
    event.button.down = down;
    return event;
}

SDL_Event key(SDL_Scancode code, bool down)
{
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = code;
    event.key.down = down;
    return event;
}

SDL_Event text(const char* typed)
{
    SDL_Event event{};
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = typed;
    return event;
}
} // namespace

TEST(input, the_view_has_turned_before_the_shot_and_not_by_what_came_after)
{
    Devices devices;
    CHECK(devices.frame({ motion(3, 0), motion(4, 0), button(1, true), motion(5, 0), button(1, false), motion(6, 0) }) ==
        "move7 press1 move5 release1 move6");
}

TEST(input, devices_are_heard_in_the_order_they_spoke)
{
    Devices devices;
    CHECK(devices.frame({ button(3, true), key(SDL_SCANCODE_R, true), wheel(1), wheel(1), button(3, false), text("r"),
              key(SDL_SCANCODE_R, false) }) == "press2 down21 wheel2 release2 \"r\" up21");
}

TEST(input, a_tap_within_a_frame_is_told_and_is_not_held)
{
    Devices devices;
    CHECK(devices.frame({ key(SDL_SCANCODE_W, true), key(SDL_SCANCODE_W, false), button(1, true), button(1, false) }) ==
        "down26 up26 press1 release1");
    CHECK(devices.frame({}).empty());
}

TEST(input, what_stays_down_is_held)
{
    Devices devices;
    // A key is held from the frame of its press on, a button from the next one.
    CHECK(devices.frame({ key(SDL_SCANCODE_W, true), button(1, true) }) == "down26 press1 held26");
    CHECK(devices.frame({}) == "held26 hold1");
    CHECK(devices.frame({ key(SDL_SCANCODE_W, false), button(1, false) }) == "up26 release1");
    CHECK(devices.frame({}).empty());
}

TEST(input, a_key_is_asked_for_as_it_was_when_another_was_pressed)
{
    Devices devices;
    CHECK(devices.frame({ key(SDL_SCANCODE_LCTRL, true), key(SDL_SCANCODE_A, true), key(SDL_SCANCODE_LCTRL, false),
              key(SDL_SCANCODE_A, false), key(SDL_SCANCODE_A, true) }) == "down224 ctrl+down4 up224 up4 down4 held4");
}

TEST(input, no_motion_is_lost)
{
    Devices devices;
    // More of them than a queue of the old size held.
    devices.frame(std::vector<SDL_Event>(5000, motion(1.f, -2.f)));
    CHECK(devices.player.moves == 1);
    CHECK(devices.player.moved.x == 5000.f && devices.player.moved.y == -10000.f);

    devices.player.moved = {};
    for (int i = 0; i < 100; ++i)
        devices.frame({ motion(0.25f, -0.5f) });
    CHECK(devices.player.moved.x == 25.f && devices.player.moved.y == -50.f);
}

TEST(input, a_window_that_opens_hears_what_comes_after)
{
    Devices devices;
    Listener window;
    devices.player.heir = &window;
    // The player lets go of the key as the window takes the input.
    CHECK(devices.frame({ key(SDL_SCANCODE_I, true), motion(2, 0), key(SDL_SCANCODE_X, true) }) == "down12 up12");
    CHECK(window.heard() == "move2 down27 held12 held27");
    window.IR_Release();
}
