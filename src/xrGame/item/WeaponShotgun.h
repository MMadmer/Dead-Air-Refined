#pragma once

#include "item/WeaponShellLoaded.h"
#include "item/WeaponCustomPistol.h"
#include "item/WeaponMagazined.h"

class CWeaponShotgun : public CWeaponShellLoaded<CWeaponCustomPistol>
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
