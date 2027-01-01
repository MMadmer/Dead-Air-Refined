#include "stdafx.h"
#pragma hdrstop

#include "xr_input.h"
#include "IInputReceiver.h"
#include "GameFont.h"
#include "XR_IOConsole.h"
#include "Platform/Window.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"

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

namespace
{
struct DeviceChange
{
    float shake;
    u32 still, warp_echo;
    float pushed, drift;

    void Read(const Tuning::Section& in)
    {
        in(shake, "shake");
        in(still, "still");
        in(warp_echo, "warp_echo");
        in(pushed, "pushed");
        in(drift, "drift");
    }
};
const Tuning::Table<DeviceChange> g_device_change{"engine_device_change"};

// The way of a stick from the edge of its rest to the edge of its reach.
Fvector2 OutOfDeadZone(Fvector2 stick)
{
    const float inner = psControllerStickInnerDeadZone, outer = _max(psControllerStickOuterDeadZone, inner + 0.01f);
    const float magnitude = stick.magnitude();
    if (magnitude <= inner)
        return {};
    stick.mul(_min((magnitude - inner) / (outer - inner), 1.f) / magnitude);
    return stick;
}

ControllerAxisState StickState(const Fvector2& stick) { return { stick, _min(stick.magnitude(), 1.f) }; }
} // namespace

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
}

void CInput::Listen(const bool gamepads) { devices.start(SDL_GetWindowID(Device.m_sdlWnd), gamepads); }

CInput::~CInput()
{
    GrabInput(false);

    devices.stop();

    for (auto& cursor : mouseCursors)
    {
        SDL_DestroyCursor(cursor);
        cursor = nullptr;
    }
    lastCursor = nullptr;

    Device.seqAppDeactivate.Remove(this);
    Device.seqAppActivate.Remove(this);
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
        devices.output().rest();
}

void CInput::TakeWaiting()
{
    SDL_PumpEvents();
    devices.take(waiting);
}

void CInput::MoveTo(const u64 time)
{
    moment = std::max(moment, time);
    if (!CTimerBase::FrameClockActive())
        stickMoment = moment;
}

void CInput::Age(const Event& event, const u64 now)
{
    switch (event.kind)
    {
    case Event::Kind::Key: keyboardAges.heard(event.time, now); break;
    case Event::Kind::MouseMove:
    case Event::Kind::MouseButton:
    case Event::Kind::MouseWheel: mouseAges.heard(event.time, now); break;
    default:
        if (Pad* const pad = event.device ? FindPad(event.device) : nullptr)
            pad->ages.heard(event.time, now);
    }
}

// More than a motion of the view: it is for the next frame, with everything after it.
bool CInput::IsAct(const Event& event) const
{
    return !xray::devices::is_motion(event.kind) || event.kind == Event::Kind::MouseWheel || TakesOver(event);
}

void CInput::LastLook()
{
    if (AltF4Pressed || Device.dwPrecacheFrame)
        return;

    TakeWaiting();
    const u64 now = SDL_GetTicksNS();
    size_t heard = 0;
    while (heard < waiting.size() && !IsAct(waiting[heard]))
    {
        const Event event = waiting[heard++];
        Age(event, now);
        Hear(event);
    }
    MoveTo(heard < waiting.size() ? waiting[heard].time : now);
    waiting.erase(waiting.begin(), waiting.begin() + ptrdiff_t(heard));
    TellMotion();
}

// The keys pressed while a level loads wait for it. What moved meanwhile is nobody's turn of the view.
void CInput::ForgetMotions()
{
    MoveTo(SDL_GetTicksNS());
    std::erase_if(waiting, [this](const Event& event)
    {
        if (event.kind == Event::Kind::PadAttached)
        {
            AttachPad(event.device);
            return true;
        }
        if (!xray::devices::is_motion(event.kind))
            return false;
        if (Pad* const pad = event.kind == Event::Kind::PadStick ? FindPad(event.device) : nullptr)
            pad->sticks[event.code].move(OutOfDeadZone({ event.x, event.y }), stickMoment);
        return true;
    });
    for (Pad& pad : pads)
    {
        for (xray::devices::StickPath& stick : pad.sticks)
            stick.forget(stickMoment);
    }
}

