#include "StdAfx.h"
#include "WeaponStatMgun.h"
#include "Common/world/ControlIntent.h"

void CWeaponStatMgun::Control(const ControlIntent& intent)
{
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
