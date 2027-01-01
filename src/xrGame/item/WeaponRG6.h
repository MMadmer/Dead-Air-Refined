#pragma once

#include "item/RocketLauncher.h"
#include "item/WeaponShotgun.h"

class CSE_Abstract;
struct GameEvent;

class CWeaponRG6 : public CRocketLauncher, public CWeaponShotgun
{
    using inheritedRL = CRocketLauncher;
    using inheritedSG = CWeaponShotgun;

public:
    ~CWeaponRG6() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void Load(LPCSTR section) override;
    pcstr shot_rule() const override { return "launch"; }
    // A press of the trigger launches one round.
    int GetCurrentFireMode() const override { return 1; }
    void OnEvent(const GameEvent& event) override;

protected:
    void FireStart() override;
    u8 AddCartridge(u8 cnt) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponShotgun);
};