// What was typed before the window of the text changed is nobody's.
void CInput::ForgetText()
{
    TakeWaiting();
    std::erase_if(waiting, [](const Event& event) { return event.kind == Event::Kind::Text; });
}

void CInput::Process(const std::span<const Event> taken, const u64 now)
{
    // Let go and pressed again between two frames is held on; what was pressed since the last frame is not held yet.
    const auto mouseBefore = mouseState;
    const auto controllerBefore = controllerState;
    textTarget = textInputCounter;
    // Frames that are made for a film take the time they show, not the time they are made in.
    if (CTimerBase::FrameClockActive())
        stickMoment += u64(double(Device.fTimeDeltaUnscaled) * 1e9);

    for (const Event& event : taken)
    {
        Age(event, now);
        Hear(event);
        if (AltF4Pressed)
            return;
    }
    MoveTo(now);
    TellMotion();

    HoldController(controllerBefore);
    for (int i = 0; i < COUNT_KB_BUTTONS; ++i)
        if (keyboardState[i])
            cbStack.back()->IR_OnKeyboardHold(i);
    for (int i = 0; i < COUNT_MOUSE_BUTTONS; ++i)
        if (mouseState[i] && mouseBefore[i])
            cbStack.back()->IR_OnMouseHold(MOUSE_1 + i);
}

void CInput::Hear(const Event& event)
{
    MoveTo(event.time);
    switch (event.kind)
    {
    case Event::Kind::Key: KeyEvent(int(event.code), event.down); break;
    case Event::Kind::Text: TextEvent(event); break;
    case Event::Kind::Layout: seqKeyMapChanged.Process(); break;

    case Event::Kind::MouseMove:
    case Event::Kind::MouseButton:
    case Event::Kind::MouseWheel: MouseEvent(event); break;

    case Event::Kind::PadAttached: AttachPad(event.device); break;
    case Event::Kind::PadDetached: DetachPad(event.device); break;
    case Event::Kind::FocusLost: LoseFocus(); break;
    default: ControllerEvent(event); break;
    }
}

