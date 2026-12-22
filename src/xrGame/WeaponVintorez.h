#pragma once

#include "WeaponMagazined.h"

class CWeaponVintorez : public CWeaponMagazined
{
    using inherited = CWeaponMagazined;

public:
    CWeaponVintorez();
    ~CWeaponVintorez() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
