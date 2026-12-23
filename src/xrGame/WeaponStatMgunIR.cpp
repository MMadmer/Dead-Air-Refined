#include "StdAfx.h"
#include "WeaponStatMgun.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/IInputReceiver.h"

void CWeaponStatMgun::OnAxisMove(float x, float y, float scaleX, float scaleY, bool invertX, bool invertY)
{
    if (fis_zero(x) && fis_zero(y))
        return;

    float h, p;
    m_destEnemyDir.getHP(h, p);
    h -= (invertX ? -1.f : 1.f) * x * scaleX;
    p -= (invertY ? -1.f : 1.f) * y * scaleY;
    SetDesiredDir(h, p);
}


void CWeaponStatMgun::GamepadTurn(const ControllerAxisState& stick)
{
    const Fvector2 turn = m_gamepad_look.Turn(stick, false, 1.f);
    OnAxisMove(turn.x, turn.y, 1.f, 1.f, false, false);
}

void CWeaponStatMgun::OnMouseMove(int dx, int dy)
{
    const float scale = psMouseSens * psMouseSensScale / 50.f;
    OnAxisMove(float(dx), float(dy), scale, scale * 3.f / 4.f, false, psMouseInvert.test(1));
}

void CWeaponStatMgun::OnKeyboardPress(int dik)
{
    switch (dik)
    {
    case kWPN_FIRE: FireStart(); break;
    };
}

void CWeaponStatMgun::OnKeyboardRelease(int dik)
{
    switch (dik)
    {
    case kWPN_FIRE: FireEnd(); break;
    };
}

void CWeaponStatMgun::OnKeyboardHold(int dik)
{

}

void CWeaponStatMgun::OnControllerPress(int cmd, const ControllerAxisState& state)
{
    switch (cmd)
    {
    case kLOOK_AROUND:
        GamepadTurn(state);
        break;

    default:
        OnKeyboardPress(cmd);
        break;
    };
}

void CWeaponStatMgun::OnControllerRelease(int cmd, const ControllerAxisState& state)
{
    switch (cmd)
    {
    case kLOOK_AROUND:
        break;

    default:
        OnKeyboardRelease(cmd);
        break;
    };
}

void CWeaponStatMgun::OnControllerHold(int cmd, const ControllerAxisState& state)
{
    switch (cmd)
    {
    case kLOOK_AROUND:
        GamepadTurn(state);
        break;
    }; // switch (cmd)
}

void CWeaponStatMgun::OnControllerAttitudeChange(Fvector change)
{
    const Fvector2 turn = GamepadGyroTurn(change, 1.f);
    OnAxisMove(turn.x, turn.y, 1.f, 1.f, false, false);
}
