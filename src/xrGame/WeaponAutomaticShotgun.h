#pragma once

#include "WeaponShellLoaded.h"
#include "WeaponMagazined.h"

class CWeaponAutomaticShotgun : public CWeaponShellLoaded<CWeaponMagazined>
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
