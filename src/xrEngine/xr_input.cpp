#include "stdafx.h"
#pragma hdrstop

#include "xr_input.h"
#include "IInputReceiver.h"
#include "GameFont.h"
#include "XR_IOConsole.h"
#include "xrCore/Text/StringConversion.hpp"

#include <locale>

CInput* pInput = nullptr;

class DummyReceiver : public IInputReceiver
{
public:
    void IR_OnKeyboardPress(int dik) override
    {
        switch (GetBindedAction(dik))
        {
        case kQUIT:
            if (Console)
                Console->Execute("main_menu");
            return;

        case kCONSOLE:
            if (Console && g_dar_debug_menu)
                Console->Show();
            return;

        case kEDITOR:
            if (Device.b_is_Ready && g_dar_debug_menu)
                Device.editor().SwitchToNextState();
            return;
        }
    }
} dummyController;

float psMouseSens = 1.f;
float psUICursorSens = 1.f;
float psMouseSensScale = 1.f;
Flags32 psMouseInvert = {};

float psControllerStickInnerDeadZone = 0.12f;
float psControllerStickOuterDeadZone = 0.96f;

float psControllerCursorAutohideTime = 1.5f;

static bool AltF4Pressed = false;

// Max events per frame
constexpr size_t MAX_KEYBOARD_EVENTS = 64;
constexpr size_t MAX_MOUSE_EVENTS = 256;
constexpr size_t MAX_CONTROLLER_EVENTS = 256;

CInput::CInput(const bool exclusive)
{
    exclusiveInput = exclusive;

    Log("Starting INPUT device...");

    mouseState.reset();
    keyboardState.reset();

    //===================== Dummy pack
    iCapture(&dummyController);

    SDL_SetHint(SDL_HINT_WINDOWS_CLOSE_ON_ALT_F4, "0"); // We need to handle it manually

    Device.seqAppActivate.Add(this);
    Device.seqAppDeactivate.Add(this, REG_PRIORITY_HIGH);
    Device.seqFrame.Add(this, REG_PRIORITY_HIGH);

    for (int i = 0; i < SDL_SYSTEM_CURSOR_COUNT; ++i)
        mouseCursors[i] = SDL_CreateSystemCursor(static_cast<SDL_SystemCursor>(i));

    int count = 0;
    if (SDL_JoystickID* gamepads = SDL_GetGamepads(&count))
    {
        for (int i = 0; i < count; ++i)
            OpenController(gamepads[i]);
        SDL_free(gamepads);
    }
}

CInput::~CInput()
{
    GrabInput(false);

    if (const auto pad = ActiveGamepad())
        ReleaseGamepad(pad);
    for (auto& controller : controllers)
        SDL_CloseGamepad(controller);

    for (auto& cursor : mouseCursors)
    {
        SDL_DestroyCursor(cursor);
        cursor = nullptr;
    }
    lastCursor = nullptr;

    Device.seqFrame.Remove(this);
    Device.seqAppDeactivate.Remove(this);
    Device.seqAppActivate.Remove(this);
}

void CInput::OpenController(SDL_JoystickID id)
{
    // A gamepad that was there at the start is announced by an event as well.
    if (!SDL_IsGamepad(id) || SDL_GetGamepadFromID(id))
        return;

    if (const auto controller = SDL_OpenGamepad(id))
    {
        controllers.emplace_back(controller);
        Msg("* Gamepad: %s", SDL_GetGamepadName(controller));
    }
}

//-----------------------------------------------------------------------

void CInput::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    font.OutNext("*** INPUT:    %2.2fms", GetStats().FrameTime.result);
}

void CInput::SetCurrentInputType(InputType type)
{
    if (currentInputType == type)
        return;

    currentInputType = type;
    if (type == KeyboardMouse)
    {
        if (const auto pad = ActiveGamepad())
            ReleaseGamepad(pad);
    }
}

