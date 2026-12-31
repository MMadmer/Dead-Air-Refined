// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The module of devices (docs/dead-air/DEVICES.md) without a device: the queue between its threads and the game, what is
// wanted of a gamepad, what the stick and the gyroscope come to over their time, when a key went down, which output of sound
// is played on, and what is made of the library's events.

#include "xrCore/xrCore.h"

#include "xrDevices/Ages.h"
#include "xrDevices/EventQueue.h"
#include "xrDevices/Input.h"
#include "xrDevices/KeyTimes.h"
#include "xrDevices/Motion.h"
#include "xrDevices/PadWishes.h"
#include "xrDevices/SoundOutputs.h"

#include "check.h"

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

using namespace xray::devices;

namespace
{
using Kind = Event::Kind;

constexpr u64 MS = 1'000'000;

Event act(const u64 time, const u32 code) { return { .time = time, .kind = Kind::Key, .down = true, .code = code }; }
Event moved(const u64 time, const float x) { return { .time = time, .kind = Kind::MouseMove, .x = x }; }
} // namespace

TEST(devices, the_queue_gives_in_the_order_of_time)
{
    EventQueue queue;
    xr_vector<Event> events;
    queue.put(act(5, 1));
    queue.put(act(3, 2)); // of another thread, whose event was on its way for longer
    queue.take(events);
    queue.put(act(4, 3));
    queue.put(act(5, 4));
    queue.take(events); // the ones that lie there find their places among them
    std::string order;
    for (const Event& event : events)
        order += std::to_string(event.code);
    CHECK(order == "2314", "%s", order.c_str());
}

TEST(devices, a_full_queue_keeps_every_act)
{
    EventQueue queue;
    constexpr u32 COUNT = EventQueue::SIZE * 3;
    for (u32 i = 0; i < COUNT; ++i)
        queue.put(act(i, i));
    xr_vector<Event> events;
    queue.take(events);
    CHECK(events.size() == COUNT, "%zu", events.size());
    bool in_order = true;
    for (u32 i = 0; i < events.size(); ++i)
        in_order &= events[i].code == i;
    CHECK(in_order);

    queue.put(act(COUNT, 7));
    events.clear();
    queue.take(events);
    CHECK(events.size() == 1 && events[0].code == 7);
}

TEST(devices, a_full_queue_adds_motions_up)
{
    EventQueue queue;
    constexpr u32 COUNT = EventQueue::SIZE * 3;
    for (u32 i = 0; i < COUNT; ++i)
        queue.put(moved(i, 1.f));
    for (u32 i = 0; i <= 100; ++i) // where a stick is stands for the places it was in
        queue.put({ .time = COUNT + i, .device = 3, .kind = Kind::PadStick, .code = 1, .x = float(i) * 0.01f });
    queue.put(act(COUNT * 2, 1));

    xr_vector<Event> events;
    queue.take(events);
    CHECK(events.size() < EventQueue::SIZE);
    float sum = 0.f, stick = 0.f;
    for (const Event& event : events)
    {
        sum += event.kind == Kind::MouseMove ? event.x : 0.f;
        if (event.kind == Kind::PadStick)
        {
            CHECK(event.device == 3 && event.code == 1);
            stick = event.x;
        }
    }
    CHECK(sum == float(COUNT), "%f", sum);
    CHECK(stick == 1.f, "%f", stick);
    CHECK(events.back().kind == Kind::Key);
}

TEST(devices, several_threads_write_at_once)
{
    constexpr u32 WRITERS = 4, COUNT = 20000;
    EventQueue queue;
    std::atomic<u32> ended{};
    std::vector<std::thread> writers;
    for (u32 writer = 0; writer < WRITERS; ++writer)
        writers.emplace_back([&, writer]
        {
            for (u32 i = 0; i < COUNT; ++i)
            {
                queue.put({ .time = i, .device = writer, .kind = Kind::Key, .code = i });
                queue.put(moved(i, 1.f));
            }
            ++ended;
        });

    std::array<u32, WRITERS> next{};
    float sum = 0.f;
    bool in_order = true;
    for (bool last = false; !last;)
    {
        last = ended == WRITERS;
        xr_vector<Event> events;
        queue.take(events);
        for (const Event& event : events)
        {
            if (event.kind == Kind::MouseMove)
                sum += event.x;
            else
                in_order &= event.code == next[event.device]++;
        }
    }
    for (std::thread& writer : writers)
        writer.join();
    CHECK(in_order);
    for (const u32 count : next)
        CHECK(count == COUNT, "%u", count);
    CHECK(sum == float(WRITERS * COUNT), "%f", sum);
}

