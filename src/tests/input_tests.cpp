// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The keys, the mouse and the gamepad on their way to the game: nothing pressed or moved is lost, everything is told in its
// order, a stick by its time and not by frames, whoever loses the focus lets go of everything, and the last look at the
// devices takes motion alone.

#include "xrCore/xrCore.h"

#include "xrEngine/ActionMap.h"
#include "xrEngine/device.h"
#include "xrEngine/IInputReceiver.h"
#include "xrEngine/xr_input.h"

#include "check.h"

#include <vector>

namespace
{
using xray::devices::Event;
using Kind = Event::Kind;

// Writes down what it is told, a word for each call.
struct Listener final : IInputReceiver
{
    std::string told;
    Fvector2 moved{};
    int moves{};
    float turned{}, held{}; // by a stick, to the right by its seconds, and all of them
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

    static bool is_axis(int key) { return key > XR_CONTROLLER_AXIS_INVALID; }
    static int number(int key) { return key - (is_axis(key) ? int(XR_CONTROLLER_AXIS_INVALID) : int(XR_CONTROLLER_BUTTON_INVALID)); }
    void IR_OnControllerPress(int key, const ControllerAxisState&) override { say(is_axis(key) ? "pushed" : "pad", number(key)); }
    void IR_OnControllerRelease(int key, const ControllerAxisState&) override { say(is_axis(key) ? "left" : "pad_up", number(key)); }
    void IR_OnControllerStick(int key, const ControllerAxisState& state, float seconds) override
    {
        if (key != XR_CONTROLLER_AXIS_RIGHT)
            return;
        turned += state.x * seconds;
        held += seconds;
    }
    void IR_OnControllerLost() override { say("lost", 0); }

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

    std::string frame(const std::vector<Event>& events, u64 now = SDL_GetTicksNS())
    {
        input.Process({ events.data(), events.size() }, now);
        return player.heard();
    }
};

Event motion(float x, float y) { return { .kind = Kind::MouseMove, .x = x, .y = y }; }
Event wheel(float y) { return { .kind = Kind::MouseWheel, .y = y }; }
Event button(int number, bool down) { return { .kind = Kind::MouseButton, .down = down, .code = u32(number) }; }
Event key(SDL_Scancode code, bool down) { return { .kind = Kind::Key, .down = down, .code = u32(code) }; }
Event letter(char character, bool goes_on) { return { .kind = Kind::Text, .down = goes_on, .code = u32(character) }; }

constexpr u32 PAD = 9;
constexpr u32 LEFT = 0, RIGHT = 1;
Event attached() { return { .device = PAD, .kind = Kind::PadAttached }; }
Event pad_button(u32 number, bool down, u64 time = 0) { return { time, PAD, Kind::PadButton, down, number }; }
Event trigger(u32 side, bool pulled, float depth) { return { .device = PAD, .kind = Kind::PadTrigger, .down = pulled, .code = side, .x = depth }; }
Event stick(u32 side, float x, u64 time = 0) { return { .time = time, .device = PAD, .kind = Kind::PadStick, .code = side, .x = x }; }

// The queue of the library, which the last look reads by itself.
struct Queue
{
    Queue()
    {
        CHECK(SDL_InitSubSystem(SDL_INIT_EVENTS));
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    }
    ~Queue() { SDL_QuitSubSystem(SDL_INIT_EVENTS); }

