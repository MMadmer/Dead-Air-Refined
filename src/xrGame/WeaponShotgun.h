#pragma once

#include "WeaponShellLoaded.h"

class CWeaponShotgun : public CWeaponShellLoaded<CWeaponCustomPistol>
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
