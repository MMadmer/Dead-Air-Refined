#pragma once

#include "item/WeaponCustomPistol.h"
#include "item/WeaponMagazined.h"

class CWeaponSVD : public CWeaponCustomPistol
{
    using inherited = CWeaponCustomPistol;

protected:
    void switch2_Fire() override;
    void OnAnimationEnd(u32 state) override;

public:
    CWeaponSVD();
    ~CWeaponSVD() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
