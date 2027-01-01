// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/PhotoMode.h"

#include "interface/GameUI.h"
#include "interface/PhotoWorld.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Views/Photo/UIPhotoWnd.h"
#include "xrPhoto/Session.h"

extern bool g_bDisableAllInput;
extern bool g_da_block_all_except_movement;

namespace PhotoMode
{
namespace
{
constexpr u32 together = 250; // ms between the presses of the two sticks
constexpr float mouse_pitch_share = 0.75f; // as of the player's look

struct Mode
{
    PhotoWorld world;
    photo::Session session{world};
    CUIPhotoWnd window;
    Fvector2 drag{};
    bool panel{true};
    bool closes{};
};
std::unique_ptr<Mode> s_mode;
u32 s_stick_pressed[2]{};

bool key_down(EGameActions action)
{
    bool down = false;
    ForAllActionKeys(action, [&](size_t, int key) { return down = down || (key < XR_CONTROLLER_BUTTON_INVALID && pInput->iGetAsyncKeyState(key)); });
    return down;
}

float axis_of(EGameActions more, EGameActions less) { return float(key_down(more)) - float(key_down(less)); }

// Softer near the middle: a camera is led by small moves.
Fvector2 eased(const ControllerAxisState& stick)
{
    const float length = std::min(std::sqrt(stick.x * stick.x + stick.y * stick.y), 1.f);
    return {stick.x * length, stick.y * length};
}

photo::Hands hands_now(Mode& mode)
{
    photo::Hands hands;
    const ControllerState& pad = pInput->iGetAsyncControllerState();
    const Fvector2 way = eased(pad.axis.left), turn = eased(pad.axis.right);
    hands.way.set(axis_of(kR_STRAFE, kL_STRAFE) + way.x,
        axis_of(kJUMP, kCROUCH) + pad.axis.trigger_right.magnitude - pad.axis.trigger_left.magnitude, axis_of(kFWD, kBACK) - way.y);
    hands.turn.set(turn.x, -turn.y);
    hands.drag = std::exchange(mode.drag, Fvector2{});
    hands.roll = axis_of(kR_LOOKOUT, kL_LOOKOUT);
    hands.fast = key_down(kACCEL) || key_down(kSPRINT_TOGGLE) || pInput->iGetAsyncKeyState(XR_CONTROLLER_BUTTON_LEFTSTICK);
    return hands;
}

bool may_open()
{
    return g_pGameLevel && g_pGameLevel->bReady && !Device.dwPrecacheFrame && g_actor && g_actor->g_Alive() && !g_bDisableAllInput &&
        !g_da_block_all_except_movement && CurrentGameUI() && !CurrentGameUI()->TopInputReceiver();
}
} // namespace

bool Open()
{
    if (s_mode)
        return true;
    if (!may_open())
        return false;
    let_go_of_hands(true);
    s_mode = std::make_unique<Mode>();
    if (!s_mode->window.Init())
    {
        s_mode.reset();
        return false;
    }
    s_mode->window.ShowDialog(false);
    return true;
}

void Close()
{
    if (s_mode)
        s_mode->closes = true;
}

void Drop()
{
    if (!s_mode)
        return;
    if (s_mode->window.IsShown())
        s_mode->window.HideDialog();
    s_mode.reset();
}

photo::Session* Session() { return s_mode ? &s_mode->session : nullptr; }
bool PanelShown() { return s_mode && s_mode->panel; }

void ShowPanel(bool shown)
{
    if (s_mode)
        s_mode->panel = shown;
}

void Run()
{
    if (!s_mode)
        return;
    if (!s_mode->closes && s_mode->world.Holds())
    {
        s_mode->world.Keep();
        if (s_mode->session.Frame(hands_now(*s_mode), Device.fTimeDeltaUnscaled))
            return;
    }
    Drop();
}

bool OpensBy(int key)
{
    if (key != XR_CONTROLLER_BUTTON_LEFTSTICK && key != XR_CONTROLLER_BUTTON_RIGHTSTICK)
        return false;
    const bool right = key == XR_CONTROLLER_BUTTON_RIGHTSTICK;
    s_stick_pressed[right] = Device.dwTimeContinual;
    return !s_mode && pInput->iGetAsyncKeyState(right ? XR_CONTROLLER_BUTTON_LEFTSTICK : XR_CONTROLLER_BUTTON_RIGHTSTICK) &&
        Device.dwTimeContinual - s_stick_pressed[!right] < together && Open();
}

bool Turn(float dx, float dy)
{
    if (!s_mode || (s_mode->panel && !pInput->iGetAsyncKeyState(MOUSE_2)))
        return false;
    const float scale = psMouseSens * psMouseSensScale / 50.f;
    s_mode->drag.add({dx * scale, (psMouseInvert.test(1) ? dy : -dy) * scale * mouse_pitch_share});
    return true;
}

bool Zoom(float steps)
{
    if (!s_mode || s_mode->window.OverPanel())
        return false;
    if (!fis_zero(steps))
        s_mode->session.Zoom(steps > 0.f ? 1 : -1);
    return true;
}
} // namespace PhotoMode
