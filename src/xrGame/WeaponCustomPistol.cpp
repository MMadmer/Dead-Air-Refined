#include "StdAfx.h"
#include "WeaponCustomPistol.h"
#include "combat/WeaponCore.h"
#include "HudItem.h"
#include "ShootingObject.h"

CWeaponCustomPistol::CWeaponCustomPistol() : CWeaponMagazined(SOUND_TYPE_WEAPON_PISTOL) {}
CWeaponCustomPistol::~CWeaponCustomPistol() {}

void CWeaponCustomPistol::switch2_Fire()
{
    m_bFireSingleShot = true;
    m_core.release();
    m_iShotNum = 0;
    m_bStopedAfterQueueFired = false;
}

void CWeaponCustomPistol::FireEnd()
{
    if (m_core.due())
    {
        SetPending(false);
        inherited::FireEnd();
    }
}