void CInput::MouseUpdate()
{
    // Mouse2 is a middle button in SDL,
    // but in X-Ray this is a right button
    constexpr int RemapIdx[] = { 0, 2, 1, 3, 4, 5, 6, 7 };
    constexpr int IdxToKey[] = { MOUSE_1, MOUSE_2, MOUSE_3, MOUSE_4, MOUSE_5, MOUSE_6, MOUSE_7, MOUSE_8 };
    static_assert(std::size(RemapIdx) == COUNT_MOUSE_BUTTONS);
    static_assert(std::size(IdxToKey) == COUNT_MOUSE_BUTTONS);

    bool mouseMoved = false;
    float offs[2]{};
    float scroll[2]{};
    const auto mousePrev = mouseState;
    mouseAxisState[2] = 0;
    mouseAxisState[3] = 0;

    SDL_Event events[MAX_MOUSE_EVENTS];
    SDL_PumpEvents();
    const auto count = SDL_PeepEvents(events, MAX_MOUSE_EVENTS,
        SDL_GETEVENT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_WHEEL);

    for (int i = 0; i < count; ++i)
    {
        const SDL_Event& event = events[i];

        switch (event.type)
        {
        case SDL_EVENT_MOUSE_MOTION:
            mouseMoved = true;
            offs[0] += event.motion.xrel;
            offs[1] += event.motion.yrel;
            mouseAxisState[0] = static_cast<int>(event.motion.x);
            mouseAxisState[1] = static_cast<int>(event.motion.y);
            break;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        {
            // SDL can report vendor-specific buttons beyond the supported range.
            if (!event.button.button || event.button.button > COUNT_MOUSE_BUTTONS)
                break;

            const auto idx = RemapIdx[event.button.button - 1];
            mouseState[idx] = true;
            SetCurrentInputType(KeyboardMouse);
            cbStack.back()->IR_OnMousePress(IdxToKey[idx]);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP:
        {
            if (!event.button.button || event.button.button > COUNT_MOUSE_BUTTONS)
                break;

            const auto idx = RemapIdx[event.button.button - 1];
            mouseState[idx] = false;
            cbStack.back()->IR_OnMouseRelease(IdxToKey[idx]);
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            mouseMoved = true;
            scroll[0] += event.wheel.x;
            scroll[1] += event.wheel.y;
            mouseAxisState[2] += event.wheel.integer_x;
            mouseAxisState[3] += event.wheel.integer_y;
            break;
        }
    }

    for (int i = 0; i < MOUSE_COUNT; ++i)
    {
        if (mouseState[i] && mousePrev[i])
            cbStack.back()->IR_OnMouseHold(IdxToKey[i]);
    }

    if (mouseMoved)
    {
        const int dx = static_cast<int>(offs[0]), dy = static_cast<int>(offs[1]);

        // The mouse takes over from a gamepad when it is moved, not when the desk shakes or the game warps the pointer.
        constexpr int Shake = 3;
        constexpr u32 WarpEcho = 100;
        const bool scrolled = !fis_zero(scroll[0]) || !fis_zero(scroll[1]);
        if (scrolled || (_max(_abs(dx), _abs(dy)) > Shake && Device.dwTimeContinual > mouseWarped + WarpEcho))
            SetCurrentInputType(KeyboardMouse);

        if (dx || dy)
            cbStack.back()->IR_OnMouseMove(dx, dy);

        if (!fis_zero(scroll[0]) || !fis_zero(scroll[1]))
            cbStack.back()->IR_OnMouseWheel(scroll[0], scroll[1]);
    }
}

void CInput::KeyUpdate()
{
    SDL_Event events[MAX_KEYBOARD_EVENTS];
    const auto count = SDL_PeepEvents(events, MAX_KEYBOARD_EVENTS,
        SDL_GETEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEYMAP_CHANGED);

    // Let iGetAsyncKeyState work correctly during this frame immediately
    for (int i = 0; i < count; ++i)
    {
        const SDL_Event& event = events[i];

        switch (event.type)
        {
        case SDL_EVENT_KEY_DOWN:
            if (event.key.repeat)
                continue;
            keyboardState[event.key.scancode] = true;
            break;

        case SDL_EVENT_KEY_UP:
            keyboardState[event.key.scancode] = false;
            break;
        }
    }

    if (keyboardState[SDL_SCANCODE_F4] && (keyboardState[SDL_SCANCODE_LALT] || keyboardState[SDL_SCANCODE_RALT]))
    {
        AltF4Pressed = true;
        Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:quit");
        return;
    }

    if (count)
        SetCurrentInputType(KeyboardMouse);

    // If textInputCounter has changed,
    // we assume that text input target changed.
    // Theoretically, this is not always true, though.
    // But we always can change the solution.
    // If we find out something not work as expected.
    const auto cnt = textInputCounter;

    for (int i = 0; i < count; ++i)
    {
        const SDL_Event& event = events[i];

        switch (event.type)
        {
        case SDL_EVENT_KEY_DOWN:
            if (event.key.repeat)
                continue;
            cbStack.back()->IR_OnKeyboardPress(event.key.scancode);
            break;

        case SDL_EVENT_KEY_UP:
            cbStack.back()->IR_OnKeyboardRelease(event.key.scancode);
            break;

        case SDL_EVENT_TEXT_INPUT:
            if (cnt != textInputCounter)
                continue; // if input target changed, skip this frame
            cbStack.back()->IR_OnTextInput(event.text.text);
            break;

        case SDL_EVENT_KEYMAP_CHANGED:
            seqKeyMapChanged.Process();
            break;
        }
    }

    for (u32 i = 0; i < COUNT_KB_BUTTONS; ++i)
        if (keyboardState[i])
            cbStack.back()->IR_OnKeyboardHold(i);
}

namespace
{
constexpr int ControllerButtonToKey[] =
{
    XR_CONTROLLER_BUTTON_A,
    XR_CONTROLLER_BUTTON_B,
    XR_CONTROLLER_BUTTON_X,
    XR_CONTROLLER_BUTTON_Y,
    XR_CONTROLLER_BUTTON_BACK,
    XR_CONTROLLER_BUTTON_GUIDE,
    XR_CONTROLLER_BUTTON_START,
    XR_CONTROLLER_BUTTON_LEFTSTICK,
    XR_CONTROLLER_BUTTON_RIGHTSTICK,
    XR_CONTROLLER_BUTTON_LEFTSHOULDER,
    XR_CONTROLLER_BUTTON_RIGHTSHOULDER,
    XR_CONTROLLER_BUTTON_DPAD_UP,
    XR_CONTROLLER_BUTTON_DPAD_DOWN,
    XR_CONTROLLER_BUTTON_DPAD_LEFT,
    XR_CONTROLLER_BUTTON_DPAD_RIGHT,
    XR_CONTROLLER_BUTTON_MISC1,
    XR_CONTROLLER_BUTTON_PADDLE1,
    XR_CONTROLLER_BUTTON_PADDLE2,
    XR_CONTROLLER_BUTTON_PADDLE3,
    XR_CONTROLLER_BUTTON_PADDLE4,
    XR_CONTROLLER_BUTTON_TOUCHPAD,
};
static_assert(std::size(ControllerButtonToKey) == XR_CONTROLLER_BUTTON_COUNT);

ControllerAxisState ReadStick(SDL_Gamepad* pad, SDL_GamepadAxis x, SDL_GamepadAxis y)
{
    Fvector2 axis{ float(SDL_GetGamepadAxis(pad, x)), float(SDL_GetGamepadAxis(pad, y)) };
    axis.div(SDL_JOYSTICK_AXIS_MAX);

    const float inner = psControllerStickInnerDeadZone, outer = _max(psControllerStickOuterDeadZone, inner + 0.01f);
    const float magnitude = axis.magnitude();
    if (magnitude <= inner)
        return {};

    const float normalized = _min((magnitude - inner) / (outer - inner), 1.f);
    axis.mul(normalized / magnitude);
    return { axis, normalized };
}

// A trigger is a button too: pressed past a quarter of its way, let go nearer to its rest.
ControllerAxisState ReadTrigger(SDL_Gamepad* pad, SDL_GamepadAxis axis, bool active)
{
    constexpr float Press = 0.25f, Release = 0.15f;
    const float value = float(SDL_GetGamepadAxis(pad, axis)) / SDL_JOYSTICK_AXIS_MAX;
    return value > (active ? Release : Press) ? value : 0.f;
}
} // namespace

// A stick that drifts on the desk and a sensor say nothing about who plays with what.
bool CInput::ControllerEventMeant(const SDL_Event& event) const
{
    constexpr Sint16 Pushed = SDL_JOYSTICK_AXIS_MAX / 3;
    switch (event.type)
    {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN: return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: return event.gaxis.value > Pushed || event.gaxis.value < -Pushed;
    default: return false;
    }
}

// What is held stays with the receiver it was pressed for: the button that closed a window does not act in the game
// behind it, nor the trigger that chose a line fire a shot. The sticks go on.
void CInput::HandOverController()
{
    staleButtons |= controllerState.buttons;
    staleTriggers[0] |= !fis_zero(controllerState.axis.trigger_left.magnitude);
    staleTriggers[1] |= !fis_zero(controllerState.axis.trigger_right.magnitude);

    const auto id = controllerState.id;
    controllerState = {};
    controllerState.id = id;
}

// Whoever has the input hears that all of it is let go: the gamepad is gone, or another one took over.
void CInput::LetGoController()
{
    const auto prev = std::exchange(controllerState, {});
    const auto stale = std::exchange(staleButtons, {});
    staleTriggers[0] = staleTriggers[1] = false;

    for (int button = 0; button < XR_CONTROLLER_BUTTON_COUNT; ++button)
        if (prev.buttons[button] && !stale[button])
            cbStack.back()->IR_OnControllerRelease(ControllerButtonToKey[button], ControllerAxisState{ 0.f });
    for (int axis = 0; axis < XR_CONTROLLER_AXIS_COUNT; ++axis)
        if (!fis_zero(prev.axes[axis].magnitude))
            cbStack.back()->IR_OnControllerRelease(XR_CONTROLLER_AXIS_LEFT + axis, ControllerAxisState{ 0.f });
}

void CInput::ControllerUpdate()
{
    SDL_Event events[MAX_CONTROLLER_EVENTS];
    auto count = SDL_PeepEvents(events, MAX_CONTROLLER_EVENTS,
        SDL_GETEVENT, SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMAPPED);

    for (int i = 0; i < count; ++i)
    {
        const SDL_Event& event = events[i];
        if (event.type == SDL_EVENT_GAMEPAD_ADDED)
            OpenController(event.gdevice.which);
        else if (event.type == SDL_EVENT_GAMEPAD_REMOVED)
        {
            const auto controller = SDL_GetGamepadFromID(event.gdevice.which);
            const auto it = std::find(controllers.begin(), controllers.end(), controller);
            if (it == controllers.end())
                continue;

            controllers.erase(it);
            SDL_CloseGamepad(controller);
            if (controllerState.id == event.gdevice.which)
            {
                LetGoController();
                cbStack.back()->IR_OnControllerLost();
            }
        }
    }

    if (!IsControllerAvailable())
        return;

    constexpr ControllerAxisState pressedAxis{ 1.0f };
    constexpr ControllerAxisState releasedAxis{ 0.0f };

    const auto controllerPrev = controllerState;
    gyroTurn = {};
    Fvector2 touchMove{};

    SDL_PumpEvents();
    do
    {
        count = SDL_PeepEvents(events, MAX_CONTROLLER_EVENTS,
            SDL_GETEVENT, SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_SENSOR_UPDATE);

        for (int i = 0; i < count; ++i)
        {
            const SDL_Event& event = events[i];

            // `which` lies at one place in every event of a gamepad.
            if (ControllerEventMeant(event))
            {
                const bool returns = currentInputType != Controller, another = controllerState.id != event.gbutton.which;
                SetCurrentInputType(Controller);
                if (another)
                {
                    if (const auto pad = ActiveGamepad())
                        ReleaseGamepad(pad);
                    LetGoController();
                    controllerState.id = event.gbutton.which;
                    gyroOn = false;
                }
                if (returns || another)
                    seqKeyMapChanged.Process(); // its buttons have names of their own
            }
            if (controllerState.id != event.gbutton.which)
                continue;

            switch (event.type)
            {
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                if (event.gbutton.button >= std::size(ControllerButtonToKey)) // more buttons than the game has names for
                    break;
                staleButtons[event.gbutton.button] = false;
                controllerState.buttons[event.gbutton.button] = true;
                cbStack.back()->IR_OnControllerPress(ControllerButtonToKey[event.gbutton.button], pressedAxis);
                break;

            case SDL_EVENT_GAMEPAD_BUTTON_UP:
                if (event.gbutton.button >= std::size(ControllerButtonToKey))
                    break;
                controllerState.buttons[event.gbutton.button] = false;
                if (staleButtons[event.gbutton.button])
                    staleButtons[event.gbutton.button] = false;
                else
                    cbStack.back()->IR_OnControllerRelease(ControllerButtonToKey[event.gbutton.button], releasedAxis);
                break;

            case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
            case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
                if (event.gtouchpad.finger)
                    break;
                if (touched && event.type == SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION)
                    touchMove.add({ event.gtouchpad.x - touchPoint[0], event.gtouchpad.y - touchPoint[1] });
                touched = true;
                touchPoint[0] = event.gtouchpad.x;
                touchPoint[1] = event.gtouchpad.y;
                break;

            case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
                if (!event.gtouchpad.finger)
                    touched = false;
                break;

            case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
            {
                if (event.gsensor.sensor != SDL_SENSOR_GYRO)
                    break;

                // The sensor tells a speed, in radians a second: the turn is that speed over the time it was held.
                const u64 time = event.gsensor.sensor_timestamp ? event.gsensor.sensor_timestamp : event.gsensor.timestamp;
                const float dt = gyroTime && time > gyroTime ? float(double(time - gyroTime) * 1e-9) : 0.f;
                gyroTime = time;
                constexpr float LongestGap = 0.05f, Tremor = 0.01f;
                const Fvector2 speed{ -event.gsensor.data[1], -event.gsensor.data[0] };
                if (dt < LongestGap && speed.magnitude() > Tremor)
                    gyroTurn.mad(speed, dt);
                break;
            }
            } // switch (event.type)
        }
    } while (count == MAX_CONTROLLER_EVENTS);

    const auto pad = ActiveGamepad();
    if (!pad)
        return;

    // The mouse may take over while the gamepad is held, a gyroscope that plays the mouse above all: what is held goes
    // on until it is let go of.
    const bool leads = currentInputType == Controller;
    if (!leads)
        gyroTurn = touchMove = {};

    if (const bool wanted = psGamepadGyro != GyroOff; wanted != gyroOn)
    {
        SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, wanted);
        gyroOn = wanted;
        gyroTime = 0;
    }

    if (!fis_zero(gyroTurn.x) || !fis_zero(gyroTurn.y))
        cbStack.back()->IR_OnControllerAttitudeChange({ gyroTurn.x, gyroTurn.y, 0.f });
    if (!fis_zero(touchMove.x) || !fis_zero(touchMove.y))
        cbStack.back()->IR_OnControllerTouch(touchMove);

    for (int i = 0; i < XR_CONTROLLER_BUTTON_COUNT; ++i)
    {
        if (controllerState.buttons[i] && controllerPrev.buttons[i] && !staleButtons[i])
            cbStack.back()->IR_OnControllerHold(ControllerButtonToKey[i], pressedAxis);
    }

    // The previous state is asked for at each axis: the one before it may have handed the input over.
    const auto readTrigger = [&](bool& stale, SDL_GamepadAxis axis, const ControllerAxisState& prev) -> ControllerAxisState
    {
        const auto state = ReadTrigger(pad, axis, stale || !fis_zero(prev.magnitude));
        stale = stale && !fis_zero(state.magnitude);
        return stale ? ControllerAxisState{ 0.f } : state;
    };

    for (int i = 0; i < XR_CONTROLLER_AXIS_COUNT; ++i)
    {
        const int key = XR_CONTROLLER_AXIS_LEFT + i;
        const auto prev = controllerState.axes[i];
        ControllerAxisState state;
        switch (key)
        {
        case XR_CONTROLLER_AXIS_LEFT: state = ReadStick(pad, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY); break;
        case XR_CONTROLLER_AXIS_RIGHT: state = ReadStick(pad, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY); break;
        case XR_CONTROLLER_AXIS_TRIGGER_LEFT: state = readTrigger(staleTriggers[0], SDL_GAMEPAD_AXIS_LEFT_TRIGGER, prev); break;
        default: state = readTrigger(staleTriggers[1], SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, prev); break;
        }

        constexpr float Drift = 0.25f; // a stick that only drifts is not held
        if (!leads && (fis_zero(prev.magnitude) || (key <= XR_CONTROLLER_AXIS_RIGHT && state.magnitude < Drift)))
            state = {};

        controllerState.axes[i] = state;
        const bool active = !fis_zero(state.magnitude), wasActive = !fis_zero(prev.magnitude);
        if (active && wasActive)
            cbStack.back()->IR_OnControllerHold(key, state);
        else if (active)
            cbStack.back()->IR_OnControllerPress(key, state);
        else if (wasActive)
            cbStack.back()->IR_OnControllerRelease(key, state);
    }
}

bool KbdKeyToButtonName(const int dik, xr_string& result)
{
    static std::locale locale("");

    if (dik >= 0)
    {
        cpcstr name = SDL_GetKeyName(SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(dik), SDL_KMOD_NONE, false));
        if (name && name[0])
        {
            result = StringFromUTF8(name, locale);
            return true;
        }
    }

    return false;
}