TEST(devices, of_what_is_wanted_the_latest_is_told)
{
    PadWishes wishes;
    CHECK(!wishes.take(0)); // of no gamepad
    CHECK(!wishes.shine(0xff0000ff));

    wishes.use(7);
    CHECK(wishes.shine(1));
    CHECK(wishes.shine(2));
    CHECK(!wishes.shine(2));
    const GamepadTriggerEffect weapon{ .kind = GamepadTriggerEffect::Weapon, .start = 2, .end = 5, .strength = 8 };
    CHECK(wishes.resist({ GamepadTriggerEffect{}, weapon }));
    CHECK(!wishes.resist({ GamepadTriggerEffect{}, weapon }));

    const PadWishes::Orders orders = wishes.take(0);
    CHECK(orders.pad == 7 && orders.light == 2u && orders.player == 0u && !orders.body);
    CHECK(orders.effects && (*orders.effects)[1] == weapon);
    CHECK(!wishes.take(1)); // told already
}

TEST(devices, vibrations_overlap_and_end)
{
    PadWishes wishes;
    wishes.use(1);
    CHECK(wishes.take(0)); // the number of the player
    wishes.shake(0.8f, 0.1f, 0, 0.125f);
    wishes.shake(0.3f, 0.5f, 0, 0.25f);

    PadWishes::Orders orders = wishes.take(0);
    CHECK(orders.body && orders.body->first == 0.8f && orders.body->second == 0.5f);
    CHECK(orders.again == 125 * MS);
    CHECK(!wishes.take(50 * MS));
    orders = wishes.take(125 * MS);
    CHECK(orders.body && orders.body->first == 0.3f && orders.body->second == 0.5f);
    orders = wishes.take(250 * MS);
    CHECK(orders.body == PadWishes::Shake{});
    CHECK(wishes.take(251 * MS).again == ~0ull); // nothing more by itself

    // One that lasts is asked for again before the library ends it.
    wishes.shake(1.f, 1.f, 1000 * MS, 5.f);
    orders = wishes.take(1000 * MS);
    CHECK(orders.body && orders.again < 1000 * MS + orders.body->milliseconds * MS);
    CHECK(wishes.take(orders.again).body.has_value());
}

TEST(devices, a_gamepad_that_is_left_is_left_at_rest)
{
    PadWishes wishes;
    wishes.use(1);
    wishes.shake(1.f, 0.f, 0, 10.f);
    CHECK(wishes.resist({ GamepadTriggerEffect{ .kind = GamepadTriggerEffect::Resistance, .strength = 3 }, GamepadTriggerEffect{} }));
    CHECK(wishes.take(0));

    wishes.use(2);
    PadWishes::Orders orders = wishes.take(1);
    CHECK(orders.pad == 1 && orders.body == PadWishes::Shake{} && orders.effects == PadWishes::Effects{} && !orders.player);
    orders = wishes.take(1);
    CHECK(orders.pad == 2 && orders.player && !orders.body && !orders.effects);

    // The end, with nothing but a wish that was never told.
    wishes.shake(1.f, 1.f, 1, 1.f);
    wishes.use(0);
    CHECK(!wishes.take(1));
}

TEST(devices, a_stick_comes_to_the_same_however_often_it_is_asked)
{
    constexpr u64 LET_GO = 1100 * MS;
    const auto way = [](const u64 step)
    {
        StickPath stick;
        stick.move({ 1.f, 0.f }, 1000 * MS);
        float x = 0.f, seconds = 0.f;
        for (u64 time = 1000 * MS + step; time <= 1400 * MS; time += step)
        {
            if (time - step < LET_GO && LET_GO <= time)
                stick.move({ 0.f, 0.5f }, LET_GO);
            const StickPath::Held held = stick.take(time);
            x += held.at.x * held.seconds;
            seconds += held.seconds;
        }
        CHECK_NEAR(seconds, 0.4f, 0.0001f);
        return x;
    };
    CHECK_NEAR(way(200 * MS), 0.1f, 0.0001f);
    CHECK_NEAR(way(5 * MS), 0.1f, 0.0001f);

    StickPath stick;
    stick.move({ 1.f, 0.f }, 10 * MS);
    stick.forget(500 * MS);
    CHECK_NEAR(stick.take(510 * MS).seconds, 0.01f, 0.0001f);
    CHECK(stick.at().x == 1.f);
}

