// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Input.h"

#include "Platform/KeyListener.h"

#include "xrCore/Tuning.h"

#include <SDL3/SDL.h>

#include <algorithm>

namespace xray::devices
{
namespace
{
// configs\engine\gamepad_reading.ltx
struct TriggerButton
{
    float pulled, let_go;

    void Read(const Tuning::Section& in)
    {
        in(pulled, "pulled", 0.f, 1.f);
        in(let_go, "let_go", 0.f, pulled);
    }
};
const Tuning::Table<TriggerButton> g_trigger_button{"engine_gamepad_trigger_button"};
} // namespace

void Input::start(const u32 window, const bool gamepads)
{
    m_window = window;
    m_started = true;
    // What has been said since the window was made is heard as well.
    SDL_SetEventFilter(&Input::filter, this);
    if (SDL_WasInit(SDL_INIT_VIDEO))
        m_key_listener = listen_to_keys(m_key_times);
    if (gamepads)
    {
        m_gamepads.start();
        m_output.start();
    }
}

void Input::stop()
{
    if (!std::exchange(m_started, false))
        return;
    m_output.stop();
    m_gamepads.stop();
    m_key_listener = {};
    SDL_SetEventFilter(nullptr, nullptr);
}

bool Input::filter(void* self, SDL_Event* event) { return static_cast<Input*>(self)->stays(*event); }

// True leaves the event in the library's own queue.
bool Input::stays(const SDL_Event& event)
{
    Event heard{ .time = event.common.timestamp };
    switch (event.type)
    {
    // A window of the program that takes the focus from another one says so after it.
    case SDL_EVENT_WINDOW_FOCUS_GAINED: m_gamepads.set_focused(true); return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_gamepads.set_focused(false);
        if (event.window.windowID == m_window)
        {
            heard.kind = Event::Kind::FocusLost;
            tell(heard);
        }
        return true;

    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (event.key.repeat)
            return false;
        heard.time = m_key_times.of(event.key.raw, event.key.down, heard.time);
        heard.kind = Event::Kind::Key;
        heard.code = u32(event.key.scancode);
        heard.down = event.key.down;
        break;

    case SDL_EVENT_TEXT_INPUT:
        tell_text(heard.time, event.text.text);
        return false;

    case SDL_EVENT_KEYMAP_CHANGED: heard.kind = Event::Kind::Layout; break;

    case SDL_EVENT_MOUSE_MOTION:
        heard.kind = Event::Kind::MouseMove;
        heard.x = event.motion.xrel;
        heard.y = event.motion.yrel;
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        heard.kind = Event::Kind::MouseButton;
        heard.code = event.button.button;
        heard.down = event.button.down;
        break;

    case SDL_EVENT_MOUSE_WHEEL:
        heard.kind = Event::Kind::MouseWheel;
        heard.x = event.wheel.x;
        heard.y = event.wheel.y;
        break;

    // The library makes the events of a gamepad out of these: they pass, and what stays of them is cleared up.
    case SDL_EVENT_JOYSTICK_ADDED:
    case SDL_EVENT_JOYSTICK_REMOVED: m_gamepads.look_again(); [[fallthrough]];
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
    case SDL_EVENT_JOYSTICK_BALL_MOTION:
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
    case SDL_EVENT_JOYSTICK_BATTERY_UPDATED:
    case SDL_EVENT_JOYSTICK_UPDATE_COMPLETE: m_gamepads.clear_up(); return true;

    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
        std::erase_if(m_pads, [&event](const Pad& pad) { return pad.id == event.gdevice.which; });
        m_gamepads.look_again();
        return false;

    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        heard.device = event.gaxis.which;
        tell_axis(heard, event.gaxis.axis, std::max(float(event.gaxis.value) / SDL_JOYSTICK_AXIS_MAX, -1.f));
        return false;

    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        heard.device = event.gbutton.which;
        heard.kind = Event::Kind::PadButton;
        heard.code = event.gbutton.button;
        heard.down = event.gbutton.down;
        break;

    // Of the fingers on the touchpad the first one is followed.
    case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
    {
        heard.device = event.gtouchpad.which;
        const bool came = event.type == SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN;
        const Fvector2 finger{ event.gtouchpad.x, event.gtouchpad.y };
        if (Pad& pad = pad_of(event.gtouchpad.which); !event.gtouchpad.finger)
        {
            if (pad.touched && !came)
            {
                heard.kind = Event::Kind::PadTouch;
                heard.x = finger.x - pad.finger.x;
                heard.y = finger.y - pad.finger.y;
                tell(heard);
            }
            pad.touched = true;
            pad.finger = finger;
        }
        if (!came)
            return false;
        heard.kind = Event::Kind::PadFinger;
        break;
    }

    case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
        if (!event.gtouchpad.finger)
            pad_of(event.gtouchpad.which).touched = false;
        return false;

    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
    {
        if (event.gsensor.sensor != SDL_SENSOR_GYRO)
            return false;
        const u64 felt = event.gsensor.sensor_timestamp ? event.gsensor.sensor_timestamp : event.gsensor.timestamp;
        const Fvector2 turn = pad_of(event.gsensor.which).gyro.turn(felt, event.gsensor.data[0], event.gsensor.data[1]);
        if (turn.x == 0.f && turn.y == 0.f)
            return false;
        heard.device = event.gsensor.which;
        heard.kind = Event::Kind::PadTurn;
        heard.x = turn.x;
        heard.y = turn.y;
        break;
    }

    // The window, the display and the program itself. Nobody reads the rest: the input method's drafts, touch screens, the
    // clipboard, the sensors of the computer.
    default: return event.type < SDL_EVENT_KEY_DOWN || event.type >= SDL_EVENT_USER;
    }

    tell(heard);
    return false;
}

// What one thread says stays in the order it was said in, however the clocks of its devices differ.
void Input::tell(Event event)
{
    u64& last = m_last[SDL_IsMainThread() ? 0 : event.device ? 1 : 2];
    event.time = last = std::max(last, event.time);
    m_queue.put(event);
}

void Input::tell_text(const u64 time, pcstr text)
{
    while (const u32 character = SDL_StepUTF8(&text, nullptr))
        tell({ .time = time, .kind = Event::Kind::Text, .down = *text != '\0', .code = character });
}

// A trigger is a button too, let go nearer to its rest than it is pulled.
void Input::tell_axis(Event event, const u32 axis, const float value)
{
    Pad& pad = pad_of(event.device);
    event.code = axis == SDL_GAMEPAD_AXIS_RIGHTX || axis == SDL_GAMEPAD_AXIS_RIGHTY || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    switch (axis)
    {
    case SDL_GAMEPAD_AXIS_LEFTX:
    case SDL_GAMEPAD_AXIS_RIGHTX:
    case SDL_GAMEPAD_AXIS_LEFTY:
    case SDL_GAMEPAD_AXIS_RIGHTY:
    {
        Fvector2& stick = pad.sticks[event.code];
        (axis == SDL_GAMEPAD_AXIS_LEFTX || axis == SDL_GAMEPAD_AXIS_RIGHTX ? stick.x : stick.y) = value;
        // Without the focus only a way back to rest is heard, and each axis of it apart: that is nobody's push.
        if (!m_gamepads.heard())
            return;
        event.kind = Event::Kind::PadStick;
        event.x = stick.x;
        event.y = stick.y;
        break;
    }

    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
    {
        bool& pulled = pad.pulled[event.code];
        const bool before = std::exchange(pulled, value > (pulled ? g_trigger_button->let_go : g_trigger_button->pulled));
        if (!before && !pulled)
            return;
        if (before == pulled && !m_gamepads.heard())
            return;
        event.kind = before == pulled ? Event::Kind::PadDepth : Event::Kind::PadTrigger;
        event.down = pulled;
        event.x = value;
        break;
    }

    default: return;
    }
    tell(event);
}

Input::Pad& Input::pad_of(const u32 id)
{
    const auto found = std::ranges::find(m_pads, id, &Pad::id);
    return found != m_pads.end() ? *found : m_pads.emplace_back(Pad{ .id = id });
}
} // namespace xray::devices
