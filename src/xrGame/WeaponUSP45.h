#pragma once

#include "WeaponPistol.h"

class CWeaponUSP45 : public CWeaponPistol
{
    using inherited = CWeaponPistol;

public:
    CWeaponUSP45() {}
    ~CWeaponUSP45() override {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
