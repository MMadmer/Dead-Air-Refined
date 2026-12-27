// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "item/WeaponShellLoaded.h"
#include "xrEngine/xr_level_controller.h"
#include "base/Cartridge.h"
#include "base/combat/StateTimeline.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponCustomPistol.h"
#include "item/WeaponMagazined.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife_Items.h"

template <typename Base>
bool CWeaponShellLoaded<Base>::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return false;

    const auto* server_weapon = smart_cast<CSE_ALifeItemWeaponShotGun*>(DC);
    R_ASSERT2(server_weapon, make_string("Invalid server entity for shotgun '%s'", this->cNameSect().c_str()));

    // The per-cartridge list and the elapsed count travel in different parts of the server
    // state and can disagree after an offline ammo change or a mod-side edit; the reference
    // (CoC net_Import, Dead Air 1.0 net_Spawn) applies what both sides agree on and keeps
    // the default cartridge for the rest instead of refusing the spawn.
    const size_t count = std::min(server_weapon->m_AmmoIDs.size(), this->m_magazine.size());
    for (size_t i = 0; i < count; ++i)
    {
        const u8 ammo_type = server_weapon->m_AmmoIDs[i];
        if (ammo_type < this->m_ammoTypes.size())
            this->m_magazine[i].Load(this->m_ammoTypes[ammo_type].c_str(), ammo_type);
    }
    return true;
}

template <typename Base>
void CWeaponShellLoaded<Base>::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);
    P.w_u8(u8(this->m_magazine.size()));
    for (const CCartridge& cartridge : this->m_magazine)
        P.w_u8(cartridge.m_LocalAmmoType);
}

template <typename Base>
bool CWeaponShellLoaded<Base>::TakeSounds(const shared_str& section, bool test)
{
    static constexpr CWeaponMagazined::SoundLine lines[] = {
        {.key = "snd_open_weapon", .alias = "sndOpen", .noise = SOUND_TYPE_WEAPON_RECHARGING, .exclusive = false},
        {.key = "snd_add_cartridge", .alias = "sndAddCartridge", .noise = SOUND_TYPE_WEAPON_RECHARGING, .exclusive = false},
        {.key = "snd_close_weapon", .alias = "sndClose", .noise = SOUND_TYPE_WEAPON_RECHARGING, .exclusive = false},
    };
    const bool common = inherited::TakeSounds(section, test);
    return (this->IsTriStateReload() && this->ReadSounds(lines, section, test)) || common;
}

template <typename Base>
bool CWeaponShellLoaded<Base>::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    if (cmd != kWPN_FIRE || !(flags & CMD_START) || !m_by_shell || this->m_sub_state != CWeapon::eSubstateReloadInProcess)
        return false;

    // Fire ends the loading; the shell in the hand still goes in, when the hand puts it there.
    if (this->m_timeline.running() && !this->m_timeline.given(combat::Moment::Act))
        m_last_shell = true;
    else
        this->m_sub_state = CWeapon::eSubstateReloadEnd;
    return true;
}

template <typename Base>
void CWeaponShellLoaded<Base>::OnStateAct(u32 state)
{
    if (state != CWeapon::eReload || !m_by_shell)
        return inherited::OnStateAct(state);
    if (this->m_sub_state != CWeapon::eSubstateReloadInProcess)
        return;

    if (TakesShell())
        m_shell_left |= AddCartridge(1) != 0;
    if (std::exchange(m_last_shell, false))
        this->m_sub_state = CWeapon::eSubstateReloadEnd;
}

template <typename Base>
void CWeaponShellLoaded<Base>::OnAnimationEnd(u32 state)
{
    if (state != CWeapon::eReload || !m_by_shell)
    {
        this->m_sub_state = CWeapon::eSubstateReloadBegin;
        return inherited::OnAnimationEnd(state);
    }

    switch (this->m_sub_state)
    {
    case CWeapon::eSubstateReloadBegin:
        this->m_sub_state = CWeapon::eSubstateReloadInProcess;
        this->SwitchState(CWeapon::eReload);
        break;

    case CWeapon::eSubstateReloadInProcess:
        if (m_shell_left)
            this->m_sub_state = CWeapon::eSubstateReloadEnd;
        this->SwitchState(CWeapon::eReload);
        break;

    case CWeapon::eSubstateReloadEnd:
        this->m_sub_state = CWeapon::eSubstateReloadBegin;
        this->SwitchState(CWeapon::eIdle);
        break;
    }
}

