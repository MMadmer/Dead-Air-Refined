#pragma once
#include "item/WeaponMagazined.h"
#include "item/RocketLauncher.h"
#include "base/Cartridge.h"
#include "item/Weapon.h"
#include "base/inventory_space.h"

class CSE_Abstract;
struct GameEvent;
struct ItemBrief;

class CWeaponFakeGrenade;

// The magazine a weapon with a launcher does not fire from now, be it the launcher's or its own: the entity has the other
// one, and a place for no more than 63 rounds of four kinds beside it.
class MagazineAside final : public SaveComponents::State
{
public:
    MagazineAside(u8& type, xr_vector<CCartridge>& rounds) : m_type(type), m_rounds(rounds) {}

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;

private:
    u8& m_type;
    xr_vector<CCartridge>& m_rounds;
};

class CWeaponMagazinedWGrenade : public CWeaponMagazined, public CRocketLauncher
{
    using inherited = CWeaponMagazined;

public:
    CWeaponMagazinedWGrenade(ESoundTypes eSoundType = SOUND_TYPE_WEAPON_SUBMACHINEGUN);
    ~CWeaponMagazinedWGrenade() override;

    void Load(LPCSTR section) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override;
    void TellEntity(CSE_Abstract& entity) const override;
    void net_Spawn_install_upgrades(CSE_Abstract* DC) override;

    void OnH_B_Independent(bool just_before_destroy) override;

    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    bool Attach(PIItem pIItem, bool b_send_event) override;
    bool Detach(const char* item_section_name, bool b_spawn_item) override;
    void InitAddons() override;
    bool UseScopeTexture() override;
    float CurrentZoomFactor() override;
    u8 GetCurrentHudOffsetIdx() override;
    void FireEnd() override;
    void LaunchGrenade();

    void OnStateSwitch(u32 S, u32 oldState) override;

    void switch2_Reload() override;
    void state_Fire(float dt) override;
    void OnShot() override;
    void OnEvent(const GameEvent& event) override;
    void ReloadMagazine() override;
    void UnloadMagazine(bool spawn_ammo = true) override;

    bool Action(u16 cmd, u32 flags) override;


    //переключение в режим подствольника
    bool SwitchMode();
    bool CanSwitchToGL();
    void PerformSwitchGL();
    void OnAnimationEnd(u32 state) override;
    void OnMagazineEmpty() override;
    ItemBrief Brief() const override;
    int GetAmmoMagSize() const override { return m_bGrenadeMode ? 1 : inherited::GetAmmoMagSize(); }
    u8 MagazineAmmoType() const override { return m_bGrenadeMode ? AsideAmmoType() : inherited::MagazineAmmoType(); }

    bool IsNecessaryItem(const shared_str& item_sect) override;
    float OwnWeight() const override;

    //виртуальные функции для проигрывания анимации HUD
    void PlayAnimShow() override;
    void PlayAnimHide() override;
    void PlayAnimReload() override;
    void PlayAnimIdle() override;
    void PlayAnimShoot() override;
    virtual void PlayAnimModeSwitch();
    void PlayAnimBore() override;

private:
    bool TakeSounds(const shared_str& section, bool test) override;
    void TakeAmmoTypes() override;
    void TakeFirstAmmoType() override;
    // The launcher unloads to the last round even where the rifle keeps one in its chamber.
    bool HasDetachableMagazine() const override { return !m_bGrenadeMode && inherited::HasDetachableMagazine(); }

    const xr_vector<CCartridge>& LauncherMagazine() const { return m_bGrenadeMode ? m_magazine : m_magazine2; }
    u8 AsideAmmoType() const { return m_magazine2.empty() ? m_ammoType2 : m_magazine2.back().m_LocalAmmoType; }

public:
    //дополнительные параметры патронов
    //для подствольника
    //-	CWeaponAmmo*			m_pAmmo2;
    xr_vector<shared_str> m_ammoTypes2;
    u8 m_ammoType2;

    xr_vector<CCartridge> m_magazine2;

    bool m_bGrenadeMode;

    CCartridge m_DefaultCartridge2;
    MagazineAside m_kept_aside{m_ammoType2, m_magazine2};

    virtual void UpdateGrenadeVisibility(bool visibility);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
