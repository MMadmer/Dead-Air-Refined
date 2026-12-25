#pragma once
#include "item/WeaponCustomPistol.h"

class CWeaponPistol : public CWeaponCustomPistol
{
    using inherited = CWeaponCustomPistol;

public:
    CWeaponPistol();
    ~CWeaponPistol() override;

    void switch2_Reload() override;

    void OnAnimationEnd(u32 state) override;
    void net_Destroy() override;
    void OnH_B_Chield() override;

    //анимации
    void PlayAnimShow() override;
    void PlayAnimIdle() override;
    shared_str MovingClip(bool crouched) const override;
    void PlayAnimIdleSprint() override;
    void PlayAnimHide() override;
    void PlayAnimShoot() override;
    void PlayAnimBore() override;
    void PlayAnimAim() override;

protected:
    bool AllowFireWhileWorking() override { return true; }
    bool TakeSounds(const shared_str& section, bool test) override;
};
