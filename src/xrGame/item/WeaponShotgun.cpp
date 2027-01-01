// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/WeaponShotgun.h"

void CWeaponShotgun::switch2_Fire()
{
    if (GetCurrentFireMode() == 1)
        inherited::switch2_Fire();
    else
        CWeaponMagazined::switch2_Fire();
}

void CWeaponShotgun::FireEnd()
{
    // A queue of so many rounds ends by itself, one without an end with the trigger.
    if (GetCurrentFireMode() == WEAPON_ININITE_QUEUE)
        CWeaponMagazined::FireEnd();
    else
        inherited::FireEnd();
}
