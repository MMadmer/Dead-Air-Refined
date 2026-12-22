#pragma once

#include "WeaponShotgun.h"

class CWeaponBM16 : public CWeaponShotgun
{
    using inherited = CWeaponShotgun;

public:
    ~CWeaponBM16() override;
    void Load(LPCSTR section) override;

protected:
    void PlayAnimShoot() override;
    void PlayAnimReload() override;
    void PlayReloadSound() override;
    void PlayAnimIdle() override;
    void PlayAnimIdleMoving() override;
    void PlayAnimIdleSprint() override;
    void PlayAnimShow() override;
    void PlayAnimHide() override;
    void PlayAnimBore() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponShotgun);
};
