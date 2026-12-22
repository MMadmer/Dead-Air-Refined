#pragma once

#include "WeaponMagazinedWGrenade.h"

class CWeaponAK74 : public CWeaponMagazinedWGrenade
{
private:
    using inherited = CWeaponMagazinedWGrenade;

public:
    CWeaponAK74(ESoundTypes eSoundType = SOUND_TYPE_WEAPON_SUBMACHINEGUN);
    ~CWeaponAK74() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazinedWGrenade);
};