bool OtherDevicesKeyToButtonName(const int btn, xr_string& /*result*/)
{
    if (btn > CInput::COUNT_KB_BUTTONS)
    {
        // XXX: Not implemented
        return false;
    }

    return false;
}

bool CInput::GetKeyName(const int dik, pstr dest_str, int dest_sz)
{
    xr_string keyname;
    bool result;

    if (dik < COUNT_KB_BUTTONS)
        result = KbdKeyToButtonName(dik, keyname);
    else
        result = OtherDevicesKeyToButtonName(dik, keyname);

    if (keyname.empty())
        return false;

    xr_strcpy(dest_str, dest_sz, keyname.c_str());
    return result;
}

bool CInput::iGetAsyncKeyState(const int key)
{
    if (key < COUNT_KB_BUTTONS)
        return keyboardState[key];

    if (key > MOUSE_INVALID && key < MOUSE_MAX)
    {
        const int idx = key - (MOUSE_INVALID + 1);
        return mouseState[idx];
    }

    if (key > XR_CONTROLLER_BUTTON_INVALID && key < XR_CONTROLLER_BUTTON_MAX)
    {
        const int idx = key - (XR_CONTROLLER_BUTTON_INVALID + 1);
        return controllerState.buttons[idx];
    }

    if (key > XR_CONTROLLER_AXIS_INVALID && key < XR_CONTROLLER_AXIS_MAX)
    {
        return !fis_zero(controllerState.get_axis(key).magnitude);
    }

    // unknown key ???
    return false;
}

