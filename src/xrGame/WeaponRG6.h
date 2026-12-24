#pragma once

#include "RocketLauncher.h"
#include "WeaponShotgun.h"

class CWeaponRG6 : public CRocketLauncher, public CWeaponShotgun
{
    using inheritedRL = CRocketLauncher;
    using inheritedSG = CWeaponShotgun;

public:
    ~CWeaponRG6() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void Load(LPCSTR section) override;
    pcstr shot_kind() const override { return "launch"; }
    void OnEvent(NET_Packet& P, u16 type) override;

protected:
    void FireStart() override;
    u8 AddCartridge(u8 cnt) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponShotgun);
};
