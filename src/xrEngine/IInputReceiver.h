// IInputReceiver.h: interface for the IInputReceiver class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/_flags.h"

// despite being unused in this file, it's almost always used in IR_* functions
// so it's logically correct to include it
#include "xr_level_controller.h"

class IInputReceiver
{
public:
    virtual ~IInputReceiver() = default;

    [[nodiscard]]
    bool IR_GetKeyState(int dik) const;

    virtual void IR_Capture();
    virtual void IR_Release();

    virtual void IR_OnActivate();
    virtual void IR_OnDeactivate();

    virtual void IR_OnMousePress(int /*btn*/) {}
    virtual void IR_OnMouseRelease(int /*btn*/) {}
    virtual void IR_OnMouseHold(int /*btn*/) {}
    virtual void IR_OnMouseWheel(float /*x*/, float /*y*/) {}
    // Told before the button or the key that came after it, in parts of a step where the mouse knows them.
    virtual void IR_OnMouseMove(float /*x*/, float /*y*/) {}

    virtual void IR_OnKeyboardPress(int /*dik*/) {}
    virtual void IR_OnKeyboardRelease(int /*dik*/) {}
    virtual void IR_OnKeyboardHold(int /*dik*/) {}
    virtual void IR_OnTextInput(pcstr /*text*/) {}

    virtual void IR_OnControllerPress(int /*dik*/, const ControllerAxisState& /*state*/) {}
    virtual void IR_OnControllerRelease(int /*dik*/, const ControllerAxisState& /*state*/) {}
    virtual void IR_OnControllerHold(int /*dik*/, const ControllerAxisState& /*state*/) {}
    // A stick that is held, by the time it is held for and not by frames: where it stood on average and for how many
    // seconds since it was last told of. The press and the hold tell where it stands.
    virtual void IR_OnControllerStick(int /*dik*/, const ControllerAxisState& /*state*/, float /*seconds*/) {}

    // The turn of the gamepad since the last frame, radians: right, down.
    virtual void IR_OnControllerAttitudeChange(Fvector /*change*/) {}
    // A finger on the touchpad: how far it slid since the last frame, in widths and heights of the pad.
    virtual void IR_OnControllerTouch(Fvector2 /*move*/) {}
    // The gamepad in use is gone: its battery is empty or its cable is out.
    virtual void IR_OnControllerLost() {}
};

extern float psMouseSens;
extern float psMouseSensScale;
// Menu and inventory cursor speed. 1.0 is the desktop pointer's own speed, which is what
// the cursor moves at and what this multiplies; it is deliberately independent of the aim
// sensitivity above, because pointing at a button and turning the character are not the
// same gesture and should not share a slider.
extern float psUICursorSens;
extern Flags32 psMouseInvert;

extern float psControllerStickInnerDeadZone;
extern float psControllerStickOuterDeadZone;
extern float psControllerCursorAutohideTime;