    static void move(float x)
    {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.xrel = x;
        SDL_PushEvent(&event);
    }
    static void press(int number, bool down)
    {
        SDL_Event event{};
        event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.button = u8(number);
        event.button.down = down;
        SDL_PushEvent(&event);
    }
    static void repeat(SDL_Scancode code)
    {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = code;
        event.key.down = event.key.repeat = true;
        SDL_PushEvent(&event);
    }
};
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
    CHECK(devices.frame({ button(3, true), key(SDL_SCANCODE_R, true), wheel(1), wheel(1), button(3, false), letter('r', false),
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
    devices.frame(std::vector<Event>(5000, motion(1.f, -2.f)));
    CHECK(devices.player.moves == 1);
    CHECK(devices.player.moved.x == 5000.f && devices.player.moved.y == -10000.f);

    devices.player.moved = {};
    for (int i = 0; i < 100; ++i)
        devices.frame({ motion(0.25f, -0.5f) });
    CHECK(devices.player.moved.x == 25.f && devices.player.moved.y == -50.f);
}

TEST(input, the_last_look_takes_what_moved_before_the_next_press)
{
    Queue queue;
    Devices devices;
    devices.input.Listen(false);
    queue.move(3);
    queue.move(4);
    queue.press(1, true);
    queue.move(5);
    queue.press(1, false);
    queue.move(6);

    devices.input.LastLook();
    CHECK(devices.player.heard() == "move7");
    devices.input.LastLook();
    CHECK(devices.player.heard().empty());

    devices.input.OnFrame();
    CHECK(devices.player.heard() == "press1 move5 release1 move6");
}

TEST(input, the_last_look_tells_of_motion_alone)
{
    Queue queue;
    Devices devices;
    devices.input.Listen(false);
    CHECK(devices.frame({ key(SDL_SCANCODE_W, true) }) == "down26 held26");

    // the repeats of a key that is held stop no look
    queue.move(1);
    queue.repeat(SDL_SCANCODE_W);
    queue.move(2);
    devices.input.LastLook();
    CHECK(devices.player.heard() == "move3");

    devices.input.OnFrame();
    CHECK(devices.player.heard() == "held26");
}

TEST(input, a_text_of_many_letters_is_told_as_one)
{
    Devices devices;
    CHECK(devices.frame({ letter('a', true), letter('b', false), key(SDL_SCANCODE_A, true), letter('c', false) }) ==
        " \"ab\" down4 \"c\" held4");
}

TEST(input, whoever_loses_the_focus_lets_go_of_everything)
{
    Devices devices;
    CHECK(devices.frame({ attached(), key(SDL_SCANCODE_W, true), button(1, true), pad_button(0, true), trigger(RIGHT, true, 1.f),
              stick(LEFT, 1.f), Event{ .kind = Kind::FocusLost } }) == "down26 press1 pad1 pushed4 up26 release1 pad_up1 left4");
    CHECK(devices.frame({}).empty());
    // What was held of the gamepad acts again when it is pressed anew.
    CHECK(devices.frame({ pad_button(0, false), trigger(RIGHT, false, 0.f) }).empty());
    CHECK(devices.frame({ pad_button(0, true), trigger(RIGHT, true, 0.6f) }) == "pad1 pushed4");
}

TEST(input, a_trigger_pulled_and_let_go_within_a_frame_is_told)
{
    Devices devices;
    CHECK(devices.frame({ attached(), trigger(LEFT, true, 0.5f), trigger(LEFT, false, 0.1f) }) == "pushed3 left3");
    CHECK(devices.frame({}).empty());
}

TEST(input, a_gamepad_that_goes_lets_go_and_is_missed)
{
    Devices devices;
    CHECK(!devices.input.IsControllerAvailable());
    CHECK(devices.frame({ attached(), pad_button(2, true) }) == "pad3");
    CHECK(devices.input.IsControllerAvailable());
    CHECK(devices.frame({ Event{ .device = PAD, .kind = Kind::PadDetached } }) == "pad_up3 lost0");
    CHECK(!devices.input.IsControllerAvailable());
}

TEST(input, a_stick_is_told_by_its_time_and_before_the_press)
{
    constexpr u64 MS = 1'000'000;
    Devices devices;
    CHECK(devices.frame({ attached(), stick(RIGHT, 1.f, 1000 * MS) }, 1100 * MS) == "pushed2");
    CHECK_NEAR(devices.player.held, 0.1f, 0.0001f);
    CHECK_NEAR(devices.player.turned, 0.1f, 0.0001f);

    // To the right for a half of the frame and to the left for the other.
    devices.frame({ stick(RIGHT, -1.f, 1150 * MS) }, 1200 * MS);
    CHECK_NEAR(devices.player.held, 0.2f, 0.0001f);
    CHECK_NEAR(devices.player.turned, 0.1f, 0.0001f);

    struct Aiming final : IInputReceiver
    {
        float turned{}, at_press{};
        void IR_OnControllerStick(int, const ControllerAxisState& state, float seconds) override { turned += state.x * seconds; }
        void IR_OnControllerPress(int key, const ControllerAxisState&) override
        {
            if (key < XR_CONTROLLER_AXIS_INVALID)
                at_press = turned;
        }
    } aiming;
    aiming.IR_Capture();
    devices.frame({}, 1300 * MS); // the stick goes on for the new one
    aiming.turned = 0.f;
    devices.frame({ pad_button(0, true, 1325 * MS) }, 1400 * MS);
    CHECK_NEAR(aiming.at_press, -0.025f, 0.0001f);
    CHECK_NEAR(aiming.turned, -0.1f, 0.0001f);
    aiming.IR_Release();
}

TEST(input, a_gamepad_that_takes_over_tells_of_its_stick_from_then_on)
{
    constexpr u64 MS = 1'000'000;
    Devices devices;
    CHECK(devices.frame({ attached(), stick(RIGHT, 0.f, 1000 * MS) }, 1000 * MS).empty());
    CHECK(devices.frame({ stick(RIGHT, 1.f, 61'000 * MS) }, 61'100 * MS) == "pushed2");
    CHECK_NEAR(devices.player.held, 0.1f, 0.0001f);
    CHECK_NEAR(devices.player.turned, 0.1f, 0.0001f);
}

TEST(input, the_last_look_takes_the_newest_of_a_stick)
{
    Queue queue;
    Devices devices;
    devices.input.Listen(false);
    devices.frame({ attached(), stick(RIGHT, 1.f, SDL_GetTicksNS()) });
    const float before = devices.player.held;
    SDL_Delay(3);
    devices.input.LastLook();
    CHECK(devices.player.held > before + 0.002f);
    CHECK_NEAR(devices.player.turned, devices.player.held, 0.0001f);
}

TEST(input, a_stick_turns_the_view_alike_at_any_rate_of_frames)
{
    const auto turned = [](int frames)
    {
        CGamepadLook look;
        float right = 0.f;
        for (int i = 0; i < frames; ++i)
            right += look.Turn({ 0.5f, 0.f, 0.5f }, false, 1.f, 1.f / float(frames)).x;
        return right;
    };
    CHECK(turned(30) > 0.f);
    CHECK_NEAR(turned(30), turned(500), 0.001f);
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

namespace
{
// Every action bound at random, some of them to nothing and many to the keys of others.
std::vector<key_binding> random_bindings(tests::Random& random)
{
    static std::vector<keyboard_key> keys = []
    {
        std::vector<keyboard_key> made;
        for (int key = 1; key < XR_CONTROLLER_AXIS_MAX; ++key)
            made.push_back({ "key", key, "key" });
        return made;
    }();

    std::vector<key_binding> bindings;
    for (int id = 0; id < kLASTACTION; ++id)
    {
        key_binding binding{};
        binding.m_action = &actions[id];
        for (keyboard_key*& key : binding.m_keyboard)
        {
            if (const u32 which = random.below(u32(keys.size()) * 2); which < keys.size())
                key = &keys[which];
        }
        bindings.push_back(binding);
    }
    return bindings;
}

EGameActions first_bound(const std::vector<key_binding>& bindings, int key, EKeyContext context)
{
    for (const key_binding& binding : bindings)
    {
        if (binding.m_action->retired || binding.m_action->key_context != context)
            continue;
        for (const keyboard_key* bound : binding.m_keyboard)
        {
            if (bound && bound->dik == key)
                return binding.m_action->id;
        }
    }
    return kNOTBINDED;
}
} // namespace

TEST(input, the_action_of_a_key_is_the_first_bound_to_it_in_the_context)
{
    tests::Random random;
    ActionMap map;
    for (int round = 0; round < 20; ++round)
    {
        const std::vector<key_binding> bindings = random_bindings(random);
        map.Build({ bindings.data(), bindings.size() });
        for (int context = 0; context < int(EKeyContext::Count); ++context)
        {
            for (int key = 0; key < XR_CONTROLLER_AXIS_MAX; ++key)
                CHECK(map.Of(key, EKeyContext(context)) == first_bound(bindings, key, EKeyContext(context)));
        }
    }
}

TEST(input, what_is_no_key_has_no_action)
{
    const ActionMap map;
    CHECK(map.Of(-1, EKeyContext::Undefined) == kNOTBINDED);
    CHECK(map.Of(XR_CONTROLLER_AXIS_MAX, EKeyContext::Undefined) == kNOTBINDED);
    CHECK(map.Of(0, EKeyContext::Count) == kNOTBINDED);
}

TEST(input, the_table_of_actions_is_in_the_order_of_their_ids)
{
    for (int id = 0; id < kLASTACTION; ++id)
        CHECK(actions[id].id == id);
}