// What moved is told as one until a button, a key or a text comes: a shot goes where the player looked when he pulled.
void CInput::TellMotion()
{
    const auto told = [](Fvector2& motion)
    {
        const Fvector2 moved = std::exchange(motion, {});
        return fis_zero(moved.x) && fis_zero(moved.y) ? std::nullopt : std::optional{ moved };
    };

    for (const int side : { 0, 1 })
        TellStick(side);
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

// Where a stick that is pushed stood since it was last told of, and for how long.
void CInput::TellStick(const int side)
{
    Pad* const pad = FindPad(controllerState.id);
    if (!pad || fis_zero(controllerState.axes[side].magnitude))
        return;
    const auto [at, seconds] = pad->sticks[side].take(stickMoment);
    if (seconds > 0.f)
        cbStack.back()->IR_OnControllerStick(XR_CONTROLLER_AXIS_LEFT + side, StickState(at),
            std::min(seconds, CRenderDevice::LongestFrame));
}

// The state changes with each event: a receiver that asks for Ctrl finds it as it was when the key was pressed.
void CInput::KeyEvent(const int key, const bool down)
{
    TellMotion();
    keyboardState[key] = down;

    if (keyboardState[SDL_SCANCODE_F4] && (keyboardState[SDL_SCANCODE_LALT] || keyboardState[SDL_SCANCODE_RALT]))
    {
        AltF4Pressed = true;
        Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:quit");
        return;
    }

    SetCurrentInputType(KeyboardMouse);
    if (down)
        cbStack.back()->IR_OnKeyboardPress(key);
    else
        cbStack.back()->IR_OnKeyboardRelease(key);
}

void CInput::TextEvent(const Event& event)
{
    char character[5]{};
    SDL_UCS4ToUTF8(event.code, character);
    text += character;
    if (event.down)
        return;

    const xr_string typed = std::exchange(text, {});
    // The window this was typed into may have closed meanwhile, or another one opened.
    if (textTarget != textInputCounter)
        return;
    TellMotion();
    cbStack.back()->IR_OnTextInput(typed.c_str());
}

void CInput::MouseEvent(const Event& event)
{
    switch (event.kind)
    {
    case Event::Kind::MouseMove:
    {
        // The mouse takes over from a gamepad when it is moved, not when the desk shakes or the game warps the pointer.
        const Fvector2 step{ event.x, event.y };
        mouseMove.add(step);
        if (Device.dwTimeContinual > std::exchange(mouseMoved, Device.dwTimeContinual) + g_device_change->still)
            mouseTravel = {};
        mouseTravel.add(step);
        if (_max(_abs(mouseTravel.x), _abs(mouseTravel.y)) > g_device_change->shake &&
            Device.dwTimeContinual > mouseWarped + g_device_change->warp_echo)
            SetCurrentInputType(KeyboardMouse);
        break;
    }

    case Event::Kind::MouseWheel:
        mouseScroll.add({ event.x, event.y });
        SetCurrentInputType(KeyboardMouse);
        break;

    default:
    {
        // SDL can report vendor-specific buttons beyond the supported range.
        if (!event.code || event.code > COUNT_MOUSE_BUTTONS)
            break;

        // Mouse2 is a middle button in SDL,
        // but in X-Ray this is a right button
        constexpr int RemapIdx[] = { 0, 2, 1, 3, 4, 5, 6, 7 };
        static_assert(std::size(RemapIdx) == COUNT_MOUSE_BUTTONS);
        const int idx = RemapIdx[event.code - 1];

        TellMotion();
        mouseState[idx] = event.down;
        if (event.down)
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

constexpr int FirstTrigger = XR_CONTROLLER_AXIS_TRIGGER_LEFT - XR_CONTROLLER_AXIS_LEFT;
constexpr ControllerAxisState Pressed{ 1.f };
constexpr ControllerAxisState Released{ 0.f };
} // namespace

// The gamepad is played with from here on, instead of the mouse or of another one. A stick that drifts on the desk and a
// sensor say nothing about who plays with what.
bool CInput::TakesOver(const Event& event) const
{
    if (!event.device || (currentInputType == Controller && controllerState.id == event.device))
        return false;
    switch (event.kind)
    {
    case Event::Kind::PadFinger: return true;
    case Event::Kind::PadButton: return event.down;
    case Event::Kind::PadTrigger:
    case Event::Kind::PadDepth:
    case Event::Kind::PadStick: return _max(_abs(event.x), _abs(event.y)) > g_device_change->pushed;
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

// The window that hears the keys is another one: nobody will say when they are let go of. What is held of the gamepad acts
// again when it is pressed anew.
void CInput::LoseFocus()
{
    TellMotion();
    devices.output().rest();

    for (int key = 0; key < COUNT_KB_BUTTONS; ++key)
        if (keyboardState[key])
        {
            keyboardState[key] = false;
            cbStack.back()->IR_OnKeyboardRelease(key);
        }
    for (int button = 0; button < COUNT_MOUSE_BUTTONS; ++button)
        if (mouseState[button])
        {
            mouseState[button] = false;
            cbStack.back()->IR_OnMouseRelease(MOUSE_1 + button);
        }

    for (Pad& pad : pads)
    {
        for (xray::devices::StickPath& stick : pad.sticks)
            stick.move({}, stickMoment);
    }
    const Pad* const pad = ActivePad();
    if (!pad)
        return;
    const u32 id = pad->info.id;
    const auto buttons = staleButtons | controllerState.buttons;
    const auto triggers = pad->triggers;
    LetGoController();
    controllerState.id = id;
    staleButtons = buttons;
    for (const int side : { 0, 1 })
        staleTriggers[side] = triggers[side] > 0.f;
}

CInput::Pad* CInput::FindPad(const u32 id)
{
    const auto found = std::ranges::find(pads, id, [](const Pad& pad) { return pad.info.id; });
    return found == pads.end() ? nullptr : &*found;
}

const CInput::Pad* CInput::ActivePad() const { return const_cast<CInput*>(this)->FindPad(controllerState.id); }

void CInput::AttachPad(const u32 id)
{
    pads.push_back({ .info = devices.gamepads().info(id).value_or(xray::devices::PadInfo{ .id = id }) });
}

void CInput::DetachPad(const u32 id)
{
    const bool used = controllerState.id == id;
    if (used)
        TellMotion();
    std::erase_if(pads, [id](const Pad& pad) { return pad.info.id == id; });
    if (used)
    {
        LetGoController();
        devices.output().use(0);
        cbStack.back()->IR_OnControllerLost();
    }
}

void CInput::ControllerEvent(const Event& event)
{
    Pad* const pad = FindPad(event.device);
    if (!pad)
        return;
    const int side = int(event.code);
    if (event.kind == Event::Kind::PadStick)
        pad->sticks[side].move(OutOfDeadZone({ event.x, event.y }), stickMoment);
    const bool trigger = event.kind == Event::Kind::PadTrigger || event.kind == Event::Kind::PadDepth;
    const float depth = trigger && event.down ? event.x : 0.f;
    if (trigger)
        pad->triggers[side] = depth;

    if (TakesOver(event))
    {
        TellMotion();
        SetCurrentInputType(Controller);
        if (controllerState.id != event.device)
        {
            LetGoController();
            controllerState.id = event.device;
            devices.output().use(event.device);
            // Where its sticks lay while another one was played with is no part of this push.
            for (xray::devices::StickPath& stick : pad->sticks)
                stick.forget(stickMoment);
        }
        seqKeyMapChanged.Process(); // its buttons have names of their own
    }
    if (controllerState.id != event.device)
        return;

    switch (event.kind)
    {
    // A trigger pulled and let go of between two frames is pressed all the same.
    case Event::Kind::PadTrigger:
    case Event::Kind::PadDepth: MoveControllerAxis(FirstTrigger + side, TriggerState(side, depth)); break;

    case Event::Kind::PadButton:
        if (event.code >= std::size(ControllerButtonToKey)) // more buttons than the game has names for
            break;
        TellMotion();
        controllerState.buttons[event.code] = event.down;
        if (const bool stale = staleButtons[event.code]; event.down)
        {
            staleButtons[event.code] = false;
            cbStack.back()->IR_OnControllerPress(ControllerButtonToKey[event.code], Pressed);
        }
        else if (stale)
            staleButtons[event.code] = false;
        else
            cbStack.back()->IR_OnControllerRelease(ControllerButtonToKey[event.code], Released);
        break;

    case Event::Kind::PadTouch: touchMove.add({ event.x, event.y }); break;
    case Event::Kind::PadTurn: gyroTurn.add({ event.x, event.y }); break;
    default: break;
    }
}

ControllerAxisState CInput::TriggerState(const int side, const float depth)
{
    bool& stale = staleTriggers[side];
    if (depth <= 0.f)
        stale = false;
    return stale ? Released : ControllerAxisState{ depth };
}

void CInput::MoveControllerAxis(const int axis, ControllerAxisState state)
{
    // What was held when the mouse took over goes on until it is let go of. A stick that only drifts is not held.
    const bool wasActive = !fis_zero(controllerState.axes[axis].magnitude);
    if (currentInputType != Controller && (!wasActive || (axis < FirstTrigger && state.magnitude < g_device_change->drift)))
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
    const bool there = ActivePad();
    devices.gamepads().feel_turns(there && psGamepadGyro != GyroOff ? controllerState.id : 0);
    if (!there)
        return;

    for (int i = 0; i < XR_CONTROLLER_BUTTON_COUNT; ++i)
    {
        if (controllerState.buttons[i] && before.buttons[i] && !staleButtons[i])
            cbStack.back()->IR_OnControllerHold(ControllerButtonToKey[i], Pressed);
    }

    for (int i = 0; i < XR_CONTROLLER_AXIS_COUNT; ++i)
    {
        // Asked for at each axis: the one before it may have handed the input over.
        Pad* const pad = FindPad(controllerState.id);
        if (!pad)
            return;
        const bool stick = i < FirstTrigger;
        const ControllerAxisState state =
            stick ? StickState(pad->sticks[i].at()) : TriggerState(i - FirstTrigger, pad->triggers[i - FirstTrigger]);
        const bool held = !fis_zero(controllerState.axes[i].magnitude) && !fis_zero(before.axes[i].magnitude);
        MoveControllerAxis(i, state);
        const bool active = !fis_zero(controllerState.axes[i].magnitude);
        if (held && active)
            cbStack.back()->IR_OnControllerHold(XR_CONTROLLER_AXIS_LEFT + i, controllerState.axes[i]);
        if (!stick)
            continue;
        // One that has just been pushed tells of its way here.
        TellStick(i);
        if (Pad* const same = active ? nullptr : FindPad(controllerState.id))
            same->sticks[i].forget(stickMoment);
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

    ForgetText();
}

void CInput::DisableTextInput()
{
    --textInputCounter;
    if (textInputCounter < 0)
        textInputCounter = 0;

    if (textInputCounter == 0)
        SDL_StopTextInput(Device.m_sdlWnd);

    ForgetText();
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
    devices.output().rest();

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

    TakeWaiting();
    if (Device.dwPrecacheFrame)
        ForgetMotions();
    else
    {
        // Whoever hears of them may ask for text, which looks into what waits.
        xr_vector<Event> taken = std::exchange(waiting, {});
        Process(taken);
        if (waiting.empty())
        {
            taken.clear();
            waiting.swap(taken); // for its memory
        }
    }

    stats.FrameTime.End();
    stats.FrameEnd();
}

void CInput::TellDevices(xr_vector<xray::devices::Listed>& list)
{
    const u64 now = SDL_GetTicksNS();
    const auto tell = [&](xray::devices::Listed device, xray::devices::Ages& ages)
    {
        const xray::devices::Ages::Told told = ages.tell(now);
        device.events = told.events;
        device.age = told.average;
        device.oldest = told.most;
        list.push_back(std::move(device));
    };
    // The system tells the keys of several keyboards as those of one, and so with mice.
    const auto names = [](Uint32* const ids, const int count, const char* (SDLCALL* name_of)(Uint32))
    {
        xr_string all;
        for (int i = 0; i < count; ++i)
        {
            pcstr const name = name_of(ids[i]);
            if (!name || !*name)
                continue;
            if (!all.empty())
                all += ", ";
            all += name;
        }
        SDL_free(ids);
        return all;
    };

    int count = 0;
    Uint32* const keyboards = SDL_GetKeyboards(&count);
    tell({ .kind = "keyboard", .name = names(keyboards, count, &SDL_GetKeyboardNameForID), .used = IsCurrentInputTypeKeyboardMouse() },
        keyboardAges);
    Uint32* const mice = SDL_GetMice(&count);
    tell({ .kind = "mouse", .name = names(mice, count, &SDL_GetMouseNameForID), .used = IsCurrentInputTypeKeyboardMouse() }, mouseAges);

    for (Pad& pad : pads)
    {
        xr_string state = pad.info.model;
        for (const auto& [part, name] : { std::pair{ GamepadPart::Gyro, ", gyroscope" }, std::pair{ GamepadPart::Triggers, ", triggers that resist" },
                 std::pair{ GamepadPart::Light, ", light" } })
        {
            if (pad.info.has(part))
                state += name;
        }
        tell({ .kind = "gamepad", .name = pad.info.name, .state = std::move(state),
                 .used = IsCurrentInputTypeController() && controllerState.id == pad.info.id, .rate = devices.gamepads().rate() },
            pad.ages);
    }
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
