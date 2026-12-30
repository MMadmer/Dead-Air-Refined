#include "stdafx.h"
#pragma hdrstop

#include "xr_input.h"
#include "IInputReceiver.h"
#include "GameFont.h"
#include "XR_IOConsole.h"
#include "Platform/Window.h"
#include "xrCore/Text/CodePage.h"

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
        default: break;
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
    Device.seqAppDeactivate.Add(this);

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

std::span<const SDL_Event> CInput::TakeEvents()
{
    constexpr int portion = 256;
    for (size_t taken = 0;;)
    {
        if (events.size() < taken + portion)
            events.resize(taken + portion);
        const int count = SDL_PeepEvents(&events[taken], portion, SDL_GETEVENT, SDL_EVENT_KEY_DOWN,
            SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
        taken += _max(count, 0);
        if (count < portion)
            return { events.data(), taken };
    }
}

namespace
{
enum class ForView
{
    Turns,
    Ends, // an act: it is for the next frame, with everything after it
    Nothing,
};

ForView WhatForView(const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE: return ForView::Turns;

    case SDL_EVENT_KEY_DOWN: return event.key.repeat ? ForView::Nothing : ForView::Ends;

    // The sticks are read once a frame, a trigger is a button.
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ?
            ForView::Ends : ForView::Nothing;

    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_KEYMAP_CHANGED:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_UP: return ForView::Ends;

    default: return ForView::Nothing;
    }
}
} // namespace

std::span<const SDL_Event> CInput::TakeMotions()
{
    struct Taking
    {
        xr_vector<SDL_Event>& events;
        size_t taken{};
        bool ended{};
    } taking{ events };

    SDL_FilterEvents([](void* data, SDL_Event* event)
    {
        Taking& taking = *static_cast<Taking*>(data);
        const ForView what = taking.ended ? ForView::Nothing : WhatForView(*event);
        taking.ended |= what == ForView::Ends;
        if (what != ForView::Turns)
            return true;

        if (taking.taken == taking.events.size())
            taking.events.emplace_back();
        taking.events[taking.taken++] = *event;
        return false;
    }, &taking);

    return { events.data(), taking.taken };
}

void CInput::LastLook()
{
    if (AltF4Pressed || Device.dwPrecacheFrame)
        return;

    SDL_PumpEvents();
    for (const SDL_Event& event : TakeMotions())
    {
        if (event.type == SDL_EVENT_MOUSE_MOTION)
            MouseEvent(event);
        else if (IsControllerAvailable())
            ControllerEvent(event);
    }
    TellMotion();
}

void CInput::Process(const std::span<const SDL_Event> taken)
{
    // Let go and pressed again between two frames is held on; what was pressed since the last frame is not held yet.
    const auto mouseBefore = mouseState;
    const auto controllerBefore = controllerState;
    mouseAxisState[2] = 0;
    mouseAxisState[3] = 0;

    // The library frees the texts of its events when it is asked for the next ones, which a receiver may do.
    texts.clear();
    for (const SDL_Event& event : taken)
        if (event.type == SDL_EVENT_TEXT_INPUT)
            texts.append(event.text.text).push_back('\0');
    pcstr text = texts.c_str();
    const int textTarget = textInputCounter;

    for (const SDL_Event& event : taken)
    {
        switch (event.type)
        {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (!event.key.repeat)
                KeyEvent(event.key);
            if (AltF4Pressed)
                return;
            break;

        case SDL_EVENT_TEXT_INPUT:
            // The window this was typed into may have closed meanwhile, or another one opened.
            if (textTarget == textInputCounter)
            {
                TellMotion();
                cbStack.back()->IR_OnTextInput(text);
            }
            text += xr_strlen(text) + 1;
            break;

        case SDL_EVENT_KEYMAP_CHANGED:
            seqKeyMapChanged.Process();
            break;

        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL:
            MouseEvent(event);
            break;

        case SDL_EVENT_GAMEPAD_ADDED:
            OpenController(event.gdevice.which);
            break;

        case SDL_EVENT_GAMEPAD_REMOVED:
            CloseController(event.gdevice.which);
            break;

        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
        case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
            if (IsControllerAvailable())
                ControllerEvent(event);
            break;
        }
    }
    TellMotion();

    HoldController(controllerBefore);
    for (int i = 0; i < COUNT_KB_BUTTONS; ++i)
        if (keyboardState[i])
            cbStack.back()->IR_OnKeyboardHold(i);
    for (int i = 0; i < COUNT_MOUSE_BUTTONS; ++i)
        if (mouseState[i] && mouseBefore[i])
            cbStack.back()->IR_OnMouseHold(MOUSE_1 + i);
}

