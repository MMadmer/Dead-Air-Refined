#ifndef __XR_WEAPON_LR300_H__
#define __XR_WEAPON_LR300_H__
#pragma once

#include "WeaponMagazined.h"

class CWeaponLR300 : public CWeaponMagazined
{
private:
    using inherited = CWeaponMagazined;

public:

    CWeaponLR300();
    ~CWeaponLR300() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};

#endif //__XR_WEAPON_LR300_H__
