#pragma once

#include "WeaponMagazinedWGrenade.h"

class CWeaponGroza : public CWeaponMagazinedWGrenade
{
    using inherited = CWeaponMagazinedWGrenade;

public:
    CWeaponGroza();
    ~CWeaponGroza() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazinedWGrenade);
};
