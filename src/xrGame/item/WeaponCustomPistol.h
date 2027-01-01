#pragma once
#include "item/WeaponMagazined.h"

class CWeaponCustomPistol : public CWeaponMagazined
{
    using inherited = CWeaponMagazined;

public:
    CWeaponCustomPistol();
    virtual ~CWeaponCustomPistol();
    int GetCurrentFireMode() const override { return 1; }

protected:
    void FireEnd() override;
    void switch2_Fire() override;
};
