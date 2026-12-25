#include "StdAfx.h"
#include "place/WeaponStatMgun.h"
#include "Common/world/ControlIntent.h"
#include "object/seats/Seat.h"

void CWeaponStatMgun::operate(Seat& seat, const ControlIntent& intent)
{
    if (!seat.fires_object())
    {
        SeatHost::operate(seat, intent);
        return;
    }

    if (!fis_zero(intent.look.x) || !fis_zero(intent.look.y))
    {
        float heading, pitch;
        m_destEnemyDir.getHP(heading, pitch);
        SetDesiredDir(heading - intent.look.x, pitch - intent.look.y);
    }

    if (const bool trigger = intent.is_held(ControlIntent::Fire); trigger != m_trigger)
    {
        m_trigger = trigger;
        trigger ? FireStart() : FireEnd();
    }
}
