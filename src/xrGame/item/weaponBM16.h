#pragma once

#include "item/WeaponShotgun.h"

class CWeaponBM16 : public CWeaponShotgun
{
    using inherited = CWeaponShotgun;

public:
    ~CWeaponBM16() override;

protected:
    bool TakeSounds(const shared_str& section, bool test) override;
    void PlayAnimShoot() override;
    void PlayAnimReload() override;
    void PlayReloadSound() override;
    void PlayAnimIdle() override;
    shared_str MovingClip(bool crouched) const override;
    void PlayAnimIdleSprint() override;
    void PlayAnimShow() override;
    void PlayAnimHide() override;
    void PlayAnimBore() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponShotgun);
};