void CInput::iGetAsyncScrollPos(Ivector2& p) const
{
    p = { mouseAxisState[2], mouseAxisState[3] };
}

void CInput::iGetAsyncMousePos(Ivector2& p, bool global /*= false*/) const
{
    float x, y;
    if (global)
        SDL_GetGlobalMouseState(&x, &y);
    else
        SDL_GetMouseState(&x, &y);
    p = { static_cast<int>(x), static_cast<int>(y) };
}

void CInput::iSetMousePos(const Ivector2& p, bool global /*= false*/) const
{
    const auto x = static_cast<float>(p.x), y = static_cast<float>(p.y);
    mouseWarped = Device.dwTimeContinual;
    if (global)
        SDL_WarpMouseGlobal(x, y);
    else
        SDL_WarpMouseInWindow(Device.m_sdlWnd, x, y);
}

void CInput::GrabInput(const bool grab)
{
    // Self descriptive
    ShowCursor(!grab);

    // Clip cursor to the current window
    SDL_SetWindowMouseGrab(Device.m_sdlWnd, grab);

    // Grab the mouse
    if (exclusiveInput)
        SDL_SetWindowRelativeMouseMode(Device.m_sdlWnd, grab);

    // We're done here.
    inputGrabbed = grab;
}

bool CInput::InputIsGrabbed() const
{
    return inputGrabbed;
}

