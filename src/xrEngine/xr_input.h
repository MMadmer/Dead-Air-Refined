#pragma once

#include <array>
#include <bitset>
#include <optional>
#include <span>

#include <SDL3/SDL.h>

#include "xrCore/_vector2.h"
#include "xrDevices/Ages.h"
#include "xrDevices/Input.h"
#include "xrDevices/Listed.h"
#include "xrDevices/Motion.h"
#include "pure.h"
#include "xr_gamepad.h"

DECLARE_MESSAGE(KeyMapChanged);

enum EMouseButton
{
    MOUSE_INVALID = SDL_SCANCODE_COUNT,
    MOUSE_1, // Left
    MOUSE_2, // Right
    MOUSE_3, // Middle
    MOUSE_4, // X1
    MOUSE_5, // X2
    MOUSE_6,
    MOUSE_7,
    MOUSE_8,
    MOUSE_MAX,
    MOUSE_COUNT = MOUSE_MAX - MOUSE_INVALID - 1
};

enum EControllerButton
{
    XR_CONTROLLER_BUTTON_INVALID = MOUSE_MAX,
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
    XR_CONTROLLER_BUTTON_MISC1,    /* Xbox Series X share button, PS5 microphone button, Nintendo Switch Pro capture button */
    XR_CONTROLLER_BUTTON_PADDLE1,  /* Xbox Elite paddle P1 */
    XR_CONTROLLER_BUTTON_PADDLE2,  /* Xbox Elite paddle P3 */
    XR_CONTROLLER_BUTTON_PADDLE3,  /* Xbox Elite paddle P2 */
    XR_CONTROLLER_BUTTON_PADDLE4,  /* Xbox Elite paddle P4 */
    XR_CONTROLLER_BUTTON_TOUCHPAD, /* PS4/PS5 touchpad button */
    XR_CONTROLLER_BUTTON_MAX,
    XR_CONTROLLER_BUTTON_COUNT = XR_CONTROLLER_BUTTON_MAX - XR_CONTROLLER_BUTTON_INVALID - 1
};

// SDL has separate axes for X and Y, we don't. Except trigger. Trigger should be separated.
enum EControllerAxis
{
    XR_CONTROLLER_AXIS_INVALID = XR_CONTROLLER_BUTTON_MAX,
    XR_CONTROLLER_AXIS_LEFT,
    XR_CONTROLLER_AXIS_RIGHT,
    XR_CONTROLLER_AXIS_TRIGGER_LEFT,
    XR_CONTROLLER_AXIS_TRIGGER_RIGHT,
    XR_CONTROLLER_AXIS_MAX,
    XR_CONTROLLER_AXIS_COUNT = XR_CONTROLLER_AXIS_MAX - XR_CONTROLLER_AXIS_INVALID - 1
};

static_assert(SDL_GAMEPAD_AXIS_COUNT == 6,
    "EControllerAxis needs to be updated to match changes in SDL_GamepadAxis.");

struct ControllerAxisState
{
    float x;
    float y;
    float magnitude;

    ControllerAxisState() = default;

    constexpr ControllerAxisState(const float v)
        : x{ v }, y{ v }, magnitude{ v } {}

    constexpr ControllerAxisState(const float x, const float y, const float mag)
        : x{ x }, y{ y }, magnitude{ mag } {}

    constexpr ControllerAxisState(const Fvector2& vec, const float mag)
        : x{ vec.x }, y{ vec.y }, magnitude{ mag } {}

    ControllerAxisState(const float x, const float y)
        : ControllerAxisState(Fvector2{ x, y }) {}

    ControllerAxisState(const Fvector2& vec)
        : x{ vec.x }, y{ vec.y }, magnitude{ vec.magnitude() } {}
};

// Make sure it fits the C++ standard requirements on unions and we can use default constructor
static_assert(std::is_trivial_v<ControllerAxisState>);