template <typename Base>
void CWeaponShellLoaded<Base>::Reload()
{
    if (this->IsMisfire() || !this->IsTriStateReload())
        return inherited::Reload();

    if (!TakesShell())
        return;
    this->CWeapon::Reload();
    this->m_sub_state = CWeapon::eSubstateReloadBegin;
    this->SwitchState(CWeapon::eReload);
}

template <typename Base>
void CWeaponShellLoaded<Base>::OnStateSwitch(u32 S, u32 oldState)
{
    m_last_shell = false;
    m_by_shell = S == CWeapon::eReload && this->IsTriStateReload() && !this->IsMisfire();
    if (!m_by_shell)
        return inherited::OnStateSwitch(S, oldState);

    this->CWeapon::OnStateSwitch(S, oldState);

    if (!TakesShell())
        this->m_sub_state = CWeapon::eSubstateReloadEnd;

    switch (this->m_sub_state)
    {
    case CWeapon::eSubstateReloadBegin: Open(); break;
    case CWeapon::eSubstateReloadInProcess: TakeShell(); break;
    case CWeapon::eSubstateReloadEnd: Close(); break;
    }
}

template <typename Base>
void CWeaponShellLoaded<Base>::Open()
{
    this->PlaySound("sndOpen", this->get_LastFP());
    this->PlayHUDMotion("anm_open", "anim_open", FALSE, this, this->GetState());
    this->SetPending(TRUE);
}

template <typename Base>
void CWeaponShellLoaded<Base>::TakeShell()
{
    m_shell_left = false;
    this->PlaySound("sndAddCartridge", this->get_LastFP());
    this->PlayHUDMotion("anm_add_cartridge", "anim_add_cartridge", FALSE, this, this->GetState());
    this->SetPending(TRUE);
}

template <typename Base>
void CWeaponShellLoaded<Base>::Close()
{
    this->SetPending(FALSE);
    if (this->isHUDAnimationExist("anm_close"))
    {
        this->PlaySound("sndClose", this->get_LastFP());
        this->PlayHUDMotion("anm_close", "anim_close", TRUE, this, this->GetState());
    }
    else
        this->SwitchState(CWeapon::eIdle);
}

template <typename Base>
bool CWeaponShellLoaded<Base>::HaveCartridgeInInventory(u8 cnt)
{
    if (this->unlimited_ammo())
        return true;
    if (!this->m_pInventory)
        return false;

    u32 ac = this->GetAmmoCount(this->m_ammoType);
    if (ac < cnt)
    {
        for (u8 i = 0; i < u8(this->m_ammoTypes.size()); ++i)
        {
            if (this->m_ammoType == i)
                continue;
            ac += this->GetAmmoCount(i);
            if (ac >= cnt)
            {
                this->m_ammoType = i;
                break;
            }
        }
    }
    return ac >= cnt;
}

template <typename Base>
u8 CWeaponShellLoaded<Base>::AddCartridge(u8 cnt)
{
    if (this->IsMisfire())
        this->bMisfire = false;

    if (this->m_set_next_ammoType_on_reload != CWeapon::undefined_ammo_type)
        this->m_ammoType = std::exchange(this->m_set_next_ammoType_on_reload, CWeapon::undefined_ammo_type);

    if (!HaveCartridgeInInventory(1))
        return 0;

    const u8 type = this->m_ammoType;
    CWeaponAmmo* ammo = this->GetAmmoForReload(this->m_ammoTypes[type]);
    VERIFY(u32(this->iAmmoElapsed) == this->m_magazine.size());

    if (this->m_DefaultCartridge.m_LocalAmmoType != type)
        this->m_DefaultCartridge.Load(this->m_ammoTypes[type], type);

    CCartridge cartridge = this->m_DefaultCartridge;
    for (; cnt; --cnt)
    {
        if (!this->unlimited_ammo() && !ammo->Get(cartridge))
            break;
        ++this->iAmmoElapsed;
        cartridge.m_LocalAmmoType = type;
        this->m_magazine.push_back(cartridge);
    }
    this->WeightChanged();

    VERIFY(u32(this->iAmmoElapsed) == this->m_magazine.size());

    // An emptied box is thrown away.
    if (ammo && !ammo->m_boxCurr)
        ammo->SetDropManual(TRUE);

    return cnt;
}

template class CWeaponShellLoaded<CWeaponMagazined>;
template class CWeaponShellLoaded<CWeaponCustomPistol>;
