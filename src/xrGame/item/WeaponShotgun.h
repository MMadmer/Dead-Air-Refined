#pragma once

#include "item/WeaponShellLoaded.h"
#include "item/WeaponCustomPistol.h"
#include "item/WeaponMagazined.h"

// Fires shot by shot like a pistol, or by the mode chosen among those its section names.
class CWeaponShotgun : public CWeaponShellLoaded<CWeaponCustomPistol>
{
    using inherited = CWeaponShellLoaded<CWeaponCustomPistol>;

public:
    int GetCurrentFireMode() const override { return CWeaponMagazined::GetCurrentFireMode(); }

protected:
    void FireEnd() override;
    void switch2_Fire() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
