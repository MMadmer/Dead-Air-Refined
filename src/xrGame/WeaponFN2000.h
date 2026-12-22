#ifndef __XR_WEAPON_FN2000_H__
#define __XR_WEAPON_FN2000_H__

#pragma once

#include "WeaponMagazined.h"

class CWeaponFN2000 : public CWeaponMagazined
{
private:
    using inherited = CWeaponMagazined;

public:
    CWeaponFN2000();
    ~CWeaponFN2000() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};

#endif //__XR_WEAPON_FN2000_H__