// What moved is told as one until a button, a key or a text comes: a shot goes where the player looked when he pulled.
void CInput::TellMotion()
{
    const auto told = [](Fvector2& motion)
    {
        const Fvector2 moved = std::exchange(motion, {});
        return fis_zero(moved.x) && fis_zero(moved.y) ? std::nullopt : std::optional{ moved };
    };

    // The mouse may take over while the gamepad is held, a gyroscope that plays the mouse above all.
    if (currentInputType != Controller)
        gyroTurn = touchMove = {};
    if (const auto turn = told(gyroTurn))
        cbStack.back()->IR_OnControllerAttitudeChange({ turn->x, turn->y, 0.f });
    if (const auto move = told(touchMove))
        cbStack.back()->IR_OnControllerTouch(*move);
    if (const auto move = told(mouseMove))
        cbStack.back()->IR_OnMouseMove(move->x, move->y);
    if (const auto scroll = told(mouseScroll))
        cbStack.back()->IR_OnMouseWheel(scroll->x, scroll->y);
}

// The state changes with each event: a receiver that asks for Ctrl finds it as it was when the key was pressed.
void CInput::KeyEvent(const SDL_KeyboardEvent& event)
{
    TellMotion();
    keyboardState[event.scancode] = event.down;

    if (keyboardState[SDL_SCANCODE_F4] && (keyboardState[SDL_SCANCODE_LALT] || keyboardState[SDL_SCANCODE_RALT]))
    {
        AltF4Pressed = true;
        Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:quit");
        return;
    }

    SetCurrentInputType(KeyboardMouse);
    if (event.down)
        cbStack.back()->IR_OnKeyboardPress(event.scancode);
    else
        cbStack.back()->IR_OnKeyboardRelease(event.scancode);
}

void CInput::MouseEvent(const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_MOTION:
    {
        // The mouse takes over from a gamepad when it is moved, not when the desk shakes or the game warps the pointer.
        constexpr float Shake = 6.f;
        constexpr u32 WarpEcho = 100, Still = 250;
        const Fvector2 step{ event.motion.xrel, event.motion.yrel };
        mouseMove.add(step);
        if (Device.dwTimeContinual > std::exchange(mouseMoved, Device.dwTimeContinual) + Still)
            mouseTravel = {};
        mouseTravel.add(step);
        mouseAxisState[0] = static_cast<int>(event.motion.x);
        mouseAxisState[1] = static_cast<int>(event.motion.y);
        if (_max(_abs(mouseTravel.x), _abs(mouseTravel.y)) > Shake && Device.dwTimeContinual > mouseWarped + WarpEcho)
            SetCurrentInputType(KeyboardMouse);
        break;
    }

    case SDL_EVENT_MOUSE_WHEEL:
        mouseScroll.add({ event.wheel.x, event.wheel.y });
        mouseAxisState[2] += event.wheel.integer_x;
        mouseAxisState[3] += event.wheel.integer_y;
        SetCurrentInputType(KeyboardMouse);
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        // SDL can report vendor-specific buttons beyond the supported range.
        if (!event.button.button || event.button.button > COUNT_MOUSE_BUTTONS)
            break;

        // Mouse2 is a middle button in SDL,
        // but in X-Ray this is a right button
        constexpr int RemapIdx[] = { 0, 2, 1, 3, 4, 5, 6, 7 };
        static_assert(std::size(RemapIdx) == COUNT_MOUSE_BUTTONS);
        const int idx = RemapIdx[event.button.button - 1];

        TellMotion();
        mouseState[idx] = event.button.down;
        if (event.button.down)
        {
            SetCurrentInputType(KeyboardMouse);
            cbStack.back()->IR_OnMousePress(MOUSE_1 + idx);
        }
        else
            cbStack.back()->IR_OnMouseRelease(MOUSE_1 + idx);
        break;
    }
    }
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