void CInput::ShowCursor(const bool show)
{
    if (show)
        SDL_ShowCursor();
    else
        SDL_HideCursor();
}

void CInput::SetCursor(const SDL_SystemCursor cursor)
{
    SDL_Cursor* expected_cursor = mouseCursors[cursor] ? mouseCursors[cursor] : mouseCursors[SDL_SYSTEM_CURSOR_DEFAULT];
    if (lastCursor != expected_cursor) // SDL function doesn't have an early out
    {
        SDL_SetCursor(expected_cursor);
        lastCursor = expected_cursor;
    }
}

void CInput::EnableTextInput()
{
    ++textInputCounter;

    if (textInputCounter == 1)
        SDL_StartTextInput(Device.m_sdlWnd);

    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_TEXT_EDITING, SDL_EVENT_TEXT_INPUT);
}

void CInput::DisableTextInput()
{
    --textInputCounter;
    if (textInputCounter < 0)
        textInputCounter = 0;

    if (textInputCounter == 0)
        SDL_StopTextInput(Device.m_sdlWnd);

    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_TEXT_EDITING, SDL_EVENT_TEXT_INPUT);
}

bool CInput::IsTextInputEnabled() const
{
    return textInputCounter > 0;
}

void CInput::RegisterKeyMapChangeWatcher(pureKeyMapChanged* watcher, int priority /*= REG_PRIORITY_NORMAL*/)
{
    seqKeyMapChanged.Add(watcher, priority);
}