TEST(devices, a_gyroscope_is_a_turn_over_its_own_time)
{
    GyroPath gyro;
    CHECK(gyro.turn(100 * MS, 1.f, 1.f).magnitude() == 0.f); // since when nobody knows
    const Fvector2 turn = gyro.turn(110 * MS, -2.f, -1.f);
    CHECK_NEAR(turn.x, 0.01f, 0.00001f); // to the right
    CHECK_NEAR(turn.y, 0.02f, 0.00001f); // and down
    CHECK(gyro.turn(120 * MS, 0.005f, 0.005f).magnitude() == 0.f); // a hand that holds still
    CHECK(gyro.turn(500 * MS, 1.f, 1.f).magnitude() == 0.f); // a gap
}

TEST(devices, a_key_has_the_time_it_was_noted_at)
{
    KeyTimes times;
    times.note(30, true, 1000 * MS);
    times.note(48, true, 1003 * MS); // that another program has kept for itself
    times.note(30, false, 1005 * MS);
    CHECK(times.of(30, true, 1015 * MS) == 1000 * MS);
    CHECK(times.of(30, false, 1015 * MS) == 1005 * MS);
    CHECK(times.of(30, false, 1016 * MS) == 1016 * MS); // of a program, not of the keyboard
    times.note(31, true, 2000 * MS);
    CHECK(times.of(31, true, 2500 * MS) == 2500 * MS); // another press
}

