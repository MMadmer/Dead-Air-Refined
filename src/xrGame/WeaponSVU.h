#pragma once

#include "WeaponCustomPistol.h"

class CWeaponSVU : public CWeaponCustomPistol
{
    using inherited = CWeaponCustomPistol;

public:
    CWeaponSVU() {}
    ~CWeaponSVU() override {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
