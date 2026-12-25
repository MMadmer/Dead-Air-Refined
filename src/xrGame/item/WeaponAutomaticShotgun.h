#pragma once

#include "item/WeaponShellLoaded.h"
#include "item/WeaponMagazined.h"

class CWeaponAutomaticShotgun : public CWeaponShellLoaded<CWeaponMagazined>
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