TEST(devices, the_age_of_events_is_that_of_the_last_seconds)
{
    Ages ages;
    ages.heard(100 * MS, 101 * MS);
    ages.heard(100 * MS, 103 * MS);
    Ages::Told told = ages.tell(200 * MS);
    CHECK(told.events == 2);
    CHECK_NEAR(told.average, 2.f, 0.001f);
    CHECK_NEAR(told.most, 3.f, 0.001f);
    CHECK(ages.tell(60'000 * MS).events == 0);
}

TEST(devices, a_chosen_output_is_played_on_while_it_is_there)
{
    const OutputList both{ .names = { "speakers", "headset" }, .system = "speakers" };
    const OutputList without{ .names = { "speakers" }, .system = "speakers" };
    OutputChoice choice;
    OutputChoice::Move move = choice.choose("headset", both);
    CHECK(move.chosen && move.system);
    choice.opened(true);
    CHECK(!choice.follow(both, false));
    CHECK(choice.plays(both) == "headset");

    // The list may tell of it before the device itself does.
    CHECK(!choice.follow(without, false));
    move = choice.follow(without, true);
    CHECK(!move.chosen && move.system);
    choice.opened(false);
    CHECK(choice.plays(without) == "speakers");
    CHECK(!choice.follow(without, false));

    move = choice.follow(both, false);
    CHECK(move.chosen && !move.system);
    choice.opened(true);

    // What the system chooses is not his business.
    OutputList turned = both;
    turned.system = "headset";
    ++turned.turn;
    CHECK(!choice.follow(turned, false));
}

TEST(devices, the_system_s_output_is_followed)
{
    OutputList list{ .names = { "speakers", "headset" }, .system = "speakers" };
    OutputChoice choice;
    // Whoever takes the one the system plays on goes with the system.
    CHECK(!choice.choose("speakers", list).chosen);
    CHECK(choice.chosen().empty());
    choice.opened(false);

    list.system = "headset";
    ++list.turn;
    OutputChoice::Move move = choice.follow(list, false);
    CHECK(move.system && !move.chosen);
    choice.opened(false);
    CHECK(!choice.follow(list, false));

    // One that is not there at the start is waited for, and one that no output can stand in for is tried for again.
    move = choice.choose("television", list);
    CHECK(!move.chosen && move.system);
    choice.opened(false);
    CHECK(choice.follow(list, true).system);
    CHECK(choice.follow(list, false).system);
    choice.opened(false);
    CHECK(!choice.follow(list, false));
    list.names.push_back("television");
    CHECK(choice.follow(list, false).chosen);
}

namespace
{
// The events of the library on their way through the module.
struct Library
{
    Input input;

    Library()
    {
        CHECK(SDL_InitSubSystem(SDL_INIT_EVENTS));
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
        input.start(1, false);
    }
    ~Library()
    {
        input.stop();
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
        SDL_QuitSubSystem(SDL_INIT_EVENTS);
    }

    static SDL_Event blank(const SDL_EventType type)
    {
        SDL_Event event{};
        event.type = type;
        return event;
    }

    void axis(const SDL_GamepadAxis which, const float value)
    {
        SDL_Event it = blank(SDL_EVENT_GAMEPAD_AXIS_MOTION);
        it.gaxis.which = 5;
        it.gaxis.axis = u8(which);
        it.gaxis.value = Sint16(value * SDL_JOYSTICK_AXIS_MAX);
        SDL_PushEvent(&it);
    }

    // The kinds of what has come, each by a word.
    std::string heard()
    {
        xr_vector<Event> events;
        input.take(events);
        std::string told;
        for (const Event& event : events)
        {
            told += told.empty() ? "" : " ";
            switch (event.kind)
            {
            case Kind::Key: told += (event.down ? "down" : "up") + std::to_string(event.code); break;
            case Kind::Text: told += "text" + std::to_string(event.code) + (event.down ? "+" : ""); break;
            case Kind::PadTrigger: told += event.down ? "pulled" : "let_go"; break;
            case Kind::PadDepth: told += "depth"; break;
            case Kind::PadStick: told += "stick"; break;
            case Kind::PadTouch: told += "touch"; break;
            case Kind::PadFinger: told += "finger"; break;
            case Kind::FocusLost: told += "focus_lost"; break;
            default: told += "other"; break;
            }
        }
        return told;
    }
};
} // namespace

TEST(devices, the_library_s_events_are_told_in_the_game_s_words)
{
    Library library;
    SDL_Event key = library.blank(SDL_EVENT_KEY_DOWN);
    key.key.scancode = SDL_SCANCODE_W;
    key.key.down = true;
    SDL_PushEvent(&key);
    key.key.repeat = true;
    SDL_PushEvent(&key); // a key that is held says nothing new
    SDL_Event text = library.blank(SDL_EVENT_TEXT_INPUT);
    text.text.text = "w\xD1\x86"; // a Latin letter and a Cyrillic one
    SDL_PushEvent(&text);
    CHECK(library.heard() == "down26 text119+ text1094");
}

TEST(devices, a_trigger_is_pulled_past_a_quarter_and_let_go_nearer_to_its_rest)
{
    Library library;
    for (const float depth : { 0.1f, 0.24f, 0.3f, 0.2f, 0.9f, 0.14f, 0.2f })
        library.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, depth);
    CHECK(library.heard() == "pulled depth depth let_go");
    library.axis(SDL_GAMEPAD_AXIS_LEFTX, 0.5f);
    CHECK(library.heard() == "stick");
}

TEST(devices, without_the_focus_nothing_is_pushed)
{
    Library library;
    library.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1.f);
    SDL_Event focus = library.blank(SDL_EVENT_WINDOW_FOCUS_LOST);
    focus.window.windowID = 1;
    SDL_PushEvent(&focus);
    library.axis(SDL_GAMEPAD_AXIS_LEFTX, 0.5f);
    library.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0.5f);
    library.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0.f);
    CHECK(library.heard() == "pulled focus_lost let_go");

    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    SDL_PushEvent(&focus);
    library.axis(SDL_GAMEPAD_AXIS_LEFTX, 0.4f);
    CHECK(library.heard() == "stick");
}

TEST(devices, a_finger_slides_from_where_it_came_down)
{
    Library library;
    SDL_Event finger = library.blank(SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN);
    finger.gtouchpad.which = 5;
    finger.gtouchpad.x = 0.5f;
    SDL_PushEvent(&finger);
    finger.type = SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION;
    finger.gtouchpad.x = 0.75f;
    SDL_PushEvent(&finger);
    xr_vector<Event> events;
    library.input.take(events);
    CHECK(events.size() == 2 && events[0].kind == Kind::PadFinger && events[1].kind == Kind::PadTouch);
    CHECK(!events.empty() && events.back().x == 0.25f);
}

TEST(devices, the_window_s_own_events_stay_with_the_library)
{
    Library library;
    SDL_Event quit = library.blank(SDL_EVENT_QUIT);
    CHECK(SDL_PushEvent(&quit));
    SDL_Event resized = library.blank(SDL_EVENT_WINDOW_RESIZED);
    CHECK(SDL_PushEvent(&resized));
    CHECK(library.heard().empty());
    CHECK(SDL_HasEvent(SDL_EVENT_QUIT) && SDL_HasEvent(SDL_EVENT_WINDOW_RESIZED));
}
