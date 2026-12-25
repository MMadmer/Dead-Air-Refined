#pragma once

#include "WeaponShellLoaded.h"
#include "WeaponCustomPistol.h"
#include "WeaponMagazined.h"

class CWeaponShotgun : public CWeaponShellLoaded<CWeaponCustomPistol>
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
