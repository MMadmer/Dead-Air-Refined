#pragma once

#include "WeaponCustomPistol.h"

class CWeaponShotgun : public CWeaponCustomPistol
{
    using inherited = CWeaponCustomPistol;

public:
    CWeaponShotgun();
    ~CWeaponShotgun() override;

    void Load(LPCSTR section) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override;
    void net_Import(NET_Packet& P) override;

    void Reload() override;
    void switch2_Fire() override;
    void switch2_StartReload();
    void switch2_AddCartgidge();
    void switch2_EndReload();

    virtual void PlayAnimOpenWeapon();
    virtual void PlayAnimAddOneCartridgeWeapon();
    void PlayAnimCloseWeapon();

    bool Action(u16 cmd, u32 flags) override;

protected:
    void OnAnimationEnd(u32 state) override;
    void TriStateReload();
    void OnStateSwitch(u32 S, u32 oldState) override;

    bool HaveCartridgeInInventory(u8 cnt);
    virtual u8 AddCartridge(u8 cnt);

    ESoundTypes m_eSoundOpen;
    ESoundTypes m_eSoundAddCartridge;
    ESoundTypes m_eSoundClose;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