void CInput::RemoveKeyMapChangeWatcher(pureKeyMapChanged* watcher)
{
    seqKeyMapChanged.Remove(watcher);
}

void CInput::iCapture(IInputReceiver* p)
{
    VERIFY(p);

    // change focus
    if (!cbStack.empty())
        cbStack.back()->IR_OnDeactivate();
    cbStack.push_back(p);
    cbStack.back()->IR_OnActivate();

    HandOverController();
}

void CInput::iRelease(IInputReceiver* p)
{
    if (p == cbStack.back())
    {
        cbStack.back()->IR_OnDeactivate();
        cbStack.pop_back();
        HandOverController();
        cbStack.back()->IR_OnActivate();
    }
    else
    {
        // we are not topmost receiver, so remove the nearest one
        for (size_t cnt = cbStack.size(); cnt > 0; --cnt)
            if (cbStack[cnt - 1] == p)
            {
                xr_vector<IInputReceiver*>::iterator it = cbStack.begin();
                std::advance(it, cnt - 1);
                cbStack.erase(it);
                break;
            }
    }
}

void CInput::OnAppActivate()
{
    if (CurrentIR())
        CurrentIR()->IR_OnActivate();

    mouseState.reset();
    keyboardState.reset();
    HandOverController();
}

void CInput::OnAppDeactivate()
{
    if (const auto pad = ActiveGamepad())
        ReleaseGamepad(pad);

    if (CurrentIR())
        CurrentIR()->IR_OnDeactivate();

    mouseState.reset();
    keyboardState.reset();
    HandOverController();
}

void CInput::OnFrame()
{
    if (AltF4Pressed)
        return;

    stats.FrameStart();
    stats.FrameTime.Begin();

    if (Device.dwPrecacheFrame == 0)
    {
        ControllerUpdate();
        KeyUpdate();
        MouseUpdate();
        UpdateRumble();

        // What the game never reads comes with every report of a gamepad: left in the queue, it fills the queue up.
        SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE);
        SDL_FlushEvents(SDL_EVENT_GAMEPAD_UPDATE_COMPLETE, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
    }

    stats.FrameTime.End();
    stats.FrameEnd();
}

IInputReceiver* CInput::CurrentIR()
{
    if (cbStack.size())
        return cbStack.back();

    return nullptr;
}

void CInput::ExclusiveMode(const bool exclusive)
{
    GrabInput(false);

    exclusiveInput = exclusive;

    GrabInput(true);
}

bool CInput::IsExclusiveMode() const
{
    return exclusiveInput;
}
