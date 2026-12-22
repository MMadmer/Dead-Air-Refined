#pragma once

#include "WeaponMagazined.h"

class CWeaponVal : public CWeaponMagazined
{
    using inherited = CWeaponMagazined;

public:
    CWeaponVal();
    ~CWeaponVal() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