constexpr int FirstTrigger = XR_CONTROLLER_AXIS_TRIGGER_LEFT - XR_CONTROLLER_AXIS_LEFT;
constexpr ControllerAxisState Pressed{ 1.f };
constexpr ControllerAxisState Released{ 0.f };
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
            cbStack.back()->IR_OnControllerRelease(ControllerButtonToKey[button], Released);
    for (int axis = 0; axis < XR_CONTROLLER_AXIS_COUNT; ++axis)
        if (!fis_zero(prev.axes[axis].magnitude))
            cbStack.back()->IR_OnControllerRelease(XR_CONTROLLER_AXIS_LEFT + axis, Released);
}

void CInput::CloseController(SDL_JoystickID id)
{
    const auto it = std::find(controllers.begin(), controllers.end(), SDL_GetGamepadFromID(id));
    if (it == controllers.end())
        return;

    SDL_CloseGamepad(*it);
    controllers.erase(it);
    if (controllerState.id == id)
    {
        TellMotion();
        LetGoController();
        cbStack.back()->IR_OnControllerLost();
    }
}

void CInput::ControllerEvent(const SDL_Event& event)
{
    // `which` lies at one place in every event of a gamepad.
    if (ControllerEventMeant(event))
    {
        const bool returns = currentInputType != Controller, another = controllerState.id != event.gbutton.which;
        if (returns || another)
            TellMotion();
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
        return;

    switch (event.type)
    {
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        // A trigger pulled and let go of between two frames is pressed all the same. The sticks are read once a frame.
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        {
            const int side = event.gaxis.axis - SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
            MoveControllerAxis(FirstTrigger + side, TriggerState(side, event.gaxis.value));
        }
        break;

    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (event.gbutton.button >= std::size(ControllerButtonToKey)) // more buttons than the game has names for
            break;
        TellMotion();
        staleButtons[event.gbutton.button] = false;
        controllerState.buttons[event.gbutton.button] = true;
        cbStack.back()->IR_OnControllerPress(ControllerButtonToKey[event.gbutton.button], Pressed);
        break;

    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (event.gbutton.button >= std::size(ControllerButtonToKey))
            break;
        TellMotion();
        controllerState.buttons[event.gbutton.button] = false;
        if (staleButtons[event.gbutton.button])
            staleButtons[event.gbutton.button] = false;
        else
            cbStack.back()->IR_OnControllerRelease(ControllerButtonToKey[event.gbutton.button], Released);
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

// A trigger is a button too: pressed past a quarter of its way, let go nearer to its rest.
ControllerAxisState CInput::TriggerState(const int side, const s16 position)
{
    constexpr float Press = 0.25f, Release = 0.15f;
    bool& stale = staleTriggers[side];
    const float value = float(position) / SDL_JOYSTICK_AXIS_MAX;
    const bool active = stale || !fis_zero(controllerState.axes[FirstTrigger + side].magnitude);
    if (value > (active ? Release : Press))
        return stale ? Released : ControllerAxisState{ value };
    stale = false;
    return Released;
}

void CInput::MoveControllerAxis(const int axis, ControllerAxisState state)
{
    // What was held when the mouse took over goes on until it is let go of. A stick that only drifts is not held.
    constexpr float Drift = 0.25f;
    const bool wasActive = !fis_zero(controllerState.axes[axis].magnitude);
    if (currentInputType != Controller && (!wasActive || (axis < FirstTrigger && state.magnitude < Drift)))
        state = Released;

    const bool active = !fis_zero(state.magnitude);
    if (active != wasActive)
        TellMotion();
    controllerState.axes[axis] = state;
    if (active && !wasActive)
        cbStack.back()->IR_OnControllerPress(XR_CONTROLLER_AXIS_LEFT + axis, state);
    else if (wasActive && !active)
        cbStack.back()->IR_OnControllerRelease(XR_CONTROLLER_AXIS_LEFT + axis, state);
}

void CInput::HoldController(const ControllerState& before)
{
    const auto pad = ActiveGamepad();
    if (!pad)
        return;

    if (const bool wanted = psGamepadGyro != GyroOff; wanted != gyroOn)
    {
        SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, wanted);
        gyroOn = wanted;
        gyroTime = 0;
    }

    for (int i = 0; i < XR_CONTROLLER_BUTTON_COUNT; ++i)
    {
        if (controllerState.buttons[i] && before.buttons[i] && !staleButtons[i])
            cbStack.back()->IR_OnControllerHold(ControllerButtonToKey[i], Pressed);
    }

    for (int i = 0; i < XR_CONTROLLER_AXIS_COUNT; ++i)
    {
        const auto trigger = [&](int side)
        { return TriggerState(side, SDL_GetGamepadAxis(pad, SDL_GamepadAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER + side))); };
        ControllerAxisState state;
        switch (XR_CONTROLLER_AXIS_LEFT + i)
        {
        case XR_CONTROLLER_AXIS_LEFT: state = ReadStick(pad, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY); break;
        case XR_CONTROLLER_AXIS_RIGHT: state = ReadStick(pad, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY); break;
        default: state = trigger(i - FirstTrigger); break;
        }

        // Asked for at each axis: the one before it may have handed the input over.
        const bool held = !fis_zero(controllerState.axes[i].magnitude) && !fis_zero(before.axes[i].magnitude);
        MoveControllerAxis(i, state);
        if (held && !fis_zero(controllerState.axes[i].magnitude))
            cbStack.back()->IR_OnControllerHold(XR_CONTROLLER_AXIS_LEFT + i, controllerState.axes[i]);
    }
}

// A letter as the key has it: SDL raises those of the English layout alone.
xr_string as_on_key(cpcstr name)
{
    pcstr rest = name;
    Uint32 letter = SDL_StepUTF8(&rest, nullptr);
    if (*rest)
        return name;
    if (letter >= 0xE0 && letter <= 0xFE && letter != 0xF7)
        letter -= 0x20;
    char raised[8]{};
    SDL_UCS4ToUTF8(letter, raised);
    return raised;
}

// Whether the letters of the layout in use are Latin ones.
bool layout_is_latin()
{
    constexpr SDL_Keycode latin_end = 0x250;
    for (int code = SDL_SCANCODE_A; code <= SDL_SCANCODE_Z; ++code)
    {
        if (SDL_GetKeyFromScancode(SDL_Scancode(code), SDL_KMOD_NONE, false) >= latin_end)
            return false;
    }
    return true;
}

// The keys are named in Latin letters whatever is typed with them: under a Russian or a Greek layout by the English one,
// under a French or a German layout by its own.
bool KbdKeyToButtonName(const int dik, xr_string& result)
{
    if (dik >= 0)
    {
        const auto code = SDL_Scancode(dik);
        cpcstr name = layout_is_latin() ? SDL_GetKeyName(SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false)) :
                                          SDL_GetScancodeName(code);
        if (name && name[0])
        {
            result = Utf8ToPage(as_on_key(name).c_str());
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

void CInput::ShowCursor(const bool show)
{
    Platform::show_cursor(show);
    if (show)
        SDL_ShowCursor();
    else
        SDL_HideCursor();
}

void CInput::MovesCursor(const bool cursor)
{
    if (mouseMovesCursor == cursor)
        return;
    mouseMovesCursor = cursor;
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, cursor ? "1" : "0");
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

void CInput::RegisterKeyMapChangeWatcher(pureKeyMapChanged* watcher)
{
    seqKeyMapChanged.Add(watcher);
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

    SDL_PumpEvents();
    if (Device.dwPrecacheFrame == 0)
    {
        Process(TakeEvents());
        UpdateRumble();
    }
    else
    {
        // The keys pressed while a level loads wait for it. What moved meanwhile is nobody's turn of the view, and there
        // is enough of it to fill the queue up, the release of a key left out.
        SDL_FlushEvents(SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION);
        SDL_FlushEvents(SDL_EVENT_MOUSE_WHEEL, SDL_EVENT_MOUSE_WHEEL);
        SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE);
        SDL_FlushEvents(SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_AXIS_MOTION);
        SDL_FlushEvents(SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
    }
    // Touch screens, sensors, the clipboard: the game never reads them.
    SDL_FlushEvents(SDL_EVENT_FINGER_DOWN, SDL_EVENT_USER - 1);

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
