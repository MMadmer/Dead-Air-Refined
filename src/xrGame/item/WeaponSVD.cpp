#include "StdAfx.h"
#include "item/WeaponSVD.h"
#include "base/combat/WeaponCore.h"
#include "item/HudItem.h"
#include "object/ShootingObject.h"
#include "item/Weapon.h"

CWeaponSVD::CWeaponSVD() {}
CWeaponSVD::~CWeaponSVD() {}
void CWeaponSVD::switch2_Fire()
{
    // Same as CWeaponMagazined::switch2_Fire: the shot interval paces firing, not the animation.
    m_bFireSingleShot = true;
    m_core.release();
    SetPending(TRUE);
    m_iShotNum = 0;
    m_bStopedAfterQueueFired = false;
}

void CWeaponSVD::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eFire: { SetPending(FALSE);
    }
    break; // End of reload animation
    }
    inherited::OnAnimationEnd(state);
}
