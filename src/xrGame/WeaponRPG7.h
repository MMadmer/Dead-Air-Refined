#pragma once

#include "WeaponCustomPistol.h"
#include "RocketLauncher.h"

class CWeaponRPG7 : public CWeaponCustomPistol, public CRocketLauncher
{
    using inherited = CWeaponCustomPistol;

public:
    CWeaponRPG7();
    ~CWeaponRPG7() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void OnStateSwitch(u32 S, u32 oldState) override;
    void OnEvent(NET_Packet& P, u16 type) override;
    void ReloadMagazine() override;
    void Load(LPCSTR section) override;
    void switch2_Fire() override;
    void FireTrace(const Fvector& P, const Fvector& D) override;
    void on_a_hud_attach() override;

    void FireStart() override;
    void SwitchState(u32 S) override;

    void UpdateMissileVisibility();
    void UnloadMagazine(bool spawn_ammo = true) override;

    void net_Import(NET_Packet& P) override; // import from server
protected:
    bool AllowBore() override;
    void PlayAnimReload() override;

    shared_str m_sRocketSection;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
