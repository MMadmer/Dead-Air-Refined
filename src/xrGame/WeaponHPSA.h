#ifndef __XR_WEAPON_HPSA_H__
#define __XR_WEAPON_HPSA_H__

#pragma once

#include "WeaponPistol.h"

class CWeaponHPSA : public CWeaponPistol
{
private:
    using inherited = CWeaponPistol;

protected:
public:
    CWeaponHPSA();
    ~CWeaponHPSA() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};

#endif //__XR_WEAPON_HPSA_H__