struct ControllerState
{
    union
    {
        ControllerAxisState axes[XR_CONTROLLER_AXIS_COUNT]{};
        struct
        {
            ControllerAxisState left;
            ControllerAxisState right;
            ControllerAxisState trigger_left;
            ControllerAxisState trigger_right;
        } axis;
    };
    static_assert(sizeof(axes) == sizeof(axis),
        "New axis added in EControllerAxis. "
        "Please, add new corresponding *named* axis.");

    std::bitset<XR_CONTROLLER_BUTTON_COUNT> buttons;

    u32 id{}; // The current active controller ID, 0 without one

    const ControllerAxisState& get_axis(const int key) const noexcept
    {
        if (key > XR_CONTROLLER_AXIS_INVALID && key < XR_CONTROLLER_AXIS_MAX)
        {
            const int idx = key - (XR_CONTROLLER_AXIS_INVALID + 1);
            return axes[idx];
        }
        static ControllerAxisState dummy{};
        return dummy;
    }
};

class IInputReceiver;

class CInput
    : public pureAppActivate,
      public pureAppDeactivate
{
public:
    enum FeedbackType
    {
        FeedbackController, // Entire gamepad
        FeedbackTriggers,
    };

    enum InputType : u8
    {
        KeyboardMouse,
        Controller,
    };

    enum
    {
        COUNT_MOUSE_BUTTONS = MOUSE_COUNT,
        COUNT_KB_BUTTONS = SDL_SCANCODE_COUNT,
    };

    struct InputStatistics
    {
        CStatTimer FrameTime;

        void FrameStart() { FrameTime.FrameStart(); }
        void FrameEnd() { FrameTime.FrameEnd(); }
    };

private:
    using Event = xray::devices::Event;

    // A gamepad that is attached, as its events have told of it.
    struct Pad
    {
        xray::devices::PadInfo info;
        std::array<xray::devices::StickPath, 2> sticks; // out of their dead zones
        std::array<float, 2> triggers{}; // how deep they are pulled, 0: let go of
        xray::devices::Ages ages;
    };

    InputStatistics stats;

    xray::devices::Input devices;
    xr_vector<Event> waiting; // for the next frame, in the order of their time
    u64 moment{}; // which of it is being heard
    u64 stickMoment{}; // the same by the clock of the frames while that is not the wall's
    xray::devices::Ages keyboardAges, mouseAges;

    std::bitset<COUNT_KB_BUTTONS> keyboardState;
    std::bitset<COUNT_MOUSE_BUTTONS> mouseState;
    ControllerState controllerState;

    xr_string text; // that is being heard, a character at a time
    int textTarget{};

    // Moved and not told of yet.
    Fvector2 mouseMove{}, mouseScroll{};
    Fvector2 gyroTurn{}; // radians, right and down
    Fvector2 touchMove{};

    Fvector2 mouseTravel{}; // since it last lay still
    u32 mouseMoved{};

    xr_vector<IInputReceiver*> cbStack;

    xr_vector<Pad> pads; // the one that was plugged in first is the first

    // Held when the receiver of the input changed: nobody's until they are let go.
    std::bitset<XR_CONTROLLER_BUTTON_COUNT> staleButtons;
    bool staleTriggers[2]{};

    mutable u32 mouseWarped{}; // the pointer moved by the game is not a hand on the mouse

    void SetCurrentInputType(InputType type);

    void TakeWaiting();
    void ForgetMotions();
    void ForgetText();
    void MoveTo(u64 time);
    void Age(const Event& event, u64 now);
    [[nodiscard]] bool IsAct(const Event& event) const;

    void Hear(const Event& event);
    void TellMotion();
    void TellStick(int side);
    void KeyEvent(int key, bool down);
    void MouseEvent(const Event& event);
    void TextEvent(const Event& event);
    void ControllerEvent(const Event& event);
    void LoseFocus();

    ControllerAxisState TriggerState(int side, float depth);
    void MoveControllerAxis(int axis, ControllerAxisState state);
    void HoldController(const ControllerState& before);

    [[nodiscard]] Pad* FindPad(u32 id);
    [[nodiscard]] const Pad* ActivePad() const;
    void AttachPad(u32 id);
    void DetachPad(u32 id);
    [[nodiscard]] bool TakesOver(const Event& event) const;
    void HandOverController();
    void LetGoController();

    CallList<pureKeyMapChanged> seqKeyMapChanged;

    int textInputCounter{};

    InputType currentInputType{ KeyboardMouse };

    bool exclusiveInput;
    bool inputGrabbed;
    bool mouseMovesCursor{};

    SDL_Cursor* mouseCursors[SDL_SYSTEM_CURSOR_COUNT]{};
    SDL_Cursor* lastCursor{};

public:
    const InputStatistics& GetStats() const { return stats; }
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

    void iCapture(IInputReceiver* pc);
    void iRelease(IInputReceiver* pc);

    bool iGetAsyncKeyState(const int key);
    const auto& iGetAsyncControllerState() const { return controllerState; }
    bool iAnyMouseButtonDown() const { return mouseState.any(); }
    bool iAnyKeyButtonDown() const { return keyboardState.any(); }
    bool iAnyControllerButtonDown() const { return controllerState.buttons.any(); }

    void iGetAsyncMousePos(Ivector2& p, bool global = false) const;
    void iSetMousePos(const Ivector2& p, bool global = false) const;

    void GrabInput(const bool grab);

    void ShowCursor(const bool show);
    // A grabbed mouse moves a cursor by the speed and the acceleration of the system's own pointer, a view by its counts.
    void MovesCursor(bool cursor);
    void SetCursor(const SDL_SystemCursor cursor);

    void EnableTextInput();
    void DisableTextInput();

    void RegisterKeyMapChangeWatcher(pureKeyMapChanged* watcher);
    void RemoveKeyMapChangeWatcher(pureKeyMapChanged* watcher);

    CInput(const bool exclusive = true);
    ~CInput();

    // The devices are heard from here on (docs/dead-air/DEVICES.md).
    void Listen(bool gamepads);

    void OnFrame();
    // One frame of input: the receiver on top hears what happened in the order it happened, then what is held.
    void Process(std::span<const xray::devices::Event> taken, u64 now = SDL_GetTicksNS());
    // Right before the view of the frame is made: what the mouse, the sticks, the gyroscope and the touchpad moved since
    // OnFrame. A press waits for the next frame, and so does all that moved after it: it is heard with the view it was
    // made at.
    void LastLook();
    void OnAppActivate() override;
    void OnAppDeactivate() override;

    IInputReceiver* CurrentIR();

    bool IsControllerAvailable() const { return !pads.empty(); }
    // The keyboard, the mouse and the gamepads, for whoever asks what is attached.
    void TellDevices(xr_vector<xray::devices::Listed>& list);

    auto GetCurrentInputType() const { return currentInputType; }
    auto IsCurrentInputTypeController() const { return GetCurrentInputType() == InputType::Controller; }
    auto IsCurrentInputTypeKeyboardMouse() const { return GetCurrentInputType() == InputType::KeyboardMouse; }

public:
    void ExclusiveMode(const bool exclusive);
    bool IsExclusiveMode() const;
    bool GetKeyName(const int dik, pstr dest, int dest_sz);

    /**
    *  Start a gamepad vibration effect
    *  Each call to this function cancels any previous vibration effect, and calling it with 0 intensity stops any vibration.
    *
    *  @param type Feedback source
    *  @param s1 The intensity of the low frequency (left) motor or left trigger motor, from 0 to 1
    *  @param s2 The intensity of the high frequency (right) motor or right trigger motor, from 0 to 1
    *  @param duration The duration of the rumble effect, in seconds
    */
    void Feedback(FeedbackType type, float s1, float s2, float duration);

    // Of the gamepad in use; the one that was plugged in first while none is.
    GamepadFamily GetGamepadFamily() const;
    // Of the one that is connected; false without one.
    bool GamepadHas(GamepadPart part) const;

    // What holds until it is set again; a gamepad without such triggers or a light has nothing to do.
    void SetTriggerEffects(GamepadTriggerEffect left, GamepadTriggerEffect right);
    void SetGamepadLight(u32 color);
};

extern CInput* pInput;
