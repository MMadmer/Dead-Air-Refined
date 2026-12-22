#pragma once

#include "WeaponPistol.h"

class CWeaponFORT : public CWeaponPistol
{
private:
    using inherited = CWeaponPistol;

protected:
public:
    CWeaponFORT() {}
    ~CWeaponFORT() override {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
